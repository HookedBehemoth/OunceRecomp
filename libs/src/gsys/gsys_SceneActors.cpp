#include <atomic>
#include <cstring>

#include "gsys/gsys_ModelComponent.h"
#include "gsys/gsys_ModelUnit.h"
#include "gsys/gsys_SceneJobs.h"
#include "gsys/gsys_Water.h"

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
    return (actor.state & SceneActor::State_Listed) != 0 &&
           (actor.state & SceneActor::State_PlacedMask) == SceneActor::State_Placed &&
           (actor.state & SceneActor::State_Unk14) == 0;
}

/// The actor's own model is loaded and shown
bool IsShown(const SceneActor& actor, const SceneModelManager& models) {
    if (actor.pSlot == nullptr) return false;
    const ModelUnit* pUnit = actor.pSlot->GetReadyUnit(GetModelLoaders());
    const SceneActorModel* pModel = models.GetModel(actor);
    if (pUnit == nullptr || pModel == nullptr || pModel->pActor != &actor) return false;
    return (pUnit->pInstanceSet == nullptr ? pUnit->viewMask & 1u : pModel->pInstance->flags & 1u) != 0;
}

void RegisterWaterVolumes(SceneActor& actor, const ModelUnit& model, ModelInfo& info, u32 frame, WaterVolumeObject& water) {
    if ((info.flags & ModelInfoFlag::WaterBehave) != 0) water.RegisterActor(actor, frame, 0);
    if ((info.flags & ModelInfoFlag::WaterVolume) != 0) water.RegisterActor(actor, frame, 1);
    constexpr u16 kPassFlagAny2 = 1u << 2;
    const bool hasPass2 = (model.pMaterialSet->passFlagsAny & kPassFlagAny2) != 0;
    if ((info.flags & ModelInfoFlag::Unk30) != 0 || !hasPass2 || (actor.flags & SceneActor::Flag_Unk19) != 0) return;
    std::atomic_ref<u32>(info.flags8c).fetch_or(ModelInfo::Flag8c_Unk0);
    std::atomic_ref<u32>(info.flags8c).fetch_and(~ModelInfo::Flag8c_Unk1);
    std::atomic_ref<u32>(actor.flags).fetch_or(SceneActor::Flag_Unk21);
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
    return slot.GetLoadedUnit(GetModelLoaders());
}

// ---- The rules -------------------------------------------------------------------------------------------------------

bool ActorAttachmentRule::IsFor(const SceneActor& actor, const ModelUnit& model) const {
    using Param = ActorAttachmentParam;
    switch (pParam->Get(&Param::target, &Param::ownTarget)) {
    case Param::Target_ModelName: {
        const char* pName = GetModelName(model);
        pKey[keySize - 1] = '\0';
        return IsSame(pName, pKey);
    }
    case Param::Target_ActorFile:
        pKey[keySize - 1] = '\0';
        return IsSame(actor.pInfo->fileName, pKey);
    case Param::Target_ActorId:
        return actor.id == pParam->Get(&Param::actorId, &Param::ownActorId);
    default:
        return true;
    }
}

bool ActorAttachmentRule::IsForBone(const char* pName) const {
    using Param = ActorAttachmentParam;
    const char* pWanted = pParam->Get(&Param::pBoneName, &Param::ownBoneName);
    if (pParam->Get(&Param::isWholeName, &Param::ownIsWholeName) == 1) return IsSame(pName, pWanted);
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
    pAttachment->isPlain = (actor.state & SceneActor::State_PlainMask) == SceneActor::State_Plain ? 1 : 0;

    bool hasRule = false;
    nn::os::LockMutex(&pAttachment->mutex);
    const s32 boneCount = GetModelBoneCount(model);
    for (s32 bone = 0; bone < boneCount; ++bone) {
        const char* pBoneName = GetModelBoneName(model, bone);
        for (s32 i = 0; i < ruleCount; ++i) {
            using Param = ActorAttachmentParam;
            const ActorAttachmentRule& rule = rules[i < MaxRules ? i : 0];
            if (rule.pParam->Get(&Param::pBoneName, &Param::ownBoneName)[0] == '\0') continue;
            if (!rule.IsFor(actor, model) || !rule.IsForBone(pBoneName)) continue;
            if (rule.pSource->AddPart(*pAttachment, model, bone, pBoneName)) hasRule = true;
            if ((rule.pParam->Get(&Param::isLast, &Param::ownIsLast) & 1) != 0) break;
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

void EnvBe8::UpdateActor(SceneActor& actor, u32 frame, WaterVolumeObject& water, EnvBa0& lights,
                         const SceneActorGlobals& globals) {
    if (actor.pInfo == nullptr || actor.pInfo->pSwitches == nullptr) return;
    const ModelUnit* pModel = globals.pModels->GetReadyModel(*actor.pInfo);
    if (!IsPlaced(actor) || !IsShown(actor, *globals.pModels) || pModel == nullptr) return;
    if (ModelInfo* pInfo = GetInfo(*pModel)) RegisterWaterVolumes(actor, *pModel, *pInfo, frame, water);
    nn::os::LockMutex(&lights.mutex);
    lights.UpdateActor(actor, *pModel, frame);
    nn::os::UnlockMutex(&lights.mutex);
}

void EnvBe8::Update(WaterVolumeObject& water, EnvBa0& lights, const SceneActorGlobals& globals) {
    if (globals.pActors == nullptr) return;
    const SceneActorList::Copy& actors = globals.pActors->GetCopy();
    const u32 frame = *globals.pFrameCounter;
    if (next >= actors.count) {
        next = 0;
        roundStart = *globals.pFrameCounter;
    }
    const u32 first = next;
    const u32 share = frameCount - 1 != 0 ? actors.count / (frameCount - 1) : 0;
    for (u32 i = first; i != actors.count; ++i) {
        if (next - first >= share) return;
        if (SceneActor* pActor = actors.ppActors[i]) UpdateActor(*pActor, frame, water, lights, globals);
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
        if ((actor.state & SceneActor::State_Listed) != 0 && actor.HasAttachment()) FreeAttachment(*actor.pAttachment);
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

bool EnvBa0::UpdateActors(const EnvBe8& actors, const SceneActorGlobals& globals) {
    bool hasActors = true;
    nn::os::LockMutex(&mutex);
    nn::os::LockMutex(&attachmentMutex);
    if ((flags & Flag_NewActors) != 0) hasActors = globals.pActors != nullptr;
    if ((flags & Flag_NewActors) != 0 && hasActors) {
        if ((flags & Flag_FreeAttachments) != 0) {
            flags &= ~Flag_FreeAttachments;
            FreeAllAttachments(*globals.pModels);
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
        if ((group.flags241 & ModelUnitGroup::Flag241_HasObjects) == 0) continue;
        RemoveModelObjects(group);
        AddModelObjects(group);
    }
    nn::os::UnlockMutex(&registry.mutex);
    flags &= ~Flag_NewModels;
}

void EnvBa0::UpdateFrame(const EnvBe8& actors, s32 time, const SceneActorGlobals& globals) {
    if ((flags & Flag_NewModels) != 0) AddModelUnits(*globals.pRegistry);
    if (actorPauseCount == 0 && !UpdateActors(actors, globals)) return;
    if (pLightTimeResource != nullptr && pLightTimeResource->pParam != nullptr) UpdateLightTimeTables(time);
    UpdateLightFades(pModelScene->deltaTime);
    UpdateSceneLightFades(pModelScene->deltaTime);
}

}  // namespace gsys
