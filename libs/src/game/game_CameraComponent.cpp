#include "game/game_CameraComponent.h"

#include <algorithm>
#include <iterator>

#include "agl/agl_Layer.h"
#include "agl/agl_OcclusionDepth.h"
#include "agl/agl_Parameter.h"
#include "engine/engine_Calls.h"
#include "game/game_ActorModelFade.h"
#include "gsys/gsys_FrameTimer.h"
#include "gsys/gsys_View.h"
#include "host/host_Mutex.h"
#include "nn/os/os_Atomic.h"
#include "nn/os/os_Mutex.h"
#include "nn/util/util_Arithmetic.h"
#include "nn/util/util_Math.h"
#include "ounce/ounce_Picture.h"
#include "ounce/ounce_WorldFreeze.h"
#include "sead/sead_Camera.h"
#include "sead/sead_Projection.h"
#include "settings/GameCameraParam.h"

namespace game {

namespace {

using nn::util::Double3;
using nn::util::Float3;
using nn::util::Float4;
using nn::util::MatrixRowMajor4x3f;
using nn::util::math::fma;

constexpr f32 kShortestLength = __builtin_bit_cast(f32, 0x29cccccdu);
constexpr f32 kShrink = __builtin_bit_cast(f32, 0x1f13cd3bu);   // (of a vector whose length is past the largest number)

template <typename T>
bool IsZero(const T& v) { return v.x == 0 && v.y == 0 && v.z == 0; }

Float3 ToFloat(const Double3& v) { return {static_cast<f32>(v.x), static_cast<f32>(v.y), static_cast<f32>(v.z)}; }

/// The place, or the one given for this frame alone, which is used up
Double3 TakePlace(const Double3& place, Double3& once) {
    if (IsZero(once)) return place;
    const Double3 taken = once;
    once = {};
    return taken;
}

Float3 Normalize(Float3 v) {
    const auto getLength = [&] { return nn::util::math::sqrt(fma(v.x, v.x, fma(v.y, v.y, v.z * v.z))); };
    f32 length = getLength();
    if (length <= kShortestLength) return {};
    if (length == __builtin_inff()) {
        v = {v.x * kShrink, v.y * kShrink, v.z * kShrink};
        length = getLength();
    }
    const f32 inverse = 1.0f / length;
    return {inverse * v.x, inverse * v.y, inverse * v.z};
}

Float3 Cross(const Float3& a, const Float3& b) {
    return {fma(a.y, b.z, -(a.z * b.y)), fma(a.z, b.x, -(a.x * b.z)), fma(a.x, b.y, -(a.y * b.x))};
}

/// The view, kept when the eye is the target. Each product but the first is rounded with its sum, as the game inlines it: a view of other
/// roundings moves every vertex of the picture
void LookAt(MatrixRowMajor4x3f* pView, const Double3& eye, const Double3& at, const Float3& up) {
    if (eye.x == at.x && eye.y == at.y && eye.z == at.z) return;
    const Float3 z = Normalize(ToFloat({eye.x - at.x, eye.y - at.y, eye.z - at.z}));
    const Float3 side = Cross(up, z);
    const Float3 reversed = Normalize({side.z, side.y, side.x});   // (its length is summed from x)
    const Float3 x = {reversed.z, reversed.y, reversed.x};
    const Float3 y = Cross(z, x);
    const f64 right = fma(eye.x, f64{x.x}, fma(eye.y, f64{x.y}, eye.z * f64{x.z}));
    const f64 top = fma(eye.z, f64{y.z}, fma(eye.y, f64{y.y}, eye.x * f64{y.x}));
    const f64 back = fma(eye.x, f64{z.x}, fma(eye.y, f64{z.y}, eye.z * f64{z.z}));
    *pView = {{{x.x, x.y, x.z, -static_cast<f32>(right)}, {y.x, y.y, y.z, -static_cast<f32>(top)}, {z.x, z.y, z.z, -static_cast<f32>(back)}}};
}

void UpdateMatrix(sead::LookAtCameraRoot& camera) {
    if (camera.IsLookAtUpdate()) {
        LookAt(&camera.viewMatrix, camera.eyeDouble, camera.atDouble, camera.up);
    } else {
        camera.DoUpdateMatrix(&camera.viewMatrix);
    }
}

Float4 Normalize(Float4 q) {
    const auto getLength = [&] { return nn::util::math::sqrt(fma(q.x, q.x, fma(q.y, q.y, fma(q.z, q.z, q.w * q.w)))); };
    f32 length = getLength();
    if (length <= kShortestLength) return q;
    if (length == __builtin_inff()) {
        q = {q.x * kShrink, q.y * kShrink, q.z * kShrink, q.w * kShrink};
        length = getLength();
    }
    const f32 inverse = 1.0f / length;
    return {inverse * q.x, inverse * q.y, inverse * q.z, inverse * q.w};
}

/// The rows of the rotation (each product rounded, unlike MatrixRowMajor4x3f::FromQuaternion)
void SetRotation(Float3 (&rows)[3], const Float4& q) {
    const f32 x2 = q.x + q.x, y2 = q.y + q.y, w2 = q.w + q.w;
    const f32 xx = -(q.x * x2), yy = -(q.y * y2);
    const f32 oneLessZz = fma(q.z * q.z, -2.0f, 1.0f);
    const f32 xy = x2 * q.y, xz = x2 * q.z, yz = y2 * q.z;
    const f32 wx = q.x * w2, wy = q.y * w2, wz = w2 * q.z;
    rows[0] = {oneLessZz + yy, xy - wz, xz + wy};
    rows[1] = {xy + wz, xx + oneLessZz, yz - wx};
    rows[2] = {xz - wy, yz + wx, yy + (1.0f + xx)};
}

/// The cameras as they were first handed over in a freeze: one eases towards Link by a share a frame, and the eye still moved 0.017 in the
/// 1700 frames after one
class HeldCameras {
public:
    void Hold(sead::LookAtCameraRoot& camera) {
        const host::ScopedLock lock(m_Mutex);
        const bool isFrozen = ounce::GetWorldFreeze().IsFrozen();
        if (isFrozen != m_WasFrozen) std::ranges::fill(m_Cameras, Held{}), m_WasFrozen = isFrozen;
        if (!isFrozen) return;
        Held* pHeld = std::ranges::find(m_Cameras, &camera, &Held::pCamera);
        if (pHeld != std::end(m_Cameras)) {
            camera = pHeld->camera;
        } else if (pHeld = std::ranges::find(m_Cameras, nullptr, &Held::pCamera); pHeld != std::end(m_Cameras)) {
            *pHeld = {&camera, camera};
        }
    }

private:
    struct Held {
        const sead::LookAtCameraRoot* pCamera = nullptr;
        sead::LookAtCameraRoot camera;
    };

