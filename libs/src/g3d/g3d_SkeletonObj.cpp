#include "nn/g3d/g3d_SkeletonObj.h"

#include <new>

#include "nn/util/util_BitUtil.h"

#include "nn/util/util_Arithmetic.h"
#include "nn/util/util_Matrix.h"
#include "nn/util/util_Memory.h"
#include "nn/util/util_Trigonometric.h"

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
    Normalize2D(state.rotation[1].x, state.rotation[1].y, &nx, &ny);
    Store2DRotation(pMtx, nx, ny);
}

/// Screen view point: the state's screen direction as the up vector.
void ApplyScreenViewPointBillboard(nn::util::MatrixColumnMajor4x3f* pMtx,
                                   const nn::util::MatrixColumnMajor4x3f& cameraMtx,
                                   const nn::util::MatrixColumnMajor4x3f& worldMtx,
                                   const BoneBillboardState& state) {
    ApplyViewPointBillboard(pMtx, {state.rotation[1].x, state.rotation[1].y, 0.0f}, cameraMtx, worldMtx);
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

void SkeletonObj::InitializeArgument::CalculateMemorySize() {
    worldMatrices.SetSize(sizeof(nn::util::MatrixColumnMajor4x3f) * pRes->boneCount, 0x10);
    localStates.SetSize(sizeof(BoneBillboardState) * pRes->boneCount, 0x10);
    mtxBlocks.SetSize(sizeof(nn::gfx::Buffer) * static_cast<usize>(copyCount), 8);

    layout.Reset();
    layout.Append(worldMatrices);
    layout.Append(localStates);
    layout.Append(mtxBlocks);
}

namespace {

/// A matrix block's description: a row of three columns per smooth and rigid matrix
nn::gfx::BufferInfoData MakeMtxBlockInfo(const ResSkeleton& res) {
    nn::gfx::BufferInfoData info;
    info.gpuAccessFlags = nn::gfx::BufferUsage_Constant | nn::gfx::BufferUsage_UnorderedAccess;
    info.size = static_cast<u32>((res.smoothCount + res.rigidCount) * SkeletonObj::MtxBlockEntrySize);
    return info;
}

}  // namespace

usize SkeletonObj::GetBlockBufferAlignment(const nn::gfx::Device* pDevice) const {
    return nn::gfx::Buffer::GetBufferAlignment(pDevice, MakeMtxBlockInfo(*m_pRes));
}

usize SkeletonObj::CalculateBlockBufferSize(const nn::gfx::Device* pDevice) const {
    const usize size = (m_pRes->smoothCount + m_pRes->rigidCount) * MtxBlockEntrySize;
    return nn::util::AlignUp(size, GetBlockBufferAlignment(pDevice)) * m_CopyCount;
}

bool SkeletonObj::SetupBlockBuffer(const nn::gfx::Device* pDevice, nn::gfx::MemoryPool* pPool, s64 offset, usize memorySize) {
    const usize size = CalculateBlockBufferSize(pDevice);
    if (size != 0 && size <= memorySize) {
        m_pMemoryPool = pPool;
        m_MemoryPoolOffset = static_cast<u64>(offset);
        SetupMtxBlocks(pDevice, pPool, offset);
    }
    return size <= memorySize;
}

void SkeletonObj::SetupMtxBlocks(const nn::gfx::Device* pDevice, nn::gfx::MemoryPool* pPool, s64 offset) {
    m_MtxBlockSize = (m_pRes->smoothCount + m_pRes->rigidCount) * MtxBlockEntrySize;
    for (u32 copy = 0; copy < m_CopyCount; ++copy) {
        nn::gfx::BufferInfoData info;
        info.gpuAccessFlags = nn::gfx::BufferUsage_Constant | nn::gfx::BufferUsage_UnorderedAccess;
        info.size = static_cast<u32>(m_MtxBlockSize);
        auto* pBuffer = new (const_cast<nn::gfx::Buffer*>(&m_pMtxBlockBuffers[copy])) nn::gfx::Buffer;
        pBuffer->Init(pDevice, info, pPool, offset);
        offset += static_cast<s64>(nn::util::AlignUp(m_MtxBlockSize, GetBlockBufferAlignment(pDevice)));
    }
    m_Flags |= Flag_BlocksMade;
}

bool SkeletonObj::Initialize(const InitializeArgument& arg, void* pMemory, usize memorySize) {
    if (!arg.layout.Fits(memorySize)) return false;

    m_pRes = arg.pRes;
    m_Flags = static_cast<u16>(arg.pRes->flags);
    m_CopyCount = static_cast<u8>(arg.copyCount);
    m_pBones = arg.pRes->pBones;
    m_pBillboardStates = arg.localStates.Get<BoneBillboardState>(pMemory);
    m_pLocalMemory = arg.localStates.Get<void>(pMemory);
    m_pWorldMatrices = arg.worldMatrices.Get<nn::util::MatrixColumnMajor4x3f>(pMemory);
    m_pWorldMemory = arg.worldMatrices.Get<void>(pMemory);
    m_pMtxBlockBuffers = arg.mtxBlocks.Get<nn::gfx::Buffer>(pMemory);
    m_MtxBlockSize = 0;
    m_pMemoryPool = nullptr;
    m_MemoryPoolOffset = 0;
    m_Unk50 = 0;
    m_pUserPtr = nullptr;
    m_RootBoneIndex = ResBone::InvalidIndex;
    m_pMemory = pMemory;
    m_BoneCount = arg.pRes->boneCount;
    ClearLocalMtx();
    return true;
}

namespace {

/// The columns of the quaternion's rotation
void SetRotationQuaternion(nn::util::Float4 (&out)[3], const nn::util::Float4& q) {
    const f32 xx = q.x * q.x + q.x * q.x;
    const f32 yy = q.y * q.y + q.y * q.y;
    const f32 zz = q.z * q.z + q.z * q.z;
    const f32 xy = q.x * q.y + q.x * q.y;
    const f32 yz = q.y * q.z + q.y * q.z;
    const f32 zx = q.z * q.x + q.z * q.x;
    const f32 xw = q.x * q.w + q.x * q.w;
    const f32 yw = q.y * q.w + q.y * q.w;
    const f32 zw = q.z * q.w + q.z * q.w;
    out[0] = {1.0f - (yy + zz), xy + zw, zx - yw, 0.0f};
    out[1] = {xy - zw, 1.0f - (xx + zz), yz + xw, 0.0f};
    out[2] = {zx + yw, yz - xw, 1.0f - (xx + yy), 0.0f};
}

/// The columns of the rotation about x, then y, then z
void SetRotationEuler(nn::util::Float4 (&out)[3], const nn::util::Float4& angles) {
    f32 sinX, cosX, sinY, cosY, sinZ, cosZ;
    nn::util::VectorSinCosEst(&sinX, &cosX, angles.x);
    nn::util::VectorSinCosEst(&sinY, &cosY, angles.y);
    nn::util::VectorSinCosEst(&sinZ, &cosZ, angles.z);
    out[0] = {cosZ * cosY, sinZ * cosY, -sinY, 0.0f};
    out[1] = {sinY * cosZ * sinX - sinZ * cosX, sinY * sinZ * sinX + cosZ * cosX, cosY * sinX, 0.0f};
    out[2] = {sinY * cosZ * cosX + sinZ * sinX, sinY * sinZ * cosX - cosZ * sinX, cosY * cosX, 0.0f};
}

}  // namespace

void SkeletonObj::CalculateRotation(nn::util::Float4 (&out)[3], const nn::util::Float4& rotation, bool isEuler) {
    if (isEuler) {
        SetRotationEuler(out, rotation);
    } else {
        SetRotationQuaternion(out, rotation);
    }
}

void SkeletonObj::ClearLocalMtx() {
    const bool euler = (m_Flags & Flag_RotationMask) != 0;
    for (u32 i = 0; i < m_pRes->boneCount; ++i) {
        const ResBone& bone = m_pRes->pBones[i];
        BoneBillboardState& state = m_pBillboardStates[i];
        state.flags = static_cast<u32>(bone.flags & (ResBone::BillboardModeMask | ResBone::TransformMask)) << 16;
        state.scale = {bone.scale.x, bone.scale.y, bone.scale.z, 0.0f};
        if (euler) {
            SetRotationEuler(state.rotation, bone.rotation);
        } else {
            SetRotationQuaternion(state.rotation, bone.rotation);
        }
        state.translation = {bone.translation.x, bone.translation.y, bone.translation.z, 0.0f};
    }
}

void SkeletonObj::SetLocal(u32 bone, u32 transformFlags, const nn::util::Float3& scale, const nn::util::Float4& rotation, bool isEuler,
                           const nn::util::Float3& translation) {
    constexpr u32 TransformFlags = static_cast<u32>(ResBone::TransformMask) << 16;
    BoneBillboardState& state = m_pBillboardStates[bone];
    state.flags = (state.flags & ~TransformFlags) | (transformFlags & TransformFlags);
    state.scale = {scale.x, scale.y, scale.z, 0.0f};
    state.translation = {translation.x, translation.y, translation.z, 0.0f};
    CalculateRotation(state.rotation, rotation, isEuler);
}

void SkeletonObj::CalculateBillboardMtx(nn::util::MatrixColumnMajor4x3f* pOutMtx,
                                        const nn::util::MatrixColumnMajor4x3f& cameraMtx,
                                        s32 boneIndex,
                                        bool combineWorld,
                                        CustomBillboardCallback pCustomCallback) const {
    const nn::util::MatrixColumnMajor4x3f& worldMtx = m_pWorldMatrices[boneIndex];
    const ResBone& bone = m_pBones[boneIndex];
    const BoneBillboardState& state = m_pBillboardStates[boneIndex];

    nn::util::MatrixColumnMajor4x3f viewWorld = nn::util::MatrixMultiply(cameraMtx, worldMtx);

    ApplyBillboardMode(bone.GetBillboardMode(), &viewWorld, cameraMtx, worldMtx, state, pCustomCallback);

    nn::util::MatrixColumnMajor4x3f invCamera;
    nn::util::MatrixInverse(&invCamera, cameraMtx);

    nn::util::MatrixColumnMajor4x3f result = nn::util::MatrixMultiply(invCamera, viewWorld);

    if (!combineWorld) {
        nn::util::MatrixColumnMajor4x3f invWorld;
        nn::util::MatrixInverse(&invWorld, worldMtx);
        result = nn::util::MatrixMultiply(result, invWorld);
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
            const nn::util::MatrixRowMajor4x3f world = m_pWorldMatrices[res.matrixToBone[i]].ToRowMajor();
            pPalette[i] = nn::util::MatrixMultiply(world, res.inverseModel[i]);
        }
    }

    for (u32 i = smoothCount; i < totalCount; ++i) {
        pPalette[i] = m_pWorldMatrices[res.matrixToBone[i]].ToRowMajor();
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
