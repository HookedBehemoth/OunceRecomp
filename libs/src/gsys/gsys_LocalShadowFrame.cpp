// The local depth shadows' steps at the start of a frame
#include <atomic>

#include "agl/agl_Parameter.h"
#include "gsys/gsys_LocalShadow.h"
#include "gsys/gsys_LocalShadowScene.h"
#include "gsys/gsys_RenderPipeline.h"
#include "nn/os/os_Mutex.h"

namespace gsys {

const agl::utl::ParameterTypeId LocalShadowSceneBiasParamTypeId{&LocalShadowSceneBiasParamTypeId};
const agl::utl::ParameterTypeId LightShadowConfigTypeId{&LightShadowConfigTypeId};

namespace {

constexpr u32 kDepthMemorySize = 0x3000;
constexpr u32 kSmallDepthMemorySize = 0x1000;
constexpr f32 kMinSunIntensity = 0.1f;

/// The bias parameters' places
constexpr s32 kBiasOutside = 0;
constexpr s32 kBiasDungeon = 1;

s32 AddAtomic(s32& value, s32 add) { return std::atomic_ref<s32>(value).fetch_add(add); }

void ListQueue(RenderPipeline& pipeline, RenderQueue* pQueue) {
    const s32 index = AddAtomic(pipeline.listCount, 1);
    if (index < pipeline.listCapacity) pipeline.ppList[index] = pQueue;
}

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

void LocalShadowManager::ChooseBias() {
    const bool isDungeon = mode == LocalManagerMode::kDungeon || mode == LocalManagerMode::kSkipDepth;
    const LocalShadowSceneBiasParam& bias =
        pSceneEnv->pLightShadow->GetBiases().Get(isDungeon ? kBiasDungeon : kBiasOutside);
    sceneBiasX = bias.GetBiasX();
    sceneBiasY = bias.GetBiasY();
    if ((flags & LocalManagerFlag::kUnkB7c) != 0) sceneBiasY = unkB7c;
}

void LocalShadowManager::BeginFrame(RenderPipeline& pipeline, const LocalShadowSunState* pSun) {
    blockCopy = 1 - blockCopy;
    casterLightCount = 0;
    if (unkC00 == 1) {
        RemakeMemory(depthTextureInfo, depthMemory, kDepthMemorySize);
        RemakeMemory(smallDepthTextureInfo, smallDepthMemory, kSmallDepthMemorySize);
        unkC00 = 0;
        depthMemory.used = 0;
        tree.Clear();
    }

    for (u32 i = 0; i < passListCount; i++) {
        LightPassListEntry& entry = pPassList[i];
        entry.pQueue->Clear();
        entry.pView->WriteSceneView(blockCopy);
        ListQueue(pipeline, entry.pQueue);
    }
    if ((flags & LocalManagerFlag::kKeepCasterQueue) == 0) pCasterQueue->Clear();
    pCasterView->WriteSceneView(blockCopy);
    ListQueue(pipeline, pCasterQueue);
    recordsTaken = 0;

    nn::os::LockMutex(&mutex);
    for (s32 i = 0; i < activeLightCount; i++) {
        std::atomic_ref<u32>(ppActiveLights[i]->pLight->flags).fetch_and(~LocalLightFlag::kDrawDepth);
    }
    nn::os::UnlockMutex(&mutex);

    mode = static_cast<s32>(unkC04);
    if (mode == LocalManagerMode::kOutside && pSun != nullptr && (flags & LocalManagerFlag::kBanc19) != 0 &&
        pSun->intensity < kMinSunIntensity) {
        mode = LocalManagerMode::kDungeon;
    }
    pSunState = pSun;
    ChooseBias();
    isSunOn = pSun->intensity > 0.0f;
}

void LocalShadowLight::ReadVisibility() {
    constexpr s32 kMemberSum = 0;
    constexpr u32 kSumOfCell = 12;
    agl::ShaderStorageBlock& block = GetVisibilityBlock();
    block.InvalidateCurrentCopy();
    block.BeginCpuRead(sizeof(f32));
    f32& sum = *reinterpret_cast<f32*>(block.GetMemberData(kMemberSum));
    visibility = sum / static_cast<f32>(visibilityCells * kSumOfCell);
    if (visibility > 1.0f) visibility = 1.0f;
    if (visibility < 0.0f) visibility = 0.0f;
    sum = 0.0f;
    block.FlushCurrentCopy();
}

void LocalShadowManager::ReadLightVisibility() {
    if ((flags & LocalManagerFlag::kNoVisibility) != 0) return;
    nn::os::LockMutex(&mutex);
    for (s32 i = 0; i < activeLightCount; i++) {
        LocalShadowLight& light = *ppActiveLights[i]->pLight;
        if ((light.flags & LocalLightFlag::kBox14) != 0) light.ReadVisibility();
    }
    nn::os::UnlockMutex(&mutex);
}

}  // namespace gsys