    host::Mutex m_Mutex;
    Held m_Cameras[8]{};
    bool m_WasFrozen = false;
};
constinit HeldCameras s_HeldCameras;

/// The view that the camera's layers draw: the last one's (0: it has none; -1: that is no 3D layer)
s32 GetView(const gsys::NamedCamera& camera) {
    s32 view = 0;
    const sead::ListNode* const pHead = &camera.users;
    for (const sead::ListNode* pNode = pHead->next; pNode != pHead; pNode = pNode->next) {
        const s32 layer = gsys::NamedCameraUser::Of(*pNode).GetLayer();
        if (layer == gsys::NamedCameraUser::NoLayer) continue;
        const agl::lyr::Layer* pLayer = agl::lyr::FindLayer3D(layer);
        view = pLayer != nullptr ? pLayer->view : -1;
    }
    return view;
}

template <typename T>
T& At(T* pItems, u32 count, s32 index) { return pItems[static_cast<u32>(index) < count ? index : 0]; }

}  // namespace

void CameraComponent::Shift::AddTo(Double3& place) const {
    if (IsZero(amount)) return;
    place = {shift.x + place.x, shift.y + place.y, shift.z + place.z};
}

/// The parameter, its count taken and given back as the game's handle does
const component::GameCameraParam* CameraComponent::TakeParam() const {
    if (pParam == nullptr || pParam->pParam == nullptr) return nullptr;
    if (agl::utl::CastParameterObject(pParam->pParam, component::GameCameraParam::GetType()) == nullptr) return nullptr;
    auto* pResource = reinterpret_cast<gsys::GameBancParamResource*>(pParam);
    nn::os::AtomicRef<u32>(pResource->refCount).fetch_add(1, nn::os::MemoryOrder_Relaxed);
    const component::GameCameraParam* pTaken = pParam->pParam;
    gsys::ReleaseStageResource(pResource, gsys::s_pReleaseQueue);
    return pTaken;
}

void CameraComponent::PrepareMainView() {
    constexpr f32 kDegreesPerRadian = 57.2957763671875f;

    const s32 view = GetView(*pCamera);
    gsys::RmCascadeOwner& cascades = *gsys::s_pEnvPlayer->pScene->pCascades;
    gsys::RmCascadeRecord& cascade = At(cascades.pRecords, cascades.count, view);
    cascade.eye = eye;
    cascade.at = at;
    cascade.fovyChange = nn::util::math::abs(fovy - cascade.fovy) * kDegreesPerRadian;
    cascade.fovy = fovy;
    const f32 narrowing = cascade.unzoomedFovy / fovy - 1.0f;
    cascade.narrowing = narrowing < 0.0f ? 0.0f : narrowing;

    MatrixRowMajor4x3f matrix = sead::Frustum::kIdentity43;
    LookAt(&matrix, {eye.x, eye.y, eye.z}, {at.x, at.y, at.z}, {0.0f, 1.0f, 0.0f});
    const agl::DepthBufferEx& depth = *cascade.pDepth;
    if (depth.TestCamera(depth.CompareCamera(matrix, fovy), gsys::s_pFrameTimer->stepRatio) != agl::DepthBufferEx::CameraChange::None) {
        cascade.flags7338 = cascade.flags7338 | gsys::RmCascadeRecordFlag7338::Cut;
    }

    if (!NN_UTIL_HAS_ANY(flags, CameraFlag::KeepsNear)) {
        const bool isCut = NN_UTIL_HAS_ANY(cascade.flags7338, gsys::RmCascadeRecordFlag7338::Cut);
        nearZ = isCut ? TakeParam()->DefaultNear() : wantedNear > cascade.wantedNear ? wantedNear : cascade.wantedNear;
    }

    const gsys::RmModelScene& scene = **gsys::s_pRmRoot->ppMainScene;
    const agl::lyr::Layer& layer = *At(scene.pViewRecords, scene.viewRecordCount, view).pCameraHolder;
    if (layer.GetUsedAttachment() != nullptr) layer.pAttachment->nearZ = nearZ;
}

void CameraComponent::PlaceView(MatrixRowMajor4x3f* pView) {
    auto& camera = *reinterpret_cast<sead::LookAtCameraRoot*>(const_cast<sead::LookAtCamera*>(pCamera->pCamera));
    Double3 from = TakePlace(eyeDouble, eyeOnce);
    eyeShift.AddTo(from);
    Double3 to = TakePlace(atDouble, atOnce);
    atShift.AddTo(to);
    Float3 top = up;
    if (!IsZero(upShift)) top = {upShift.x + top.x, upShift.y + top.y, upShift.z + top.z};

    camera.eyeDouble = from;
    camera.atDouble = to;
    camera.eye = ToFloat(from);
    camera.at = ToFloat(to);
    camera.up = Normalize(top);
    UpdateMatrix(camera);
    s_HeldCameras.Hold(camera);
    *pView = camera.viewMatrix;
}

void CameraComponent::PlaceActor(const MatrixRowMajor4x3f& view) const {
    constexpr f32 kBefore = 0.01f;   // (the actor is that much before the eye)
    const auto& m = view.m;
    const f32 depth = m[2][3] + kBefore;
    const MatrixRowMajor4x3f inverse = {{{m[0][0], m[1][0], m[2][0], 0.0f}, {m[0][1], m[1][1], m[2][1], 0.0f}, {m[0][2], m[1][2], m[2][2], 0.0f}}};
    const auto getPlace = [&](s32 axis) { return -fma(depth, m[2][axis], fma(m[1][3], m[1][axis], m[0][3] * m[0][axis])); };
    pActor->position = {getPlace(0), getPlace(1), getPlace(2)};
    SetRotation(pActor->rotation, Normalize(inverse.ToQuaternion()));
    pActor->OnPlaced(false);
}

void CameraComponent::SetLens() const {
    auto& projection = *static_cast<sead::PerspectiveProjection*>(const_cast<sead::Projection*>(pCamera->pProjection));
    projection.SetLens(nearZ, farZ, ounce::GetCameraFovy(fovy), ounce::GetCameraRatio(aspect), offset);
}

void CameraComponent::PlaceListener() const {
    if (pActor == nullptr || pActor->pModelHolder == nullptr || pActor->pModelHolder->pListenerHolder == nullptr) return;
    ListenerPlace place = {sead::Frustum::kIdentity43, {0.0f, 0.0f, 1.0f}, fovy};
    if (pCamera->pCamera != nullptr) place.view = pCamera->pCamera->getViewMatrix();
    const gsys::RmScene* const pScene = gsys::s_pEnvPlayer->pScene;
    if (pScene != nullptr && pScene->pB78 != nullptr) place.focus = pScene->pB78->pViews[0].focusPoint;
    PlaceActorListener(*pActor->pModelHolder->pListenerHolder->pListener, place);
}

void CameraComponent::HandOver() {
    const gsys::CameraManager& manager = *gsys::s_pCameraManager;
    if (const gsys::NamedCamera* const pMain = gsys::FindNamedCamera(manager, s_pActorFadeGameState->mainCameraName);
        pMain != nullptr && pMain == pCamera) {
        PrepareMainView();
    }
    if (const f32 defaultFar = TakeParam()->DefaultFar(); defaultFar > wantedFar) farZ = defaultFar;

    MatrixRowMajor4x3f view;
    nn::os::LockMutex(&manager.viewMutex);
    PlaceView(&view);
    if (!TakeParam()->IsOutsourceApplyMtxToActor()) PlaceActor(view);
    SetLens();
    nn::os::UnlockMutex(&manager.viewMutex);
    PlaceListener();
}

}  // namespace game
