#pragma once

#include "engine/engine_Boundary.h"
#include "nn/types.h"
#include "nn/util/util_MathTypes.h"

namespace sead {

enum class DepthMode : s8;
enum class DeviceRotation : s32;

class Projection;

/// The game's orthographic projection, as far as a projection's matrix update is told to be its (the game inlines it)
struct GUEST_CLASS(vt_sead_ortho_projection) OrthoProjectionRoot {
    GUEST_VIRTUAL_IS(0x58, sead_ortho_proj_update) bool IsOrthoUpdate() const;
};

/// A projection the game made: its run-time cast, which libs asks of the game's projections, and its matrix updates.
/// The projections' root, sead::Projection, has no table of its own in the image (its test is inlined in each class's).
/// Projection below is libs' port, whose layout from +0x8 on is the game's
struct GUEST_CLASS(vt_sead_perspective_projection) ProjectionRoot {
    /// The game's object that libs' layout names a field of (its table of virtual functions is the game's)
    static ProjectionRoot& Of(Projection& projection) { return reinterpret_cast<ProjectionRoot&>(projection); }
    /// The projection as the class of the type object (a guarded static of the game's: the cast compares its address),
    /// that class or one derived from it, else null (+0x0)
    GUEST_VIRTUAL(0x0) void* Cast(const void* pType) const;
    GUEST_VIRTUAL(0x20) f32 GetNear() const;
    GUEST_VIRTUAL(0x28) f32 GetFar() const;
    GUEST_VIRTUAL(0x30) f32 GetFovy() const;
    GUEST_VIRTUAL(0x38) f32 GetAspect() const;
    GUEST_VIRTUAL(0x40) void GetOffset(nn::util::Float2* pOut) const;
    /// The projection matrix of the class (the global depth mode read by it)
    GUEST_VIRTUAL(0x58) void DoUpdateMatrix(nn::util::MatrixRowMajor4x4f* pOut) const;
    /// The device matrix of the projection matrix
    GUEST_VIRTUAL(0x60) void DoUpdateDeviceMatrix(nn::util::MatrixRowMajor4x4f* pOut, const nn::util::MatrixRowMajor4x4f& mtx,
                                                  DeviceRotation rotation) const;
    /// Whether the device update is the root's own, which the game inlines
    GUEST_VIRTUAL_IS(0x60, sead_proj_device_update) bool IsRootDeviceUpdate() const;

    /// The projection matrix, brought up to date with the device matrix; the global depth mode is the graphics system's
    GUEST_REPLACE() const nn::util::MatrixRowMajor4x4f& GetProjectionMatrix();
    /// The device matrix, brought up to date (with the projection matrix when it is dirty) as the game inlines it
    const nn::util::MatrixRowMajor4x4f& GetDeviceProjectionMatrix(DepthMode globalDepthMode);

private:
    void Refresh(DepthMode globalDepthMode);
};

/// The depth range a projection matrix maps to. kGlobal takes the graphics system's mode, which callers pass in as
/// `globalDepthMode`.
enum class DepthMode : s8 {
    kMinusOneToOne = 0,
    kZeroToOne = 1,
    kGlobal = 2,
};

/// The device rotation of the device matrix: rows 0 and 1 of the projection matrix turned or mirrored.
enum class DeviceRotation : s32 {
    kNone = 0,
    kRot90 = 1,
    kRot270 = 2,
    kRot180 = 3,
    kFlipX = 4,
    kFlipY = 5,
};

/// A camera projection with a lazily computed matrix and device matrix. The layout is the engine's from +0x8 on; +0x0
/// holds this class's virtual table pointer, so an engine object is converted by copying its bytes after +0x8.
class Projection {
public:
    virtual f32 GetNear() const = 0;
    virtual f32 GetFar() const = 0;
    virtual f32 GetFovy() const = 0;
    virtual f32 GetAspect() const = 0;
    virtual nn::util::Float2 GetOffset() const = 0;

    /// Brings the attributes (near, far, fovy, aspect, offset) up to date for a projection given by its matrix. The
    /// frustum calls it before it reads them.
    virtual void UpdateAttributesForDirectProjection(DepthMode globalDepthMode) {}

    /// Writes the projection matrix.
    virtual void DoUpdateMatrix(nn::util::MatrixRowMajor4x4f* pOut, DepthMode globalDepthMode) const = 0;

    /// Writes the device matrix from the projection matrix: the rotation, then the device depth scale and offset.
    virtual void DoUpdateDeviceMatrix(nn::util::MatrixRowMajor4x4f* pOut, const nn::util::MatrixRowMajor4x4f& mtx,
                                      DeviceRotation rotation) const;

