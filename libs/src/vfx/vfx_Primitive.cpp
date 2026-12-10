#include "nn/util/util_MinMax.h"
#include "nn/vfx/vfx_Primitive.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <memory>

#include "engine/engine_System.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/gfx/gfx_MemoryPool.h"
#include "nn/gfx/gfx_Shader.h"
#include "nn/vfx/vfx_EmitterInit.h"
#include "nn/vfx/vfx_Heap.h"

namespace nn::vfx {

// f_812a9700 finds an attribute's data by its name (NnVfx3VertexAttrPosition0, ...) in the header's slot, sizes its
// buffer by bufferFormat and gives its record the gfx format and stride of attributeFormat
struct MeshVertexAttribute {
    const char* pName = nullptr;
    u8 slot = 0;              // +0x08: MeshFileHeader::attributeData, < MaxAttributeSlots
    u8 bufferFormat = 0;      // +0x09: 0..3: 1..4 floats a vertex; 4..11: no buffer
    u8 attributeFormat = 0;   // +0x0a: AttributeFormats
    u8 reserved0b[5] = {};
};
static_assert(sizeof(MeshVertexAttribute) == 0x10);

struct MeshAttributeData {
    const void* pData = nullptr;
    u64 reserved08 = 0;
};

struct MeshFileHeader {
    static constexpr s32 MaxAttributeSlots = 10;

