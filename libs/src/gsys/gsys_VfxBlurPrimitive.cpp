// gsys' blur trail mesh, its pool's records, and how a trail is made (f_80107680)
#include "gsys/gsys_VfxBlurPrimitive.h"

#include <cstring>
#include <memory>

#include "nn/util/util_Math.h"
#include "sead/sead_Heap.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/util/util_BitUtil.h"
#include "nn/vfx/vfx_Renderer.h"

namespace gsys {
namespace {

using Matrix34 = nn::util::MatrixRowMajor4x3f;

constexpr s32 PositionFormat = 0x1805;   // three floats
constexpr s32 UvFormat = 0x1705;         // two floats
static_assert(PositionFormat == nn::gfx::AttributeFormat_32_32_32_Float);
static_assert(UvFormat == nn::gfx::AttributeFormat_32_32_Float);

// Six vertices across each sample, this far apart in the sample's z (times the width)
constexpr s32 VerticesPerSample = 6;
constexpr s32 IndicesPerSegment = 30;
constexpr f32 VertexSpacing = 0.2f;      // g_83e60998
constexpr f32 MinNormalLength = 1e-4f;   // g_83e61234
// The vertices' u across the trail (the engine's bit patterns)
constexpr f32 VertexU[VerticesPerSample] = {0.0f, 0.2f, 0.4f, 0.6f, 0.8f, 1.0f};


// mtx34_inverse: by cofactors; without a determinant the result stays as it was
void Invert(Matrix34& out, const Matrix34& in) {
    const auto& m = in.m;
    const f32 c0 = nn::util::math::fma(m[1][1], m[2][2], -(m[1][2] * m[2][1]));
    const f32 c1 = nn::util::math::fma(m[2][0], m[1][2], -(m[1][0] * m[2][2]));
    const f32 c2 = nn::util::math::fma(m[1][0], m[2][1], -(m[2][0] * m[1][1]));
    const f32 determinant = nn::util::math::fma(c2, m[0][2], nn::util::math::fma(c1, m[0][1], c0 * m[0][0]));
    if (determinant == 0.0f) return;
    const f32 scale = 1.0f / determinant;
    const f32 rows[3][3] = {
        {scale * c0, scale * nn::util::math::fma(m[0][2], m[2][1], -(m[0][1] * m[2][2])),
         scale * nn::util::math::fma(m[0][1], m[1][2], -(m[0][2] * m[1][1]))},
        {scale * c1, scale * nn::util::math::fma(m[2][2], m[0][0], -(m[0][2] * m[2][0])),
         scale * nn::util::math::fma(m[0][2], m[1][0], -(m[1][2] * m[0][0]))},
        {scale * c2, scale * nn::util::math::fma(m[2][0], m[0][1], -(m[2][1] * m[0][0])),
         scale * nn::util::math::fma(m[1][1], m[0][0], -(m[1][0] * m[0][1]))},
    };
    const f32 x = m[0][3], y = m[1][3], z = m[2][3];
    for (s32 i = 0; i < 3; ++i) {
        const f32* p = rows[i];
        out.m[i][0] = p[0];
        out.m[i][1] = p[1];
        out.m[i][2] = p[2];
        out.m[i][3] = -nn::util::math::fma(z, p[2], nn::util::math::fma(y, p[1], x * p[0]));
    }
}

// One block to the frame's ring buffer: the next 0x100 boundary of the core's cursor (no end check, no flush)
void Upload(nn::gfx::GpuAddress* pOut, const nn::vfx::RenderInfo& info, const void* pSource, u64 size) {
    const nn::vfx::TemporaryBuffer& ring = *info.pCoreRingBuffer;
    u8* pMapped = ring.Map(static_cast<s32>(info.bufferSlot));
    const u64 offset = nn::util::AlignUp(*info.pCoreCursor, 0x100);
    *pOut = ring.GetSlotAddress(static_cast<s32>(info.bufferSlot));
    pOut->Offset(static_cast<isize>(offset));
    *info.pCoreCursor = offset + size;
    std::memcpy(pMapped + offset, pSource, size);
}

}  // namespace

VfxBlurPrimitive* VfxBlurPrimitiveRecord::AdoptPrimitive() {
    VfxBlurPrimitiveData data;
    std::memcpy(&data, primitiveStorage + sizeof(void*), sizeof(data));
    return std::construct_at(reinterpret_cast<VfxBlurPrimitive*>(primitiveStorage), data);
}

void VfxBlurPrimitive::GetVertexInput(nn::gfx::VertexAttributeStateInfo* pAttributes, s32 attributeCount,
                                      nn::gfx::VertexBufferStateInfo* pBuffers, s32 bufferCount,
                                      const nn::gfx::Shader*) const {
    if (!IsDrawable() || static_cast<u32>(attributeCount) <= 2 || static_cast<u32>(bufferCount) <= 2) return;
    for (s32 i = 0; i < VfxBlurPrimitiveData::BufferCount; ++i) pBuffers[i].stride = static_cast<s32>(m_Data.stride);
    // (the locations and the names stay as they are)
    for (s32 i = 0; i < VfxBlurPrimitiveData::BufferCount; ++i) {
        pAttributes[i].bufferIndex = static_cast<u16>(i);
        pAttributes[i].offset = 0;
        pAttributes[i].format = i == 2 ? UvFormat : PositionFormat;
    }
}

void VfxBlurPrimitive::BindVertexBuffer(nn::gfx::CommandBuffer* pCmd, s32 index, nn::vfx::PrimitiveDrawInfo&) const {
    if (!IsDrawable() || static_cast<u32>(index) >= VfxBlurPrimitiveData::BufferCount) return;
    pCmd->SetVertexBuffer(index, m_Data.vertexBuffers[index], static_cast<usize>(m_Data.stride),
                          static_cast<usize>(m_Data.sizes[index]));
}

void VfxBlurPrimitive::DrawInstanced(nn::gfx::CommandBuffer* pCmd, s32 instanceCount, s32 baseInstance,
                                     nn::vfx::PrimitiveDrawInfo& info) const {
    if (!IsDrawable()) return;
    BindVertexBuffer(pCmd, 0, info);
    pCmd->DrawIndexed(nn::gfx::PrimitiveTopology_TriangleList, nn::gfx::IndexFormat_Uint32, m_Data.indexBuffer,
                      static_cast<s32>(m_Data.indexCount), instanceCount, 0, baseInstance);
}

bool BuildVfxBlurPrimitive(f32 width, VfxBlurPrimitiveRecord* pRecord, sead::Heap* pHeap, const Matrix34* pSamples,
                           const Matrix34* pBase, u32 count, const nn::vfx::RenderInfo& info) {
    if ((pRecord->isBuilt & 1) != 0) return false;
    if (pSamples == nullptr || pHeap == nullptr || count < 2) return false;
    const u32 segments = count - 1;
    const u32 vertexCount = count * VerticesPerSample;

    // positions, normals (Float3 each), uvs (Float2), indices (u32)
    auto* pCpu = static_cast<u8*>(pHeap->TryAlloc(static_cast<u64>(count * 0xc0 + segments * 0x78), 8));
    pRecord->pCpuData = pCpu;
    if (pCpu == nullptr) return false;
    auto* pPositions = reinterpret_cast<f32*>(pCpu);
    f32* pNormals = pPositions + vertexCount * 3;
    f32* pUvs = pNormals + vertexCount * 3;
    auto* pIndices = reinterpret_cast<u32*>(pUvs + vertexCount * 2);

    // Each sample's six vertices along its z, into the base's space
    Matrix34 inverse{};
    Invert(inverse, *pBase);
    const auto& inv = inverse.m;
    const f32 step = width * VertexSpacing;
    f32* pOut = pPositions;
    for (u32 sample = 0; sample < count; ++sample) {
        const auto& m = pSamples[sample].m;
        for (u32 k = 0; k < VerticesPerSample; ++k) {
            const f32 t = step * static_cast<f32>(k);
            // (the x and y offsets are 0: their columns still count, times 0)
            const f32 x = nn::util::math::fma(m[0][1] + m[0][0], 0.0f, nn::util::math::fma(m[0][2], t, m[0][3]));
            const f32 y = nn::util::math::fma(m[1][1] + m[1][0], 0.0f, nn::util::math::fma(m[1][2], t, m[1][3]));
            const f32 z = nn::util::math::fma(m[2][1] + m[2][0], 0.0f, nn::util::math::fma(m[2][2], t, m[2][3]));
            pOut[0] = nn::util::math::fma(inv[0][2], z, nn::util::math::fma(inv[0][1], y, nn::util::math::fma(inv[0][0], x, inv[0][3])));
            pOut[1] = nn::util::math::fma(inv[1][2], z, nn::util::math::fma(inv[1][1], y, nn::util::math::fma(inv[1][0], x, inv[1][3])));
            pOut[2] = nn::util::math::fma(inv[2][2], z, nn::util::math::fma(inv[2][1], y, nn::util::math::fma(inv[2][0], x, inv[2][3])));
            pOut += 3;
        }
    }

    // One face normal a segment (its first vertex's two edges), added to the segment's twelve vertices
    std::memset(pNormals, 0, static_cast<usize>(vertexCount) * 0xc);
    for (u32 segment = 0; segment < segments; ++segment) {
        const f32* p0 = pPositions + segment * 18;
        const f32* p5 = p0 + 15;
        const f32* pNext = p0 + 18;
        const f32 ax = pNext[0] - p0[0], ay = pNext[1] - p0[1], az = pNext[2] - p0[2];
        const f32 bx = p5[0] - p0[0], by = p5[1] - p0[1], bz = p5[2] - p0[2];
        f32 cx = nn::util::math::fma(ay, bz, -(az * by));
        f32 cy = nn::util::math::fma(az, bx, -(ax * bz));
        f32 cz = nn::util::math::fma(ax, by, -(ay * bx));
        const f32 length = nn::util::math::sqrt(nn::util::math::fma(cx, cx, nn::util::math::fma(cy, cy, cz * cz)));
        if (length > MinNormalLength) {
            const f32 scale = 1.0f / length;
            cx *= scale;
            cy *= scale;
            cz *= scale;
        }
        f32* pSum = pNormals + segment * 18;
        for (s32 i = 0; i < 2 * VerticesPerSample; ++i) {
            pSum[i * 3 + 0] += cx;
            pSum[i * 3 + 1] += cy;
            pSum[i * 3 + 2] += cz;
        }
    }
    for (u32 i = 0; i < vertexCount * 3; i += 3) {
        f32 x = pNormals[i], y = pNormals[i + 1], z = pNormals[i + 2];
        const f32 length = nn::util::math::sqrt(nn::util::math::fma(z, z, nn::util::math::fma(y, y, x * x)));
        if (length > MinNormalLength) {
            const f32 scale = 1.0f / length;
            x *= scale;
            y *= scale;
            z *= scale;
        } else {
            x = 0.0f;
            y = 0.0f;
            z = 1.0f;
        }
        pNormals[i] = x;
        pNormals[i + 1] = y;
        pNormals[i + 2] = z;
    }

    // v from 1 at the first sample down by 1 / segments
    f32 v = 1.0f;
    f32* pUv = pUvs;
    for (u32 sample = 0; sample < count; ++sample) {
        for (s32 k = 0; k < VerticesPerSample; ++k) {
            pUv[k * 2] = VertexU[k];
            pUv[k * 2 + 1] = v;
        }
        v = v - 1.0f / static_cast<f32>(segments);
        pUv += VerticesPerSample * 2;
    }

    // Five quads a segment, two triangles each
    u32* pIndex = pIndices;
    for (u32 segment = 0; segment < segments; ++segment) {
        const u32 b = segment * VerticesPerSample;
        for (u32 k = 0; k < VerticesPerSample - 1; ++k) {
            const u32 index[6] = {b + k, b + k + 6, b + k + 7, b + k, b + k + 7, b + k + 1};
            std::memcpy(pIndex, index, sizeof(index));
            pIndex += 6;
        }
    }

    VfxBlurPrimitive& primitive = *pRecord->AdoptPrimitive();
    VfxBlurPrimitiveData& data = primitive.GetData();
    if ((data.isValid & 1) == 0) {
        data.reserved80[0] = 0;
        data.reserved80[1] = 0;
        data.reserved80[2] = 0;
        const u32 indexCount = (vertexCount / VerticesPerSample) * IndicesPerSegment - IndicesPerSegment;
        data.bufferCount = VfxBlurPrimitiveData::BufferCount;
        data.vertexCount = vertexCount;
        data.indexCount = indexCount;
        data.stride = 0xc;
        data.sizes[0] = static_cast<u64>(vertexCount) * 0xc;
        data.sizes[1] = static_cast<u64>(vertexCount) * 0xc;
        data.sizes[2] = static_cast<u64>(vertexCount) * 8;
        data.indexSize = static_cast<u64>(indexCount) * 4;
        void* pPositionCopy = pHeap->TryAlloc(data.sizes[0], 8);
        void* pNormalCopy = pHeap->TryAlloc(data.sizes[1], 8);
        void* pUvCopy = pHeap->TryAlloc(data.sizes[2], 8);
        if (pPositionCopy != nullptr && pNormalCopy != nullptr && pUvCopy != nullptr) {
            std::memcpy(pPositionCopy, pPositions, data.sizes[0]);
            std::memcpy(pNormalCopy, pNormals, data.sizes[1]);
            std::memcpy(pUvCopy, pUvs, data.sizes[2]);
            // (the engine takes it with aligned_alloc while the game has no heap manager, which a running game has)
            auto* pBlock = static_cast<nn::gfx::GpuAddress*>(pHeap->TryAlloc(0x40, 8));
            for (s32 i = 0; i < 4; ++i) pBlock[i] = nn::gfx::GpuAddress();
            data.pAddressBlock = pBlock;
            Upload(&pBlock[0], info, pPositionCopy, data.sizes[0]);
            Upload(&pBlock[1], info, pNormalCopy, data.sizes[1]);
            Upload(&pBlock[2], info, pUvCopy, data.sizes[2]);
            Upload(&pBlock[3], info, pIndices, data.indexSize);
            pHeap->Free(pPositionCopy);
            pHeap->Free(pNormalCopy);
            pHeap->Free(pUvCopy);
            for (s32 i = 0; i < VfxBlurPrimitiveData::BufferCount; ++i) data.vertexBuffers[i] = data.pAddressBlock[i];
            data.indexBuffer = data.pAddressBlock[3];
            data.isValid = 1;
            pRecord->isBuilt = 1;
            return true;
        }
        if (pPositionCopy != nullptr) pHeap->Free(pPositionCopy);
        if (pNormalCopy != nullptr) pHeap->Free(pNormalCopy);
        if (pUvCopy != nullptr) pHeap->Free(pUvCopy);
    }
    pHeap->Free(pRecord->pCpuData);
    pRecord->pCpuData = nullptr;
    return false;
}

}  // namespace gsys
