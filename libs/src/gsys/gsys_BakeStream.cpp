#include "gsys/gsys_BakeStream.h"

#include <bit>

#include "nn/os/os_Atomic.h"
#include "nn/util/util_Memory.h"

namespace gsys {

namespace {

constexpr s32 HeapAlignment = 8;
constexpr u32 NoPosition = 0x7fc00000;

bool IsPosition(const nn::util::Float3& position) {
    return std::bit_cast<u32>(position.x) != NoPosition;
}

/// A reference to the storage taken (the holder's inlined set): null when the storage is going (its count below 0)
LightProbeStorage* AcquireStorage(LightProbeStorage* pStorage) {
    if (pStorage == nullptr) return nullptr;
    nn::os::AtomicRef<s32> count(pStorage->referenceCount);
    if (count.fetch_add(1, nn::os::MemoryOrder_Relaxed) < 0) {
        count.fetch_add(-1, nn::os::MemoryOrder_Relaxed);
        return nullptr;
    }
    return pStorage;
}

}  // namespace

bool BakeConfigHandle::Poll(ResourceReleaseQueue* pQueue) {
    if (pRequest != nullptr && state == State_Loading) return false;
    if (pResource != nullptr) {
        ++pResource->refCount;
        ReleaseStageResource(pResource, pQueue);
        if (pResource->pLoad != nullptr && (reinterpret_cast<uintptr_t>(pResource->pLoad) & 1) == 0) {
            PushResourceLoad(pResource->pLoad);
        }
    }
    return true;
}

// The probes' module

void ProbeManager::Update() {
    if (pScene->state == ProbeScene::State_CreateStorage) {
        pScene->CreateStorage(pStorageHeap != nullptr ? pStorageHeap : pHeap);
    }
    if (pScene->state == ProbeScene::State_Ready && pScene->pUnk010->unkf8 == 0 && pStorage == nullptr) {
        // (through a holder on the stack, as the engine's inlined copy does: its reference given back after)
        if (LightProbeStorage* pTaken = AcquireStorage(pScene->pStorage)) {
            LightProbeStorage* pHeld = AcquireStorage(pTaken);
            if (pHeld != nullptr) pStorage = pHeld;
            nn::os::AtomicRef<s32>(pTaken->referenceCount).fetch_add(-1, nn::os::MemoryOrder_Relaxed);
        }
    }
    pScene->UpdateStream();

    // (the copy the game makes: one minus the current one; written unchecked, as the engine's)
    block.SetCurrentCopy(1u - block.GetCurrentCopy());
    auto* pAddresses = reinterpret_cast<u64*>(block.MapElement(0));
    pAddresses[0] = GetStorage().sizeBlock.GetBaseAddress();
    pAddresses[1] = GetStorage().headerBlock.GetBaseAddress();
    pAddresses[2] = GetStorage().cellBlock.GetCurrentGpuAddress();
    pAddresses[3] = GetStorage().nodeBlock.GetBaseAddress();
    pAddresses[4] = GetStorage().probeBlock.GetBaseAddress();
    block.FlushCurrentCopy();
    usedSceneStorage = usesSceneStorage;
    usesSceneStorage = pStorage == nullptr;
}

// The update

void BakeStream::RequestSceneFile() {
    if ((slotUsed[0] & 1) != 0) return;
    slotUsed[0] = 1;
    path.terminate();
    if (path.cstr()[0] == '\0') return;
    BakeFileSlot& file = slots[0];
    if (file.state == BakeFileSlot::State_Free && file.request.Request(path)) {
        file.state = BakeFileSlot::State_Requested;
        file.isWanted = 1;
    }
}

void BakeStream::UpdateProbes() {
    const ProbeScene& scene = *s_pProbeManager->pScene;
    if (scene.state != ProbeScene::State_Ready) return;
    if (pProbeState == nullptr) {
        pProbeState = new (pHeap, HeapAlignment) ProbeStreamState;
        pProbeState->Initialize(*scene.pGrid, pHeap);
        pProbeState->hasLargeProbeLevels = hasLargeProbeLevels;
    }
    const nn::util::Float3 position = s_pBakeFocus->GetPosition();
    if (!IsPosition(position) || pProbeState == nullptr) return;
    pProbeState->position = position;
    pProbeState->Update();

    ProbeStream& probes = *scene.pStream;
    nn::os::LockMutex(&probes.mutex);
    probes.position = position;
    nn::os::UnlockMutex(&probes.mutex);
    for (s32 i = probes.levelCount - 2; i >= 0; --i) probes.levels.get(i).Update(*pProbeState, *s_pProbeManager->pWorker);
}

void BakeStream::Update() {
    GameBancParamResource* pResource = AcquireStageResource(*s_pStageOwner);
    if (pResource == nullptr) return;
    const auto isReady = [&] {
        if (pResource->pParam == nullptr) return false;
        if ((pStage != nullptr ? pStage->pParam : nullptr) != pResource->pParam) {
            if (!ReleaseFiles()) return false;
            if (pStage != nullptr) ReleaseStageResource(pStage, s_pReleaseQueue);
            pStage = pResource;
            ++pResource->refCount;
            SetUpStage();
        }
        return pStage != nullptr && pStage->pParam != nullptr;
    };
    if (isReady()) {
        if (mode == Mode_Grid) {
            if ((isConfigTaken & 1) == 0 && configHandle.Poll(s_pReleaseQueue)) {
                GameBancParamResource* pNew = configHandle.pResource;
                if (pNew != nullptr && (pNew->pParam == nullptr ||
                                        agl::utl::CastParameterObject(pNew->pParam, SceneLayerConfig::GetType()) ==
                                            nullptr)) {
                    pNew = nullptr;
                }
                if (pNew != nullptr) ++pNew->refCount;
                GameBancParamResource* pOld = pConfig;
                pConfig = pNew;
                if (pOld != nullptr) ReleaseStageResource(pOld, s_pReleaseQueue);
                isConfigTaken = 1;
            }
            if ((isConfigTaken & 1) != 0) {
                const nn::util::Float3 position = s_pBakeFocus->GetPosition();
                path.terminate();
                if (IsPosition(position) && path.cstr()[0] != '\0') {
                    nn::os::LockMutex(&mutex);
                    UpdateGrid(position);
                    nn::os::UnlockMutex(&mutex);
                }
            }
        } else if (mode == Mode_SceneFile) {
            RequestSceneFile();
        }
        if (mode == Mode_SceneFile || mode == Mode_Grid) UpdateProbes();
    }
    ReleaseStageResource(pResource, s_pReleaseQueue);
}

}  // namespace gsys
