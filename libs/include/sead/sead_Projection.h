#pragma once

#include "nn/types.h"
#include "nn/util/util_MathTypes.h"

namespace sead {

enum class DepthMode : s8 {
    kMinusOneToOne = 0,
    kZeroToOne = 1,
    kGlobal = 2,
};

enum class DeviceRotation : s32 {
    kNone = 0,
    kRot90 = 1,
    kRot270 = 2,
    kRot180 = 3,
    kFlipX = 4,
    kFlipY = 5,
};

class Projection {
public:
    virtual f32 GetNear() const { return 0.0f; }
    virtual f32 GetFar() const { return 0.0f; }
    virtual f32 GetFovy() const { return 0.0f; }
    virtual f32 GetAspect() const { return 1.0f; }
    virtual nn::util::Float2 GetOffset() const { return {0.0f, 0.0f}; }
    virtual void UpdateDerived() {}
    virtual void DoUpdateMatrix(nn::util::MatrixRowMajor4x4f* pOut, s32 globalDepthMode) const {}
    virtual void DoUpdateDeviceMatrix(nn::util::MatrixRowMajor4x4f* pOut,
                                      const nn::util::MatrixRowMajor4x4f& mtx, s32 rotation) const;

    const nn::util::MatrixRowMajor4x4f& GetProjectionMatrix(s32 globalDepthMode = 0);
    const nn::util::MatrixRowMajor4x4f& GetDeviceProjectionMatrix(s32 globalDepthMode = 0);

    void SetDirty() {
        m_MatrixDirty = 1;
        m_DeviceDirty = 1;
    }
    void SetDeviceDirty() { m_DeviceDirty = 1; }

    void SetDepthSwap(bool swap) {
        m_DepthSwap = swap ? 1 : 0;
        SetDirty();
    }
    bool IsDepthSwap() const { return m_DepthSwap != 0; }

    void SetDepthMode(s8 mode) {
        m_DepthMode = mode;
        SetDirty();
    }
    s8 GetDepthMode() const { return m_DepthMode; }
    s32 GetEffectiveDepthMode(s32 globalDepthMode) const {
        return m_DepthMode == static_cast<s8>(DepthMode::kGlobal) ? globalDepthMode : static_cast<s32>(m_DepthMode);
    }

    void SetRotation(s32 rotation) {
        m_Rotation = rotation;
        m_DeviceDirty = 1;
    }
    s32 GetRotation() const { return m_Rotation; }

    void SetDeviceDepthScaleOffset(f32 scale, f32 offset) {
        m_DeviceZScale = scale;
        m_DeviceZOffset = offset;
        m_DeviceDirty = 1;
    }

    static void RotateDeviceMatrix(nn::util::MatrixRowMajor4x4f* pOut,
                                   const nn::util::MatrixRowMajor4x4f& mtx, s32 rotation, f32 zScale, f32 zOffset);

protected:
    ~Projection() = default;

    u8 m_MatrixDirty = 1;                              // +0x08
    u8 m_DeviceDirty = 1;                              // +0x09
    u8 m_DepthSwap = 0;                                // +0x0a
    s8 m_DepthMode = 2;                                // +0x0b
    nn::util::MatrixRowMajor4x4f m_Matrix = {};        // +0x0c
    nn::util::MatrixRowMajor4x4f m_DeviceMatrix = {};  // +0x4c
    s32 m_Rotation = 0;                                // +0x8c
    f32 m_DeviceZScale = 1.0f;                         // +0x90
    f32 m_DeviceZOffset = 0.0f;                        // +0x94

    friend struct ProjectionLayoutAssert;
};
static_assert(sizeof(Projection) == 0x98);

class PerspectiveProjection : public Projection {
public:
    PerspectiveProjection() = default;
    PerspectiveProjection(f32 nearZ, f32 farZ, f32 fovy, f32 aspect);

    void Set(f32 nearZ, f32 farZ, f32 fovy, f32 aspect);
    void SetNear(f32 nearZ) {
        m_Near = nearZ;
        SetDirty();
    }
    void SetFar(f32 farZ) {
        m_Far = farZ;
        SetDirty();
    }
    void SetFovy(f32 fovy);
    void SetAspect(f32 aspect) {
        m_Aspect = aspect;
        SetDirty();
    }
    void SetOffset(const nn::util::Float2& offset) {
        m_Offset = offset;
        SetDirty();
    }

    f32 GetNear() const override { return m_Near; }
    f32 GetFar() const override { return m_Far; }
    f32 GetFovy() const override { return m_Fovy; }
    f32 GetAspect() const override { return m_Aspect; }
    nn::util::Float2 GetOffset() const override { return m_Offset; }
    void DoUpdateMatrix(nn::util::MatrixRowMajor4x4f* pOut, s32 globalDepthMode) const override;

private:
    f32 m_Near = 1.0f;                 // +0x98
    f32 m_Far = 10000.0f;              // +0x9c
    f32 m_Fovy = 0.78539816f;          // +0xa0
    f32 m_FovySin = 0.0f;              // +0xa4
    f32 m_FovyCos = 1.0f;              // +0xa8
    f32 m_FovyTan = 0.0f;              // +0xac
    f32 m_Aspect = 1.0f;               // +0xb0
    nn::util::Float2 m_Offset = {};    // +0xb4
    u8 m_PadBc[4] = {};                // +0xbc