    /// The projection matrix, computed again first when it is dirty (the device matrix with it).
    const nn::util::MatrixRowMajor4x4f& GetProjectionMatrix(DepthMode globalDepthMode);
    const nn::util::MatrixRowMajor4x4f& GetDeviceProjectionMatrix(DepthMode globalDepthMode);

    void SetDirty() {
        m_MatrixDirty = 1;
        m_DeviceDirty = 1;
    }
    void SetDeviceDirty() { m_DeviceDirty = 1; }
    /// The matrix alone dirty (the device matrix kept).
    void SetMatrixDirty() { m_MatrixDirty = 1; }

    /// Depth swap: near maps to the far end of the depth range and far to the near end.
    void SetDepthSwap(bool swap) {
        m_DepthSwap = swap ? 1 : 0;
        SetDirty();
    }
    bool IsDepthSwap() const { return m_DepthSwap != 0; }

    void SetDepthMode(DepthMode mode) {
        m_DepthMode = mode;
        SetDirty();
    }
    DepthMode GetDepthMode() const { return m_DepthMode; }
    /// The depth mode in effect: the object's own, or the global one when the object's is kGlobal.
    DepthMode GetEffectiveDepthMode(DepthMode globalDepthMode) const {
        return m_DepthMode == DepthMode::kGlobal ? globalDepthMode : m_DepthMode;
    }

    void SetDeviceRotation(DeviceRotation rotation) {
        m_DeviceRotation = rotation;
        m_DeviceDirty = 1;
    }
    DeviceRotation GetDeviceRotation() const { return m_DeviceRotation; }

    void SetDeviceDepthScaleOffset(f32 scale, f32 offset) {
        m_DeviceZScale = scale;
        m_DeviceZOffset = offset;
        m_DeviceDirty = 1;
    }

    /// The device matrix of `mtx`: rows 0 and 1 by the rotation, row 2 as scale · (row 2 + offset · row 3).
    static void RotateDeviceMatrix(nn::util::MatrixRowMajor4x4f* pOut, const nn::util::MatrixRowMajor4x4f& mtx,
                                   DeviceRotation rotation, f32 zScale, f32 zOffset);

protected:
    Projection() = default;
    Projection(const Projection&) = default;
    Projection& operator=(const Projection&) = default;
    ~Projection() = default;

    u8 m_MatrixDirty = 1;                              // +0x08
    u8 m_DeviceDirty = 1;                              // +0x09
    u8 m_DepthSwap = 0;                                // +0x0a
    DepthMode m_DepthMode = DepthMode::kGlobal;        // +0x0b
    nn::util::MatrixRowMajor4x4f m_Matrix = {};        // +0x0c
    nn::util::MatrixRowMajor4x4f m_DeviceMatrix = {};  // +0x4c
    DeviceRotation m_DeviceRotation = DeviceRotation::kNone;  // +0x8c
    f32 m_DeviceZScale = 1.0f;                         // +0x90
    f32 m_DeviceZOffset = 0.0f;                        // +0x94

    friend struct ProjectionLayoutAssert;
    friend struct ProjectionRoot;
};
static_assert(sizeof(Projection) == 0x98);

/// A perspective projection from near, far, the vertical field of view and the aspect ratio, with an off-centre
/// offset in units of the view's width and height.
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
    /// All of it, as the game's cameras do: only the matrix is marked, with which the device matrix is made anew too
    void SetLens(f32 nearZ, f32 farZ, f32 fovy, f32 aspect, const nn::util::Float2& offset);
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
    void DoUpdateMatrix(nn::util::MatrixRowMajor4x4f* pOut, DepthMode globalDepthMode) const override;

private:
    f32 m_Near = 1.0f;               // +0x98
    f32 m_Far = 10000.0f;            // +0x9c
    f32 m_Fovy = 0.78539816f;        // +0xa0
    f32 m_HalfFovySin = 0.38268343f; // +0xa4
    f32 m_HalfFovyCos = 0.92387953f; // +0xa8
    f32 m_HalfFovyTan = 0.41421356f; // +0xac
    f32 m_Aspect = 1.0f;             // +0xb0
    nn::util::Float2 m_Offset = {};  // +0xb4
    u8 m_PadBc[4] = {};              // +0xbc

    friend struct ProjectionLayoutAssert;
};
static_assert(sizeof(PerspectiveProjection) == 0xc0);

/// An orthographic projection from near, far and the view box's top, bottom, left and right.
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
    void DoUpdateMatrix(nn::util::MatrixRowMajor4x4f* pOut, DepthMode globalDepthMode) const override;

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

/// A projection given by its matrix. Its attributes (near, far, fovy, aspect, offset) are derived from the matrix's
/// inverse at the depth range's corners, on the first request after the matrix is set.
class DirectProjection : public Projection {
public:
    DirectProjection() = default;

