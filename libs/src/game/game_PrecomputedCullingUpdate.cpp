// The precomputed culling's update: the stage's box file, the positions, the lists that load and go
#include <cstring>
#include <limits>
#include <new>
#include <string>
#include <string_view>

#include "game/game_ActorJudge.h"
#include "game/game_PlacementGrid.h"
#include "game/game_PrecomputedCulling.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_NamedCamera.h"
#include "nn/os/os_Atomic.h"
#include "nn/util/util_Math.h"
#include "sead/sead_Camera.h"

namespace game {

namespace {

/// The events' cuts during which nothing is culled
constexpr const char* kUnculledCuts[] = {"Dm_Kokiri_0030", "Dm_Title_0000"};

/// The flag and the stage with which the second height does not count
constexpr u32 kNoSecondHeightFlag = 0xdca9ed78;
constexpr std::string_view kNoSecondHeightStage = "CrumblingGanonCastle";

constexpr std::string_view kStageNamePart = "_CheckSequence";   // not in the box files' names

/// A path's file name without its extension
std::string_view GetBaseFileName(std::string_view path) {
    const usize separator = path.find_last_of("\\/");
    if (separator != std::string_view::npos) path.remove_prefix(separator + 1);
    return path.substr(0, path.rfind('.'));
}

/// The stage's name in its box file's path, from its parameter file's path
std::string GetPrecomputedCullingStage(std::string_view stagePath) {
    std::string name(GetBaseFileName(stagePath));
    for (usize at = name.find(kStageNamePart); at != std::string::npos; at = name.find(kStageNamePart, at)) {
        name.erase(at, kStageNamePart.size());
    }
    return name;
}

/// The name of the event's demo that plays; empty when there is none
const char* GetDemoName(const gsys::PlayingEvent& event) {
    const s32 index = static_cast<s32>(event.current);
    if (event.ppDemos == nullptr || index < 0 || index >= event.demoCount || event.ppDemos[index] == nullptr) return "";
    const gsys::EventDemo& demo = *event.ppDemos[index];
    demo.pBuffer[demo.bufferSize - 1] = '\0';
    return demo.pBuffer;
}

}  // namespace

bool PrecomputedCullingBoxFile::Acquire() {
    return nn::os::AtomicRef<s32>(useCount).fetch_add(1) >= 0;
}

void PrecomputedCullingBoxFile::Release() {
    nn::os::AtomicRef<s32>(useCount).fetch_sub(1);
}

bool PrecomputedCullingBoxFile::Close() {
    if (status == Status::None) return true;
    s32 expected = 0;
    if (!nn::os::AtomicRef<s32>(useCount).compare_exchange_strong(expected, NotUsed)) return false;
    Reset();
    return true;
}

void PrecomputedCullingBoxFile::Reset() {
    load.Unload();
    status = Status::None;
    useCount = NotUsed;
}

bool PrecomputedCullingBoxFile::Request(const char* pPath) {
    if (status != Status::None) return false;
    const engine::res::FileLoadArg arg;
    if (NN_UTIL_HAS_ANY(load.flags, engine::res::HandleFlag::Requested)) {
        // (the game formats both files' paths here, for a message it does not show)
        if (load.pUnit != nullptr) load.pUnit->pPath[load.pUnit->pathCapacity - 1] = '\0';
        load.status = engine::res::HandleStatus::Busy;
        return false;
    }
    load.flags = (load.flags & engine::res::HandleFlag::KeptMask) | engine::res::HandleFlag::Requested;
    load.kind = arg.kind;
    load.status = engine::res::HandleStatus::None;
    if (engine::res::s_pResourceMgr->RequestLoadAsync(load, sead::SafeString(pPath), &arg) != engine::res::HandleStatus::Queued) return false;
    status = Status::Requested;
    return true;
}

void PrecomputedCulling::LoseLists() {
    flags = flags & ~PrecomputedCullingFlag::Loaded;
}

bool PrecomputedCulling::UpdateEvent() {
    const gsys::PlayingEvent* pEvent = gsys::s_pEventManager->pPlaying;
    const bool wasEvent = NN_UTIL_HAS_ANY(flags, PrecomputedCullingFlag::WasEvent);
    if (wasEvent != (pEvent != nullptr) && s_pPlacementGrid != nullptr) s_pPlacementGrid->RequestDisplayUpdate();
    nn::os::AtomicRef<u32> lists(listFlags);
    if (pEvent == nullptr) {
        if (wasEvent) {
            nn::os::LockMutex(&basePositionMutex);
            basePositions.Clear();
            nn::os::UnlockMutex(&basePositionMutex);
        }
        flags = flags & ~PrecomputedCullingFlag::WasEvent;
        lists.fetch_and(~ListFlag_Off);
        return true;
    }
    flags = flags | PrecomputedCullingFlag::WasEvent;
    if ((listFlags & ListFlag_Off) == 0) {
        const char* pName = GetDemoName(*pEvent);
        for (const char* pCut : kUnculledCuts) {
            if (std::strcmp(pName, pCut) == 0) lists.fetch_or(ListFlag_Off);
        }
    }
    return (listFlags & ListFlag_Off) == 0;
}

void PrecomputedCulling::Update() {
    const bool isEnabled = NN_UTIL_HAS_ANY(flags, PrecomputedCullingFlag::Enabled);
    if (isEnabled != NN_UTIL_HAS_ANY(flags, PrecomputedCullingFlag::WasEnabled) && s_pPlacementGrid != nullptr) s_pPlacementGrid->RequestDisplayUpdate();
    flags = isEnabled ? flags | PrecomputedCullingFlag::WasEnabled : flags & ~PrecomputedCullingFlag::WasEnabled;
    if (!UpdateEvent()) return;
    if (!NN_UTIL_HAS_ALL(flags, PrecomputedCullingFlag::Enabled | PrecomputedCullingFlag::Loaded)) return;

    gsys::GameBancParamResource* pResource = gsys::AcquireStageResource(*gsys::s_pStageOwner);
    if (pResource == nullptr) return;
    if (pResource->pParam != nullptr) UpdateStage(pResource);
    gsys::ReleaseStageResource(pResource, gsys::s_pReleaseQueue);
}

void PrecomputedCulling::UpdateStage(gsys::GameBancParamResource* pResource) {
    const bool isSameStage = pStage != nullptr && pStage->pParam == pResource->pParam;
    if (!isSameStage && !ChangeStage(pResource, gsys::s_pReleaseQueue)) return LoseLists();
    if (!UpdateState()) return;

    UpdateEye();
    if (NN_UTIL_HAS_ANY(flags, PrecomputedCullingFlag::WritesNames)) {
        if (!pBoxFile->Acquire()) {
            pBoxFile->Release();
            return LoseLists();
        }
        if (pBoxFile->pTable == nullptr) return LoseLists();
        // (the boxes' names, then the base positions: nothing is left of what was shown of them)
        nn::os::LockMutex(&mutex);
        nn::os::UnlockMutex(&mutex);
        nn::os::LockMutex(&basePositionMutex);
        nn::os::UnlockMutex(&basePositionMutex);
        pBoxFile->Release();
    }
    KeepPreviousBoxes();
    if (!pBoxFile->Acquire()) {
        pBoxFile->Release();
        return LoseLists();
    }
    if (pBoxFile->pTable == nullptr) return LoseLists();
    const bool isEventRunning = gsys::s_pEventManager->pPlaying != nullptr;
    PrecomputedCullingPositions positions;
    CollectPositions(&positions, isEventRunning);
    FindBoxes(*pBoxFile->pTable, positions.positions, positions.count, isEventRunning);
    pBoxFile->Release();

    nn::os::LockMutex(&mutex);
    RequestLists();
    if (!isEventRunning) ReleaseLists();
    nn::os::UnlockMutex(&mutex);
    ActivateLists(s_pPlacementGrid);
}

bool PrecomputedCulling::ChangeStage(gsys::GameBancParamResource* pResource,
                                     gsys::ResourceReleaseQueue* pReleaseQueue) {
    if (!pBoxFile->Close()) return false;
    secondEye.x = std::numeric_limits<f32>::quiet_NaN();
    candidateCount = 0;
    activeBoxes.Clear();
    previousBoxes.Clear();
    basePositions.Clear();
    keptBoxes.Clear();
    nn::os::AtomicRef<u32>(listFlags).fetch_and(~ListFlag_On);
    if (pStage != nullptr) gsys::ReleaseStageResource(pStage, pReleaseQueue);
    pStage = pResource;
    ++pStage->refCount;
    state = PrecomputedCullingState::Clearing;
    return true;
}

bool PrecomputedCulling::UpdateState() {
    if (pStage == nullptr || pStage->pParam == nullptr) return false;
    switch (state) {
    case PrecomputedCullingState::None:
        RequestBoxFile();
        return false;
    case PrecomputedCullingState::Loading:
        FinishBoxFile();
        return false;
    case PrecomputedCullingState::Clearing:
        ClearLists();
        return false;
    default:
        return state == PrecomputedCullingState::Loaded;
    }
}

void PrecomputedCulling::RequestBoxFile() {
    pStage->pName[pStage->nameBufferSize - 1] = '\0';
    sead::FixedSafeString<0x100> path;
    path.format("PreComputedCulling/%s/Boxes.bbox", GetPrecomputedCullingStage(pStage->pName).c_str());
    state = pBoxFile->Request(path.cstr()) ? PrecomputedCullingState::Loading : PrecomputedCullingState::Failed;
}

void PrecomputedCulling::FinishBoxFile() {
    gsys::ResourceLoadHandle& load = pBoxFile->load;
    if (!load.IsLoadDone()) return;
    if (load.Update() && !load.IsFailed() && load.IsReady()) {
        pBoxFile->useCount = 0;
        pBoxFile->status = PrecomputedCullingBoxFile::Status::Ready;
        pBoxFile->pTable = reinterpret_cast<PrecomputedCullingBoxTable*>(load.pUnit->pResource);
        if (pBoxFile->pTable != nullptr) {
            state = PrecomputedCullingState::Loaded;
            return;
        }
    }
    pBoxFile->Reset();
    state = PrecomputedCullingState::Failed;
}

void PrecomputedCulling::ClearLists() {
    nn::os::LockMutex(&mutex);
    nn::os::LockMutex(&queueMutex);
    bool isAnyUsed = false;
    for (s32 i = 0; i < entries.count && !isAnyUsed; ++i) {
        PrecomputedCullingEntry& entry = *entries.ppEntries[i];
        const s32 use = entry.Drop();
        if (use == 0) entry.load.Unload();
        isAnyUsed = use != 0 && use != PrecomputedCullingEntry::Use_Queued && use != PrecomputedCullingEntry::Use_Dropped;
    }
    if (!isAnyUsed) {
        entries.Clear();
        queue.Clear();
        state = PrecomputedCullingState::None;
    }
    nn::os::UnlockMutex(&queueMutex);
    nn::os::UnlockMutex(&mutex);
}

void PrecomputedCulling::UpdateEye() {
    constexpr s32 CameraEntry = 1;
    const gsys::NamedCamera* pNamed = gsys::s_pCameraManager->entries[CameraEntry].pCamera;
    if (pNamed == nullptr || pNamed->pCamera == nullptr) return;
    const void* pCamera = reinterpret_cast<const sead::CameraRoot*>(pNamed->pCamera)
                              ->Cast(engine::MakeTypeObject(engine::pCubeQueryType, engine::pCubeQueryTypeVtable));
    if (pCamera != nullptr) eye = static_cast<const sead::Camera*>(pCamera)->getWorldPosByMatrix();
}

void PrecomputedCulling::CollectPositions(PrecomputedCullingPositions* pPositions, bool isEventRunning) {
    pPositions->Add(eye);
    bool isSecondHeightOff = true;
    if (s_pGameData != nullptr && s_pGameData->GetBool(&isSecondHeightOff, kNoSecondHeightFlag) && !isSecondHeightOff) {
        sead::FixedSafeString<0x40> stageName;
        const PlayerComponent1f* pComponent = GetPlayerComponent1f();
        if (pComponent != nullptr && GetStageName(&stageName) &&
            !std::string_view(stageName.cstr()).starts_with(kNoSecondHeightStage) && !isEventRunning &&
            !((pComponent->unk9bc & 1) != 0 && (pComponent->unk9bd & 1) == 0) && !nn::util::math::isnan(secondEye.x) &&
            !nn::util::math::isnan(eye.x)) {
            pPositions->Add({eye.x, secondEye.y, eye.z});
        }
    }
    nn::os::LockMutex(&basePositionMutex);
    for (s32 i = 0; i < basePositions.count; ++i) pPositions->Add(basePositions.Get(i));
    nn::os::UnlockMutex(&basePositionMutex);
}

}  // namespace game
