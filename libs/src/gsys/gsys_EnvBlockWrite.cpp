#include "gsys/gsys_EnvBlock.h"

#include <cmath>
#include <limits>

#include "engine/engine_Calls.h"
#include "gsys/gsys_EnvUniformBlock.h"
#include "gsys/gsys_RenderPipelineSetup.h"
#include "gsys/gsys_VfxDraw.h"
#include "nn/util/util_Memory.h"

namespace gsys {
namespace {

constexpr s32 kMemberAmbient = 0;
constexpr s32 kMemberHemisphere = 1;
constexpr s32 kMemberDirectional = 2;
constexpr s32 kMemberFog = 3;
constexpr s32 kMemberHemisphereDirection = 4;
constexpr s32 kMemberDirectionalPosition = 5;   // two members
constexpr s32 kMemberVfx = 8;
constexpr s32 kMemberUserData = 9;

constexpr usize kInvokeSlot = 0;   // of a delegate

constexpr u32 kDirectionalCount = 2;
constexpr u32 kFogCount = 4;
constexpr u32 kFogStride = 0x30;

template <class T>
void WriteMember(const agl::UniformBlock& block, s32 member, const T& value, u32 offset = 0) {
    nn::util::CopyMemory(block.GetMemberData(member) + offset, &value, sizeof(value));
}

nn::util::Float4 Scale(const nn::util::Float4& v, f32 s) { return {v.x * s, v.y * s, v.z * s, v.w * s}; }

nn::util::Float3 Normalize(const nn::util::Float3& v) {
    constexpr f32 kMinLength = 9.094947e-14f;
    constexpr f32 kSmall = 3.1298224e-20f;   // makes a vector with an endless length short enough
    f32 length = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    if (!(length > kMinLength)) return {0.0f, 0.0f, 0.0f};
    nn::util::Float3 from = v;
    if (length == std::numeric_limits<f32>::infinity()) {
        from = {v.x * kSmall, v.y * kSmall, v.z * kSmall};
        length = std::sqrt(from.x * from.x + from.y * from.y + from.z * from.z);
    }
    const f32 inverse = 1.0f / length;
    return {from.x * inverse, from.y * inverse, from.z * inverse};
}

void WriteDirectional(const EnvUniformBlock& env, const EnvObjectSet& objects, u32 index, u32 viewIndex) {
    EnvBlockDirectional value;
    EnvObject* pObject = objects.GetObject(EnvObject::GetDirectionalLightType(), index);
    auto* pLight = pObject != nullptr ? reinterpret_cast<EnvDirectionalLight*>(pObject->AsDirectionalLight()) : nullptr;
    if (pLight != nullptr && pLight->enabled == 1) {
        value.direction = pLight->GetDirection(viewIndex);
        value.intensity = pLight->intensity;
        const nn::util::Float4 color{pLight->color.x, pLight->color.y, pLight->color.z, pLight->colorW};
        value.diffuseColor = Scale(color, pLight->intensity);
        value.specularColor = value.diffuseColor;
        WriteMember(env.block, kMemberDirectionalPosition + static_cast<s32>(index), pLight->GetViewPosition(viewIndex));
    }
    WriteMember(env.block, kMemberDirectional, value, index * static_cast<u32>(sizeof(EnvBlockDirectional)));
}

void WriteAmbient(const EnvUniformBlock& env, const EnvObjectSet& objects) {
    nn::util::Float4 color{0.0f, 0.0f, 0.0f, 1.0f};
    EnvObject* pObject = objects.GetObject(EnvObject::GetAmbientLightType(), 0);
    auto* pLight = pObject != nullptr ? reinterpret_cast<EnvAmbientLight*>(pObject->AsAmbientLight()) : nullptr;
    if (pLight != nullptr && pLight->enabled == 1) color = Scale(pLight->color, pLight->intensity);
    WriteMember(env.block, kMemberAmbient, color);
}

void WriteHemisphere(const EnvUniformBlock& env, const EnvObjectSet& objects, u32 viewIndex) {
    EnvBlockHemisphere value;
    EnvObject* pObject = objects.GetObject(EnvObject::GetHemisphereLightType(), 0);
    auto* pLight = pObject != nullptr ? reinterpret_cast<EnvHemisphereLight*>(pObject->AsHemisphereLight()) : nullptr;
    if (pLight != nullptr && pLight->enabled == 1) {
        value.skyColor = Scale(pLight->skyColor, pLight->intensity);
        value.groundColor = Scale(pLight->groundColor, pLight->intensity);
        value.direction = pLight->GetDirection(viewIndex);
        WriteMember(env.block, kMemberHemisphereDirection, pLight->direction);
    }
    WriteMember(env.block, kMemberHemisphere, value);
}

const EnvFog* FindFog(const EnvObjectSet& objects, u32 index) {
    EnvObject* pObject = objects.GetObject(EnvObject::GetFogType(), index);
    return pObject != nullptr ? reinterpret_cast<EnvFog*>(pObject->AsFog()) : nullptr;
}

/// The two fogs mixed. Without the first one the second counts whole (and is added to the values it starts from).
EnvBlockFog MixFogs(const EnvFog* pFrom, const EnvFog* pTo, f32 toShare) {
    nn::util::Float4 color{0.0f, 0.0f, 0.0f, 0.0f};
    nn::util::Float3 direction{0.0f, 0.0f, 1.0f};
    f32 start = 0.0f;
    f32 end = 0.0f;
    f32 unk24 = 1.0f;
    f32 share = 1.0f;
    const bool hasFrom = pFrom != nullptr && pFrom->enabled == 1;
    const bool hasTo = pTo != nullptr && pTo->enabled == 1;
    if (hasFrom) {
        share = pTo != nullptr && (pTo->enabled & 1) != 0 ? toShare : 0.0f;
        const f32 fromShare = 1.0f - share;
        color = Scale(pFrom->color, fromShare);
        direction = {pFrom->direction.x * fromShare, pFrom->direction.y * fromShare, pFrom->direction.z * fromShare};
        start = pFrom->start * fromShare;
        end = pFrom->end * fromShare;
        unk24 = pFrom->unk158 * fromShare;
    }
    if (hasTo) {
        const nn::util::Float4 added = Scale(pTo->color, share);
        color = {color.x + added.x, color.y + added.y, color.z + added.z, color.w + added.w};
        direction = {direction.x + pTo->direction.x * share, direction.y + pTo->direction.y * share,
                     direction.z + pTo->direction.z * share};
        start += pTo->start * share;
        end += pTo->end * share;
        unk24 += pTo->unk158 * share;
    }

    EnvBlockFog value;
    if (!hasFrom && !hasTo) return value;
    const f32 length = end - start;
    value.color = color;
    value.direction = Normalize(direction);
    value.scale = length != 0.0f ? 1.0f / length : 1.0f;
    value.offset = -(start * value.scale);
    value.unk24 = unk24;
    return value;
}

}  // namespace

const EnvObjectSet* EnvObjectSets::Get(u32 index) const {
    return index < static_cast<u32>(sets.mSize) ? sets.mBuffer[index] : nullptr;
}

void RmViewRecord::WriteEnvBlock(s32 index) {
    const auto& sets = *static_cast<const EnvObjectSets*>(pObject518);
    const u32 blockIndex = static_cast<u32>(index) < static_cast<u32>(envBlocks.mSize) ? static_cast<u32>(index) : 0;
    EnvUniformBlock& env = envBlocks.mBuffer[blockIndex];
    const EnvObjectSet& objects = *sets.Get(static_cast<u32>(index));

    for (u32 i = 0; i < kDirectionalCount; i++) WriteDirectional(env, objects, i, viewSlot);
    WriteAmbient(env, objects);
    WriteHemisphere(env, objects, viewSlot);

    const EnvObjectSet* pFromFogs = &objects;
    const EnvObjectSet* pToFogs = &objects;
    f32 fogShare = 0.0f;
    if (env.fogSetA != EnvUniformBlock::NoFogSet && env.fogSetB != EnvUniformBlock::NoFogSet) {
        pFromFogs = sets.Get(static_cast<u32>(static_cast<s32>(env.fogSetA)));
        pToFogs = sets.Get(static_cast<u32>(static_cast<s32>(env.fogSetB)));
        fogShare = env.fogBlend;
    }
    for (u32 i = 0; i < kFogCount; i++) {
        WriteMember(env.block, kMemberFog, MixFogs(FindFog(*pFromFogs, i), FindFog(*pToFogs, i), fogShare), i * kFogStride);
    }

    WriteMember(env.block, kMemberVfx, GetPipelineVfxManager()->unk1a68);
    if (env.pUserData != nullptr) {
        EnvUserDataArg arg{viewSlot, static_cast<u32>(index), env.pUserData, &sets, this};
        if (engine::IsEngineObject(&env.onWrite)) {
            engine::GetCalls().delegate_invoke(engine::GetVirtual(&env.onWrite, kInvokeSlot), &env.onWrite, &arg);
        } else {
            env.onWrite.invoke(arg);
        }
        nn::util::CopyMemory(env.block.GetMemberData(kMemberUserData), env.pUserData, env.userDataSize);
    }
    env.block.FlushCurrentCopy();
}

}  // namespace gsys
