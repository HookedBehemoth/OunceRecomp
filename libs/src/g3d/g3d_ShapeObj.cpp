#include "nn/g3d/g3d_ShapeObj.h"

#include <algorithm>
#include <bitset>
#include <cstring>
#include <iterator>
#include <new>

#include "gsys/gsys_DrawList.h"
#include "gsys/gsys_ShapeCull.h"
#include "nn/util/util_BitUtil.h"
#include "nn/util/util_BytePtr.h"
#include "nn/util/util_Float16.h"
#include "nn/util/util_Hash.h"
#include "nn/util/util_Math.h"
#include "nn/util/util_Memory.h"

namespace nn::g3d {

namespace {

using nn::util::Float16;

// ---- Key shape blending -------------------------------------------------------

/// A 10_10_10_2 Snorm vertex attribute (normals, tangents): three signed 10-bit components and a 2-bit one.
struct PackedSnorm10_10_10_2 {
    s32 x : 10;
    s32 y : 10;
    s32 z : 10;
    s32 w : 2;
};
static_assert(sizeof(PackedSnorm10_10_10_2) == 4);

// The first key shape's contribution (Blend) and each further one's (BlendAdd), per component type. Integer
// components take the weighted value truncated toward zero.

template <typename T>
T Blend(T key, f32 weight) {
    return static_cast<T>(static_cast<s32>(weight * static_cast<f32>(key)));
}

template <typename T>
T BlendAdd(T value, T key, f32 weight) {
    return static_cast<T>(value + static_cast<s32>(weight * static_cast<f32>(key)));
}

f32 Blend(f32 key, f32 weight) {
    return weight * key;
}

f32 BlendAdd(f32 value, f32 key, f32 weight) {
    return key * weight + value;
}

Float16 Blend(Float16 key, f32 weight) {
    return Float16(weight * key);
}

Float16 BlendAdd(Float16 value, Float16 key, f32 weight) {
    return Float16(weight * key + value);
}

PackedSnorm10_10_10_2 Blend(PackedSnorm10_10_10_2 key, f32 weight) {
    PackedSnorm10_10_10_2 out;
    out.x = static_cast<s32>(weight * static_cast<f32>(key.x));
    out.y = static_cast<s32>(weight * static_cast<f32>(key.y));
    out.z = static_cast<s32>(weight * static_cast<f32>(key.z));
    out.w = 0;
    return out;
}

PackedSnorm10_10_10_2 BlendAdd(PackedSnorm10_10_10_2 value, PackedSnorm10_10_10_2 key, f32 weight) {
    PackedSnorm10_10_10_2 out;
    out.x = value.x + static_cast<s32>(weight * static_cast<f32>(key.x));
    out.y = value.y + static_cast<s32>(weight * static_cast<f32>(key.y));
    out.z = value.z + static_cast<s32>(weight * static_cast<f32>(key.z));
    out.w = 0;
    return out;
}

/// One attribute's values in a vertex buffer: the first vertex's at the attribute offset, then one per stride.
struct VertexStream {
    void* pBuffer;
    usize offset;
    isize stride;
};

/// Blends one key shape's attribute into the output attribute for every vertex: components of type T, componentCount
/// of them per vertex.
template <typename T>
void BlendAttribute(const VertexStream& out, const VertexStream& key, s32 componentCount, u32 vertexCount, f32 weight,
                    bool add) {
    nn::util::BytePtr pOut(out.pBuffer, static_cast<isize>(out.offset));
    nn::util::BytePtr pKey(key.pBuffer, static_cast<isize>(key.offset));
    for (u32 v = 0; v < vertexCount; ++v) {
        T* pValue = pOut.Get<T>();
        const T* pKeyValue = pKey.Get<T>();
        for (s32 c = 0; c < componentCount; ++c) {
            pValue[c] = add ? BlendAdd(pValue[c], pKeyValue[c], weight) : Blend(pKeyValue[c], weight);
        }
        pOut.Advance(out.stride);
        pKey.Advance(key.stride);
    }
}

/// The component type by the output attribute's format (the key shape's own format is not read).
void BlendAttribute(nn::gfx::AttributeFormat format, const VertexStream& out, const VertexStream& key,
                    u32 vertexCount, f32 weight, bool add) {
    using namespace nn::gfx;
    const s32 componentCount = ShapeObj::GetVertexFormatComponentCount(format);
    switch (format) {
    case AttributeFormat_8_Unorm:
    case AttributeFormat_8_Uint:
    case AttributeFormat_8_8_Unorm:
    case AttributeFormat_8_8_Uint:
    case AttributeFormat_8_8_8_8_Unorm:
    case AttributeFormat_8_8_8_8_Uint:
        BlendAttribute<u8>(out, key, componentCount, vertexCount, weight, add);
        break;
    case AttributeFormat_8_Snorm:
    case AttributeFormat_8_8_Snorm:
    case AttributeFormat_8_8_8_8_Snorm:
        BlendAttribute<s8>(out, key, componentCount, vertexCount, weight, add);
        break;
    case AttributeFormat_16_Unorm:
    case AttributeFormat_16_16_Unorm:
    case AttributeFormat_16_16_16_16_Unorm:
        BlendAttribute<u16>(out, key, componentCount, vertexCount, weight, add);
        break;
    case AttributeFormat_16_16_Snorm:
        BlendAttribute<s16>(out, key, componentCount, vertexCount, weight, add);
        break;
    case AttributeFormat_16_Float:
    case AttributeFormat_16_16_Float:
    case AttributeFormat_16_16_16_16_Float:
        BlendAttribute<Float16>(out, key, componentCount, vertexCount, weight, add);
        break;
    case AttributeFormat_32_Float:
    case AttributeFormat_32_32_Float:
    case AttributeFormat_32_32_32_Float:
    case AttributeFormat_32_32_32_32_Float:
        BlendAttribute<f32>(out, key, componentCount, vertexCount, weight, add);
        break;
    case AttributeFormat_10_10_10_2_Snorm:
        BlendAttribute<PackedSnorm10_10_10_2>(out, key, 1, vertexCount, weight, add);
        break;
    default:
        break;
    }
}

// ---- Shape block members & instance rows ---------------------------------------

/// A member of the shape block: the block's layout comes from the shader (the member table's offsets).
void* GetMemberAddress(void* pBlock, const ShapeMemberTable& table, s32 member) {
    return nn::util::BytePtr(pBlock, table.offset[member]).Get();
}

void* GetRowAddress(void* pBlock, const ShapeMemberTable& table, s32 row) {
    return nn::util::BytePtr(pBlock, table.offset[ShapeMemberTable::Member_Rows] + ShapeMemberTable::RowStride * row)
        .Get();
}

inline u64 RowDirtyBit(s32 row, s32 copy) {
    return MemberDirtyBit(ShapeMemberTable::SingleMemberBits + row, copy);
}

inline u64 RowDirtyBitsAll(s32 row) {
    return RowDirtyBit(row, 0) | RowDirtyBit(row, 1) | RowDirtyBit(row, 2);
}

constexpr u64 SeedDirtyAllCopies =
    MemberDirtyBit(ShapeMemberTable::Member_Seed, 0) |
    MemberDirtyBit(ShapeMemberTable::Member_Seed, 1) |
    MemberDirtyBit(ShapeMemberTable::Member_Seed, 2);

inline u64 UpdateUnitRowDirty(u64 x, s32 row, u32 next) {
    if (next == 0u) return (x & ~(RowDirtyBit(row, 0) | RowDirtyBit(row, 1))) | RowDirtyBit(row, 1) | RowDirtyBit(row, 2);
    if (next == 1u) return (x & ~(RowDirtyBit(row, 0) | RowDirtyBit(row, 1))) | RowDirtyBit(row, 0) | RowDirtyBit(row, 2);
    if (next == 2u) return (x | RowDirtyBit(row, 0) | RowDirtyBit(row, 1)) & ~RowDirtyBit(row, 2);
    return x | RowDirtyBitsAll(row);
}

inline u16 UpdateRingWrittenMask(u32 h) {
    constexpr u32 kWrittenMask = 7u << RingState::WrittenShift;
    return static_cast<u16>((h & ~kWrittenMask & 0xffffu) |
                            (~(0xffffffffu << ((h >> RingState::CountShift) & 3u)) << RingState::WrittenShift));
}

inline s32 GetUnitShapeCount(const ShapeUnit& unit) {
    return unit.countIsDefault ? static_cast<s32>(unit.shapeCount) : unit.countOverride;
}

template <typename Row>
void WriteUnitRow(ShapeUnit& unit, const ShapeMemberTable& table, s32 row, const Row& value) {
    static_assert(sizeof(Row) == ShapeMemberTable::RowStride);
    const s32 count = GetUnitShapeCount(unit);
    u32 h = unit.ring;
    if (count >= 1) {
        u32 r = static_cast<u8>(unit.ring);
        for (u32 s = 0; s != static_cast<u32>(count); ++s) {
            ShapeObj& item = unit.pItems[s];
            const u32 next = RingNext(r);
            const u32 copyCount = item.GetCopyCount();
            if (copyCount != 0u) {
                for (u32 c = 0; c < copyCount; ++c) {
                    const s32 slotIdx = item.IsPerView()
                        ? static_cast<s32>(c * item.GetViewStride() + next)
                        : static_cast<s32>(next);
                    if (nn::gfx::Buffer* pSlot = item.GetShapeBlockSlot(slotIdx)) {
                        if (void* pBlock = pSlot->Map()) {
                            nn::util::CopyMemory(GetRowAddress(pBlock, table, row), &value, sizeof(value));
                        }
                        pSlot->FlushMappedRange(0, ShapeObj::WorldBlockFlushSize);
                    }
                }
            }
            unit.pDirty[2 * s] = UpdateUnitRowDirty(unit.pDirty[2 * s], row, next);
            h = UpdateRingWrittenMask(unit.ring);
            unit.ring = static_cast<u16>(h);
            r = h & 0xffu;
        }
    }
    unit.ring = UpdateRingWrittenMask(h);
}

}  // namespace

// ---- ShapeObj ---------------------------------------------------------------

s32 ShapeObj::GetVertexFormatComponentCount(nn::gfx::AttributeFormat format) {
    using namespace nn::gfx;
    switch (format) {
    case AttributeFormat_8_Unorm:
    case AttributeFormat_8_Snorm:
    case AttributeFormat_8_Uint:
    case AttributeFormat_16_Unorm:
    case AttributeFormat_16_Float:
    case AttributeFormat_32_Float:
        return 1;
    case AttributeFormat_8_8_Unorm:
    case AttributeFormat_8_8_Snorm:
    case AttributeFormat_8_8_Uint:
    case AttributeFormat_16_16_Unorm:
    case AttributeFormat_16_16_Snorm:
    case AttributeFormat_16_16_Float:
    case AttributeFormat_32_32_Float:
        return 2;
    case AttributeFormat_10_10_10_2_Snorm:
    case AttributeFormat_32_32_32_Float:
        return 3;
    case AttributeFormat_8_8_8_8_Unorm:
    case AttributeFormat_8_8_8_8_Snorm:
    case AttributeFormat_8_8_8_8_Uint:
    case AttributeFormat_16_16_16_16_Unorm:
    case AttributeFormat_16_16_16_16_Float:
    case AttributeFormat_32_32_32_32_Float:
        return 4;
    default:
        return 0;
    }
}

namespace {

/// A bit per vertex buffer with an attribute that key shapes blend
std::bitset<ResVertex::VertexBufferCountMax> GetBlendBufferBits(const ResVertex& vertex) {
    std::bitset<ResVertex::VertexBufferCountMax> bits;
    for (u32 i = 0; i < vertex.vertexAttrCount; ++i) {
        if (vertex.pVertexAttrArray[i].flag & 1u) bits.set(vertex.pVertexAttrArray[i].bufferIndex);
    }
    return bits;
}

}  // namespace

// ---- Initialization ----------------------------------------------------------

void ShapeObj::InitializeArgument::CalculateMemorySize() {
    usize submeshCount = 0;
    for (u32 lod = 0; lod < pRes->meshCount; ++lod) submeshCount += pRes->pMeshArray[lod].submeshCount;
    const bool hasBoxes = bounding && pRes->vertexSkinCount == 0;
    const usize blockViewCount = static_cast<usize>(viewDependent ? viewCount : 1);
    const usize weightBitSize = nn::util::DivideUp(usize(pRes->keyShapeCount), usize(32)) * sizeof(u32);
    const usize blendBufferCount = GetBlendBufferBits(*pRes->pVertex).count();

    worldBoxes.SetSize(hasBoxes ? sizeof(sead::CullBox) * submeshCount : 0, 0x10);
    shapeBlocks.SetSize(sizeof(nn::gfx::Buffer) * static_cast<usize>(copyCount) * blockViewCount, 8);
    blendWeights.SetSize(sizeof(f32) * pRes->keyShapeCount, 4);
    blendWeightBits.SetSize(weightBitSize, 4);
    worldSphere.SetSize(bounding ? sizeof(gsys::ShapeSphere) : 0, 0x10);
    blendBufferArrays.SetSize(blendBufferCount != 0 ? sizeof(nn::gfx::Buffer*) * pRes->pVertex->vertexBufferCount : 0, 8);
    blendBuffers.SetSize(sizeof(nn::gfx::Buffer) * static_cast<usize>(copyCount) * blendBufferCount, 8);
    userArea.SetSize(nn::util::AlignUp(userAreaSize, 8), 8);

    layout.Reset();
    layout.Append(worldBoxes);
    layout.Append(shapeBlocks);
    layout.Append(blendWeights);
    layout.Append(blendWeightBits);
    layout.Append(worldSphere);
    layout.Append(blendBufferArrays);
    layout.Append(blendBuffers);
    layout.Append(userArea);
}

bool ShapeObj::Initialize(const InitializeArgument& arg, void* pMemory, usize memorySize) {
    if (!arg.layout.Fits(memorySize)) return false;

    m_pRes = arg.pRes;
    m_Flags = 0;
    m_ViewCount = static_cast<u8>(arg.viewCount);
    m_ViewDependent = arg.viewDependent;
    m_BlockViewCount = arg.viewDependent ? m_ViewCount : 1;
    m_CopyCount = static_cast<u8>(arg.copyCount);
    m_pShapeBlockArray = arg.shapeBlocks.Get<nn::gfx::Buffer>(pMemory);
    m_pBlendWeightArray = arg.blendWeights.Get<f32>(pMemory);
    m_pBlendWeightBits = arg.blendWeightBits.Get<u32>(pMemory);
    m_pWorldSphere = arg.worldSphere.Get<gsys::ShapeSphere>(pMemory);
    m_pWorldBoxes = arg.worldBoxes.Get<sead::CullBox>(pMemory);
    InitializeBlendBuffers(arg, pMemory);
    m_pUserArea = arg.userArea.Get<void>(pMemory);
    m_Reserved58 = 0;
    m_UserAreaSize = nn::util::AlignUp(arg.userAreaSize, 8);
    m_pMemory = pMemory;
    m_pMemoryPool = nullptr;
    m_MemoryPoolOffset = 0;
    m_pUserPtr = nullptr;

    if (m_pWorldSphere != nullptr) {
        // (until the bones are known: the first local sphere)
        const nn::util::Float4& sphere = m_pRes->pSphereArray[0];
        const f32 center[4] = {sphere.x, sphere.y, sphere.z, 0.0f};
        std::copy(std::begin(center), std::end(center), m_pWorldSphere->center);
        m_pWorldSphere->radius = sphere.w;
    }
    ClearBlendWeights();
    return true;
}

namespace {

nn::gfx::BufferInfoData MakeShapeBlockInfo() {
    nn::gfx::BufferInfoData info;
    info.gpuAccessFlags = nn::gfx::BufferUsage_Constant;
    info.size = ShapeBlock::Size;
    return info;
}

/// A blend buffer's description: its vertex buffer's, written by the GPU too
nn::gfx::BufferInfoData MakeBlendBufferInfo(const ResVertex& vertex, u32 index) {
    nn::gfx::BufferInfoData info = vertex.pVertexBufferInfoArray[index];
    info.gpuAccessFlags |= nn::gfx::BufferUsage_UnorderedAccess;
    return info;
}

/// The identity's rows
constexpr nn::util::Float4 IdentityRows[3] = {{1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f, 0.0f}};

}  // namespace

usize ShapeObj::GetBlockBufferAlignment(const nn::gfx::Device* pDevice) const {
    return nn::gfx::Buffer::GetBufferAlignment(pDevice, MakeShapeBlockInfo());
}

usize ShapeObj::CalculateBlockBufferSize(const nn::gfx::Device* pDevice) const {
    const usize blockAlignment = GetBlockBufferAlignment(pDevice);
    usize blendSize = 0;
    if (m_ppBlendShapeBufferArray != nullptr) {
        const ResVertex& vertex = *m_pRes->pVertex;
        for (u32 i = 0; i < vertex.vertexBufferCount; ++i) {
            if (m_ppBlendShapeBufferArray[i] == nullptr) continue;
            const nn::gfx::BufferInfoData info = MakeBlendBufferInfo(vertex, i);
            blendSize += nn::util::AlignUp(usize(info.size), nn::gfx::Buffer::GetBufferAlignment(pDevice, info)) * m_CopyCount;
        }
    }
    return blendSize + nn::util::AlignUp(ShapeBlock::Size, blockAlignment) * m_BlockViewCount * m_CopyCount;
}

bool ShapeObj::SetupBlockBuffer(const nn::gfx::Device* pDevice, nn::gfx::MemoryPool* pPool, s64 offset, usize memorySize) {
    const usize size = CalculateBlockBufferSize(pDevice);
    if (size != 0 && size <= memorySize) {
        m_pMemoryPool = pPool;
        m_MemoryPoolOffset = static_cast<u64>(offset);
        SetupShapeBlocks(pDevice, pPool, offset);
        const usize blocks = nn::util::AlignUp(ShapeBlock::Size, GetBlockBufferAlignment(pDevice)) * m_BlockViewCount * m_CopyCount;
        SetupBlendBuffers(pDevice, pPool, offset + static_cast<s64>(blocks));
    }
    return size <= memorySize;
}

void ShapeObj::SetupShapeBlocks(const nn::gfx::Device* pDevice, nn::gfx::MemoryPool* pPool, s64 offset) {
    const u32 viewCount = m_BlockViewCount;
    for (u32 view = 0; view != viewCount; ++view) {
        for (u32 copy = 0; copy < m_CopyCount; ++copy) {
            const nn::gfx::BufferInfoData info = MakeShapeBlockInfo();
            nn::gfx::Buffer* pBuffer = new (&m_pShapeBlockArray[copy + view * m_CopyCount]) nn::gfx::Buffer;
            pBuffer->Init(pDevice, info, pPool, offset);
            offset += static_cast<s64>(nn::util::AlignUp(ShapeBlock::Size, nn::gfx::Buffer::GetBufferAlignment(pDevice, info)));
            auto* pBlock = static_cast<ShapeBlock*>(pBuffer->Map());
            pBlock->vertexSkinCount = m_pRes->vertexSkinCount;
            std::copy(std::begin(IdentityRows), std::end(IdentityRows), pBlock->worldMtx);
            pBlock->seed = m_pRes->reserved5e;
            pBuffer->FlushMappedRange(0, ShapeBlock::Size);
        }
    }
    m_Flags |= Flag_HasSlots;
}

void ShapeObj::SetupBlendBuffers(const nn::gfx::Device* pDevice, nn::gfx::MemoryPool* pPool, s64 offset) {
    if (m_ppBlendShapeBufferArray == nullptr) return;
    const ResVertex& vertex = *m_pRes->pVertex;
    for (u32 i = 0; i != vertex.vertexBufferCount; ++i) {
        if (m_ppBlendShapeBufferArray[i] == nullptr) continue;
        const nn::gfx::BufferInfoData info = MakeBlendBufferInfo(vertex, i);
        const usize alignment = nn::gfx::Buffer::GetBufferAlignment(pDevice, info);
        for (u32 copy = 0; copy < m_CopyCount; ++copy) {
            const s64 place = static_cast<s64>(nn::util::AlignUp(static_cast<usize>(offset), alignment));
            m_ppBlendShapeBufferArray[i][copy].Init(pDevice, info, pPool, place);
            offset = place + info.size;
        }
    }
    m_Flags |= Flag_KeyShapeBuffersMade;
    for (u32 copy = 0; copy < m_CopyCount; ++copy) {
        for (u32 i = 0; i != vertex.vertexBufferCount; ++i) {
            nn::gfx::Buffer* pBlend = m_ppBlendShapeBufferArray[i];
            if (pBlend == nullptr) continue;
            const u32 size = vertex.pVertexBufferInfoArray[i].size;
            const nn::gfx::Buffer& source = *vertex.ppVertexBufferArray[i];
            std::memcpy(pBlend[copy].Map(), source.Map(), size);
            pBlend[copy].FlushMappedRange(0, size);
        }
    }
}

/// The copies of every vertex buffer that key shapes blend; the other buffers have none
void ShapeObj::InitializeBlendBuffers(const InitializeArgument& arg, void* pMemory) {
    m_ppBlendShapeBufferArray = arg.blendBufferArrays.Get<nn::gfx::Buffer*>(pMemory);
    if (m_ppBlendShapeBufferArray == nullptr) return;

    const auto blended = GetBlendBufferBits(*m_pRes->pVertex);
    nn::gfx::Buffer* pBuffer = arg.blendBuffers.Get<nn::gfx::Buffer>(pMemory);
    for (u32 i = 0; i < m_pRes->pVertex->vertexBufferCount; ++i) {
        if (!blended.test(i)) {
            m_ppBlendShapeBufferArray[i] = nullptr;
            continue;
        }
        m_ppBlendShapeBufferArray[i] = pBuffer;
        for (u32 copy = 0; copy < m_CopyCount; ++copy) new (pBuffer++) nn::gfx::Buffer;
    }
}

void ShapeObj::ClearBlendWeights() {
    const u32 count = m_pRes->keyShapeCount;
    std::fill_n(m_pBlendWeightArray, count, 0.0f);
    std::fill_n(m_pBlendWeightBits, nn::util::DivideUp(count, 32u), 0u);
    m_Flags &= ~Flag_KeyShapeEnabled;
}

void ShapeObj::WriteShapeBlock(ShapeBlock* pBlock, const nn::util::MatrixColumnMajor4x3f& worldMtx) const {
    pBlock->vertexSkinCount = m_pRes->vertexSkinCount;
    pBlock->worldMtx[0] = {worldMtx.c[0].x, worldMtx.c[1].x, worldMtx.c[2].x, worldMtx.c[3].x};
    pBlock->worldMtx[1] = {worldMtx.c[0].y, worldMtx.c[1].y, worldMtx.c[2].y, worldMtx.c[3].y};
    pBlock->worldMtx[2] = {worldMtx.c[0].z, worldMtx.c[1].z, worldMtx.c[2].z, worldMtx.c[3].z};

    const usize userAreaSize = m_UserAreaSize & ~3ull;
    if (userAreaSize > 0) {
        nn::util::CopyMemory(pBlock->userArea, m_pUserArea, userAreaSize);
    }
}

void ShapeObj::CalculateShape(u32 viewIndex, const nn::util::MatrixColumnMajor4x3f& worldMtx, u32 bufferIndex) {
    if (!m_BlockViewCount || (m_Flags & Flag_HasSlots) == 0) return;

    const s32 slot = m_ViewDependent ? static_cast<s32>(viewIndex * m_CopyCount + bufferIndex)
                                     : static_cast<s32>(bufferIndex);
    nn::gfx::Buffer& buffer = m_pShapeBlockArray[slot];
    if (auto* pBlock = static_cast<ShapeBlock*>(buffer.Map())) {
        WriteShapeBlock(pBlock, worldMtx);
    }
    buffer.FlushMappedRange(0, sizeof(ShapeBlock));
}

void ShapeObj::CalculateBlendShape(u32 bufferIndex) const {
    if ((m_Flags & Flag_KeyShapeEnabled) == 0) return;

    const ResVertex& vertex = *m_pRes->pVertex;
    const ResKeyShape* pKeyShapes = m_pRes->pKeyShapeArray;
    bool touched[256] = {};

    for (s32 slot = 0; slot < ResKeyShape::TargetAttribCount; ++slot) {
        const u8 baseIndex = pKeyShapes[0].targetAttribIndices[slot];
        if (baseIndex == 0) continue;

        const ResVertexAttr& attr = vertex.pVertexAttrArray[baseIndex - 1];
        const u8 bufferSlot = attr.bufferIndex;
        const nn::gfx::Buffer* pCopies = m_ppBlendShapeBufferArray[bufferSlot];
        if (!pCopies) continue;

        const nn::gfx::Buffer& outBuffer = pCopies[static_cast<s32>(bufferIndex)];
        void* pOut = outBuffer.Map();
        if (!touched[bufferSlot]) {
            outBuffer.InvalidateMappedRange(0, vertex.pVertexBufferInfoArray[bufferSlot].size);
            touched[bufferSlot] = true;
        }

        const VertexStream out = {pOut, attr.offset, vertex.pVertexBufferStateInfoArray[bufferSlot].stride};
        bool first = true;
        for (s32 k = 0; k < m_pRes->keyShapeCount; ++k) {
            const f32 weight = m_pBlendWeightArray[k];
            if (nn::util::math::fabs(weight) < BlendWeightThreshold) continue;

            const u8 keyIndex = pKeyShapes[k].targetAttribIndices[slot];
            if (keyIndex == 0) continue;

            const ResVertexAttr& keyAttr = vertex.pVertexAttrArray[keyIndex - 1];
            const nn::gfx::Buffer& keyBuffer = *vertex.ppVertexBufferArray[keyAttr.bufferIndex];
            const VertexStream key = {keyBuffer.Map(), keyAttr.offset,
                                      vertex.pVertexBufferStateInfoArray[keyAttr.bufferIndex].stride};
            BlendAttribute(attr.format, out, key, vertex.vertexCount, weight, !first);
            first = false;
        }
    }

    for (s32 i = 0; i < vertex.vertexBufferCount; ++i) {
        if (!touched[i]) continue;
        const nn::gfx::Buffer& outBuffer = m_ppBlendShapeBufferArray[i][static_cast<s32>(bufferIndex)];
        outBuffer.FlushMappedRange(0, vertex.pVertexBufferInfoArray[i].size);
    }
}

// ---- LOD & seed writes ------------------------------------------------------

void WriteShapeUnitSeed(f32 seed,
                        ShapeUnit& unit,
                        const ShapeMemberTable& table) {
    const s32 count = GetUnitShapeCount(unit);
    if (count >= 1) {
        for (u32 s = 0; s != static_cast<u32>(count); ++s) {
            ShapeObj& item = unit.pItems[s];
            u64& dirty = unit.pDirty[2 * s];
            const u32 next = RingNext(static_cast<u8>(unit.ring));
            const u32 copyCount = item.GetCopyCount();
            if (copyCount != 0u) {
                for (u32 c = 0; c < copyCount; ++c) {
                    const s32 slotIdx = item.IsPerView()
                        ? static_cast<s32>(c * item.GetViewStride() + next)
                        : static_cast<s32>(next);
                    if (nn::gfx::Buffer* pSlot = item.GetShapeBlockSlot(slotIdx)) {
                        if (void* pBlock = pSlot->Map()) {
                            nn::util::CopyMemory(GetMemberAddress(pBlock, table, ShapeMemberTable::Member_Seed), &seed,
                                                 sizeof(seed));
                        }
                        pSlot->FlushMappedRange(0, ShapeObj::WorldBlockFlushSize);
                    }
                }
            }
            u64 x = dirty & ~SeedDirtyAllCopies;
            if (next == 1u) {
                x |= MemberDirtyBit(ShapeMemberTable::Member_Seed, 0) |
                     MemberDirtyBit(ShapeMemberTable::Member_Seed, 2);
            } else if ((next & 0xffu) == 0u) {
                x |= MemberDirtyBit(ShapeMemberTable::Member_Seed, 1) |
                     MemberDirtyBit(ShapeMemberTable::Member_Seed, 2);
            } else {
                x |= MemberDirtyBit(ShapeMemberTable::Member_Seed, 0) |
                     MemberDirtyBit(ShapeMemberTable::Member_Seed, 1);
            }
            dirty = x;
        }
    }
    unit.ring = UpdateRingWrittenMask(unit.ring);
}

void WriteShapeUnitRow(ShapeUnit& unit, const ShapeMemberTable& table, s32 row, const nn::util::Float4& value) {
    WriteUnitRow(unit, table, row, value);
}

// ---- ResMesh / Shape draw state ---------------------------------------------

void ResMesh::SetDrawState(const ResShapeMaterial& material) {
    const GeometryModeSource* pProgram = slots[0].pProgram;

    geometryMode = ShapeGeometryMode_None;
    if (pProgram != nullptr && pProgram->pOwner != nullptr && pProgram->pOwner->pBytes != nullptr) {
        const GeometryModeBytes* pBytes = pProgram->pOwner->pBytes;
        if (pBytes->unk06 != GeometryModeBytes::None) {
            geometryMode = ShapeGeometryMode_FromByte6;
        } else if (pBytes->unk07 != GeometryModeBytes::None) {
            geometryMode = ShapeGeometryMode_FromByte7;
        }
    }

    if (material.programCount >= 1 && material.ppPrograms != nullptr && material.ppPrograms[0] != nullptr) {
        const u32 kind = material.ppPrograms[0]->meshKindWord;
        meshKind = static_cast<MeshKind>(kind < ResMaterialProgram::MeshKindLimit ? kind : 0u);
    }

    if (handle != NoHandle) ReleaseShapeHandle(&handle);
    handle = NoHandle;

    u32 geometry = ShapeStateKey::GeometryNone;
    if (geometryMode == ShapeGeometryMode_FromByte6) {
        geometry = 0;
    } else if (geometryMode == ShapeGeometryMode_FromByte7) {
        geometry = ShapeStateKey::GeometryFromByte7;
    }
    u32 materialBits = (material.unk15a & ResShapeMaterial::Unk15aMask) == 1u ? 0u : ShapeStateKey::Material15a;
    if ((material.unk158 & ResShapeMaterial::Unk158Mask) == 1u) {
        materialBits += ShapeStateKey::Material158;
    }
    const u32 key = (materialBits | geometry) << ShapeStateKey::ModeShift;

    for (s32 i = 0; i < SlotCount; ++i) {
        ShapeStateSlot& s = slots[i];
        s.stateKey = key;
        if (s.pProgram == nullptr) continue;

        const u64 objectAddress = reinterpret_cast<uptr>(s.pProgramObject);
        const u32 programHash = ~nn::util::UpdateCrc32c(nn::util::Crc32InitialValue, objectAddress);
        s.stateKey = key | ((programHash & ShapeStateKey::ProgramHashMask) << ShapeStateKey::ProgramHashShift) |
                     (nameHash & ShapeStateKey::NameHashMask);
    }
}

}  // namespace nn::g3d