    friend struct ProjectionLayoutAssert;
};
static_assert(sizeof(PerspectiveProjection) == 0xc0);

class OrthoProjection : public Projection {
public:
    OrthoProjection() = default;
    OrthoProjection(f32 nearZ, f32 farZ, f32 top, f32 bottom, f32 left, f32 right);

    void Set(f32 nearZ, f32 farZ, f32 top, f32 bottom, f32 left, f32 right);

    f32 GetNear() const override { return m_Near; }
    f32 GetFar() const override { return m_Far; }
    f32 GetFovy() const override { return 0.0f; }
    f32 GetAspect() const override;
    nn::util::Float2 GetOffset() const override;
    void DoUpdateMatrix(nn::util::MatrixRowMajor4x4f* pOut, s32 globalDepthMode) const override;

    f32 GetTop() const { return m_Top; }
    f32 GetBottom() const { return m_Bottom; }
    f32 GetLeft() const { return m_Left; }
    f32 GetRight() const { return m_Right; }

private:
    f32 m_Near = 0.0f;     // +0x98
    f32 m_Far = 1.0f;      // +0x9c
    f32 m_Top = 1.0f;      // +0xa0
    f32 m_Bottom = -1.0f;  // +0xa4
    f32 m_Left = -1.0f;    // +0xa8
    f32 m_Right = 1.0f;    // +0xac

    friend struct ProjectionLayoutAssert;
};
static_assert(sizeof(OrthoProjection) == 0xb0);

class MatrixProjection : public Projection {
public:
    MatrixProjection() = default;

    void SetFromMatrix(const nn::util::MatrixRowMajor4x4f& mtx, s32 flip, s32 rotation, f32 zScale, f32 zOffset);

    f32 GetNear() const override { return m_Near; }
    f32 GetFar() const override { return m_Far; }
    f32 GetFovy() const override { return m_Fovy; }
    f32 GetAspect() const override { return m_Aspect; }
    nn::util::Float2 GetOffset() const override { return m_Offset; }
    void DoUpdateMatrix(nn::util::MatrixRowMajor4x4f* pOut, s32 globalDepthMode) const override;

    bool IsValid() const { return m_Valid != 0; }

private:
    nn::util::MatrixRowMajor4x4f m_ExplicitMatrix = {};  // +0x98
    f32 m_Near = 0.0f;                                   // +0xd8
    f32 m_Far = 0.0f;                                    // +0xdc
    f32 m_Fovy = 0.0f;                                   // +0xe0
    f32 m_Aspect = 0.0f;                                 // +0xe4
    nn::util::Float2 m_Offset = {};                      // +0xe8
    u8 m_Valid = 0;                                      // +0xf0
    u8 m_PadF1[7] = {};                                  // +0xf1

    friend struct ProjectionLayoutAssert;
};
static_assert(sizeof(MatrixProjection) == 0xf8);

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Winvalid-offsetof"
struct ProjectionLayoutAssert {
    static_assert(NN_OFFSETOF(Projection, m_MatrixDirty) == 0x08);
    static_assert(NN_OFFSETOF(Projection, m_DeviceDirty) == 0x09);
    static_assert(NN_OFFSETOF(Projection, m_DepthSwap) == 0x0a);
    static_assert(NN_OFFSETOF(Projection, m_DepthMode) == 0x0b);
    static_assert(NN_OFFSETOF(Projection, m_Matrix) == 0x0c);
    static_assert(NN_OFFSETOF(Projection, m_DeviceMatrix) == 0x4c);
    static_assert(NN_OFFSETOF(Projection, m_Rotation) == 0x8c);
    static_assert(NN_OFFSETOF(Projection, m_DeviceZScale) == 0x90);
    static_assert(NN_OFFSETOF(Projection, m_DeviceZOffset) == 0x94);

    static_assert(NN_OFFSETOF(PerspectiveProjection, m_Near) == 0x98);
    static_assert(NN_OFFSETOF(PerspectiveProjection, m_Far) == 0x9c);
    static_assert(NN_OFFSETOF(PerspectiveProjection, m_Fovy) == 0xa0);
    static_assert(NN_OFFSETOF(PerspectiveProjection, m_FovyTan) == 0xac);
    static_assert(NN_OFFSETOF(PerspectiveProjection, m_Aspect) == 0xb0);
    static_assert(NN_OFFSETOF(PerspectiveProjection, m_Offset) == 0xb4);

    static_assert(NN_OFFSETOF(OrthoProjection, m_Near) == 0x98);
    static_assert(NN_OFFSETOF(OrthoProjection, m_Far) == 0x9c);
    static_assert(NN_OFFSETOF(OrthoProjection, m_Top) == 0xa0);
    static_assert(NN_OFFSETOF(OrthoProjection, m_Bottom) == 0xa4);
    static_assert(NN_OFFSETOF(OrthoProjection, m_Left) == 0xa8);
    static_assert(NN_OFFSETOF(OrthoProjection, m_Right) == 0xac);

    static_assert(NN_OFFSETOF(MatrixProjection, m_ExplicitMatrix) == 0x98);
    static_assert(NN_OFFSETOF(MatrixProjection, m_Near) == 0xd8);
    static_assert(NN_OFFSETOF(MatrixProjection, m_Offset) == 0xe8);
    static_assert(NN_OFFSETOF(MatrixProjection, m_Valid) == 0xf0);
};
#pragma clang diagnostic pop

}  // namespace sead