    u8 reserved00[0x10] = {};
    s32 vertexCount = 0;                               // +0x10
    s32 indexCount = 0;                                // +0x14
    const MeshVertexAttribute* pAttributes = nullptr;  // +0x18
    s32 attributeCount = 0;                            // +0x20
    s32 attributeStride = 0;                           // +0x24
    const void* pIndexData = nullptr;                  // +0x28
    u8 reserved30[8] = {};
    MeshAttributeData attributeData[MaxAttributeSlots]{};  // +0x38
};
static_assert(NN_OFFSETOF(MeshFileHeader, pIndexData) == 0x28);
static_assert(NN_OFFSETOF(MeshFileHeader, attributeData) == 0x38);

namespace {

constexpr u32 PoolProperty = nn::gfx::MemoryPoolProperty_CpuCached | nn::gfx::MemoryPoolProperty_GpuCached;   // 0x24
constexpr u32 IndexBufferAccess = 0x8;    // GpuAccess_IndexBuffer
constexpr u32 VertexBufferAccess = 0x44;  // GpuAccess_VertexBuffer | GpuAccess_UnorderedAccessBuffer
constexpr u64 MinPoolAlignment = 0x10;

// The engine's format table (g_83e6152c: nn::gfx AttributeFormat) and the strides f_812aa5f0 gives them
struct AttributeFormatInfo {
    u32 format;
    s32 stride;
};
constexpr AttributeFormatInfo AttributeFormats[] = {
    {0x1405, 4}, {0x1705, 8}, {0x1805, 12}, {0x1905, 16}, {0x204, 1}, {0x904, 2}, {0xb04, 4}, {0xa04, 2},
};

// The attribute loops step 0x10 bytes over attributeCount * attributeStride bytes (f_812a9700, f_812aa980): the
// number of attributes when the stride is 0x10
s64 AttributeLoopCount(const MeshFileHeader& header) {
    return static_cast<s64>(header.attributeCount) * header.attributeStride / static_cast<s64>(sizeof(MeshVertexAttribute));
}

const MeshVertexAttribute& AttributeAt(const MeshFileHeader& header, s64 index) { return header.pAttributes[index]; }

const void* AttributeData(const MeshFileHeader& header, u8 slot) {
    if (slot >= MeshFileHeader::MaxAttributeSlots) {   // (UnexpectedDefault)
        engine::Fatal("vfx: a primitive's vertex attribute names a slot past the mesh file's slots");
        std::abort();
    }
    return header.attributeData[slot].pData;
}

u64 PoolAlignment(const nn::gfx::Device* pDevice) {
    return nn::util::Max<u64>(nn::gfx::MemoryPool::GetPoolMemoryAlignment(pDevice, PoolProperty), MinPoolAlignment);
}

// One buffer of the file's data in its own pool over memory from the heap (f_8087b860, f_8087b8b0, then the copy)
bool InitBuffer(CoreRingBuffer* pRing, CorePoolMemory* pPoolMemory, const nn::gfx::Device* pDevice, Allocator& allocator,
                const void* pData, u64 size, u32 gpuAccess, std::string_view name) {
    const u64 poolSize = CalcPoolMemorySize(pDevice, PoolProperty, size, 1, gpuAccess);
    void* pMemory = allocator.Allocate(poolSize, PoolAlignment(pDevice));
    if (pMemory == nullptr) return false;
    *pPoolMemory = {pMemory, poolSize};
    pRing->Init(pDevice, PoolProperty, pMemory, poolSize, size, 1, gpuAccess, name);
    std::memcpy(pRing->buffer.Map(0), pData, size);
    pRing->buffer.Flush();
    return true;
}

template <typename T>
nn::util::Float3 ReadFloat3(const f32* p, s32 index, T fallback) {
    if (p == nullptr) return fallback;
    p += static_cast<s64>(index) * 3;
    return {p[0], p[1], p[2]};
}
nn::util::Float2 ReadFloat2(const f32* p, s32 index) {
    if (p == nullptr) return {0.0f, 0.0f};
    p += static_cast<s64>(index) * 2;
    return {p[0], p[1]};
}
nn::util::Float4 ReadFloat4(const f32* p, s32 index) {
    if (p == nullptr) return {1.0f, 1.0f, 1.0f, 1.0f};
    p += static_cast<s64>(index) * 4;
    return {p[0], p[1], p[2], p[3]};
}

}  // namespace

MeshPrimitive::~MeshPrimitive() {
    std::destroy_n(m_VertexRings.pItems, m_VertexRings.count);
}

bool MeshPrimitive::Init(const nn::gfx::Device* pDevice, Heap* pHeap, const MeshFileHeader* pHeader,
                         std::string_view /*logTag*/, std::string_view name) {
    const MeshFileHeader& header = *pHeader;
    if (header.vertexCount < 1) return false;
    m_pHeader = pHeader;
    Allocator& allocator = *pHeap;
    const s64 vertexCount = header.vertexCount;

    // The index buffer
    if (!InitBuffer(&m_IndexRing, &m_IndexPoolMemory, pDevice, allocator, header.pIndexData,
                    static_cast<u64>(header.indexCount) * 4, IndexBufferAccess, name)) {
        return false;
    }

    // The records: inline for up to six
    const s32 count = header.attributeCount;
    if (count <= InlineRecordCount) {
        m_Records.pItems = m_InlineRecords;
        m_Records.count = count;
        m_Records.capacity = InlineRecordCount;
        std::fill_n(m_InlineRecords, count, VertexBufferRecord{});
        m_Records.isFreeNeeded = 0;
    } else {
        auto* pRecords = static_cast<VertexBufferRecord*>(allocator.Allocate(sizeof(VertexBufferRecord) * count, 8));
        if (pRecords == nullptr) return false;
        std::uninitialized_value_construct_n(pRecords, count);
        m_Records.pItems = pRecords;
        m_Records.count = count;
        m_Records.capacity = count;
        m_Records.isFreeNeeded = allocator.IsFreeNeeded();
    }
    m_Records.isSetUp = 1;

    // A ring buffer and its pool's memory per attribute
    if (!InitArray(&m_VertexRings, allocator, count, 8)) return false;
    if (!InitArray(&m_VertexPoolMemories, allocator, count, 8)) return false;

    // The attributes' data by name, and the buffers of those that have one
    const s64 loopCount = AttributeLoopCount(header);
    for (s64 i = 0; i < loopCount; ++i) {
        const MeshVertexAttribute& attribute = AttributeAt(header, i);
        const std::string_view attributeName(attribute.pName);
        const f32** ppTarget = nullptr;
        if (attributeName == "NnVfx3VertexAttrPosition0") ppTarget = &m_pPosition0;
        else if (attributeName == "NnVfx3VertexAttrNormal0") ppTarget = &m_pNormal0;
        else if (attributeName == "NnVfx3VertexAttrTangent0") ppTarget = &m_pTangent0;
        else if (attributeName == "NnVfx3VertexAttrBinormal0") ppTarget = &m_pBinormal0;
        else if (attributeName == "NnVfx3VertexAttrColor0") ppTarget = &m_pColor0;
        else if (attributeName == "NnVfx3VertexAttrColor1") ppTarget = &m_pColor1;
        else if (attributeName == "NnVfx3VertexAttrUv0") ppTarget = &m_pUv0;
        else if (attributeName == "NnVfx3VertexAttrUv1") ppTarget = &m_pUv1;
        if (ppTarget != nullptr) *ppTarget = static_cast<const f32*>(AttributeData(header, attribute.slot));

        u64 size = 0;
        switch (attribute.bufferFormat) {
            case 0: size = static_cast<u64>(vertexCount * 4); break;
            case 1: size = static_cast<u64>(vertexCount * 8); break;
            case 2: size = static_cast<u64>(vertexCount * 12); break;
            case 3: size = static_cast<u64>(vertexCount * 16); break;
            case 4: case 5: case 6: case 7: case 8: case 9: case 10: case 11: continue;   // no buffer
            default:   // (UnexpectedDefault)
                engine::Fatal("vfx: a primitive's vertex attribute of an unknown buffer format");
                std::abort();
        }
        if (!InitBuffer(&m_VertexRings.pItems[i], &m_VertexPoolMemories.pItems[i], pDevice, allocator,
                        AttributeData(header, attribute.slot), size, VertexBufferAccess, name)) {
            return false;
        }
    }

    m_IndexAddress = m_IndexRing.buffer.GetBaseAddress();
    m_IndexCount = static_cast<u32>(header.indexCount);
    m_VertexCount = header.vertexCount;

    // The records' formats, and the buffers' addresses and sizes
    for (s32 i = 0; i < count; ++i) {
        const MeshVertexAttribute& attribute = AttributeAt(header, i);
        VertexBufferRecord& record = m_Records.pItems[i];
        record.format = AttributeFormats[attribute.attributeFormat].format;
        record.stride = AttributeFormats[attribute.attributeFormat].stride;
        const CoreRingBuffer& ring = m_VertexRings.pItems[i];
        if (ring.buffer.IsValid()) {
            record.address = ring.buffer.GetBaseAddress();
            record.size = static_cast<u32>(ring.buffer.GetSize());
        }
    }
    return true;
}

void MeshPrimitive::Finalize(const nn::gfx::Device* pDevice, Heap* pHeap) {
    m_VertexCount = 0;
    m_IndexCount = 0;
    m_IndexAddress = {};

    if (m_Records.isSetUp == 1) {
        if (m_Records.count <= InlineRecordCount) {
            m_Records.isSetUp = 0;
            m_Records.pItems = nullptr;
            m_Records.count = 0;
            m_Records.capacity = 0;
        } else {
            VertexBufferRecord* pRecords = m_Records.pItems;
            m_Records.pItems = nullptr;
            m_Records.count = 0;
            if (pRecords != nullptr) pHeap->Free(pRecords);
            m_Records.isSetUp = 0;
            m_Records.isFreeNeeded = 0;
        }
    }

    if (m_VertexRings.isSetUp && m_VertexPoolMemories.isSetUp && m_VertexRings.count != 0) {
        for (s32 i = 0; i < m_VertexRings.count; ++i) {
            CoreRingBuffer& ring = m_VertexRings.pItems[i];
            if (ring.buffer.IsValid()) ring.Finalize(pDevice);
            CorePoolMemory& poolMemory = m_VertexPoolMemories.pItems[i];
            if (poolMemory.size != 0) {
                pHeap->Free(poolMemory.pMemory);
                poolMemory = {};
            }
        }
    }
    if (m_VertexPoolMemories.isSetUp) {
        CorePoolMemory* pItems = m_VertexPoolMemories.pItems;
        m_VertexPoolMemories.pItems = nullptr;
        m_VertexPoolMemories.count = 0;
        if (pItems != nullptr) pHeap->Free(pItems);
        m_VertexPoolMemories.isSetUp = 0;
        m_VertexPoolMemories.isFreeNeeded = 0;
    }
    if (m_VertexRings.isSetUp) {
        CoreRingBuffer* pItems = m_VertexRings.pItems;
        std::destroy_n(pItems, m_VertexRings.count);
        m_VertexRings.pItems = nullptr;
        m_VertexRings.count = 0;
        if (pItems != nullptr) pHeap->Free(pItems);
        m_VertexRings.isSetUp = 0;
        m_VertexRings.isFreeNeeded = 0;
    }

    if (m_IndexRing.buffer.IsValid()) m_IndexRing.Finalize(pDevice);
    if (m_IndexPoolMemory.size != 0) {
        pHeap->Free(m_IndexPoolMemory.pMemory);
        m_IndexPoolMemory = {};
    }
    m_pHeader = nullptr;
}

s32 MeshPrimitive::GetVertexAttributeCount(const nn::gfx::Shader* pShader) const {
    const MeshFileHeader& header = *m_pHeader;
    s32 found = 0;
    for (s32 i = 0; i < header.attributeCount; ++i) {
        const auto& attribute = *reinterpret_cast<const MeshVertexAttribute*>(
            reinterpret_cast<const u8*>(header.pAttributes) + static_cast<s64>(i) * header.attributeStride);
        if (nn::gfx::FindInterfaceSlot(pShader, nn::gfx::ShaderStage_Vertex, 0, attribute.pName) >= 0) ++found;
    }
    return found;
}

nn::util::Float3 MeshPrimitive::GetPosition(s32 index) const {
    return ReadFloat3(m_pPosition0, index, nn::util::Float3{0.0f, 0.0f, 0.0f});
}
nn::util::Float3 MeshPrimitive::GetNormal(s32 index) const {
    return ReadFloat3(m_pNormal0, index, nn::util::Float3{0.0f, 0.0f, 1.0f});
}
nn::util::Float3 MeshPrimitive::GetTangent(s32 index) const {
    return ReadFloat3(m_pTangent0, index, nn::util::Float3{1.0f, 0.0f, 0.0f});
}
nn::util::Float3 MeshPrimitive::GetBinormal(s32 index) const {
    return ReadFloat3(m_pBinormal0, index, nn::util::Float3{0.0f, 1.0f, 0.0f});
}
nn::util::Float2 MeshPrimitive::GetUv0(s32 index) const { return ReadFloat2(m_pUv0, index); }
nn::util::Float2 MeshPrimitive::GetUv1(s32 index) const { return ReadFloat2(m_pUv1, index); }
nn::util::Float4 MeshPrimitive::GetColor0(s32 index) const { return ReadFloat4(m_pColor0, index); }
nn::util::Float4 MeshPrimitive::GetColor1(s32 index) const { return ReadFloat4(m_pColor1, index); }

const void* const* MeshPrimitive::GetIndexData() const { return &m_pHeader->pIndexData; }

// The attributes the shader reads; their buffers by the attribute's index (the counts are not read)
void MeshPrimitive::GetVertexInput(nn::gfx::VertexAttributeStateInfo* pAttributes, s32 /*attributeCount*/,
                                   nn::gfx::VertexBufferStateInfo* pBuffers, s32 /*bufferCount*/,
                                   const nn::gfx::Shader* pShader) const {
    const MeshFileHeader& header = *m_pHeader;
    const s64 loopCount = AttributeLoopCount(header);
    s32 found = 0;
    for (s64 i = 0; i < loopCount; ++i) {
        const char* pName = AttributeAt(header, i).pName;
        const s32 location = nn::gfx::FindInterfaceSlot(pShader, nn::gfx::ShaderStage_Vertex, 0, pName);
        if (location < 0) continue;
        const VertexBufferRecord& record = m_Records.pItems[i];
        nn::gfx::VertexAttributeStateInfo& attribute = pAttributes[found];
        attribute.SetDefault();
        attribute.pName = pName;
        attribute.bufferIndex = static_cast<u16>(i);
        attribute.location = static_cast<s16>(location);
        attribute.offset = 0;
        attribute.format = static_cast<s32>(record.format);
        nn::gfx::VertexBufferStateInfo& buffer = pBuffers[i];
        buffer.SetDefault();
        buffer.divisor = 0;
        buffer.stride = record.stride;
        ++found;
    }
}

void MeshPrimitive::BindVertexBuffer(nn::gfx::CommandBuffer* pCmd, s32 index, PrimitiveDrawInfo& /*info*/) const {
    if (index < 0 || m_VertexCount < 1 || index >= m_Records.count) return;
    const VertexBufferRecord& record = m_Records.pItems[index];
    pCmd->SetVertexBuffer(index, record.address, static_cast<usize>(record.stride), static_cast<usize>(record.size));
}

void MeshPrimitive::DrawInstanced(nn::gfx::CommandBuffer* pCmd, s32 instanceCount, s32 baseInstance,
                                  PrimitiveDrawInfo& /*info*/) const {
    if (m_VertexCount < 1) return;
    pCmd->DrawIndexed(nn::gfx::PrimitiveTopology_TriangleList, nn::gfx::IndexFormat_Uint32, m_IndexAddress,
                      static_cast<s32>(m_IndexCount), instanceCount, 0, baseInstance);
}

}  // namespace nn::vfx
