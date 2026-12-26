#pragma once

#include "engine/engine_Boundary.h"
#include "nn/types.h"
#include "nn/util/util_MathTypes.h"

namespace sead {

/// A camera the game made (its classes' root, sead::Camera, is abstract: vt_sead_camera): only its run-time cast, which
/// libs asks of the game's cameras. Camera below is libs' port
struct GUEST_CLASS(vt_sead_camera, vt_sead_look_at_camera, vt_sead_look_at_camera_b) CameraRoot {
    /// The camera as the class of the type object (a guarded static of the game's, only its table of virtual functions:
    /// the cast compares its address), that class or one derived from it, else null (+0x0)
    GUEST_VIRTUAL(0x0) void* Cast(const void* pType) const;

    const void* pVtable = nullptr;                     // +0x00
    nn::util::MatrixRowMajor4x3f viewMatrix = {};      // +0x08: world to camera, as sead::Camera's
};
static_assert(NN_OFFSETOF(CameraRoot, viewMatrix) == 0x08);

/// A look-at camera the game made; its update reads the eye and the target in doubles
struct GUEST_CLASS(vt_sead_look_at_camera, vt_sead_look_at_camera_b) LookAtCameraRoot {
    /// The view matrix from the eye, the target and the up vector (sead::Camera::doUpdateMatrix)
    GUEST_VIRTUAL(0x20) void DoUpdateMatrix(nn::util::MatrixRowMajor4x3f* pDst) const;
    /// Whether that is the class's own, which the game inlines
    GUEST_VIRTUAL_IS(0x20, sead_look_at_camera_update) bool IsLookAtUpdate() const;

    const void* pVtable = nullptr;                 // +0x00
    nn::util::MatrixRowMajor4x3f viewMatrix{};     // +0x08
    nn::util::Float3 eye{};                        // +0x38
    nn::util::Float3 at{};                         // +0x44
    nn::util::Float3 up{};                         // +0x50
    u8 reserved5c[4] = {};
    nn::util::Double3 eyeDouble{};                 // +0x60
    nn::util::Double3 atDouble{};                  // +0x78
};
static_assert(NN_OFFSETOF(LookAtCameraRoot, eye) == 0x38);
static_assert(NN_OFFSETOF(LookAtCameraRoot, eyeDouble) == 0x60);
static_assert(sizeof(LookAtCameraRoot) == 0x90);

/// sead::Camera: the view matrix (world to camera, row major 3x4), computed by the derived camera. The layout is the
/// engine's from +0x8 on (+0x0 holds this class's virtual table pointer).
class Camera {
public:
    virtual ~Camera() = default;
    virtual void doUpdateMatrix(nn::util::MatrixRowMajor4x3f* pDst) const = 0;

    void updateViewMatrix() { doUpdateMatrix(&m_Matrix); }
    const nn::util::MatrixRowMajor4x3f& getViewMatrix() const { return m_Matrix; }

    /// The camera's position, its look direction (toward -z of camera space), right and up vectors in world space,
    /// read from the view matrix.
    nn::util::Float3 getWorldPosByMatrix() const;
    nn::util::Float3 getLookVectorByMatrix() const;
    nn::util::Float3 getRightVectorByMatrix() const;
    nn::util::Float3 getUpVectorByMatrix() const;
    /// A world position in camera space.
    nn::util::Float3 worldPosToCameraPosByMatrix(const nn::util::Float3& worldPos) const;
    /// A camera space position in world space.
    nn::util::Float3 cameraPosToWorldPosByMatrix(const nn::util::Float3& cameraPos) const;

protected:
    nn::util::MatrixRowMajor4x3f m_Matrix = {};  // +0x08
};

/// sead::LookAtCamera: a camera from a position, a target and an up vector (right handed).
class LookAtCamera : public Camera {
public:
    LookAtCamera() = default;
    LookAtCamera(const nn::util::Float3& pos, const nn::util::Float3& at, const nn::util::Float3& up)
        : m_Pos(pos), m_At(at), m_Up(up) {}

    void doUpdateMatrix(nn::util::MatrixRowMajor4x3f* pDst) const override;

    const nn::util::Float3& getPos() const { return m_Pos; }
    const nn::util::Float3& getAt() const { return m_At; }
    const nn::util::Float3& getUp() const { return m_Up; }
    void setPos(const nn::util::Float3& pos) { m_Pos = pos; }
    void setAt(const nn::util::Float3& at) { m_At = at; }
    void setUp(const nn::util::Float3& up) { m_Up = up; }

private:
    nn::util::Float3 m_Pos = {0.0f, 0.0f, 10.0f};  // +0x38
    nn::util::Float3 m_At = {0.0f, 0.0f, 0.0f};    // +0x44
    nn::util::Float3 m_Up = {0.0f, 1.0f, 0.0f};    // +0x50

    friend struct CameraLayoutAssert;
};

/// sead::DirectCamera: a camera whose view matrix is given.
class DirectCamera : public Camera {
public:
    DirectCamera() = default;

    void doUpdateMatrix(nn::util::MatrixRowMajor4x3f* pDst) const override { *pDst = m_DirectMatrix; }

    void setByMatrix(const nn::util::MatrixRowMajor4x3f& matrix) { m_DirectMatrix = matrix; }
    const nn::util::MatrixRowMajor4x3f& getDirectMatrix() const { return m_DirectMatrix; }

private:
    nn::util::MatrixRowMajor4x3f m_DirectMatrix = {};  // +0x38

    friend struct CameraLayoutAssert;
};

// The camera classes are polymorphic (not standard layout); their offsets are still fixed by the ABI.
struct CameraLayoutAssert {
    static_assert(sizeof(Camera) == 0x38);
    static_assert(sizeof(LookAtCamera) == 0x60);
    static_assert(NN_OFFSETOF(LookAtCamera, m_Pos) == 0x38);
    static_assert(NN_OFFSETOF(LookAtCamera, m_At) == 0x44);
    static_assert(NN_OFFSETOF(LookAtCamera, m_Up) == 0x50);
    static_assert(sizeof(DirectCamera) == 0x68);
    static_assert(NN_OFFSETOF(DirectCamera, m_DirectMatrix) == 0x38);
};

}  // namespace sead
