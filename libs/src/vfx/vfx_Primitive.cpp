#include "nn/vfx/vfx_Primitive.h"

#include <algorithm>
#include <cstring>
#include <memory>

#include "nn/gfx/gfx_Buffer.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/gfx/gfx_MemoryPool.h"
#include "nn/util/util_Memory.h"
#include "nn/vfx/vfx_ResourceFile.h"
#include "nn/vfx/vfx_TemporaryBuffer.h"

namespace nn::vfx {
namespace {

constexpr u32 kIndexBufferUsage = 0x24;   // GpuAccess_IndexBuffer | GpuAccess_Read
constexpr u32 kVertexBufferUsage = 0x44;  // GpuAccess_VertexBuffer | GpuAccess_Read
constexpr u32 kCpuCachedPoolFlags =
    nn::gfx::MemoryPoolProperty_CpuCached | nn::gfx::MemoryPoolProperty_GpuCached;

// f_812a9700 reads an attribute's data from the header's slot, sizes its buffer by bufferFormat and gives its record
// the gfx format and stride of attributeFormat. The name (NnVfx3VertexAttrPosition0, ...) is not read here.
struct MeshVertexAttribute {
    const char* pName = nullptr;
    u8 slot = 0;              // +0x08: MeshFileHeader::attributeData, < kMaxAttributeSlots
    u8 bufferFormat = 0;      // +0x09: 0..3: 1..4 floats a vertex; 4..11: no buffer
    u8 attributeFormat = 0;   // +0x0a: kAttributeFormats
    u8 reserved0b[5] = {};
};
static_assert(sizeof(MeshVertexAttribute) == 0x10);

constexpr s32 kMaxAttributeSlots = 10;

struct MeshAttributeData {
    const void* pData = nullptr;
    u64 reserved08 = 0;
};

// The engine's format table (nn::gfx AttributeFormat, read by f_812a9700) and the strides f_812aa5f0 gives them
struct AttributeFormatInfo {
    u32 format;
    s32 stride;
};
constexpr AttributeFormatInfo kAttributeFormats[] = {
    {0x1405, 4}, {0x1705, 8}, {0x1805, 12}, {0x1905, 16}, {0x204, 1}, {0x904, 2}, {0xb04, 4}, {0xa04, 2},
};

struct MeshFileHeader {
    u8 reserved00[0x10] = {};
    s32 vertexCount = 0;                        // +0x10
    s32 indexCount = 0;                         // +0x14
    const MeshVertexAttribute* pAttributes = nullptr;  // +0x18
    s32 attributeCount = 0;                     // +0x20
    s32 attributeStride = 0;                    // +0x24
    const void* pIndexData = nullptr;           // +0x28
    u8 reserved30[8] = {};
    MeshAttributeData attributeData[kMaxAttributeSlots]{};  // +0x38
};
static_assert(NN_OFFSETOF(MeshFileHeader, pIndexData) == 0x28);
static_assert(NN_OFFSETOF(MeshFileHeader, attributeData) == 0x38);

}  // namespace

struct MeshBufferStorage {
    TemporaryBuffer buffer{};
    nn::gfx::MemoryPool pool{};
    void* pCpuMemory = nullptr;
    u64 cpuMemorySize = 0;
};

namespace {

bool InitMeshBuffer(MeshBufferStorage* pStorage, const nn::gfx::Device* pDevice, Heap& allocator,
                    const void* pSrcData, u64 dataSize, u32 usage, std::string_view name) {
    const u64 alignment = std::max<u64>(nn::gfx::GetBufferAlignment(pDevice, usage), 0x1000);
    const u64 poolSize = nn::util::AlignUp(dataSize, alignment);
    void* pCpuMem = allocator.Allocate(poolSize, alignment);
    if (pCpuMem == nullptr) return false;
    pStorage->pCpuMemory = pCpuMem;
    pStorage->cpuMemorySize = poolSize;
    pStorage->pool.Init(pDevice, {kCpuCachedPoolFlags, static_cast<u32>(poolSize), pCpuMem, 0});
    pStorage->buffer.Init(pDevice, &pStorage->pool, kCpuCachedPoolFlags, 0, dataSize, 1, usage, name);
    if (!pStorage->buffer.IsValid()) return false;
    if (u8* pMapped = pStorage->buffer.Map(0); pMapped != nullptr) {
        std::memcpy(pMapped, pSrcData, dataSize);
        pStorage->buffer.Flush();
    }
    return true;
}

void FinalizeMeshBuffer(MeshBufferStorage* pStorage, Heap* pAllocator) {
    if (pStorage == nullptr) return;
    if (pStorage->buffer.IsValid()) pStorage->buffer.Finalize();
    if (pStorage->pool.GetHandle() != nullptr) pStorage->pool.Finalize();
    if (pStorage->pCpuMemory != nullptr && pAllocator != nullptr) {
        pAllocator->Free(pStorage->pCpuMemory);
        pStorage->pCpuMemory = nullptr;
        pStorage->cpuMemorySize = 0;
    }
}


}  // namespace

void MeshPrimitive::BindVertexBuffer(nn::gfx::CommandBuffer* pCmd, s32 index, PrimitiveDrawInfo& /*info*/) const {
    if (index < 0 || m_SubCount < 1 || index >= m_VertexBufferCount) return;

    const VertexBufferRecord& rec = m_pVertexBuffers[index];
    pCmd->SetVertexBuffer(index, rec.address, static_cast<usize>(rec.stride), static_cast<usize>(rec.size));
}

void MeshPrimitive::DrawInstanced(nn::gfx::CommandBuffer* pCmd, s32 instanceCount, s32 baseInstance,
                                  PrimitiveDrawInfo& /*info*/) const {
    if (m_SubCount < 1) return;

    pCmd->DrawIndexed(
        nn::gfx::PrimitiveTopology_TriangleList,
        nn::gfx::IndexFormat_Uint32,
        m_IndexBuffer,
        static_cast<s32>(m_IndexCount),
        instanceCount,
        0,
        baseInstance);
}

bool FileMesh::Init(const nn::gfx::Device* pDevice, Heap* pHeap, const u8* pMeshData, std::string_view name) {
    if (pMeshData == nullptr || pHeap == nullptr) return false;
    const auto& header = *reinterpret_cast<const MeshFileHeader*>(pMeshData);
    if (header.vertexCount < 1) return false;

    Heap& allocator = *pHeap;

    // Index buffer
    const u64 indexBytes = static_cast<u64>(header.indexCount) * sizeof(u32);
    m_pIndexBufferStorage = new MeshBufferStorage();
    if (!InitMeshBuffer(m_pIndexBufferStorage, pDevice, allocator, header.pIndexData, indexBytes, kIndexBufferUsage,
                        name)) {
        Finalize(pDevice, &allocator);
        return false;
    }

    m_SubCount = header.vertexCount;
    m_IndexCount = static_cast<u32>(header.indexCount);
    m_IndexBuffer = m_pIndexBufferStorage->buffer.GetBaseAddress();

    // Vertex attribute buffers
    const s32 attrCount = header.attributeCount;
    m_VertexBufferCount = attrCount;
    if (attrCount > 0) {
        VertexBufferRecord* pRecords = nullptr;
        if (attrCount <= kMaxInlineVertexBuffers) {
            pRecords = m_InlineVertexBuffers;
        } else {
            pRecords = allocator.Allocate<VertexBufferRecord>(attrCount);
            if (pRecords == nullptr) {
                Finalize(pDevice, &allocator);
                return false;
            }
            std::uninitialized_value_construct_n(pRecords, attrCount);
            m_OwnsVertexBufferArray = true;
        }
        m_pVertexBuffers = pRecords;

        m_pVertexBuffersStorage = new std::vector<MeshBufferStorage>(static_cast<usize>(attrCount));
        for (s32 i = 0; i < attrCount; ++i) {
            const auto& attr = *reinterpret_cast<const MeshVertexAttribute*>(
                reinterpret_cast<const u8*>(header.pAttributes) + static_cast<s64>(header.attributeStride) * i);
            if (attr.attributeFormat >= std::size(kAttributeFormats)) {
                Finalize(pDevice, &allocator);
                return false;
            }
            if (attr.slot < kMaxAttributeSlots && attr.pName != nullptr) {
                const auto* pData = static_cast<const f32*>(header.attributeData[attr.slot].pData);
                const std::string_view attrName(attr.pName);
                if (attrName == "NnVfx3VertexAttrPosition0") m_pPositions = pData;
                else if (attrName == "NnVfx3VertexAttrNormal0") m_pNormals = pData;
                else if (attrName == "NnVfx3VertexAttrColor0") m_pColors0 = pData;
            }
            pRecords[i].format = kAttributeFormats[attr.attributeFormat].format;
            pRecords[i].stride = kAttributeFormats[attr.attributeFormat].stride;
            if (attr.bufferFormat >= 4 && attr.bufferFormat < 12) continue;   // no buffer: the record has no address
            if (attr.bufferFormat >= 4 || attr.slot >= kMaxAttributeSlots) {
                Finalize(pDevice, &allocator);
                return false;
            }
            const u64 dataSize = (attr.bufferFormat + 1) * sizeof(f32) * static_cast<u64>(header.vertexCount);
            MeshBufferStorage& storage = (*m_pVertexBuffersStorage)[static_cast<usize>(i)];
            if (!InitMeshBuffer(&storage, pDevice, allocator, header.attributeData[attr.slot].pData, dataSize,
                                kVertexBufferUsage, name)) {
                Finalize(pDevice, &allocator);
                return false;
            }
            pRecords[i].address = storage.buffer.GetBaseAddress();
            pRecords[i].size = static_cast<u32>(dataSize);
        }
    }
    return true;
}

void FileMesh::Finalize(const nn::gfx::Device* /*pDevice*/, Heap* pAllocator) {
    if (m_pVertexBuffersStorage != nullptr) {
        for (MeshBufferStorage& storage : *m_pVertexBuffersStorage) {
            FinalizeMeshBuffer(&storage, pAllocator);
        }
        delete m_pVertexBuffersStorage;
        m_pVertexBuffersStorage = nullptr;
    }
    if (m_OwnsVertexBufferArray && m_pVertexBuffers != nullptr && pAllocator != nullptr) {
        pAllocator->Free(const_cast<VertexBufferRecord*>(m_pVertexBuffers));
    }
    m_OwnsVertexBufferArray = false;
    if (m_pIndexBufferStorage != nullptr) {
        FinalizeMeshBuffer(m_pIndexBufferStorage, pAllocator);
        delete m_pIndexBufferStorage;
        m_pIndexBufferStorage = nullptr;
    }
    m_pPositions = nullptr;
    m_pNormals = nullptr;
    m_pColors0 = nullptr;
    m_SubCount = 0;
    m_IndexCount = 0;
    m_IndexBuffer = {};
    m_pVertexBuffers = nullptr;
    m_VertexBufferCount = 0;
}

nn::util::Float3 FileMesh::GetPosition(s32 index) const {
    if (m_pPositions == nullptr) return Primitive::GetPosition(index);
    const f32* p = m_pPositions + index * 3;
    return {p[0], p[1], p[2]};
}

nn::util::Float3 FileMesh::GetNormal(s32 index) const {
    if (m_pNormals == nullptr) return Primitive::GetNormal(index);
    const f32* p = m_pNormals + index * 3;
    return {p[0], p[1], p[2]};
}

nn::util::Float4 FileMesh::GetColor0(s32 index) const {
    if (m_pColors0 == nullptr) return Primitive::GetColor0(index);
    const f32* p = m_pColors0 + index * 4;
    return {p[0], p[1], p[2], p[3]};
}

}  // namespace nn::vfx
