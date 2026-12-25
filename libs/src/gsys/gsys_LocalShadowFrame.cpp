// The local depth shadows' steps at the start of a frame

#include "agl/agl_Parameter.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_GameScene.h"
#include "gsys/gsys_LocalShadow.h"
#include "gsys/gsys_LocalShadowScene.h"
#include "gsys/gsys_RenderPipeline.h"
#include "nn/os/os_Atomic.h"
#include "nn/os/os_Mutex.h"

namespace gsys {

const agl::utl::ParameterTypeId LocalShadowSceneBiasParamTypeId{};
const agl::utl::ParameterTypeId LightShadowConfigTypeId{};

namespace {

constexpr u32 kDepthMemorySize = 0x3000;
constexpr u32 kSmallDepthMemorySize = 0x1000;
constexpr f32 kMinSunIntensity = 0.1f;

/// The bias parameters' places
constexpr s32 kBiasOutside = 0;
constexpr s32 kBiasDungeon = 1;

s32 AddAtomic(s32& value, s32 add) { return nn::os::AtomicRef<s32>(value).fetch_add(add); }

}  // namespace

s32 LocalShadowSceneBiasArray::GetTotalCount() const {
    return count + (pParent != nullptr ? pParent->GetTotalCount() : 0);
}

const LocalShadowSceneBiasParam& LocalShadowSceneBiasArray::Get(s32 index) const {
    const LocalShadowSceneBiasArray* pArray = this;
    while (pArray->pParent != nullptr) {
        const s32 first = pArray->pParent->GetTotalCount();
        if (index >= first) return *pArray->ppParams[index - first];
        pArray = pArray->pParent;
    }
    return *pArray->ppParams[index];
}

void LocalShadowTree::Free(LocalShadowTreeNode* pNode) {
    while (pNode != nullptr) {
        if (pNode->pLeft != nullptr) Free(pNode->pLeft);
        LocalShadowTreeNode* pRight = pNode->pRight;
        pNode->pLeft = pFree;
        pFree = pNode;
        pNode = pRight;
    }
}

void LocalShadowTree::Clear() {
    Free(pRoot);
    count = 0;
    pRoot = nullptr;
}

void LocalShadowManager::RemakeMemory(LocalShadowMap& map, LocalShadowMemory& memory, u32 size) {
    RemakeLocalShadowMemory(this, &map, &memory, size);
}

void LocalShadowManager::ChooseBias() {
    const bool isDungeon = mode == LocalManagerMode::kDungeon || mode == LocalManagerMode::kSkipDepth;
    const LocalShadowSceneBiasParam& bias =
        pSceneEnv->pLightShadow->Inherited<&LightShadowConfig::biases>().Get(isDungeon ? kBiasDungeon : kBiasOutside);
    pcfType = bias.Inherited<&LocalShadowSceneBiasParam::pcfType>();
    blurWidth = bias.Inherited<&LocalShadowSceneBiasParam::blurWidth>();
    if (NN_UTIL_HAS_ANY(flags, LocalManagerFlag::kOverwriteBlurWidth)) blurWidth = paletteBlurWidth;
}

void LocalShadowManager::BeginFrame(RenderPipeline& pipeline, const EnvLightState* pSun) {
    blockCopy = 1 - blockCopy;
    casterLightCount = 0;
    if (remakesDepthMemory == 1) {
        RemakeMemory(depthMap, depthMemory, kDepthMemorySize);
        RemakeMemory(smallDepthMap, smallDepthMemory, kSmallDepthMemorySize);
        remakesDepthMemory = 0;
        depthMemory.used = 0;
        tree.Clear();
    }

    for (u32 i = 0; i < passListCount; i++) {
        LightPassListEntry& entry = pPassList[i];
        entry.pQueue->Clear();
        entry.pView->WriteSceneView(blockCopy);
        pipeline.ListQueue(*entry.pQueue);
    }
    if (!NN_UTIL_HAS_ANY(flags, LocalManagerFlag::kKeepCasterQueue)) pCasterQueue->Clear();
    pCasterView->WriteSceneView(blockCopy);
    pipeline.ListQueue(*pCasterQueue);
    recordsTaken = 0;

    nn::os::LockMutex(&mutex);
    for (s32 i = 0; i < activeLightCount; i++) {
        nn::os::AtomicRef<u32>(ppActiveLights[i]->pLight->flags).fetch_and(~LocalLightFlag::kDrawDepth);
    }
    nn::os::UnlockMutex(&mutex);

    mode = static_cast<s32>(stageMode);
    if (mode == LocalManagerMode::kOutside && pSun != nullptr &&
        NN_UTIL_HAS_ANY(flags, LocalManagerFlag::kDgnLocalDepthAoWithIntensity) && pSun->intensity < kMinSunIntensity) {
        mode = LocalManagerMode::kDungeon;
    }
    pSunState = pSun;
    ChooseBias();
    isSunOn = pSun->intensity > 0.0f;
}

}  // namespace gsys
