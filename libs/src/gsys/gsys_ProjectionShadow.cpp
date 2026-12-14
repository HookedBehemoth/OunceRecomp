// The shadow module's projection shadows: their set-up, animation and matrices, the shadow mask's presets and the
// environment objects the module's parameters name.
#include <cstring>

#include "gsys/gsys_Foliage.h"
#include "gsys/gsys_SunShadow.h"
#include "nn/util/util_Math.h"
#include "nn/util/util_Memory.h"
#include "sead/sead_Vector.h"

namespace gsys {

namespace {

constexpr f32 kPi = 3.1415927f;
constexpr f32 kTwoPi = 6.2831855f;

/// A row of the bias matrix through the projector's matrix
nn::util::Float4 MultiplyRow(const f32 (&row)[4], const nn::util::MatrixRowMajor4x4f& matrix) {
    f32 result[4];
    for (int c = 0; c < 4; ++c) {
        result[c] = row[0] * matrix.m[0][c];
        for (int k = 1; k < 4; ++k) result[c] = nn::util::math::fma(matrix.m[k][c], row[k], result[c]);
    }
    return {result[0], result[1], result[2], result[3]};
}

/// One wrap of a scroll position into 0..1
f32 WrapScroll(f32 position) {
    if (position < 0.0f) position += 1.0f;
    if (position > 1.0f) position -= 1.0f;
    return position;
}

}  // namespace

ProjectionShadow::ProjectionShadow() : IParameterIO("aglprojsdw", 0) {
    sampler.Construct();
    pOwner = this;

    biasScale.init({1.0f, 1.0f}, "bias_scale", "テクスチャSRT Scale", &params);
    animTransVel.init({0.0f, 0.0f}, "anim_trans_vel", "スクロールアニメーション", &params);
    animSwingCycleX.init(0, "anim_swing_cyc_x", "揺れアニメーション周期X", &params);
    animSwingCycleY.init(0, "anim_swing_cyc_y", "揺れアニメーション周期Y", &params);
    animSwingAmplitude.init({0.0f, 0.0f}, "anim_swing_amp", "揺れアニメーション幅", &params);
    biasTrans.init({0.0f, 0.0f}, "bias_trans", "テクスチャSRT Trans", &params);
    animRotSpeed.init(0.0f, "anim_rot_speed", "回転アニメーション", &params);
    biasRotate.init(0.0f, "bias_rotate", "テクスチャSRT Rotate", &params);
    repeat.init(0, "repeat", "Repeat", &params);
    unk488 = 0;
    unk48C[0] = 0;
    unk48C[1] = 0;
    addObj(&params, "projection_shadow");

    sampler.SetWrap(repeat.ref() != 0 ? ShadowSamplerWrap::Repeat : ShadowSamplerWrap::NoRepeat);
    sampler.SetFilter(ShadowSamplerFilter::Value1, ShadowSamplerFilter::Value1, ShadowSamplerFilter::Value1);
    scroll = {0.0f, 0.0f};
    rotation = 0.0f;
    swing = {0.0f, 0.0f};
    swingAngle = {0.0f, 0.0f};
    UpdateBiasMatrix();
}

void ProjectionShadow::UpdateBiasMatrix() {
    // A turn about x, y and z; the picture is only turned about its centre (z). The zeros keep the engine's signs
    const f32 angle = biasRotate.ref() + rotation;
    constexpr f32 sinX = 0.0f, sinY = 0.0f, cosX = 1.0f, cosY = 1.0f;
    const f32 sinZ = nn::util::math::sin(angle);
    const f32 cosZ = nn::util::math::cos(angle);
    const f32 scaleX = 0.5f / biasScale.ref().x;
    const f32 scaleY = -0.5f / biasScale.ref().y;

    biasMatrix.m[0][0] = cosZ * cosY * scaleX;
    biasMatrix.m[0][1] = nn::util::math::fma(sinX * sinY, cosZ, -(cosX * sinZ)) * scaleY;
    biasMatrix.m[0][2] = nn::util::math::fma(cosX * cosZ, sinY, sinX * sinZ);
    biasMatrix.m[0][3] = biasTrans.ref().x + 0.5f + scroll.x + swing.x;

    biasMatrix.m[1][0] = sinZ * cosY * scaleX;
    biasMatrix.m[1][1] = nn::util::math::fma(sinX * sinY, sinZ, cosX * cosZ) * scaleY;
    biasMatrix.m[1][2] = nn::util::math::fma(cosX * sinZ, sinY, -(cosZ * sinX));
    biasMatrix.m[1][3] = biasTrans.ref().y + 0.5f + scroll.y + swing.y;

    biasMatrix.m[2][0] = -(sinY * scaleX);
    biasMatrix.m[2][1] = sinX * cosY * scaleY;
    biasMatrix.m[2][2] = cosX * cosY;
    biasMatrix.m[2][3] = 0.0f;
}

void ProjectionShadow::Animate(f32 frames) {
    scroll.x = WrapScroll(scroll.x) + frames * animTransVel.ref().x * (1.0f / 60.0f);
    scroll.y = WrapScroll(scroll.y) + frames * animTransVel.ref().y * (1.0f / 60.0f);

    f32 angle = rotation;
    if (angle > kPi) angle -= kTwoPi;
    if (angle < -kPi) angle += kTwoPi;
    rotation = angle + frames * animRotSpeed.ref() / 60.0f;

    if (animSwingCycleX.ref() >= 2) {
        swingAngle.x = frames * kTwoPi / static_cast<f32>(animSwingCycleX.ref()) + swingAngle.x;
        swing.x = animSwingAmplitude.ref().x * nn::util::math::cos(swingAngle.x);
    }
    if (animSwingCycleY.ref() >= 2) {
        swingAngle.y = frames * kTwoPi / static_cast<f32>(animSwingCycleY.ref()) + swingAngle.y;
        swing.y = animSwingAmplitude.ref().y * nn::util::math::sin(swingAngle.y);
    }
    UpdateBiasMatrix();
}

void ProjectionShadow::UpdateProjection() {
    const nn::util::MatrixRowMajor4x4f& projector = pProjector->viewProj;
    const nn::util::Float4 rowX = MultiplyRow(biasMatrix.m[0], projector);
    const nn::util::Float4 rowY = MultiplyRow(biasMatrix.m[1], projector);
    const nn::util::Float4 rowZ = MultiplyRow(biasMatrix.m[2], projector);
    const nn::util::Float4 rowW = {projector.m[3][0], projector.m[3][1], projector.m[3][2], projector.m[3][3]};
    uvRows[0] = rowX;
    uvRows[1] = rowY;
    uvRows[2] = rowW;
    std::memcpy(worldToTexture.m[0], &rowX, sizeof rowX);
    std::memcpy(worldToTexture.m[1], &rowY, sizeof rowY);
    std::memcpy(worldToTexture.m[2], &rowZ, sizeof rowZ);
    std::memcpy(worldToTexture.m[3], &rowW, sizeof rowW);
    direction = sead::NormalizeVector({pProjector->target.x - pProjector->position.x,
                                       pProjector->target.y - pProjector->position.y,
                                       pProjector->target.z - pProjector->position.z});
}

namespace {

/// A matrix as three vec4 rows of a member's array
void WriteRows(u8* pData, u32 strideWords, const nn::util::MatrixRowMajor4x3f& matrix) {
    for (s32 row = 0; row < 3; ++row) {
        nn::util::CopyMemory(pData + row * strideWords * sizeof(f32), matrix.m[row], sizeof matrix.m[row]);
    }
}

}  // namespace

void WriteViewProjectionTextures(const agl::UniformBlock& block, const nn::util::MatrixRowMajor4x3f& texture0,
                                 const nn::util::MatrixRowMajor4x3f& texture1, f32 weight0, f32 weight1) {
    const u32 stride = GetMemberStride(block, ViewBlockProjectionTextureMember);
    u8* pRows = GetMemberData(block, ViewBlockProjectionTextureMember);
    WriteRows(pRows, stride, texture0);
    WriteRows(pRows + 3 * stride * sizeof(f32), stride, texture1);
    const nn::util::Float4 weights = {weight0, weight1, 0.0f, 0.0f};
    nn::util::CopyMemory(GetMemberData(block, ViewBlockProjectionWeightMember), &weights, sizeof weights);
}

ShadowMask::Shape* ShadowMask::NewShape(Shape::Type type, const nn::util::Float3& position, f32 radius) {
    const s32 index = shapeCount;
    if (index >= maxShapeCount) return nullptr;
    shapeCount = index + 1;
    Shape& shape = pShapes[static_cast<u32>(index) < shapeCapacity ? index : 0];
    shape.type = type;
    shape.position = position;
    shape.radius = radius;
    return &shape;
}

void ShadowMask::AddSphere(const nn::util::Float3& position, const nn::util::Float4& color, f32 radius, f32 unk28) {
    if (Shape* pShape = NewShape(Shape::Type::Sphere, position, radius)) {
        pShape->color = color;
        pShape->unk28 = unk28;
    }
}

void ShadowMask::AddCapsule(const nn::util::Float3& position, const nn::util::Float4& color, f32 radius, f32 length,
                            f32 unk28) {
    if (Shape* pShape = NewShape(Shape::Type::Capsule, position, radius)) {
        pShape->length = length;
        pShape->color = color;
        pShape->unk28 = unk28;
    }
}

void ShadowMask::ApplyPresets() {
    if ((usePresets & 1) == 0) return;
    shapeCount = 0;
    unk5D4 = presetUnk5D4;
    for (s32 i = 0; i < presetCount; ++i) {
        const Shape& preset = pPresets[static_cast<u32>(i) < presetCapacity ? i : 0];
        const nn::util::Float4 white = {1.0f, 1.0f, 1.0f, 1.0f};
        if (preset.length == 0.0f) {
            AddSphere(preset.position, white, preset.radius, preset.unk28);
        } else {
            AddCapsule(preset.position, white, preset.radius, preset.length, preset.unk28);
        }
    }
}

void SunShadowModule::UpdateFrame() {
    const s32 count = projectionShadowCount;
    for (s32 i = 0; i < count; ++i) {
        ProjectionShadow& shadow = pProjectionShadows[i];
        const u32 texture = static_cast<u32>(i) < ProjectionShadowTextures::Count ? static_cast<u32>(i) : 0;
        if (shadow.pProjector == nullptr || pProjectionTextures->pTextures[texture] == nullptr) {
            shadow.enabled = 0;
            continue;
        }
        if (shadow.animated == 1) shadow.Animate(shadow.animationRate * frameStep);
        shadow.enabled = 1;
        shadow.UpdateProjection();
        shadow.sampler.ApplyTextureData(pProjectionTextures->views[texture]);
    }

    if (pShadowMask != nullptr && pParam->enableShadowMaskPresets == 1 && NN_UTIL_HAS_ANY(pShadowMask->enabled, ShadowMaskFlag::On)) {
        pShadowMask->ApplyPresets();
    }
    pOverrideB = nullptr;
    pOverrideA = nullptr;
}

namespace {

/// (the buffer's last byte is made the string's end first)
const char* GetCString(ShadowStringParam& param) {
    param.ref().terminate();
    return param.ref().cstr();
}

bool IsNamed(ShadowStringParam& name, EnvObject* pObject) {
    return std::strcmp(GetCString(name), pObject->GetName()) == 0;
}

EnvObject* FindDirectionalLight(const EnvObjectSet& objects, ShadowStringParam& name) {
    const u32 count = objects.GetRange(EnvObject::GetDirectionalLightType()).count;
    for (u32 i = 0; i < count; ++i) {
        EnvObject* pLight = objects.GetObject(EnvObject::GetDirectionalLightType(), i)->AsDirectionalLight();
        if (IsNamed(name, pLight)) return pLight;
    }
    return nullptr;
}

EnvObject* FindProjector(const EnvObjectSet& objects, ShadowStringParam& name) {
    const u32 count = objects.GetRange(EnvObject::GetProjectorType()).count;
    for (u32 i = 0; i < count; ++i) {
        EnvObject* pProjector = objects.GetObject(EnvObject::GetProjectorType(), i)->AsProjector();
        if (IsNamed(name, pProjector)) return pProjector;
    }
    return nullptr;
}

}  // namespace

void SunShadowModule::BindEnvObjects() {
    // The sun's light, even with an empty name; none found: none
    pLightSource = reinterpret_cast<ShadowLightSource*>(FindDirectionalLight(*pEnvObjects, lightName));

    // The others keep what they had when no object has their name
    if (GetCString(staticShadowLightName)[0] != '\0') {
        EnvObject* pLight = FindDirectionalLight(*pEnvObjects, staticShadowLightName);
        if (pLight != nullptr) pStaticLightSource = reinterpret_cast<ShadowLightSource*>(pLight);
    }
    for (s32 i = 0; i < projectionShadowCount; ++i) {
        ProjectionShadow& shadow = pProjectionShadows[i];
        if (GetCString(shadow.projName)[0] == '\0') continue;
        EnvObject* pProjector = FindProjector(*pEnvObjects, shadow.projName);
        if (pProjector != nullptr) shadow.pProjector = reinterpret_cast<ShadowProjector*>(pProjector);
    }
}

}  // namespace gsys
