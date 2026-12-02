#include "nn/g3d/g3d_SkeletonObj.h"

#include "nn/util/util_Arithmetic.h"
#include "nn/util/util_Matrix.h"
#include "nn/util/util_Memory.h"

namespace nn::g3d {

namespace {

using nn::util::Float3;

f32 ColumnLength(const nn::util::Float4& c) {
    return nn::util::Sqrt(c.x * c.x + c.y * c.y + c.z * c.z + c.w * c.w);
}

Float3 Cross(const Float3& a, const Float3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

/// Scales v to unit length; false (v unchanged) when its squared length is not positive.
bool Normalize(Float3* pV) {
    const f32 lenSq = pV->x * pV->x + pV->y * pV->y + pV->z * pV->z;
    if (!(lenSq > 0.0f)) return false;
    const f32 invLen = 1.0f / nn::util::Sqrt(lenSq);
    pV->x *= invLen;
    pV->y *= invLen;
    pV->z *= invLen;
    return true;
}

/// The bone's Y axis in view space: the camera's rotation applied to the world matrix's Y column.
Float3 ViewYAxis(const nn::util::MatrixColumnMajor4x3f& cameraMtx, const nn::util::MatrixColumnMajor4x3f& worldMtx) {
    const nn::util::Float4& wy = worldMtx.c[1];
    return {
        cameraMtx.c[0].x * wy.x + cameraMtx.c[1].x * wy.y + cameraMtx.c[2].x * wy.z,
        cameraMtx.c[0].y * wy.x + cameraMtx.c[1].y * wy.y + cameraMtx.c[2].y * wy.z,
        cameraMtx.c[0].z * wy.x + cameraMtx.c[1].z * wy.y + cameraMtx.c[2].z * wy.z,
    };
}

/// From the bone to the viewpoint in view space: the negated view-space position of the bone.
Float3 ToViewpoint(const nn::util::MatrixColumnMajor4x3f& cameraMtx, const nn::util::MatrixColumnMajor4x3f& worldMtx) {
    const nn::util::Float4& wt = worldMtx.c[3];
    return {
        -(cameraMtx.c[0].x * wt.x + cameraMtx.c[1].x * wt.y + cameraMtx.c[2].x * wt.z + cameraMtx.c[3].x),
        -(cameraMtx.c[0].y * wt.x + cameraMtx.c[1].y * wt.y + cameraMtx.c[2].y * wt.z + cameraMtx.c[3].y),
        -(cameraMtx.c[0].z * wt.x + cameraMtx.c[1].z * wt.y + cameraMtx.c[2].z * wt.z + cameraMtx.c[3].z),
    };
}

/// The rotation columns of the view-space bone matrix; the translation column stays.
void StoreRotation(nn::util::MatrixColumnMajor4x3f* pMtx, const Float3& x, const Float3& y, const Float3& z) {
    pMtx->c[0] = {x.x, x.y, x.z, 0.0f};
    pMtx->c[1] = {y.x, y.y, y.z, 0.0f};
    pMtx->c[2] = {z.x, z.y, z.z, 0.0f};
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

/// World view vector: the bone's Y axis turned about the view direction only.
void ApplyWorldViewVectorBillboard(nn::util::MatrixColumnMajor4x3f* pMtx,
                                   const nn::util::MatrixColumnMajor4x3f& cameraMtx,
                                   const nn::util::MatrixColumnMajor4x3f& worldMtx) {
    const Float3 vy = ViewYAxis(cameraMtx, worldMtx);

    f32 nx = 0.0f;
    f32 ny = 1.0f;
    Normalize2D(vy.x, vy.y, &nx, &ny);
    Store2DRotation(pMtx, nx, ny);
}

/// The view-point modes: Z faces the viewpoint, X is perpendicular to the up vector and Z, Y completes the basis.
/// Up parallel to Z: X from the view Y axis, then the view X axis.
void ApplyViewPointBillboard(nn::util::MatrixColumnMajor4x3f* pMtx, const Float3& up,
                             const nn::util::MatrixColumnMajor4x3f& cameraMtx,
                             const nn::util::MatrixColumnMajor4x3f& worldMtx) {
    Float3 vz = ToViewpoint(cameraMtx, worldMtx);
    if (!Normalize(&vz)) vz = {0.0f, 0.0f, 1.0f};

    Float3 vx = Cross(up, vz);
    if (!Normalize(&vx)) {
        vx = Cross({0.0f, 1.0f, 0.0f}, vz);
        if (!Normalize(&vx)) vx = {1.0f, 0.0f, 0.0f};
    }
    StoreRotation(pMtx, vx, Cross(vz, vx), vz);
}

/// World view point: the bone's Y axis as the up vector.
void ApplyWorldViewPointBillboard(nn::util::MatrixColumnMajor4x3f* pMtx,
                                  const nn::util::MatrixColumnMajor4x3f& cameraMtx,
                                  const nn::util::MatrixColumnMajor4x3f& worldMtx) {
    ApplyViewPointBillboard(pMtx, ViewYAxis(cameraMtx, worldMtx), cameraMtx, worldMtx);
}

/// Screen view vector: the state's screen direction turned about the view direction.
void ApplyScreenViewVectorBillboard(nn::util::MatrixColumnMajor4x3f* pMtx, const BoneBillboardState& state) {
    f32 nx = 0.0f;
    f32 ny = 1.0f;
    Normalize2D(state.direction.x, state.direction.y, &nx, &ny);
    Store2DRotation(pMtx, nx, ny);
}

/// Screen view point: the state's screen direction as the up vector.
void ApplyScreenViewPointBillboard(nn::util::MatrixColumnMajor4x3f* pMtx,
                                   const nn::util::MatrixColumnMajor4x3f& cameraMtx,
                                   const nn::util::MatrixColumnMajor4x3f& worldMtx,
                                   const BoneBillboardState& state) {
    ApplyViewPointBillboard(pMtx, {state.direction.x, state.direction.y, 0.0f}, cameraMtx, worldMtx);
}

/// The Y-axis modes keep the bone's Y axis and turn about it: X is perpendicular to Y and the facing direction, Z
/// completes the basis. Y parallel to the facing direction: X from Y and the view Z axis, then the view X axis.
void ApplyYAxisBillboard(nn::util::MatrixColumnMajor4x3f* pMtx, const Float3& vy, const Float3& facing) {
    Float3 ny = vy;
    if (!Normalize(&ny)) ny = {0.0f, 1.0f, 0.0f};

    Float3 vx = Cross(ny, facing);
    if (!Normalize(&vx)) {
        vx = Cross(ny, {0.0f, 0.0f, 1.0f});
        if (!Normalize(&vx)) vx = {1.0f, 0.0f, 0.0f};
    }
    StoreRotation(pMtx, vx, ny, Cross(vx, ny));
}

/// Y axis view vector: faces the view direction.
void ApplyYAxisViewVectorBillboard(nn::util::MatrixColumnMajor4x3f* pMtx,
                                   const nn::util::MatrixColumnMajor4x3f& cameraMtx,
                                   const nn::util::MatrixColumnMajor4x3f& worldMtx) {
    ApplyYAxisBillboard(pMtx, ViewYAxis(cameraMtx, worldMtx), {0.0f, 0.0f, 1.0f});
}

/// Y axis view point: faces the viewpoint.
void ApplyYAxisViewPointBillboard(nn::util::MatrixColumnMajor4x3f* pMtx,
                                  const nn::util::MatrixColumnMajor4x3f& cameraMtx,
                                  const nn::util::MatrixColumnMajor4x3f& worldMtx) {
    ApplyYAxisBillboard(pMtx, ViewYAxis(cameraMtx, worldMtx), ToViewpoint(cameraMtx, worldMtx));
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
    case BillboardMode_WorldViewPoint:
        ApplyWorldViewPointBillboard(pMtx, cameraMtx, worldMtx);
        break;
    case BillboardMode_ScreenViewVector:
        ApplyScreenViewVectorBillboard(pMtx, state);
        break;
    case BillboardMode_ScreenViewPoint:
        ApplyScreenViewPointBillboard(pMtx, cameraMtx, worldMtx, state);
        break;
    case BillboardMode_YAxisViewVector:
        ApplyYAxisViewVectorBillboard(pMtx, cameraMtx, worldMtx);
        break;
    case BillboardMode_YAxisViewPoint:
        ApplyYAxisViewPointBillboard(pMtx, cameraMtx, worldMtx);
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
