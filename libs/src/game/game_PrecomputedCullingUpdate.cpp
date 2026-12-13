// The precomputed culling's update: the stage's box file, the positions, the lists that load and go
#include <cstring>
#include <limits>
#include <new>
#include <string>
#include <string_view>

#include "game/game_ActorJudge.h"
#include "game/game_PrecomputedCulling.h"
#include "gsys/gsys_Env.h"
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

}  // namespace

bool PrecomputedCullingBoxFile::Acquire() {
    return nn::os::AtomicRef<s32>(useCount).fetch_add(1) >= 0;
}

void PrecomputedCullingBoxFile::Release() {
    nn::os::AtomicRef<s32>(useCount).fetch_sub(1);
}

bool PrecomputedCullingBoxFile::Close() {
    if (status == Status_None) return true;
    s32 expected = 0;
    if (!nn::os::AtomicRef<s32>(useCount).compare_exchange_strong(expected, Use_None)) return false;
    Reset();
    return true;
}

void PrecomputedCullingBoxFile::Reset() {
    load.Unload();
    status = Status_None;
    useCount = Use_None;
}

const char* PrecomputedCullingEvent::GetCutName() const {
    if (ppCuts == nullptr || cutIndex < 0 || cutIndex >= cutCount || ppCuts[cutIndex] == nullptr) return "";
    const Cut& cut = *ppCuts[cutIndex];
    cut.pName[cut.nameSize - 1] = '\0';
    return cut.pName;
}

void PrecomputedCulling::LoseLists() {
    flags48 &= ~Flag48_Loaded;
}

bool PrecomputedCulling::UpdateEvent() {
    const PrecomputedCullingEvent* pEvent = s_pPrecomputedCullingEvents->pRunning;
    const bool wasEvent = (flags48 & Flag48_WasEvent) != 0;
    if (wasEvent != (pEvent != nullptr)) if (s_pPlacementGrid != nullptr) s_pPlacementGrid->RequestDisplayUpdate();
    nn::os::AtomicRef<u32> flags(flags4c);
    if (pEvent == nullptr) {
        if (wasEvent) {
            nn::os::LockMutex(&basePositionMutex);
            basePositions.Clear();
            nn::os::UnlockMutex(&basePositionMutex);
        }
        flags48 &= ~Flag48_WasEvent;
        flags.fetch_and(~Flag4c_Off);
        return true;
    }
    flags48 |= Flag48_WasEvent;
    if ((flags4c & Flag4c_Off) == 0) {
        const char* pName = pEvent->GetCutName();
        for (const char* pCut : kUnculledCuts) {
            if (std::strcmp(pName, pCut) == 0) flags.fetch_or(Flag4c_Off);
        }
    }
    return (flags4c & Flag4c_Off) == 0;
}

void PrecomputedCulling::Update() {
    const bool isEnabled = (flags48 & Flag48_Enabled) != 0;
    if (isEnabled != ((flags48 & Flag48_WasEnabled) != 0)) if (s_pPlacementGrid != nullptr) s_pPlacementGrid->RequestDisplayUpdate();
    flags48 = isEnabled ? flags48 | Flag48_WasEnabled : flags48 & ~Flag48_WasEnabled;
    if (!UpdateEvent()) return;
    if ((flags48 & (Flag48_Enabled | Flag48_Loaded)) != (Flag48_Enabled | Flag48_Loaded)) return;

    gsys::GameBancParamResource* pResource = gsys::AcquireStageResource(*gsys::s_pStageOwner);
    if (pResource == nullptr) return;
    if (pResource->pParam != nullptr) UpdateStage(pResource);
    gsys::ReleaseStageResource(pResource, gsys::s_pReleaseQueue);
}