    /// Sets the matrix, its rows 0 and 1 flipped by `flip` (DeviceRotation's cases, by sign bit), with the given
    /// device rotation and depth scale / offset. The depth mode becomes kGlobal and the attributes dirty.
    void SetDirectMatrix(const nn::util::MatrixRowMajor4x4f& mtx, DeviceRotation flip, DeviceRotation rotation,
                         f32 zScale, f32 zOffset);
    /// Sets the matrix alone, its rows 0 and 1 flipped by `flip` as above; the matrix and the attributes dirty.
    void SetDirectMatrix(const nn::util::MatrixRowMajor4x4f& mtx, DeviceRotation flip);
    const nn::util::MatrixRowMajor4x4f& GetDirectMatrix() const { return m_DirectMatrix; }

    f32 GetNear() const override { return m_Near; }
    f32 GetFar() const override { return m_Far; }
    f32 GetFovy() const override { return m_Fovy; }
    f32 GetAspect() const override { return m_Aspect; }
    nn::util::Float2 GetOffset() const override { return m_Offset; }
    void UpdateAttributesForDirectProjection(DepthMode globalDepthMode) override;
    void DoUpdateMatrix(nn::util::MatrixRowMajor4x4f* pOut, DepthMode globalDepthMode) const override;

    bool IsAttributesDirty() const { return m_AttributesDirty != 0; }

private:
    nn::util::MatrixRowMajor4x4f m_DirectMatrix = {};  // +0x98
    f32 m_Near = 0.0f;                                 // +0xd8
    f32 m_Far = 0.0f;                                  // +0xdc
    f32 m_Fovy = 0.0f;                                 // +0xe0
    f32 m_Aspect = 0.0f;                               // +0xe4
    nn::util::Float2 m_Offset = {};                    // +0xe8
    u8 m_AttributesDirty = 0;                          // +0xf0
    u8 m_PadF1[7] = {};                                // +0xf1

    /// m_DirectMatrix = mtx with rows 0 and 1 flipped by `flip`.
    void SetFlippedMatrix(const nn::util::MatrixRowMajor4x4f& mtx, DeviceRotation flip);

    friend struct ProjectionLayoutAssert;
};
static_assert(sizeof(DirectProjection) == 0xf8);

struct ProjectionLayoutAssert {
    static_assert(NN_OFFSETOF(Projection, m_MatrixDirty) == 0x08);
    static_assert(NN_OFFSETOF(Projection, m_DeviceDirty) == 0x09);
    static_assert(NN_OFFSETOF(Projection, m_DepthSwap) == 0x0a);
    static_assert(NN_OFFSETOF(Projection, m_DepthMode) == 0x0b);
    static_assert(NN_OFFSETOF(Projection, m_Matrix) == 0x0c);
    static_assert(NN_OFFSETOF(Projection, m_DeviceMatrix) == 0x4c);
    static_assert(NN_OFFSETOF(Projection, m_DeviceRotation) == 0x8c);
    static_assert(NN_OFFSETOF(Projection, m_DeviceZScale) == 0x90);
    static_assert(NN_OFFSETOF(Projection, m_DeviceZOffset) == 0x94);

    static_assert(NN_OFFSETOF(PerspectiveProjection, m_Near) == 0x98);
    static_assert(NN_OFFSETOF(PerspectiveProjection, m_Far) == 0x9c);
    static_assert(NN_OFFSETOF(PerspectiveProjection, m_Fovy) == 0xa0);
    static_assert(NN_OFFSETOF(PerspectiveProjection, m_HalfFovyTan) == 0xac);
    static_assert(NN_OFFSETOF(PerspectiveProjection, m_Aspect) == 0xb0);
    static_assert(NN_OFFSETOF(PerspectiveProjection, m_Offset) == 0xb4);

    static_assert(NN_OFFSETOF(OrthoProjection, m_Near) == 0x98);
    static_assert(NN_OFFSETOF(OrthoProjection, m_Far) == 0x9c);
    static_assert(NN_OFFSETOF(OrthoProjection, m_Top) == 0xa0);
    static_assert(NN_OFFSETOF(OrthoProjection, m_Bottom) == 0xa4);
    static_assert(NN_OFFSETOF(OrthoProjection, m_Left) == 0xa8);
    static_assert(NN_OFFSETOF(OrthoProjection, m_Right) == 0xac);

    static_assert(NN_OFFSETOF(DirectProjection, m_DirectMatrix) == 0x98);
    static_assert(NN_OFFSETOF(DirectProjection, m_Near) == 0xd8);
    static_assert(NN_OFFSETOF(DirectProjection, m_Fovy) == 0xe0);
    static_assert(NN_OFFSETOF(DirectProjection, m_Offset) == 0xe8);
    static_assert(NN_OFFSETOF(DirectProjection, m_AttributesDirty) == 0xf0);
};

}  // namespace sead
