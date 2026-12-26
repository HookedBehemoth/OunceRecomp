// The step of the actor that places a terrain
#include <cstring>

#include "game/game_ActorJudge.h"
#include "game/game_ActorModelFade.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_ModelGroup.h"
#include "gsys/gsys_NamedCamera.h"
#include "nn/util/util_Math.h"
#include "tera/tera_GroundDraw.h"
#include "tera/tera_SceneSetup.h"
#include "tera/tera_System.h"

namespace tera {

namespace {

using nn::util::Float3;
using nn::util::math::fma;

/// SceneSettings::flags: the component has an eye
constexpr u8 kHasEye = 1u << 2;
constexpr u8 kHasOtherEye = 1u << 3;   // (another source of it, which this game's code never takes)

/// Where the main camera's actor is; false: there is none, or it is not to be seen
bool FindEye(Float3* pOut) {
    const gsys::CameraManager::Entry* pEntry = gsys::FindCameraEntry(*gsys::s_pCameraManager, "Main");
    if (pEntry == nullptr) return false;
    game::ProcLink link;
    link.CopyFrom(pEntry->actor);
    if (!link.IsAlive()) return false;

    bool isFound = false;
    nn::os::MutexType* pUseLock = nullptr;
    if (const game::Proc* pProc = link.Acquire(&pUseLock)) {
        constexpr auto Away = game::ActorStateFlag::Deleting | game::ActorStateFlag::Sleeping | game::ActorStateFlag::Stopping;
        const auto& actor = *reinterpret_cast<const game::ActorFadeOwner*>(pProc);
        isFound = actor.state == game::ActorState::Active && !nn::util::HasAny(actor.stateFlags, Away);
        if (isFound) *pOut = actor.position;
    }
    if (pUseLock != nullptr) nn::os::UnlockMutex(pUseLock);
    link.Release();
    return isFound;
}

/// A finite number that an s32 holds
bool IsInRange(f32 value) {
    constexpr f32 Limit = 2147483648.0f;
    return nn::util::math::isfinite(value) && nn::util::math::fabs(value) <= Limit;
}

void SetNextEye(DrawViewEntry& view, const Float3& eye, bool isChange) {
    nn::os::LockMutex(&view.mutex);
    if (view.frames_since_update < 2) {
        view.next_eye[0] = eye.x;
        view.next_eye[1] = eye.y;
        view.next_eye[2] = eye.z;
        view.frames_since_update = 1;
        if (isChange) view.eye_changed = 1;
    }
    nn::os::UnlockMutex(&view.mutex);
}

}  // namespace

void TerrainComponent::Calc() {
    if (scene->descriptor_version != descriptor_version) {
        nn::os::LockMutex(&scene->stream_mutex);
        ApplyVariants(*scene);
        nn::os::UnlockMutex(&scene->stream_mutex);
        s_pSystem->flags |= SystemFlag::FilesRenamed;
        descriptor_version = scene->descriptor_version;
    }

    constexpr u32 AwakeMask = 0x1fff000;   // ActorFadeOwner::request
    constexpr u32 AwakeValue = 0x1ff0000;
    const auto& actor = *reinterpret_cast<const game::ActorFadeOwner*>(settings.actor);
    const bool isGoing = static_cast<u32>(nn::util::ToUnderlying(actor.state) - 7) < 5;
    if ((actor.request & AwakeMask) == AwakeValue && !isGoing && !nn::util::HasAny(actor.stateFlags, game::ActorStateFlag::Deleting)) {
        Float3 found;
        const bool hasEye = FindEye(&found);
        settings.flags = static_cast<u8>((settings.flags & ~(kHasEye | kHasOtherEye)) | (hasEye ? kHasEye : 0));
        if (hasEye) {
            eye = found;
            if (IsInRange(eye.x) && IsInRange(eye.z) && IsInRange(fma(eye.x, eye.x, eye.z * eye.z))) {
                SetNextEye(scene->views[0], eye, s_pTerrainManager->FollowsEye());
            }
        }
    }
    UpdateColourWeight();
}

void TerrainComponent::UpdateColourWeight() {
    // The game data's names (their hashes)
    constexpr u32 NoWeight = 0xcea220d3;     // a flag
    constexpr u32 FullWeight = 0x82F1E564u;   // expressions
    constexpr u32 PartWeight = 0x6148ad2b;
    constexpr f32 PartWeightValue = 0.74f;

    f32 weight = s_pTerrainManager->fixed_colour_weight;
    if (weight < 0.0f) {
        const game::GameData& data = game::GetGameData();
        bool isOn = false;
        weight = 0.0f;
        if (!(data.GetBool(&isOn, NoWeight) && isOn)) {
            isOn = false;
            if (data.EvaluateExpression(&isOn, FullWeight) && isOn) weight = 1.0f;
            if (data.EvaluateExpression(&isOn, PartWeight) && isOn) weight = PartWeightValue;
        }
    }
    if (colour_weight == weight) return;

    gsys::ModelUnit* pModel = nullptr;
    for (s32 i = 0; i < scene->models->headCount && pModel == nullptr; ++i) {
        gsys::ModelUnit* pUnit = scene->models->ppHeads[i]->pUnit;
        if (std::strcmp(pUnit->GetName(), "TeraTerrain") == 0) pModel = pUnit;
    }
    static constexpr const char* kColourParam = "ns_param_color0";
    const s32 count = pModel->GetMaterialCount();
    for (s32 i = 0; i < count; ++i) {
        const s32 param = pModel->FindMaterialParam(i, &kColourParam);
        if (param != gsys::NoMaterialParam) pModel->SetMaterialParamFloat4(i, param, {1.0f, 1.0f, 1.0f, weight});
    }
    colour_weight = weight;
}

}  // namespace tera
