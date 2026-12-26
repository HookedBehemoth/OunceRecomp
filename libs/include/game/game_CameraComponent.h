#pragma once

#include "engine/engine_Boundary.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_NamedCamera.h"
#include "nn/types.h"
#include "nn/util/util_EnumFlags.h"
#include "nn/util/util_MathTypes.h"

namespace game::component {
struct GameCameraParam;
}  // namespace game::component

namespace game {

struct ActorFadeOwner;
struct ActorListener;

/// CameraComponent::flags
enum class CameraFlag : u8 {
    None = 0,
    KeepsNear = 1u << 0,   // the near plane stays the one that was asked for
};
NN_UTIL_ENUM_FLAGS(CameraFlag)

/// An actor's camera: where it looks from and to, and its lens. Its own controllers write these; HandOver gives them to the view
struct CameraComponent {
    /// A move away from where the camera is (shaking): it counts when its floats are not all 0, and is added in doubles
    struct Shift {
        nn::util::Float3 amount;   // +0x00
        u8 reserved0c[4] = {};
        nn::util::Double3 shift;   // +0x10

        void AddTo(nn::util::Double3& place) const;
    };

    u8 reserved000[0x10] = {};
    ActorFadeOwner* pActor = nullptr;            // +0x010
    const gsys::NamedCamera* pCamera = nullptr;  // +0x018: what the views read
    gsys::ParamResource<component::GameCameraParam>* pParam = nullptr;   // +0x020
    u8 reserved028[0xbc - 0x28] = {};
    f32 wantedNear = 0.0f;                       // +0x0bc
    f32 wantedFar = 0.0f;                        // +0x0c0
    u8 reserved0c4[0xd8 - 0xc4] = {};
    nn::util::Float3 eye{};                      // +0x0d8
    u8 reserved0e4[4] = {};
    nn::util::Double3 eyeDouble{};               // +0x0e8
    nn::util::Float3 at{};                       // +0x100
    u8 reserved10c[4] = {};
    nn::util::Double3 atDouble{};                // +0x110
    nn::util::Float3 up{};                       // +0x128
    f32 nearZ = 0.0f;                            // +0x134
    f32 farZ = 0.0f;                             // +0x138
    f32 fovy = 0.0f;                             // +0x13c
    f32 aspect = 0.0f;                           // +0x140
    nn::util::Float2 offset{};                   // +0x144
    u8 reserved14c[0x180 - 0x14c] = {};
    nn::util::Double3 eyeOnce{};                 // +0x180: not all 0: the eye of this frame alone
    nn::util::Double3 atOnce{};                  // +0x198
    Shift eyeShift;                              // +0x1b0
    Shift atShift;                               // +0x1d8
    nn::util::Float3 upShift{};                  // +0x200
    CameraFlag flags = CameraFlag::None;         // +0x20c

    /// The camera's place and lens to its view, its actor and its listener, once a frame. The main camera also sets the near plane by
    /// what the shadows' cascades want of it, and tells them and the culling when the picture is cut.
    /// The camera's shape is the picture's where the game has its own 16:9, its view is as wide as the player chose (ounce_Picture.h), and it
    /// stands still in a frozen world (DEVIATION(world-freeze))
    GUEST_REPLACE() void HandOver();

private:
    /// Null: none, which the game does not expect
    const component::GameCameraParam* TakeParam() const;
    void PrepareMainView();
    void PlaceView(nn::util::MatrixRowMajor4x3f* pView);
    void PlaceActor(const nn::util::MatrixRowMajor4x3f& view) const;
    void SetLens() const;
    void PlaceListener() const;
};
static_assert(sizeof(CameraComponent::Shift) == 0x28);
static_assert(NN_OFFSETOF(CameraComponent, wantedNear) == 0xbc);
static_assert(NN_OFFSETOF(CameraComponent, eye) == 0xd8);
static_assert(NN_OFFSETOF(CameraComponent, eyeDouble) == 0xe8);
static_assert(NN_OFFSETOF(CameraComponent, atDouble) == 0x110);
static_assert(NN_OFFSETOF(CameraComponent, up) == 0x128);
static_assert(NN_OFFSETOF(CameraComponent, offset) == 0x144);
static_assert(NN_OFFSETOF(CameraComponent, eyeOnce) == 0x180);
static_assert(NN_OFFSETOF(CameraComponent, eyeShift) == 0x1b0);
static_assert(NN_OFFSETOF(CameraComponent, atShift) == 0x1d8);
static_assert(NN_OFFSETOF(CameraComponent, upShift) == 0x200);
static_assert(NN_OFFSETOF(CameraComponent, flags) == 0x20c);

/// What a listener is given: it keeps the last two
struct ListenerPlace {
    nn::util::MatrixRowMajor4x3f view;
    nn::util::Float3 focus;   // the point that the view's sharpness is for
    f32 fovy;
};
static_assert(sizeof(ListenerPlace) == 0x40);
/// (it moves a focus that lies in the eye)
GUEST_CALL() void PlaceActorListener(ActorListener& listener, ListenerPlace& place);

}  // namespace game
