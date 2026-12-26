#include "sead/sead_Projection.h"

#include "agl/agl_OcclusionDepth.h"
#include "nn/util/util_Arithmetic.h"
#include "nn/util/util_Math.h"
#include "nn/util/util_Matrix.h"
#include "nn/util/util_Memory.h"

namespace sead {

namespace {

inline f32 NegateSignBit(f32 x) {
    return __builtin_bit_cast(f32, __builtin_bit_cast(u32, x) ^ 0x80000000u);
}

}  // namespace

void Projection::RotateDeviceMatrix(nn::util::MatrixRowMajor4x4f* pOut,
                                    const nn::util::MatrixRowMajor4x4f& mtx, DeviceRotation rotation, f32 zScale,
                                    f32 zOffset) {
    nn::util::MatrixRowMajor4x4f src = mtx;
    nn::util::CopyMemory(pOut->m[0], src.m[0], sizeof(src.m[0]));
    nn::util::CopyMemory(pOut->m[1], src.m[1], sizeof(src.m[1]));
    nn::util::CopyMemory(pOut->m[3], src.m[3], sizeof(src.m[3]));

    if (rotation == DeviceRotation::kRot90) {
        for (s32 j = 0; j < 4; ++j) {
            pOut->m[0][j] = src.m[1][j];
            pOut->m[1][j] = -src.m[0][j];
        }
    } else if (rotation == DeviceRotation::kRot270) {
        for (s32 j = 0; j < 4; ++j) {
            pOut->m[0][j] = -src.m[1][j];
            pOut->m[1][j] = src.m[0][j];
        }
    } else if (rotation == DeviceRotation::kRot180) {
        for (s32 j = 0; j < 4; ++j) {
            pOut->m[0][j] = -src.m[0][j];
            pOut->m[1][j] = -src.m[1][j];
        }
    } else if (rotation == DeviceRotation::kFlipX) {
        for (s32 j = 0; j < 4; ++j) {
            pOut->m[0][j] = -src.m[0][j];
        }
    } else if (rotation == DeviceRotation::kFlipY) {
        for (s32 j = 0; j < 4; ++j) {
            pOut->m[1][j] = -src.m[1][j];
        }
    }

    pOut->m[2][0] = zScale * src.m[2][0];
    pOut->m[2][1] = zScale * src.m[2][1];
    pOut->m[2][2] = (zOffset * src.m[3][2] + src.m[2][2]) * zScale;
    pOut->m[2][3] = zOffset * src.m[3][3] + zScale * src.m[2][3];
}

void Projection::DoUpdateDeviceMatrix(nn::util::MatrixRowMajor4x4f* pOut,
                                      const nn::util::MatrixRowMajor4x4f& mtx, DeviceRotation rotation) const {
    RotateDeviceMatrix(pOut, mtx, rotation, m_DeviceZScale, m_DeviceZOffset);
}

const nn::util::MatrixRowMajor4x4f& Projection::GetProjectionMatrix(DepthMode globalDepthMode) {
    bool rotate = false;
    if (m_MatrixDirty == 1) {
        DoUpdateMatrix(&m_Matrix, globalDepthMode);
        m_MatrixDirty = 0;
        m_DeviceDirty = 1;
        rotate = true;
    } else if (m_DeviceDirty == 1) {
        rotate = true;
    }
    if (rotate) {
        DoUpdateDeviceMatrix(&m_DeviceMatrix, m_Matrix, m_DeviceRotation);
        m_DeviceDirty = 0;
    }
    return m_Matrix;
}

void ProjectionRoot::Refresh(DepthMode globalDepthMode) {
    auto& projection = *reinterpret_cast<Projection*>(this);
    if (projection.m_MatrixDirty == 1) {
        if (reinterpret_cast<const OrthoProjectionRoot*>(this)->IsOrthoUpdate()) {
            reinterpret_cast<const OrthoProjection&>(projection).OrthoProjection::DoUpdateMatrix(&projection.m_Matrix, globalDepthMode);
        } else {
            DoUpdateMatrix(&projection.m_Matrix);
        }
        projection.m_MatrixDirty = 0;
        projection.m_DeviceDirty = 1;
    } else if (projection.m_DeviceDirty != 1) {
        return;
    }
    if (IsRootDeviceUpdate()) {
        Projection::RotateDeviceMatrix(&projection.m_DeviceMatrix, projection.m_Matrix, projection.m_DeviceRotation,
                                       projection.m_DeviceZScale, projection.m_DeviceZOffset);
    } else {
        DoUpdateDeviceMatrix(&projection.m_DeviceMatrix, projection.m_Matrix, projection.m_DeviceRotation);
    }
    projection.m_DeviceDirty = 0;
}

const nn::util::MatrixRowMajor4x4f& ProjectionRoot::GetProjectionMatrix() {
    Refresh(agl::GetGraphicsDepthMode());
    return reinterpret_cast<const Projection*>(this)->m_Matrix;
}

const nn::util::MatrixRowMajor4x4f& ProjectionRoot::GetDeviceProjectionMatrix(DepthMode globalDepthMode) {
    Refresh(globalDepthMode);
    return reinterpret_cast<const Projection*>(this)->m_DeviceMatrix;
}

const nn::util::MatrixRowMajor4x4f& Projection::GetDeviceProjectionMatrix(DepthMode globalDepthMode) {
    (void)GetProjectionMatrix(globalDepthMode);
    return m_DeviceMatrix;
}

PerspectiveProjection::PerspectiveProjection(f32 nearZ, f32 farZ, f32 fovy, f32 aspect) {
    Set(nearZ, farZ, fovy, aspect);
}

void PerspectiveProjection::Set(f32 nearZ, f32 farZ, f32 fovy, f32 aspect) {
    m_Near = nearZ;
    m_Far = farZ;
    m_Aspect = aspect;
    SetFovy(fovy);
}

void PerspectiveProjection::SetFovy(f32 fovy) {
    m_Fovy = fovy;
    nn::util::SinCos(&m_HalfFovySin, &m_HalfFovyCos, fovy * 0.5f);
    m_HalfFovyTan = nn::util::Tan(fovy * 0.5f);
    SetDirty();
}

void PerspectiveProjection::SetLens(f32 nearZ, f32 farZ, f32 fovy, f32 aspect, const nn::util::Float2& offset) {
    const u8 wasDeviceDirty = m_DeviceDirty;
    Set(nearZ, farZ, fovy, aspect);
    m_Offset = offset;
    m_DeviceDirty = wasDeviceDirty;
}

void PerspectiveProjection::DoUpdateMatrix(nn::util::MatrixRowMajor4x4f* pOut, DepthMode globalDepthMode) const {
    const DepthMode mode = GetEffectiveDepthMode(globalDepthMode);
    const f32 invTan = 1.0f / m_HalfFovyTan;
    const f32 scaleX = invTan / m_Aspect;

    pOut->m[0][0] = scaleX;
    pOut->m[0][1] = 0.0f;
    pOut->m[0][2] = m_Offset.x + m_Offset.x;
    pOut->m[0][3] = 0.0f;

    pOut->m[1][0] = 0.0f;
    pOut->m[1][1] = invTan;
    pOut->m[1][2] = m_Offset.y + m_Offset.y;
    pOut->m[1][3] = 0.0f;

    pOut->m[2][0] = 0.0f;
    pOut->m[2][1] = 0.0f;

    const f32 n = m_DepthSwap != 0 ? m_Far : m_Near;
    const f32 f = m_DepthSwap != 0 ? m_Near : m_Far;
    const f32 invRange = 1.0f / (f - n);

    if (mode == DepthMode::kMinusOneToOne) {
        pOut->m[2][2] = -((m_Near + m_Far) * invRange);
        pOut->m[2][3] = ((f * -2.0f) * invRange) * n;
    } else if (mode == DepthMode::kZeroToOne) {
        const f32 z22 = -(f * invRange);
        pOut->m[2][2] = z22;
        pOut->m[2][3] = z22 * n;
    }

    pOut->m[3][0] = 0.0f;
    pOut->m[3][1] = 0.0f;
    pOut->m[3][2] = -1.0f;
    pOut->m[3][3] = 0.0f;
}

OrthoProjection::OrthoProjection(f32 nearZ, f32 farZ, f32 top, f32 bottom, f32 left, f32 right) {
    Set(nearZ, farZ, top, bottom, left, right);
}

void OrthoProjection::Set(f32 nearZ, f32 farZ, f32 top, f32 bottom, f32 left, f32 right) {
    m_Near = nearZ;
    m_Far = farZ;
    m_Top = top;
    m_Bottom = bottom;
    m_Left = left;
    m_Right = right;
    SetDirty();
}

f32 OrthoProjection::GetAspect() const {
    return (m_Right - m_Left) / (m_Top - m_Bottom);
}

nn::util::Float2 OrthoProjection::GetOffset() const {
    return {
        ((m_Right + m_Left) * 0.5f) / (m_Right - m_Left),
        ((m_Bottom + m_Top) * 0.5f) / (m_Top - m_Bottom),
    };
}

void OrthoProjection::DoUpdateMatrix(nn::util::MatrixRowMajor4x4f* pOut, DepthMode globalDepthMode) const {
    const DepthMode mode = GetEffectiveDepthMode(globalDepthMode);
    const f32 width = m_Right - m_Left;
    const f32 height = m_Top - m_Bottom;

    pOut->m[0][0] = 2.0f / width;
    pOut->m[0][1] = 0.0f;
    pOut->m[0][2] = 0.0f;
    pOut->m[0][3] = ((m_Right + m_Left) * -0.5f) / (width * 0.5f);

    pOut->m[1][0] = 0.0f;
    pOut->m[1][1] = 2.0f / height;
    pOut->m[1][2] = 0.0f;
    pOut->m[1][3] = ((m_Bottom + m_Top) * -0.5f) / (height * 0.5f);

    pOut->m[2][0] = 0.0f;
    pOut->m[2][1] = 0.0f;

    const f32 n = m_DepthSwap != 0 ? m_Far : m_Near;
    const f32 f = m_DepthSwap != 0 ? m_Near : m_Far;
    const f32 invRange = 1.0f / (f - n);

    if (mode == DepthMode::kMinusOneToOne) {
        pOut->m[2][2] = invRange * -2.0f;
        pOut->m[2][3] = (m_Near + m_Far) * -invRange;
    } else if (mode == DepthMode::kZeroToOne) {
        pOut->m[2][2] = -invRange;
        pOut->m[2][3] = n * -invRange;
    }

    pOut->m[3][0] = 0.0f;
    pOut->m[3][1] = 0.0f;
    pOut->m[3][2] = 0.0f;
    pOut->m[3][3] = 1.0f;
}

void DirectProjection::SetDirectMatrix(const nn::util::MatrixRowMajor4x4f& mtx, DeviceRotation flip,
                                       DeviceRotation rotation, f32 zScale, f32 zOffset) {
    m_Matrix = {};
    m_DeviceMatrix = {};
    m_DepthSwap = 0;
    m_DepthMode = DepthMode::kGlobal;
    m_DeviceRotation = rotation;
    m_DeviceZScale = zScale;
    m_DeviceZOffset = zOffset;

    m_Near = 0.0f;
    m_Far = 0.0f;
    m_Fovy = 0.0f;
    m_Aspect = 0.0f;
    m_Offset = {0.0f, 0.0f};
    SetFlippedMatrix(mtx, flip);

    SetDirty();
    m_AttributesDirty = 1;
}

void DirectProjection::SetDirectMatrix(const nn::util::MatrixRowMajor4x4f& mtx, DeviceRotation flip) {
    SetFlippedMatrix(mtx, flip);
    SetMatrixDirty();
    m_AttributesDirty = 1;
}

void DirectProjection::SetFlippedMatrix(const nn::util::MatrixRowMajor4x4f& mtx, DeviceRotation flip) {
    m_DirectMatrix = mtx;
    auto& row0 = m_DirectMatrix.m[0];
    auto& row1 = m_DirectMatrix.m[1];
    for (s32 j = 0; j < 4; ++j) {
        switch (flip) {
        case DeviceRotation::kRot90:
            row0[j] = NegateSignBit(mtx.m[1][j]);
            row1[j] = mtx.m[0][j];
            break;
        case DeviceRotation::kRot270:
            row0[j] = mtx.m[1][j];
            row1[j] = NegateSignBit(mtx.m[0][j]);
            break;
        case DeviceRotation::kRot180:
            row0[j] = NegateSignBit(mtx.m[0][j]);
            row1[j] = NegateSignBit(mtx.m[1][j]);
            break;
        case DeviceRotation::kFlipX:
            row0[j] = NegateSignBit(mtx.m[0][j]);
            break;
        case DeviceRotation::kFlipY:
            row1[j] = NegateSignBit(mtx.m[1][j]);
            break;
        default:
            break;
        }
    }
}

void DirectProjection::UpdateAttributesForDirectProjection(DepthMode globalDepthMode) {
    if (m_AttributesDirty != 1) return;
    m_AttributesDirty = 0;

    nn::util::MatrixRowMajor4x4f inverse;
    if (!nn::util::MatrixInverse(&inverse, m_DirectMatrix)) return;

    // The depth range's ends in normalized device coordinates, swapped with the depth swap
    const DepthMode mode = GetEffectiveDepthMode(globalDepthMode);
    const f32 rangeFar = static_cast<u32>(mode) < 2u ? 1.0f : 0.0f;
    const f32 rangeNear = mode == DepthMode::kMinusOneToOne ? -1.0f : 0.0f;
    const f32 nearDepth = m_DepthSwap != 0 ? rangeFar : rangeNear;
    const f32 farDepth = m_DepthSwap != 0 ? rangeNear : rangeFar;

    // The near plane's corners (-1, -1), (-1, 1), (1, 1) and the far plane's (-1, -1) in view space
    auto unproject = [&inverse](f32 x, f32 y, f32 z) {
        const auto& m = inverse.m;
        const f32 w = m[3][0] * x + m[3][1] * y + m[3][2] * z + m[3][3];
        const f32 invW = 1.0f / w;
        return nn::util::Float3{(m[0][0] * x + m[0][1] * y + m[0][2] * z + m[0][3]) * invW,
                                (m[1][0] * x + m[1][1] * y + m[1][2] * z + m[1][3]) * invW,
                                (m[2][0] * x + m[2][1] * y + m[2][2] * z + m[2][3]) * invW};
    };
    const nn::util::Float3 nearBottomLeft = unproject(-1.0f, -1.0f, nearDepth);
    const nn::util::Float3 nearTopLeft = unproject(-1.0f, 1.0f, nearDepth);
    const nn::util::Float3 nearTopRight = unproject(1.0f, 1.0f, nearDepth);
    const nn::util::Float3 farBottomLeft = unproject(-1.0f, -1.0f, farDepth);

    const f32 width = nearTopRight.x - nearBottomLeft.x;
    const f32 height = nearTopLeft.y - nearBottomLeft.y;
    m_Near = -nearBottomLeft.z;
    m_Far = -farBottomLeft.z;
    m_Aspect = width / height;
    m_Offset = {((nearTopRight.x + nearBottomLeft.x) * 0.5f) / width,
                ((nearBottomLeft.y + nearTopLeft.y) * 0.5f) / height};
    const bool perspective = m_DirectMatrix.m[3][2] < -0.5f;
    m_Fovy = perspective ? 2.0f * nn::util::math::atan2(height * 0.5f, m_Near) : 0.0f;
}

void DirectProjection::DoUpdateMatrix(nn::util::MatrixRowMajor4x4f* pOut, DepthMode) const {
    *pOut = m_DirectMatrix;
}

}  // namespace sead
