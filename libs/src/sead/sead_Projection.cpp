#include "sead/sead_Projection.h"

#include "nn/util/util_Arithmetic.h"
#include "nn/util/util_Memory.h"

namespace sead {

namespace {

inline f32 NegateSignBit(f32 x) {
    return __builtin_bit_cast(f32, __builtin_bit_cast(u32, x) ^ 0x80000000u);
}

}  // namespace

void Projection::RotateDeviceMatrix(nn::util::MatrixRowMajor4x4f* pOut,
                                    const nn::util::MatrixRowMajor4x4f& mtx, s32 rotation, f32 zScale, f32 zOffset) {
    nn::util::MatrixRowMajor4x4f src = mtx;
    nn::util::CopyMemory(pOut->m[0], src.m[0], sizeof(src.m[0]));
    nn::util::CopyMemory(pOut->m[1], src.m[1], sizeof(src.m[1]));
    nn::util::CopyMemory(pOut->m[3], src.m[3], sizeof(src.m[3]));

    if (rotation == 1) {
        for (s32 j = 0; j < 4; ++j) {
            pOut->m[0][j] = src.m[1][j];
            pOut->m[1][j] = -src.m[0][j];
        }
    } else if (rotation == 2) {
        for (s32 j = 0; j < 4; ++j) {
            pOut->m[0][j] = -src.m[1][j];
            pOut->m[1][j] = src.m[0][j];
        }
    } else if (rotation == 3) {
        for (s32 j = 0; j < 4; ++j) {
            pOut->m[0][j] = -src.m[0][j];
            pOut->m[1][j] = -src.m[1][j];
        }
    } else if (rotation == 4) {
        for (s32 j = 0; j < 4; ++j) {
            pOut->m[0][j] = -src.m[0][j];
        }
    } else if (rotation == 5) {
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
                                      const nn::util::MatrixRowMajor4x4f& mtx, s32 rotation) const {
    RotateDeviceMatrix(pOut, mtx, rotation, m_DeviceZScale, m_DeviceZOffset);
}

const nn::util::MatrixRowMajor4x4f& Projection::GetProjectionMatrix(s32 globalDepthMode) {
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
        DoUpdateDeviceMatrix(&m_DeviceMatrix, m_Matrix, m_Rotation);
        m_DeviceDirty = 0;
    }
    return m_Matrix;
}

const nn::util::MatrixRowMajor4x4f& Projection::GetDeviceProjectionMatrix(s32 globalDepthMode) {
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
    nn::util::SinCos(&m_FovySin, &m_FovyCos, fovy * 0.5f);
    m_FovyTan = nn::util::Tan(fovy * 0.5f);
    SetDirty();
}

void PerspectiveProjection::DoUpdateMatrix(nn::util::MatrixRowMajor4x4f* pOut, s32 globalDepthMode) const {
    const s32 mode = GetEffectiveDepthMode(globalDepthMode);
    const f32 invTan = 1.0f / m_FovyTan;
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

    if (mode == 0) {
        pOut->m[2][2] = -((m_Near + m_Far) * invRange);
        pOut->m[2][3] = ((f * -2.0f) * invRange) * n;
    } else if (mode == 1) {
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

void OrthoProjection::DoUpdateMatrix(nn::util::MatrixRowMajor4x4f* pOut, s32 globalDepthMode) const {
    const s32 mode = GetEffectiveDepthMode(globalDepthMode);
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

    if (mode == 0) {
        pOut->m[2][2] = invRange * -2.0f;
        pOut->m[2][3] = (m_Near + m_Far) * -invRange;
    } else if (mode == 1) {
        pOut->m[2][2] = -invRange;
        pOut->m[2][3] = n * -invRange;
    }

    pOut->m[3][0] = 0.0f;
    pOut->m[3][1] = 0.0f;
    pOut->m[3][2] = 0.0f;
    pOut->m[3][3] = 1.0f;
}

void MatrixProjection::SetFromMatrix(const nn::util::MatrixRowMajor4x4f& mtx, s32 flip, s32 rotation, f32 zScale,
                                     f32 zOffset) {
    nn::util::FillMemory(&m_Matrix, 0, sizeof(m_Matrix));
    nn::util::FillMemory(&m_DeviceMatrix, 0, sizeof(m_DeviceMatrix));
    m_MatrixDirty = 1;
    m_DeviceDirty = 1;
    m_DepthSwap = 0;
    m_DepthMode = static_cast<s8>(DepthMode::kGlobal);
    m_Rotation = rotation;
    m_DeviceZScale = zScale;
    m_DeviceZOffset = zOffset;

    m_Near = 0.0f;
    m_Far = 0.0f;
    m_Fovy = 0.0f;
    m_Aspect = 0.0f;
    m_Offset = {0.0f, 0.0f};
    m_ExplicitMatrix = mtx;

    if (flip == 1) {
        for (s32 j = 0; j < 4; ++j) {
            m_ExplicitMatrix.m[0][j] = NegateSignBit(mtx.m[1][j]);
            m_ExplicitMatrix.m[1][j] = mtx.m[0][j];
        }
    } else if (flip == 2) {
        for (s32 j = 0; j < 4; ++j) {
            m_ExplicitMatrix.m[0][j] = mtx.m[1][j];
            m_ExplicitMatrix.m[1][j] = NegateSignBit(mtx.m[0][j]);
        }
    } else if (flip == 3) {
        for (s32 j = 0; j < 4; ++j) {
            m_ExplicitMatrix.m[0][j] = NegateSignBit(mtx.m[0][j]);
            m_ExplicitMatrix.m[1][j] = NegateSignBit(mtx.m[1][j]);
        }
    } else if (flip == 4) {
        for (s32 j = 0; j < 4; ++j) {
            m_ExplicitMatrix.m[0][j] = NegateSignBit(mtx.m[0][j]);
        }
    } else if (flip == 5) {
        for (s32 j = 0; j < 4; ++j) {
            m_ExplicitMatrix.m[1][j] = NegateSignBit(mtx.m[1][j]);
        }
    }

    m_MatrixDirty = 1;
    m_Valid = 1;
}

void MatrixProjection::DoUpdateMatrix(nn::util::MatrixRowMajor4x4f* pOut, s32) const {
    *pOut = m_ExplicitMatrix;
}

}  // namespace sead
