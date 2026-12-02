#include "gsys/gsys_BakeStream.h"

#include <bit>


namespace gsys {

namespace {

constexpr s32 HeapAlignment = 8;
constexpr u32 NoPosition = 0x7fc00000;

bool IsPosition(const nn::util::Float3& position) {
    return std::bit_cast<u32>(position.x) != NoPosition;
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

void BakeStream::UpdateProbes(const BakeStreamGlobals& globals) {
    const ProbeScene& scene = *globals.pProbes->pScene;
    if (scene.state != ProbeScene::State_Ready) return;
    if (pProbeState == nullptr) {
        pProbeState = new (pHeap, HeapAlignment) ProbeStreamState;
        pProbeState->Initialize(*scene.pGrid, pHeap);
        pProbeState->unk39 = unk3f8;
    }
    const nn::util::Float3 position = globals.pFocus->GetPosition();
    if (!IsPosition(position) || pProbeState == nullptr) return;
    pProbeState->position = position;
    pProbeState->Update();

    ProbeStream& probes = *scene.pStream;
    nn::os::LockMutex(&probes.mutex);
    probes.position = position;
    nn::os::UnlockMutex(&probes.mutex);
    for (s32 i = probes.levelCount - 2; i >= 0; --i) probes.levels.get(i).Update(*pProbeState, *globals.pProbes->pWorker);
}

void BakeStream::Update(const BakeStreamGlobals& globals) {
    GameBancParamResource* pResource = AcquireStageResource(*globals.pStageOwner);
    if (pResource == nullptr) return;
    const auto isReady = [&] {
        if (pResource->pParam == nullptr) return false;
        if ((pStage != nullptr ? pStage->pParam : nullptr) != pResource->pParam) {
            if (!ReleaseFiles(globals)) return false;
            if (pStage != nullptr) ReleaseStageResource(pStage, globals.pReleaseQueue);
            pStage = pResource;
            ++pResource->refCount;
            SetUpStage(globals);
        }
        return pStage != nullptr && pStage->pParam != nullptr;
    };
    if (isReady()) {
        if (mode == Mode_Grid) {
            if ((isConfigTaken & 1) == 0 && configHandle.Poll(globals.pReleaseQueue)) {
                GameBancParamResource* pNew = configHandle.pResource;
                if (pNew != nullptr && (pNew->pParam == nullptr ||
                                        agl::utl::CastParameterObject(pNew->pParam, BakeSceneLayerConfigTypeId) ==
                                            nullptr)) {
                    pNew = nullptr;
                }
                if (pNew != nullptr) ++pNew->refCount;
                GameBancParamResource* pOld = pConfig;
                pConfig = pNew;
                if (pOld != nullptr) ReleaseStageResource(pOld, globals.pReleaseQueue);
                isConfigTaken = 1;
            }
            if ((isConfigTaken & 1) != 0) {
                const nn::util::Float3 position = globals.pFocus->GetPosition();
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
        if (mode == Mode_SceneFile || mode == Mode_Grid) UpdateProbes(globals);
    }
    ReleaseStageResource(pResource, globals.pReleaseQueue);
}

}  // namespace gsys
