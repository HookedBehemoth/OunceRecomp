#include <cstring>

#include "gsys/gsys_ModelComponent.h"
#include "gsys/gsys_ModelUnit.h"
#include "gsys/gsys_SceneJobs.h"
#include "gsys/gsys_Water.h"
#include "nn/os/os_Atomic.h"

// The frame's actors: the water volumes of their models are registered, and the environment objects that belong to
// their models' bones are made and taken away

namespace gsys {

/// The model's name and its bones (the engine's virtual functions; not ported)
const char* GetModelName(const ModelUnit& model);
s32 GetModelBoneCount(const ModelUnit& model);
const char* GetModelBoneName(const ModelUnit& model, s32 bone);

namespace {

constexpr s32 kMaxNameLength = 0x400000;

bool IsSame(const char* pA, const char* pB) { return pA == pB || std::strncmp(pA, pB, kMaxNameLength) == 0; }

ModelInfo* GetInfo(const ModelUnit& model) { return model.pParams != nullptr ? model.pParams->pInfo : nullptr; }

bool IsPlaced(const SceneActor& actor) {
    return NN_UTIL_HAS_ANY(actor.state, SceneActorState::Listed) &&
           (actor.state & SceneActorState::PlacedMask) == SceneActorState::Placed &&
           !NN_UTIL_HAS_ANY(actor.state, SceneActorState::Unk14);
}

/// The actor's own model is loaded and shown
bool IsShown(const SceneActor& actor, const SceneModelManager& models) {
    if (actor.pSlot == nullptr) return false;
    const ModelUnit* pUnit = actor.pSlot->GetReadyUnit();
    const SceneActorModel* pModel = models.GetModel(actor);
    if (pUnit == nullptr || pModel == nullptr || pModel->pActor != &actor) return false;
    return (pUnit->pInstanceSet == nullptr ? pUnit->viewMask & 1u : pModel->pInstance->flags & 1u) != 0;
}

void RegisterWaterVolumes(SceneActor& actor, const ModelUnit& model, ModelInfo& info, u32 frame, WaterVolumeObject& water) {
    if ((info.flags & ModelInfoFlag::WaterBehave) != 0) water.RegisterActor(actor, frame, 0);
    if ((info.flags & ModelInfoFlag::WaterVolume) != 0) water.RegisterActor(actor, frame, 1);
    constexpr u16 kPassFlagAny2 = 1u << 2;
    const bool hasPass2 = (model.pMaterialSet->passFlagsAny & kPassFlagAny2) != 0;
    if ((info.flags & ModelInfoFlag::Unk30) != 0 || !hasPass2 || NN_UTIL_HAS_ANY(actor.flags, SceneActorFlag::Unk19)) return;
    nn::os::AtomicRef<ModelInfoCastFlag>(info.flags8c).fetch_or(ModelInfoCastFlag::CastersByModeC);
    nn::os::AtomicRef<ModelInfoCastFlag>(info.flags8c).fetch_and(~ModelInfoCastFlag::Unk1);
    nn::os::AtomicRef<SceneActorFlag>(actor.flags).fetch_or(SceneActorFlag::Unk21);
}

}  // namespace

const SceneActorModel* SceneModelManager::GetModel(const SceneActor& actor) const {
    return actor.pModels[pFrame->copyIndex < SceneActor::ModelCount ? pFrame->copyIndex : 0];
}

const ModelUnit* SceneModelManager::GetReadyModel(const ActorInfoRecord& info) const {
    const u32 index = static_cast<u32>(info.index);
    const ResourceSlot& slot = pSlots[index < slotCount ? index : 0];
    const auto* pOwner = reinterpret_cast<const SceneModelSlotOwner*>(slot.pOwner);   // (of the manager's own class)
    if (pOwner == nullptr || *pOwner->pLoaded == 0) return nullptr;
    return slot.GetLoadedUnit();
}

// ---- The rules -------------------------------------------------------------------------------------------------------

bool ActorAttachmentRule::IsFor(const SceneActor& actor, const ModelUnit& model) const {
    using Param = ActorAttachmentParam;
    switch (pParam->Inherited<&Param::target>()) {
    case Param::Target_ModelName: {
        const char* pName = GetModelName(model);
        pKey[keySize - 1] = '\0';
        return IsSame(pName, pKey);
    }
    case Param::Target_ActorFile:
        pKey[keySize - 1] = '\0';
        return IsSame(actor.pInfo->fileName, pKey);
    case Param::Target_ActorId:
        return actor.id == pParam->Inherited<&Param::actorId>();
    default:
        return true;
    }
}

bool ActorAttachmentRule::IsForBone(const char* pName) const {
    using Param = ActorAttachmentParam;
    const char* pWanted = pParam->Inherited<&Param::pBoneName>();
    if (pParam->Inherited<&Param::isWholeName>() == 1) return IsSame(pName, pWanted);
    return std::strncmp(pName, pWanted, std::strlen(pWanted)) == 0;
}

// ---- An actor's attachment -------------------------------------------------------------------------------------------

ActorAttachment* EnvBa0::TakeAttachment() {
    nn::os::LockMutex(&attachmentMutex);
    ActorAttachment* pAttachment = freeAttachments.size() > 0 ? freeAttachments[--freeAttachments.mPtrNum] : nullptr;
    if (pAttachment != nullptr) {
        attachments.pushBack(pAttachment);
        pAttachment->OnTaken(0);
    }
    nn::os::UnlockMutex(&attachmentMutex);
    return pAttachment;
}

void EnvBa0::ReturnAttachment(ActorAttachment& attachment) {
    if (attachment.pActor != nullptr) attachment.pActor->pAttachment = nullptr;
    attachment.pActor = nullptr;
    attachment.pInfo = nullptr;
    nn::os::LockMutex(&attachmentMutex);
    attachment.OnFreed();
    for (s32 i = 0; i < attachments.size(); ++i) {
        if (attachments[i] != &attachment) continue;
        attachments.mPtrNum -= 1;
        std::memmove(attachments.data() + i, attachments.data() + i + 1,
                     static_cast<size_t>(attachments.size() - i) * sizeof(ActorAttachment*));
        freeAttachments.pushBack(&attachment);
        break;
    }
    nn::os::UnlockMutex(&attachmentMutex);
}

void EnvBa0::FreeAttachment(ActorAttachment& attachment) {
    nn::os::LockMutex(&mutex);
    RemoveAttachmentObjects(attachment);
    ReturnAttachment(attachment);
    nn::os::UnlockMutex(&mutex);
}

void EnvBa0::UpdateActor(SceneActor& actor, const ModelUnit& model, u32 frame) {
    if (actor.pAttachment == SceneActor::NoAttachment()) return;
    if (actor.pAttachment != nullptr) {
        if (actor.pAttachment->pActor == &actor) {
            actor.pAttachment->frame = frame;
            return;
        }
        actor.pAttachment = nullptr;   // (it was given to another actor)
    }
    ActorAttachment* pAttachment = TakeAttachment();
    if (pAttachment == nullptr) return;
    pAttachment->pActor = &actor;
    pAttachment->pInfo = actor.pInfo;
    pAttachment->isPlain = (actor.state & SceneActorState::PlainMask) == SceneActorState::Plain ? 1 : 0;

    bool hasRule = false;
    nn::os::LockMutex(&pAttachment->mutex);
    const s32 boneCount = GetModelBoneCount(model);
    for (s32 bone = 0; bone < boneCount; ++bone) {
        const char* pBoneName = GetModelBoneName(model, bone);
        for (s32 i = 0; i < ruleCount; ++i) {
            using Param = ActorAttachmentParam;
            const ActorAttachmentRule& rule = rules[i < MaxRules ? i : 0];
            if (rule.pParam->Inherited<&Param::pBoneName>()[0] == '\0') continue;
            if (!rule.IsFor(actor, model) || !rule.IsForBone(pBoneName)) continue;
            if (rule.pSource->AddPart(*pAttachment, model, bone, pBoneName)) hasRule = true;
            if ((rule.pParam->Inherited<&Param::isLast>() & 1) != 0) break;
        }
    }
    nn::os::UnlockMutex(&pAttachment->mutex);

    nn::os::LockMutex(&pAttachment->mutex);
    const bool hasParts = static_cast<s32>(pAttachment->parts.size()) > 0;
    nn::os::UnlockMutex(&pAttachment->mutex);
    if (hasParts) {
        GetInfo(model)->flags |= ModelInfoFlag::Attachment;
        actor.pAttachment = pAttachment;
        pAttachment->frame = frame;
    } else {
        ReturnAttachment(*pAttachment);
        // (a rule whose objects had no room is tried again in a later frame)
        if (!hasRule) actor.pAttachment = SceneActor::NoAttachment();
    }
}

// ---- The frame's actors ----------------------------------------------------------------------------------------------

void EnvBe8::UpdateActor(SceneActor& actor, u32 frame, WaterVolumeObject& water, EnvBa0& lights) {
    if (actor.pInfo == nullptr || actor.pInfo->pSwitches == nullptr) return;
    const ModelUnit* pModel = s_pSceneModels->GetReadyModel(*actor.pInfo);
    if (!IsPlaced(actor) || !IsShown(actor, *s_pSceneModels) || pModel == nullptr) return;
    if (ModelInfo* pInfo = GetInfo(*pModel)) RegisterWaterVolumes(actor, *pModel, *pInfo, frame, water);
    nn::os::LockMutex(&lights.mutex);
    lights.UpdateActor(actor, *pModel, frame);
    nn::os::UnlockMutex(&lights.mutex);
}

void EnvBe8::Update(WaterVolumeObject& water, EnvBa0& lights) {
    if (s_pSceneActors == nullptr) return;
    const SceneActorList::Copy& actors = s_pSceneActors->GetCopy();
    const u32 frame = *s_pSceneFrameCounter;
    if (next >= actors.count) {
        next = 0;
        roundStart = *s_pSceneFrameCounter;
    }
    const u32 first = next;
    const u32 share = frameCount - 1 != 0 ? actors.count / (frameCount - 1) : 0;
    for (u32 i = first; i != actors.count; ++i) {
        if (next - first >= share) return;
        if (SceneActor* pActor = actors.ppActors[i]) UpdateActor(*pActor, frame, water, lights);
        next += 1;
    }
}

// ---- The attachments' frame ------------------------------------------------------------------------------------------

void ActorAttachment::Update(f32 step) {
    nn::os::LockMutex(&mutex);
    for (auto it = parts.begin(); it != parts.end(); ++it) {
        ActorAttachmentPart& part = **it;
        u32 isShown;
        if (step > 0.0f) {
            part.shown = static_cast<u8>(-isPlain);
            isShown = part.flags & isPlain & 1u;
        } else {
            isShown = part.flags & (part.shown != 0 ? 1u : 0u);
        }
        part.SetShown(isShown);
        if (part.pObject != nullptr) part.UpdateObject(step);
    }
    nn::os::UnlockMutex(&mutex);
}

void EnvBa0::FreeAllAttachments(const SceneModelManager& models) {
    const auto free = [&](const SceneActor& actor) {
        if (NN_UTIL_HAS_ANY(actor.state, SceneActorState::Listed) && actor.HasAttachment()) FreeAttachment(*actor.pAttachment);
    };
    for (const SceneActorBuckets& group : models.buckets) {
        for (s32 i = 0; i < group.count; ++i) {
            const SceneActorBucket& bucket = group.pBuckets[i];
            for (s32 j = 0; j < bucket.count; ++j) free(bucket.pActors[static_cast<u32>(j) < bucket.capacity ? j : 0]);
        }
    }
    nn::os::LockMutex(&const_cast<SceneModelManager&>(models).madeMutex);
    for (auto it = models.made.begin(); it != models.made.end(); ++it) free(**it);
    nn::os::UnlockMutex(&const_cast<SceneModelManager&>(models).madeMutex);
}

void EnvBa0::UpdateAttachments(const EnvBe8& actors, f32 step) {
    constexpr s32 kMaxOver = 0x400;
    ActorAttachment* pOver[kMaxOver];
    s32 overCount = 0;
    for (s32 i = 0; i < attachments.size(); ++i) {
        ActorAttachment& attachment = *attachments[i];
        if (!actors.IsOver(attachment.frame)) {
            attachment.Update(step);
        } else if (overCount < kMaxOver) {
            pOver[overCount++] = &attachment;
        }
    }
    while (overCount > 0) FreeAttachment(*pOver[--overCount]);
}

bool EnvBa0::UpdateActors(const EnvBe8& actors) {
    bool hasActors = true;
    nn::os::LockMutex(&mutex);
    nn::os::LockMutex(&attachmentMutex);
    if (NN_UTIL_HAS_ANY(flags, EnvBa0Flag::NewActors)) hasActors = s_pSceneActors != nullptr;
    if (NN_UTIL_HAS_ANY(flags, EnvBa0Flag::NewActors) && hasActors) {
        if (NN_UTIL_HAS_ANY(flags, EnvBa0Flag::FreeAttachments)) {
            flags = flags & ~EnvBa0Flag::FreeAttachments;
            FreeAllAttachments(*s_pSceneModels);
        }
        UpdateAttachments(actors, pModelScene->objects.lodScale);
    }
    nn::os::UnlockMutex(&attachmentMutex);
    nn::os::UnlockMutex(&mutex);
    return hasActors;
}

void EnvBa0::AddModelUnits(ModelUnitRegistry& registry) {
    nn::os::LockMutex(&registry.mutex);
    for (auto it = registry.groups.begin(); it != registry.groups.end(); ++it) {
        ModelUnitGroup& group = **it;
        if (!NN_UTIL_HAS_ANY(group.flags241, ModelUnitGroupFlag241::HasObjects)) continue;
        RemoveModelObjects(group);
        AddModelObjects(group);
    }
    nn::os::UnlockMutex(&registry.mutex);
    flags = flags & ~EnvBa0Flag::NewModels;
}

void EnvBa0::UpdateFrame(const EnvBe8& actors, s32 time) {
    if (NN_UTIL_HAS_ANY(flags, EnvBa0Flag::NewModels)) AddModelUnits(*s_pModelUnitRegistry);
    if (actorPauseCount == 0 && !UpdateActors(actors)) return;
    if (pLightTimeResource != nullptr && pLightTimeResource->pParam != nullptr) UpdateLightTimeTables(time);
    UpdateLightFades(pModelScene->deltaTime);
    UpdateSceneLightFades(pModelScene->deltaTime);
}

}  // namespace gsys
