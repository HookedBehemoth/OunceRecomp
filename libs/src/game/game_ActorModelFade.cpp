#include "game/game_ActorModelFade.h"

#include "agl/agl_DrawContext.h"
#include "engine/engine_Calls.h"
#include "game/game_ActorTransformBlock.h"
#include "gsys/gsys_Env.h"
#include "nn/os/os_Atomic.h"
#include "nn/util/util_Arithmetic.h"
#include "nn/util/util_Math.h"

namespace game {

namespace {

using nn::util::Float3;
using nn::util::MatrixRowMajor4x3f;
using nn::util::math::fma;

const agl::utl::ParameterTypeId ActorModelParamTypeId{&engine::pActorModelParamType, engine::pActorModelParamTypeVtable};

constexpr s32 ShapeKind_Scaled = 3;
constexpr f32 DefaultRate = 1.0f / 6.0f;

/// The parameter object of the fade's resource (null: none, or not of the class), its count taken and given back as
/// the game's handle does
const ActorModelParam* TakeParam(const ActorModelFade& fade) {
    ActorModelParamResource* pResource = fade.pParamResource;
    if (pResource == nullptr || pResource->pParam == nullptr) return nullptr;
    if (agl::utl::CastParameterObject(pResource->pParam, ActorModelParamTypeId) == nullptr) return nullptr;
    nn::os::AtomicRef<u32>(pResource->refCount).fetch_add(1, nn::os::MemoryOrder_Relaxed);
    const ActorModelParam* pParam = pResource->pParam;
    // (the engine's counted resources share the stage parameter resource's layout and release)
    gsys::ReleaseStageResource(reinterpret_cast<gsys::GameBancParamResource*>(pResource), gsys::s_pReleaseQueue);
    return pParam;
}

ActorModelParam::FadeMode GetFadeMode(const ActorModelParam* pParam) {
    return agl::utl::GetInheritedValue(pParam, &ActorModelParam::fadeMode, &ActorModelParam::ownFadeMode,
                                       ActorModelParamTypeId);
}
f32 GetFadeTarget(const ActorModelParam* pParam) {
    return agl::utl::GetInheritedValue(pParam, &ActorModelParam::fadeTarget, &ActorModelParam::ownFadeTarget,
                                       ActorModelParamTypeId);
}

/// The rate toward a lower target: one over the parameter's frames
f32 GetFallRate(const ActorModelFade& fade) { return 1.0f / *GetActorModelFadeFrames(TakeParam(fade)); }

/// The model's alpha: the fade clamped to 0..1
void ApplyAlpha(const ActorModelFade& fade) {
    const ActorFadeModelHolder* pHolder = fade.pOwner->pModelHolder;
    if (pHolder == nullptr) return;
    ActorFadeModel* pModel = pHolder->pModel;
    if (pModel == nullptr) return;
    const f32 upper = fade.fade <= 1.0f ? fade.fade : 1.0f;
    const f32 alpha = 0.0f <= fade.fade ? upper : 0.0f;
    if (pModel->alpha != alpha) {
        pModel->alpha = alpha;
        pModel->flags |= ActorFadeModelFlag::AlphaChanged;
    }
}

/// The shape of the parameter's list at an index: the parents' shapes first
const ActorModelShape* FindShape(const ActorModelParam* pParam, s32 index) {
    const ActorModelShapeList* pList = GetActorModelShapes(pParam);
    for (;;) {
        const ActorModelShapeList* pParent = pList->pParent;
        if (pParent == nullptr) return pList->ppShapes[index];
        const s32 parentCount = GetActorModelShapeCount(pParent);
        if (index >= parentCount) return pList->ppShapes[static_cast<u32>(index - parentCount)];
        pList = pParent;
    }
}

/// The block takes the frame's copy when the list has room and it is not in it yet
void TakeFrameCopy(BlockCopyList& list, ActorTransformBlock& block) {
    nn::os::LockMutex(&list.mutex);
    auto* pNode = reinterpret_cast<BlockCopyList::Node*>(reinterpret_cast<u8*>(&block) + list.nodeOffset);
    const s32 slot = list.count;
    if (pNode->pPrev != nullptr || pNode->pNext != nullptr || slot == BlockCopyList::Capacity) {
        nn::os::UnlockMutex(&list.mutex);
        return;
    }
    BlockCopyList::Node* pFirst = list.pHead;
    list.pHead = pNode;
    pNode->pNext = pFirst;
    pNode->pPrev = reinterpret_cast<BlockCopyList::Node*>(&list.pHead);
    if (pFirst != nullptr) pFirst->pPrev = pNode;
    ++list.count;
    nn::os::UnlockMutex(&list.mutex);
    if (slot == -1) return;
    const u8 copy = list.copy;
    block.block.SetCurrentCopy(copy);
    block.copyValues[copy] = static_cast<s16>(slot);
}

/// Each block: the frame's copy, then its shape's transform under the actor's matrix
void WriteBlocks(ActorModelFade& fade, const ActorModelParam* pParam, const ActorFadeScene& scene) {
    const ActorFadeOwner& owner = *fade.pOwner;
    const MatrixRowMajor4x3f matrix = {{
        {owner.rotation[0].x, owner.rotation[0].y, owner.rotation[0].z, owner.position.x},
        {owner.rotation[1].x, owner.rotation[1].y, owner.rotation[1].z, owner.position.y},
        {owner.rotation[2].x, owner.rotation[2].y, owner.rotation[2].z, owner.position.z},
    }};
    for (s32 i = 0; i < fade.blockCount; ++i) {
        ActorTransformBlock& block = *fade.ppBlocks[i];
        TakeFrameCopy(*scene.pBlockCopies, block);
        const ActorModelShape* pShape = FindShape(pParam, i);
        if (*GetActorModelShapeKind(pShape) == ShapeKind_Scaled) {
            const Float3& position = *GetActorModelShapePosition(pShape);
            const Float3 translation = {owner.scale.x * position.x, owner.scale.y * position.y,
                                        owner.scale.z * position.z};
            const Float3& shapeScale = *GetActorModelShapeScale(pShape);
            const Float3 scale = {owner.scale.x * shapeScale.x, owner.scale.y * shapeScale.y,
                                  owner.scale.z * shapeScale.z};
            WriteActorTransformBlockScaled(block, matrix, translation, *GetActorModelShapeRotation(pShape), scale);
        } else {
            const f32 s = owner.scale.x;
            const Float3& position = *GetActorModelShapePosition(pShape);
            const Float3 translation = {position.x * s, position.y * s, position.z * s};
            const Float3& rotation = *GetActorModelShapeRotation(pShape);
            const f32 height = *GetActorModelShapeHeight(pShape);
            const f32 radius = *GetActorModelShapeRadius(pShape);
            WriteActorTransformBlock(block, matrix, translation, rotation, height * s, radius * s);
        }
        block.kind = *GetActorModelShapeKind(pShape);
    }
}

/// The target mode: toward the parameter's target (1 while the fade does not fade, at a sixth a frame)
void UpdateTarget(ActorModelFade& fade, f32 frameRate) {
    const ActorModelParam* pParam = TakeParam(fade);
    if (fade.pOwner->state != ActorState::Active) return;
    if (!nn::util::HasAny(fade.flags, ActorModelFadeFlag::Fades)) {
        const f32 step = frameRate * DefaultRate;
        const f32 current = fade.fade;
        if (current < 1.0f) {
            const f32 next = current + step;
            fade.fade = (next < 1.0f && !(next < current)) ? next : 1.0f;
        } else if (!(current <= 1.0f)) {
            const f32 next = current - step;
            fade.fade = (next > 1.0f && !(current < next)) ? next : 1.0f;
        }
        return;
    }
    if (1.0f <= fade.targetScale) {
        fade.fade = GetFadeTarget(pParam);
        return;
    }
    const f32 target = fma(GetFadeTarget(pParam) + -1.0f, fade.targetScale, 1.0f);
    f32 current = fade.fade;
    f32 rate = DefaultRate;
    if (target < current) {
        rate = GetFallRate(fade);
        current = fade.fade;
    }
    const f32 step = rate * frameRate;
    if (current < target) {
        const f32 next = step + current;
        fade.fade = (target > next && !(next < current)) ? next : target;
    } else if (current > target) {
        const f32 next = current - step;
        fade.fade = (next > target && !(current < next)) ? next : target;
    }
}

/// The visibility mode: toward the blocks' largest coverage scaled into the parameter's target; the blocks written
/// every eighth frame while the fade fades and something is shown
void UpdateVisibility(ActorModelFade& fade, f32 frameRate) {
    const ActorModelParam* pParam = TakeParam(fade);
    if (fade.pOwner->state != ActorState::Active) {
        fade.frameCounter = 0;
        return;
    }
    if (nn::util::HasAny(fade.flags, ActorModelFadeFlag::Fades)) {
        f32 coverage = 0.0f;
        for (s32 i = 0; i < fade.blockCount; ++i) {
            const f32 c = fade.ppBlocks[i]->coverage;
            coverage = c <= coverage ? coverage : c;
        }
        const f32 target = fma(GetFadeTarget(pParam) + -1.2f, coverage, 1.2f);
        f32 current = fade.fade;
        f32 rate = DefaultRate;
        if (target < current) {
            rate = GetFallRate(fade);
            current = fade.fade;
        }
        const f32 step = rate * frameRate;
        if (current < target) {
            const f32 next = step + current;
            fade.fade = (next < current || target <= next) ? target : next;
        } else if (current > target) {
            const f32 next = current - step;
            fade.fade = (current < next || next <= target) ? target : next;
        }
    }

    // (as plain integers: the helpers' calls, seen before they are inlined, move the test ahead of the stage's)
    constexpr u16 kForcesAB = nn::util::ToUnderlying(ActorFadeGameFlag::ForceA | ActorFadeGameFlag::ForceB);
    constexpr u16 kForcesC = nn::util::ToUnderlying(ActorFadeGameFlag::ForceC);
    const u16 stateFlags = static_cast<u16>(s_pActorFadeGameState->flags);
    const bool forced = (stateFlags & kForcesAB) != 0 || (stateFlags & kForcesC) != 0;
    if (nn::util::HasAny(fade.flags, ActorModelFadeFlag::Fades) && (s_pActorFadeStageHolder->pStage == nullptr || forced)) {
        const u8 counter = fade.frameCounter;
        bool due = counter == ActorModelFade::kFrameCounterOff;
        if (!due) {
            fade.frameCounter = static_cast<u8>(counter + 1);
            due = counter > 7;
        }
        const ActorFadeScene* pScene = s_pActorFadeWorld->pScene;
        if (due && pScene != nullptr) WriteBlocks(fade, pParam, *pScene);
        return;
    }
    for (s32 i = 0; i < fade.blockCount; ++i) fade.ppBlocks[i]->coverage = 0.0f;
    fade.fade = 1.0f;
    fade.frameCounter = 0;
}

}  // namespace

void UpdateActorModelFade(ActorModelFade& fade, const f32& frameRate) {
    const ActorModelParam* pParam = TakeParam(fade);
    switch (GetFadeMode(pParam)) {
    case ActorModelParam::FadeMode::Target:
        UpdateTarget(fade, frameRate);
        ApplyAlpha(fade);
        fade.targetScale = 0.0f;
        return;
    case ActorModelParam::FadeMode::Delegated:
        UpdateActorModelFadeDelegated(fade);
        return;
    case ActorModelParam::FadeMode::Visibility:
        UpdateVisibility(fade, frameRate);
        ApplyAlpha(fade);
        return;
    }
}

}  // namespace game
