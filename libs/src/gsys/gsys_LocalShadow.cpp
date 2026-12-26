#include "gsys/gsys_LocalShadow.h"

#include "gsys/gsys_ModelGroup.h"
#include "agl/agl_OcclusionDepth.h"
#include "nn/util/util_Math.h"

#include <cfloat>

#include "nn/util/util_Matrix.h"
#include "nn/util/util_Vector.h"

namespace gsys {

namespace {

/// The texture bias of the shadow matrix by the global depth mode: depth -1..1 (mode 0) or 0..1 (mode 1) to the
/// map's 0..1 with y flipped; the identity for the others.
constexpr nn::util::MatrixRowMajor4x4f kBiasDepthMode0 = {{
    {0.5f, 0.0f, 0.0f, 0.5f}, {0.0f, -0.5f, 0.0f, 0.5f}, {0.0f, 0.0f, 0.5f, 0.5f}, {0.0f, 0.0f, 0.0f, 1.0f}}};
constexpr nn::util::MatrixRowMajor4x4f kBiasDepthMode1 = {{
    {0.5f, 0.0f, 0.0f, 0.5f}, {0.0f, -0.5f, 0.0f, 0.5f}, {0.0f, 0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 0.0f, 1.0f}}};
constexpr nn::util::MatrixRowMajor4x4f kBiasIdentity = {{
    {1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 0.0f, 1.0f}}};

/// The up vector is z unless the direction is (nearly) along z: then y.
constexpr f32 kUpParallelLimit = 0.01f;

/// The box's corner k (bit 0: x max, bit 1: y max, bit 2: z max)
nn::util::Float3 BoxCorner(const sead::BoundBox3f& box, s32 k) {
    return {(k & 1) != 0 ? box.max.x : box.min.x, (k & 2) != 0 ? box.max.y : box.min.y,
            (k & 4) != 0 ? box.max.z : box.min.z};
}

}  // namespace

void LightCamera::UpdateMatrix() {
    nn::util::MatrixLookAtRightHanded(&view, eyeD, atD, up);
}

bool LocalShadowLight::UpdateBox() {
    const sead::BoundBox3f& bounds = casterBounds;
    if (bounds.min.x > bounds.max.x || bounds.min.y > bounds.max.y || bounds.min.z > bounds.max.z) return false;
    if (bounds.min.x == bounds.max.x || bounds.min.y == bounds.max.y || bounds.min.z == bounds.max.z) return false;
    if ((flags & (LocalLightFlag::kNoBox4 | LocalLightFlag::kNoBox9)) != 0) return false;
    if ((flags & LocalLightFlag::kEnabled) == 0) return false;
    flags |= LocalLightFlag::kBoxUpdated;

    const nn::util::Float3 center = {(bounds.max.x + bounds.min.x) * 0.5f, (bounds.max.y + bounds.min.y) * 0.5f,
                                     (bounds.max.z + bounds.min.z) * 0.5f};
    const nn::util::Float3 half = {((bounds.max.x - bounds.min.x) + boxPad.x) * 0.5f,
                                   ((bounds.max.y - bounds.min.y) + boxPad.y) * 0.5f,
                                   ((bounds.max.z - bounds.min.z) + boxPad.z) * 0.5f};
    box.min = {center.x - half.x, center.y - half.y, center.z - half.z};
    box.max = {half.x + center.x, half.y + center.y, half.z + center.z};
    if ((flags & LocalLightFlag::kBox14) != 0) flags |= LocalLightFlag::kBox15;
        return true;
}

void LocalShadowLight::UpdateCamera(sead::DepthMode globalDepthMode, const nn::util::MatrixRowMajor4x3f& fallbackInverse) {
    // The eye at the box's centre (the corners' mean), looking along the direction
    cameraBox = box;
    nn::util::Float3 eye = {0.0f, 0.0f, 0.0f};
    for (s32 k = 0; k < 8; k++) {
        const nn::util::Float3 corner = BoxCorner(cameraBox, k);
        eye.x += corner.x, eye.y += corner.y, eye.z += corner.z;
    }
    eye = {eye.x * 0.125f, eye.y * 0.125f, eye.z * 0.125f};
    camera.eye = eye;
    camera.eyeD = {eye.x, eye.y, eye.z};
    camera.at = {eye.x + direction.x, eye.y + direction.y, eye.z + direction.z};
    camera.atD = {camera.at.x, camera.at.y, camera.at.z};
    // (direction x z: any component past the limit and z is up)
    const nn::util::Float3 across = {direction.y - direction.z * 0.0f, direction.z * 0.0f - direction.x,
                                     direction.x * 0.0f - direction.y * 0.0f};
    const bool upZ = nn::util::math::fabs(across.x) > kUpParallelLimit || nn::util::math::fabs(across.y) > kUpParallelLimit ||
                     nn::util::math::fabs(across.z) > kUpParallelLimit;
    camera.up = upZ ? nn::util::Float3{0.0f, 0.0f, 1.0f} : nn::util::Float3{0.0f, 1.0f, 0.0f};
    camera.UpdateMatrix();

    // The box's view-space bounds; the projection on them, its depth at least minDepth
    const nn::util::MatrixRowMajor4x3f& view = camera.view;
    sead::BoundBox3f bounds;
    bounds.SetUndef();
    for (s32 k = 0; k < 8; k++) {
        nn::util::Float3 p = nn::util::VectorTransform(BoxCorner(cameraBox, k), view);
        if (p.x > bounds.max.x) bounds.max.x = p.x;
        if (p.y > bounds.max.y) bounds.max.y = p.y;
        if (p.z > bounds.max.z) bounds.max.z = p.z;
        if (p.x < bounds.min.x) bounds.min.x = p.x;
        if (p.y < bounds.min.y) bounds.min.y = p.y;
        if (p.z < bounds.min.z) bounds.min.z = p.z;
    }
    const f32 extent = bounds.max.z - bounds.min.z;
    const f32 farZ = (extent < minDepth ? minDepth - extent : 0.0f) + bounds.max.z;
    projection.Set(bounds.min.z, farZ, bounds.max.y, bounds.min.y, bounds.min.x, bounds.max.x);
    const nn::util::MatrixRowMajor4x4f& proj = projection.GetProjectionMatrix(globalDepthMode);

    // The shadow matrix: the texture bias x P x V
    const nn::util::MatrixRowMajor4x4f& bias =
        globalDepthMode == sead::DepthMode::kMinusOneToOne ? kBiasDepthMode0
        : globalDepthMode == sead::DepthMode::kZeroToOne   ? kBiasDepthMode1
                                                           : kBiasIdentity;
    const nn::util::MatrixRowMajor4x4f projView = nn::util::MatrixMultiply(proj, view);
    shadowMatrix = nn::util::MatrixMultiply(bias, projView);

    // The box matrix: V's inverse on the projection's volume (2 right x 2 top x (far - near), its near face at the
    // eye's near distance)
    nn::util::MatrixRowMajor4x3f inverse = fallbackInverse;
    nn::util::MatrixInverse(&inverse, view);
    const f32 depth = nn::util::math::fabs(projection.GetFar() - projection.GetNear());
    const f32 nearZ = projection.GetNear();
    const f32 centerZ = (nn::util::math::fabs(nearZ) * -2.0f + depth) * -0.5f;
    const nn::util::MatrixRowMajor4x3f volume = {{
        {nn::util::math::fabs(projection.GetRight() + projection.GetRight()), 0.0f, 0.0f, 0.0f},
        {0.0f, nn::util::math::fabs(projection.GetTop() + projection.GetTop()), 0.0f, 0.0f},
        {0.0f, 0.0f, depth, centerZ},
    }};
    boxMatrix = nn::util::MatrixMultiply(inverse, volume);

    // The box matrix's unit cube, world bounds
    boxWorld.SetUndef();
    for (s32 k = 0; k < 8; k++) {
        const nn::util::Float3 corner = {(k & 1) != 0 ? 0.5f : -0.5f, (k & 2) != 0 ? 0.5f : -0.5f,
                                         (k & 4) != 0 ? 0.5f : -0.5f};
        const nn::util::Float3 p = nn::util::VectorTransform(corner, boxMatrix);
        if (boxWorld.min.x > p.x) boxWorld.min.x = p.x;
        if (boxWorld.min.y > p.y) boxWorld.min.y = p.y;
        if (boxWorld.min.z > p.z) boxWorld.min.z = p.z;
        if (boxWorld.max.x < p.x) boxWorld.max.x = p.x;
        if (boxWorld.max.y < p.y) boxWorld.max.y = p.y;
        if (boxWorld.max.z < p.z) boxWorld.max.z = p.z;
    }
}

namespace {

constexpr f32 kFlatExtent = 1e-5f;      // a caster box flatter than this in y ...
constexpr f32 kFlatPad = 0.1f;          // ... gets this on its y max
constexpr f32 kDungeonBiasX = 0.01f;    // the dungeon's D leans this way in x
constexpr f32 kTypeFourFadeScale = 0.025f;
constexpr f32 kLowBlend = 0.3f;
constexpr f32 kLowBlendSlope = -3.3333333f;
constexpr f32 kHighBlendSlope = 1.4285715f;
constexpr f32 kHighBlendOffset = -0.42857146f;
constexpr f32 kBoxHeightScale = 0.8333333f;
constexpr f32 kBoxHeightSlope = 4.9f;

/// 1 - t clamped to 0..1 (1 for t < 0)
f32 FadeRamp(f32 t) {
    if (t < 0.0f) return 1.0f;
    return 1.0f - (t > 1.0f ? 1.0f : t);
}

f32 Clamp01(f32 v) {
    if (v < 0.0f) return 0.0f;
    return v > 1.0f ? 1.0f : v;
}

/// The xz distance of two points
f32 DistanceXZ(const nn::util::Float3& a, f32 bx, f32 bz) {
    const f32 dx = a.x - bx, dz = a.z - bz;
    return nn::util::math::sqrt(dz * dz + dx * dx);
}

/// The distance fade from the fade range: 0 past the end, the ramp between start and end, else unchanged
void ApplyFadeRange(f32* pFade, f32 distance, f32 start, f32 end) {
    if (distance > end) *pFade = 0.0f;
    else if (distance > start) *pFade = FadeRamp((distance - start) / (end - start));
}

}  // namespace

void LocalShadowLight::ResetCasterBounds() {
    casterBounds.SetUndef();
}

void LocalShadowLight::AddCasterBounds(const CasterModelBounds& model) {
    sead::BoundBox3f modelBox = {};
    if (model.shapeCount != 0) modelBox = model.aabb;
    const f32 radius = model.sphereRadius;
    const f32 diameter = radius + radius;
    const f32 center[3] = {model.sphereCenter.x, model.sphereCenter.y, model.sphereCenter.z};
    const f32 boxMin[3] = {modelBox.min.x, modelBox.min.y, modelBox.min.z};
    const f32 boxMax[3] = {modelBox.max.x, modelBox.max.y, modelBox.max.z};
    f32 lo[3], hi[3];
    for (s32 i = 0; i < 3; i++) {
        const bool useSphere = boxMax[i] - boxMin[i] > diameter;
        lo[i] = useSphere ? center[i] - radius : boxMin[i];
        hi[i] = useSphere ? center[i] + radius : boxMax[i];
    }
    const f32 flatPad = nn::util::math::fabs(hi[1] - lo[1]) < kFlatExtent ? kFlatPad : 0.0f;
    hi[1] = flatPad + hi[1];
    if (casterBounds.min.x > lo[0]) casterBounds.min.x = lo[0];
    if (casterBounds.min.y > lo[1]) casterBounds.min.y = lo[1];
    if (casterBounds.min.z > lo[2]) casterBounds.min.z = lo[2];
    if (casterBounds.max.x < hi[0]) casterBounds.max.x = hi[0];
    if (casterBounds.max.y < hi[1]) casterBounds.max.y = hi[1];
    if (casterBounds.max.z < hi[2]) casterBounds.max.z = hi[2];
}

void LocalShadowLight::AddCasterBounds(const ModelGroup& group) {
    group.ForEachHead([&](ModelUnit& unit) {
        if (unit.NeedsShapeSpheres()) unit.UpdateShapeSpheres();
        CasterModelBounds model;
        model.shapeCount = unit.shapeIndexCount;
        model.aabb.SetUndef();
        if (model.shapeCount != 0) unit.GetBounds(&model.aabb, 0);
        model.sphereCenter = {unit.pSphere[0], unit.pSphere[1], unit.pSphere[2]};
        model.sphereRadius = unit.pSphere[3];
        AddCasterBounds(model);
    });
}

void LocalShadowLight::SetCameraFrustumBounds(const LocalShadowCameraRecord& camera) {
    CalcCameraFrustumBounds(&casterBounds, camera, camera.nearZ, 30.0f, camera.fovy, camera.aspect);
}

void LocalShadowLight::UpdateSources(const LocalShadowManager& manager, const LocalShadowSourceFrame& frame) {
    // The camera's position, negated (R^T t of its view)
    const auto& m = frame.cameraView.m;
    const nn::util::Float3 negEye = {m[0][3] * m[0][0] + m[1][3] * m[1][0] + m[2][3] * m[2][0],
                                     m[0][1] * m[0][3] + m[1][1] * m[1][3] + m[2][1] * m[2][3],
                                     m[0][2] * m[0][3] + m[1][2] * m[1][3] + m[2][2] * m[2][3]};
    const f32 centerX = (casterBounds.max.x + casterBounds.min.x) * 0.5f;
    const f32 centerZ = (casterBounds.max.z + casterBounds.min.z) * 0.5f;
    const bool isOverridden = manager.overridesOn == 1;

    // The distance fade
    distanceFade = 1.0f;
    const bool fadeType = type == 1 || type == 6 || type == 7 || type == 10;
    if (fadeType || type == 4 || (flags & LocalLightFlag::kForceDistanceFade) != 0) {
        f32 start = frame.npcFadeStart, end = frame.npcFadeEnd;
        if (type == 4) {
            // (the fade range grows toward 150 .. 200 with the box's largest extent)
            const f32 ex = box.max.x - box.min.x, ey = box.max.y - box.min.y, ez = box.max.z - box.min.z;
            const f32 extent = ex > ey ? (ex > ez ? ex : ez) : (ey > ez ? ey : ez);
            const f32 scale = extent * kTypeFourFadeScale;
            start = (150.0f - frame.npcFadeStart) * scale + frame.npcFadeStart;
            end = (200.0f - frame.npcFadeEnd) * scale + frame.npcFadeEnd;
        }
        if ((flags & LocalLightFlag::kForceDistanceFade) != 0) start = distanceFadeStart, end = distanceFadeEnd;
        if (((manager.overridesOn & manager.overridesFadeDistance) & 1) != 0) {
            start = manager.overrideFadeStart, end = manager.overrideFadeEnd;
        }
        ApplyFadeRange(&distanceFade, DistanceXZ(frame.focusPosition, centerX, centerZ), start, end);
    }
    if (frame.modeAtStart == LocalManagerMode::kOutside && type == 2) {
        ApplyFadeRange(&distanceFade, DistanceXZ(frame.focusPosition, centerX, centerZ),
                       frame.npcFadeStart + frame.npcFadeStart, frame.npcFadeEnd + frame.npcFadeEnd);
    }

    // D: the sun's; in dungeons down (leaning along the actor's local z); or -(the actor's local y)
    nn::util::Float3 dir = manager.pSunState->direction;
    bool localY;
    if (manager.mode == LocalManagerMode::kDungeon && type != 0xd) {
        nn::util::Float3 down = {kDungeonBiasX, -1.0f, 0.0f};
        if (static_cast<u32>(type) <= 3) {
            const f32 c = frame.zDirEfficiencyInDungeon;
            down = {kDungeonBiasX - c * actorRotation[0].z, -1.0f - c * actorRotation[1].z, -(actorRotation[2].z * c)};
        }
        nn::util::VectorNormalize(&dir, down);
        localY = true;
    } else {
        localY = frame.modeAtStart == LocalManagerMode::kOutside && manager.dungeonAoRatio > 0.0f;
    }
    if (localY && (flags & LocalLightFlag::kDirLocalY) != 0) {
        nn::util::Float3 up;
        nn::util::VectorNormalize(&up, {actorRotation[0].y, actorRotation[1].y, actorRotation[2].y});
        dir = {-up.x, -up.y, -up.z};
    }

    // The blend intensity, and D blended with it (the override's toward +y, the dungeons' toward -y)
    const f32 blend = manager.dungeonAoRatio;
    if (frame.modeAtStart != LocalManagerMode::kOutside || ((flags & LocalLightFlag::kBox14) == 0 && !(blend > 0.0f))) {
        blendIntensity = 1.0f;
    } else {
        nn::util::Float3 blended = dir;
        if (isOverridden && (manager.overridesAo & 1) != 0 && (flags & LocalLightFlag::kTakesOverrides) != 0) {
            if (manager.downwardLight == 1) {
                blendIntensity = 1.0f;
                blended = {-0.0f, -1.0f, -0.0f};
            } else {
                const f32 a = manager.overrideAoModeRate;
                const f32 b = 1.0f - a;
                blendIntensity = a;
                nn::util::VectorNormalize(&blended, {b * dir.x + a * 0.0f, b * dir.y + a, b * dir.z + a * 0.0f});
            }
        } else if (blend > 0.0f) {
            f32 intensity;
            if (type == 0xb) {
                intensity = 1.0f - blend;
            } else {
                if (blend > 0.5f) {
                    const f32 t = blend * 2.0f - 1.0f;
                    blended = {dir.x - t * dir.x, t * (-1.0f - dir.y) + dir.y, dir.z - t * dir.z};
                }
                if (blend < kLowBlend) {
                    const f32 sun = Clamp01(manager.pSunState->intensity);
                    intensity = blend * kLowBlendSlope * sun + sun;
                } else {
                    intensity = blend * kHighBlendSlope + kHighBlendOffset;
                }
            }
            blendIntensity = intensity;
            if ((flags & LocalLightFlag::kBox14) == 0 && blend < kLowBlend) blendIntensity = 0.0f;
        } else {
            const f32 sun = manager.pSunState->intensity;
            blendIntensity = sun < 0.0f ? 0.0f : sun > 1.0f ? 1.0f : sun;
        }
        if ((flags & (LocalLightFlag::kDirSet | LocalLightFlag::kDirBelow | LocalLightFlag::kDirLocalY)) == 0) {
            dir = blended;
        }
    }

    // The overrides
    if (isOverridden && (manager.overridesDirection & 1) != 0 && (flags & LocalLightFlag::kTakesOverrides) != 0) {
        dir = manager.overrideDirection;
    }
    if ((flags & LocalLightFlag::kDirSet) != 0) dir = directionSet;
    else if ((flags & LocalLightFlag::kDirBelow) != 0) dir = {-0.0f, -1.0f, -0.0f};
    direction = dir;

    // The AO fade above the camera (in dungeons): by the light's direction toward the camera, or the box's height
    // over it
    if ((flags & LocalLightFlag::kAoFadeAboveCamera) != 0 && manager.mode == LocalManagerMode::kDungeon) {
        f32 fade;
        if ((flags & LocalLightFlag::kDirLocalY) != 0) {
            nn::util::Float3 toLight;
            nn::util::VectorNormalize(&toLight, {spherePosition.x + negEye.x, spherePosition.y + negEye.y,
                                                 spherePosition.z + negEye.z});
            fade = Clamp01((toLight.x * dir.x + toLight.y * dir.y + toLight.z * dir.z) * 5.0f + 1.0f);
        } else if ((flags & LocalLightFlag::kDirBelow) != 0) {
            nn::util::Float3 toLight;
            nn::util::VectorNormalize(&toLight, {length * -0.0f + (negEye.x + spherePosition.x),
                                                 (negEye.y - length) + spherePosition.y,
                                                 length * -0.0f + (negEye.z + spherePosition.z)});
            fade = Clamp01((toLight.x * dir.x + toLight.y * dir.y + toLight.z * dir.z) * 5.0f + 1.0f);
        } else {
            f32 height = nn::util::math::fmin((box.max.y - box.min.y) * kBoxHeightScale, 1.0f);
            height = height * height;
            fade = FadeRamp((box.min.y + negEye.y) / (height * kBoxHeightSlope + kFlatPad));
        }
        distanceFade = fade * distanceFade;
    }

    // The min depth: the box's height and more with kDirBelow
    if ((flags & LocalLightFlag::kDirBelow) != 0) {
        minDepth = ((length + kFlatPad) + box.max.y) - box.min.y;
    } else if (manager.mode == LocalManagerMode::kDungeon && (flags & LocalLightFlag::kLengthInDungeon) != 0) {
        minDepth = lengthInDungeon;
    } else {
        minDepth = length;
    }
}

// ---- the pass ----------------------------------------------------------------------------------------------------

namespace {

constexpr u16 kTargetKindFullHeight = 3;
constexpr u32 kPassBarrierBits = 0x92;
constexpr u32 kPassBarrierBitsExtended = 0x192;   // with GetGraphicsSystemFlags() bit 1

}  // namespace

LocalShadowFrameRect CalcLocalShadowFrameRect(const LocalShadowTargetWords& target) {
    const u32 shift = target.mipShift & 31u;
    const u32 mipWidth = static_cast<u32>(target.width) >> shift;
    const u32 mipHeight = static_cast<u32>(target.height) >> shift;
    const u32 width = mipWidth > 1 ? mipWidth : 1;
    const u32 minHeight = target.kind == kTargetKindFullHeight ? target.height : 1u;
    const u32 height = minHeight > mipHeight ? minHeight : mipHeight;
    LocalShadowFrameRect rect;
    rect.virtualWidth = static_cast<f32>(width);
    rect.virtualHeight = static_cast<f32>(height);
    rect.viewport = {0.0f, 0.0f, rect.virtualWidth, rect.virtualHeight};
    return rect;
}

LocalShadowEndRect CalcLocalShadowEndRect(const LocalShadowFrameRect& rect, sead::DeviceRotation rotation) {
    const f32 width = rect.virtualWidth, height = rect.virtualHeight;
    // The device rectangle (x and y swapped for rotations 1 and 2; empty past 5)
    const u32 r = static_cast<u32>(rotation);
    f32 x0 = FLT_MAX, y0 = FLT_MAX, x1 = -FLT_MAX, y1 = -FLT_MAX;
    if (r == 1 || r == 2) {
        x0 = height > 0.0f ? 0.0f : height, x1 = height > 0.0f ? height : 0.0f;
        y0 = width > 0.0f ? 0.0f : width, y1 = width > 0.0f ? width : 0.0f;
    } else if (r <= 5) {
        x0 = width > 0.0f ? 0.0f : width, x1 = width > 0.0f ? width : 0.0f;
        y0 = height > 0.0f ? 0.0f : height, y1 = height > 0.0f ? height : 0.0f;
    }
    // Its origin by the rotation (mirrored along the flipped axes)
    f32 originY, originX;
    switch (rotation) {
    case sead::DeviceRotation::kRot90: originY = height - x1, originX = y0; break;
    case sead::DeviceRotation::kRot270: originX = width - y1, originY = x0; break;
    case sead::DeviceRotation::kRot180: originX = width - x1, originY = height - y1; break;
    case sead::DeviceRotation::kFlipX: originX = width - x1, originY = y0; break;
    case sead::DeviceRotation::kFlipY: originY = height - y1, originX = x0; break;
    default: originY = y0, originX = x0; break;
    }
    const bool swapped = r == 1 || r == 2;
    const f32 extentY = swapped ? x1 - x0 : y1 - y0;
    const f32 extentX = swapped ? y1 - y0 : x1 - x0;
    // Into the viewport (y from its top)
    const nn::util::Float4& vp = rect.viewport;
    const f32 vpWidth = vp.z - vp.x, vpHeight = vp.w - vp.y;
    const f32 left = vpWidth * originX / width + vp.x;
    const f32 bottom = (vp.w - vp.y * 2.0f) - vpHeight * originY / height;
    const f32 right = left + vpWidth * extentX / width;
    const f32 top = bottom - vpHeight * extentY / height;
    LocalShadowEndRect out;
    out.x = static_cast<s32>(left);
    out.y = static_cast<s32>(top);
    const f32 pixelWidth = right - static_cast<f32>(out.x), pixelHeight = bottom - static_cast<f32>(out.y);
    out.width = pixelWidth > 0.0f ? static_cast<u32>(pixelWidth) : 0u;   // (a negative extent is empty)
    out.height = pixelHeight > 0.0f ? static_cast<u32>(pixelHeight) : 0u;
    return out;
}

/// The pass view's texture table slot the casters' views take (meaning U)
constexpr s32 kPassViewTexture = 25;

void LocalShadowManager::DrawShadows(agl::JobHolder* pHolder, const LocalShadowEntryInputs& in) {
    if (!in.rendererPresent || in.rendererState != 1) return;
    if (NN_UTIL_HAS_ANY(flags, LocalManagerFlag::kOff)) return;

    // The casters' views take the pass view's word and their system texture tables
    for (u32 i = 0; i < passListCount; i++) {
        RmViewRecord* pView = pPassList[i].pView;
        pView->SetTexture(kPassViewTexture, in.pView->pTextures[kPassViewTexture]);
        WritePassSystemTextureTable(pView, 0);
    }

    nn::os::LockMutex(&mutex);
    LocalShadowTargets targets;
    const LocalShadowTargetWords target = SetupLocalShadowTargets(&targets, in);
    const LocalShadowFrameRect rect = CalcLocalShadowFrameRect(target);
    SetupLocalShadowFrameBuffer(&targets, in, rect);

    for (s32 i = 0; i < activeLightCount; i++) DrawLight(*ppActiveLights[i], pHolder, in, &targets);

    const LocalShadowEndRect end = CalcLocalShadowEndRect(rect, agl::s_ViewportMode);
    ShadowCommandBufferSetScissor(pHolder->commandBuffer, end.x, end.y, end.width, end.height);
    ShadowCommandBufferSetViewport(pHolder->commandBuffer, end.x, end.y, end.width, end.height);
    ShadowCommandBufferSetDepthRange(pHolder->commandBuffer, 0.0f, 1.0f);
    PushLocalShadowFrameBuffer(&targets, pHolder);
    SetLocalShadowRenderTargets(&targets, pHolder);
    if (IsLocalShadowVfxPending()) DrawLocalShadowVfx(&targets, pHolder, in, rect);
    PopLocalShadowFrameBuffer(&targets, pHolder);
    if ((in.callFlags & 1) != 0 && NN_UTIL_HAS_ANY(flags, LocalManagerFlag::kPostPass)) {
        DrawLocalShadowPostPass(*this, pHolder, &targets, in);
    }
    const u32 bits = (GetGraphicsSystemFlags() & 2) != 0 ? kPassBarrierBitsExtended : kPassBarrierBits;
    pHolder->commandBuffer.Barrier(bits);
    ReleaseLocalShadowTargets(&targets);
    nn::os::UnlockMutex(&mutex);
}

}  // namespace gsys