void PrecomputedCulling::UpdateStage(gsys::GameBancParamResource* pResource) {
    const bool isSameStage = pStage != nullptr && pStage->pParam == pResource->pParam;
    if (!isSameStage && !ChangeStage(pResource, gsys::s_pReleaseQueue)) return LoseLists();
    if (!UpdateState()) return;

    UpdateEye(s_pCullingCamera);
    if ((flags48 & Flag48_Unk17) != 0) {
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
    const bool isEventRunning = s_pPrecomputedCullingEvents->pRunning != nullptr;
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
    unkac.x = std::numeric_limits<f32>::quiet_NaN();
    candidateCount = 0;
    activeBoxes.Clear();
    previousBoxes.Clear();
    basePositions.Clear();
    keptBoxes.Clear();
    nn::os::AtomicRef<u32>(flags4c).fetch_and(~Flag4c_On);
    if (pStage != nullptr) gsys::ReleaseStageResource(pStage, pReleaseQueue);
    pStage = pResource;
    ++pStage->refCount;
    state = State_Clearing;
    return true;
}

bool PrecomputedCulling::UpdateState() {
    if (pStage == nullptr || pStage->pParam == nullptr) return false;
    switch (state) {
    case State_None:
        RequestBoxFile();
        return false;
    case State_Loading:
        FinishBoxFile();
        return false;
    case State_Clearing:
        ClearLists();
        return false;
    default:
        return state == State_Loaded;
    }
}

void PrecomputedCulling::RequestBoxFile() {
    pStage->pName[pStage->nameBufferSize - 1] = '\0';
    sead::FixedSafeString<0x100> path;
    path.format("PreComputedCulling/%s/Boxes.bbox", GetPrecomputedCullingStage(pStage->pName).c_str());
    state = pBoxFile->Request(path.cstr()) ? State_Loading : State_Failed;
}

void PrecomputedCulling::FinishBoxFile() {
    gsys::ResourceLoadHandle& load = pBoxFile->load;
    if (!load.IsLoadDone()) return;
    if (load.Update() && !load.IsFailed() && load.IsReady()) {
        pBoxFile->useCount = 0;
        pBoxFile->status = PrecomputedCullingBoxFile::Status_Ready;
        pBoxFile->pTable = reinterpret_cast<PrecomputedCullingBoxTable*>(load.pUnit->pResource);
        if (pBoxFile->pTable != nullptr) {
            state = State_Loaded;
            return;
        }
    }
    pBoxFile->Reset();
    state = State_Failed;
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
        state = State_None;
    }
    nn::os::UnlockMutex(&queueMutex);
    nn::os::UnlockMutex(&mutex);
}

void PrecomputedCulling::UpdateEye(const sead::Camera* pCamera) {
    if (pCamera != nullptr) eye = pCamera->getWorldPosByMatrix();
}

void PrecomputedCulling::CollectPositions(PrecomputedCullingPositions* pPositions, bool isEventRunning) {
    pPositions->Add(eye);
    bool isSecondHeightOff = true;
    if (s_pGameData != nullptr && s_pGameData->GetBool(&isSecondHeightOff, kNoSecondHeightFlag) &&
        !isSecondHeightOff) {
        sead::FixedSafeString<0x40> stageName;
        const PlayerComponent1f* pComponent = GetPlayerComponent1f();
        if (pComponent != nullptr && GetStageName(&stageName) &&
            !std::string_view(stageName.cstr()).starts_with(kNoSecondHeightStage) && !isEventRunning &&
            !((pComponent->unk9bc & 1) != 0 && (pComponent->unk9bd & 1) == 0) && !nn::util::math::isnan(unkac.x) &&
            !nn::util::math::isnan(eye.x)) {
            pPositions->Add({eye.x, unkac.y, eye.z});
        }
    }
    nn::os::LockMutex(&basePositionMutex);
    for (s32 i = 0; i < basePositions.count; ++i) pPositions->Add(basePositions.Get(i));
    nn::os::UnlockMutex(&basePositionMutex);
}

}  // namespace game
