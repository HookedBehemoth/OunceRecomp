#include "nn/g3d/g3d_SkeletonObj.h"

#include "nn/util/util_Arithmetic.h"
#include "nn/util/util_Matrix.h"
#include "nn/util/util_Memory.h"

namespace nn::g3d {

namespace {

f32 ColumnLength(const nn::util::Float4& c) {
    return nn::util::Sqrt(c.x * c.x + c.y * c.y + c.z * c.z + c.w * c.w);
}

void Normalize2D(f32 x, f32 y, f32* pOutX, f32* pOutY) {
    const f32 lenSq = x * x + y * y;
    if (lenSq > 0.0f) {
        const f32 invLen = 1.0f / nn::util::Sqrt(lenSq);
        *pOutX = x * invLen;
        *pOutY = y * invLen;
    } else {
        *pOutX = 0.0f;
        *pOutY = 1.0f;
    }
}

void Store2DRotation(nn::util::MatrixColumnMajor4x3f* pMtx, f32 nx, f32 ny) {
    const nn::util::Float4 t = pMtx->c[3];
    pMtx->c[0] = {ny, -nx, 0.0f, 0.0f};
    pMtx->c[1] = {nx, ny, 0.0f, 0.0f};
    pMtx->c[2] = {0.0f, 0.0f, 1.0f, 0.0f};
    pMtx->c[3] = {t.x, t.y, t.z, 0.0f};
}

void ApplyWorldViewVectorBillboard(nn::util::MatrixColumnMajor4x3f* pMtx,
                                   const nn::util::MatrixColumnMajor4x3f& cameraMtx,
                                   const nn::util::MatrixColumnMajor4x3f& worldMtx) {
    const nn::util::Float4& wy = worldMtx.c[1];
    const f32 vx = cameraMtx.c[0].x * wy.x + cameraMtx.c[1].x * wy.y + cameraMtx.c[2].x * wy.z;
    const f32 vy = cameraMtx.c[0].y * wy.x + cameraMtx.c[1].y * wy.y + cameraMtx.c[2].y * wy.z;

    f32 nx = 0.0f;
    f32 ny = 1.0f;
    Normalize2D(vx, vy, &nx, &ny);
    Store2DRotation(pMtx, nx, ny);
}

void ApplyScreenViewVectorBillboard(nn::util::MatrixColumnMajor4x3f* pMtx, const BoneBillboardState& state) {
    f32 nx = 0.0f;
    f32 ny = 1.0f;
    Normalize2D(state.direction.x, state.direction.y, &nx, &ny);
    Store2DRotation(pMtx, nx, ny);
}

f32 Float4Lane(const nn::util::Float4& v, s32 r) {
    switch (r) {
    case 0: return v.x;
    case 1: return v.y;
    case 2: return v.z;
    default: return v.w;
    }
}

void WriteSmoothPaletteEntry(u8* pOut,
                             const nn::util::MatrixColumnMajor4x3f& w,
                             const nn::util::MatrixRowMajor4x3f& b) {
    f32 row[3][4];
    for (s32 r = 0; r < 3; ++r) {
        const f32 wc0 = Float4Lane(w.c[0], r);
        const f32 wc1 = Float4Lane(w.c[1], r);
        const f32 wc2 = Float4Lane(w.c[2], r);
        const f32 wc3 = Float4Lane(w.c[3], r);
        for (s32 k = 0; k < 4; ++k) {
            const f32 acc = (b.m[0][k] * wc0) + (b.m[1][k] * wc1) + (b.m[2][k] * wc2);
            const f32 t = (k == 3) ? wc3 : 0.0f;
            row[r][k] = t + acc;
        }
    }
    nn::util::CopyMemory(pOut + 0x00, row[0], 0x10);
    nn::util::CopyMemory(pOut + 0x10, row[1], 0x10);
    nn::util::CopyMemory(pOut + 0x20, row[2], 0x10);
}

void WriteRigidPaletteEntry(u8* pOut, const nn::util::MatrixColumnMajor4x3f& w) {
    u32 cols[4][4];
    nn::util::CopyMemory(cols, w.c, sizeof(cols));
    u32 rows[3][4];
    for (s32 r = 0; r < 3; ++r) {
        for (s32 j = 0; j < 4; ++j) {
            rows[r][j] = cols[j][r];
        }
    }
    nn::util::CopyMemory(pOut + 0x00, rows[0], 0x10);
    nn::util::CopyMemory(pOut + 0x10, rows[1], 0x10);
    nn::util::CopyMemory(pOut + 0x20, rows[2], 0x10);
}

}  // namespace

void SkeletonObj::ApplyBillboardMode(BillboardMode mode,
                                     nn::util::MatrixColumnMajor4x3f* pMtx,
                                     const nn::util::MatrixColumnMajor4x3f& cameraMtx,
                                     const nn::util::MatrixColumnMajor4x3f& worldMtx,
                                     const BoneBillboardState& state,
                                     CustomBillboardCallback pCustomCallback) {
    const f32 scaleX = ColumnLength(worldMtx.c[0]);
    const f32 scaleY = ColumnLength(worldMtx.c[1]);
    const f32 scaleZ = ColumnLength(worldMtx.c[2]);

    switch (mode) {
    case BillboardMode_WorldViewVector:
        ApplyWorldViewVectorBillboard(pMtx, cameraMtx, worldMtx);
        break;
    case BillboardMode_ScreenViewVector:
        ApplyScreenViewVectorBillboard(pMtx, state);
        break;
    default:
        if (pCustomCallback) {
            pCustomCallback(mode, pMtx, cameraMtx, worldMtx, state);
        }
        break;
    }

    pMtx->c[0].x *= scaleX; pMtx->c[0].y *= scaleX; pMtx->c[0].z *= scaleX; pMtx->c[0].w *= scaleX;
    pMtx->c[1].x *= scaleY; pMtx->c[1].y *= scaleY; pMtx->c[1].z *= scaleY; pMtx->c[1].w *= scaleY;
    pMtx->c[2].x *= scaleZ; pMtx->c[2].y *= scaleZ; pMtx->c[2].z *= scaleZ; pMtx->c[2].w *= scaleZ;
}

void SkeletonObj::CalculateBillboardMtx(nn::util::MatrixColumnMajor4x3f* pOutMtx,
                                        const nn::util::MatrixColumnMajor4x3f& cameraMtx,
                                        s32 boneIndex,
                                        bool combineWorld,
                                        CustomBillboardCallback pCustomCallback) const {
    const nn::util::MatrixColumnMajor4x3f& worldMtx = m_pWorldMatrices[boneIndex];
    const ResBone& bone = m_pBones[boneIndex];
    const BoneBillboardState& state = m_pBillboardStates[boneIndex];

    nn::util::MatrixColumnMajor4x3f viewWorld;
    nn::util::MatrixMultiply(&viewWorld, cameraMtx, worldMtx);

    ApplyBillboardMode(bone.GetBillboardMode(), &viewWorld, cameraMtx, worldMtx, state, pCustomCallback);

    nn::util::MatrixColumnMajor4x3f invCamera;
    nn::util::MatrixInverse(&invCamera, cameraMtx);

    nn::util::MatrixColumnMajor4x3f result;
    nn::util::MatrixMultiply(&result, invCamera, viewWorld);

    if (!combineWorld) {
        nn::util::MatrixColumnMajor4x3f invWorld;
        nn::util::MatrixInverse(&invWorld, worldMtx);
        nn::util::MatrixMultiply(&result, result, invWorld);
    }

    nn::util::CopyMemory(pOutMtx, &result, sizeof(result));
}

void SkeletonObj::CalculateMtxBlock(void* pOutBlock) const {
    if (!pOutBlock || !m_pRes || !m_pWorldMatrices) return;

    auto* pDst = static_cast<u8*>(pOutBlock);
    const ResSkeleton* pRes = m_pRes;
    const s16* pMatrixToBone = pRes->matrixToBone;
    const u32 smoothCount = pRes->smoothCount;
    const u32 totalCount = smoothCount + pRes->rigidCount;

    if (smoothCount > 0 && pRes->inverseModel) {
        const nn::util::MatrixRowMajor4x3f* pInvModel = pRes->inverseModel;
        for (u32 i = 0; i < smoothCount; ++i) {
            const s64 boneIdx = static_cast<s64>(pMatrixToBone[i]);
            WriteSmoothPaletteEntry(pDst + static_cast<usize>(i) * MtxBlockEntrySize,
                                    m_pWorldMatrices[boneIdx],
                                    pInvModel[i]);
        }
    }

    for (u32 i = smoothCount; i < totalCount; ++i) {
        const s64 boneIdx = static_cast<s64>(pMatrixToBone[i]);
        WriteRigidPaletteEntry(pDst + static_cast<usize>(i) * MtxBlockEntrySize,
                               m_pWorldMatrices[boneIdx]);
    }
}

void SkeletonObj::CalculateMtxBlock(s32 bufferIndex) const {
    if (m_MtxBlockSize == 0 || !m_pRes || !m_pMtxBlockBuffers) return;

    const nn::gfx::Buffer& buf = m_pMtxBlockBuffers[bufferIndex];
    void* pDst = buf.Map();
    if (!pDst) return;

    CalculateMtxBlock(pDst);
    buf.FlushMappedRange(0, static_cast<usize>(m_MtxBlockSize));
}

}  // namespace nn::g3d
