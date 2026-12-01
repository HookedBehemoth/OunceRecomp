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

    // One row-major 4x3 matrix per palette entry: the smooth skinning ones are world * inverse bind (model) matrix,
    // the rigid ones the bone's world matrix.
    auto* pPalette = static_cast<nn::util::MatrixRowMajor4x3f*>(pOutBlock);
    const ResSkeleton& res = *m_pRes;
    const u32 smoothCount = res.smoothCount;
    const u32 totalCount = smoothCount + res.rigidCount;

    if (smoothCount > 0 && res.inverseModel) {
        for (u32 i = 0; i < smoothCount; ++i) {
            nn::util::MatrixRowMajor4x3f world;
            nn::util::MatrixConvert(&world, m_pWorldMatrices[res.matrixToBone[i]]);
            nn::util::MatrixMultiply(&pPalette[i], world, res.inverseModel[i]);
        }
    }

    for (u32 i = smoothCount; i < totalCount; ++i) {
        nn::util::MatrixConvert(&pPalette[i], m_pWorldMatrices[res.matrixToBone[i]]);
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
