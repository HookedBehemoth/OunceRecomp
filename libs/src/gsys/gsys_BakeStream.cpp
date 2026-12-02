#include "gsys/gsys_BakeStream.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <iterator>

#include "nn/util/util_Sort.h"

namespace gsys {

const agl::utl::ParameterTypeId BakeSceneLayerConfigTypeId{&BakeSceneLayerConfigTypeId};
const agl::utl::ParameterTypeId BakeGridEntryTypeId{&BakeGridEntryTypeId};
const agl::utl::ParameterTypeId BakeNamedEntryTypeId{&BakeNamedEntryTypeId};

namespace {

constexpr s32 CandidateCountMax = 32;
constexpr s32 CandidateCapacity = CandidateCountMax + 1;   // with the extra file
constexpr s32 WantedCountMax = 16;
constexpr s32 HeapAlignment = 8;
constexpr f32 SnapSize = 5.0f;
constexpr s32 WindowMargin = 7;
constexpr u32 NoPosition = 0x7fc00000;
constexpr f32 AlwaysBonus = 2.0f;   // for the files loaded by their distance
constexpr f32 ExtraPriority = 100.0f;
const char* const LevelNames[] = {"G", "G1"};

/// A grid of cells from the stage's corner
struct CellGrid {
    s32 size;
    f32 half;
};
constexpr CellGrid FineGrid{125, 62.5f};
constexpr CellGrid CoarseGrid{1000, 500.0f};

struct Ground {
    f32 x;
    f32 z;
};

struct Candidate {
    BakeFileKey key;
    sead::FixedSafeString<4> name;   // the named files' (cut to 3 characters)
    u8 isTaken = 0;                  // a slot holds it, or it was tried
};

/// A candidate's place in the sort: the higher, the sooner
struct Order {
    f32 priority;
    f32 levelPriority;
    s32 index;
};

bool IsBefore(const Order& a, const Order& b) {
    if (a.levelPriority != b.levelPriority) return a.levelPriority > b.levelPriority;
    return a.priority > b.priority;
}

struct CandidateList {
    Candidate candidates[CandidateCapacity];
    Order orders[CandidateCapacity];
    s32 count = 0;

    bool IsFull() const { return count >= CandidateCountMax; }
    Candidate& Add(const BakeFileKey& key, f32 priority, f32 levelPriority) {
        Candidate& candidate = candidates[count];
        candidate.key = key;
        orders[count] = {priority, levelPriority, count};
        ++count;
        return candidate;
    }
};

// The stage

struct StageBox {
    s32 minX;
    s32 minZ;
    s32 maxX;
    s32 maxZ;

    explicit StageBox(const GameBancParam& stage) {
        const auto& min = agl::utl::GetInheritedValue(&stage, &GameBancParam::worldAabbMin,
                                                      &GameBancParam::ownWorldAabbMin, GameBancParamTypeId);
        const auto& max = agl::utl::GetInheritedValue(&stage, &GameBancParam::worldAabbMax,
                                                      &GameBancParam::ownWorldAabbMax, GameBancParamTypeId);
        minX = min[0];
        minZ = min[2];
        maxX = max[0];
        maxZ = max[2];
    }

    /// The cells lie around the world's origin
    Ground GetCentre(s32 x, s32 z, const CellGrid& grid) const {
        const f32 halfX = static_cast<f32>(maxX - minX) / 2.0f;
        const f32 halfZ = static_cast<f32>(maxZ - minZ) / 2.0f;
        const f32 size = static_cast<f32>(grid.size);
        return {static_cast<f32>(x) * size - halfX + grid.half, static_cast<f32>(z) * size - halfZ + grid.half};
    }
    bool Contains(const Ground& point) const {
        return static_cast<f32>(minX) <= point.x && point.x <= static_cast<f32>(maxX) &&
               static_cast<f32>(minZ) <= point.z && point.z <= static_cast<f32>(maxZ);
    }
    /// From a point to a cell's centre, the cells counted from the stage's corner (not as GetCentre); at least 1
    f32 GetDistance(const Ground& from, s32 x, s32 z, const CellGrid& grid) const {
        const f32 size = static_cast<f32>(grid.size);
        const f32 dx = from.x - grid.half - static_cast<f32>(minX) - static_cast<f32>(x) * size;
        const f32 dz = from.z - grid.half - static_cast<f32>(minZ) - static_cast<f32>(z) * size;
        return std::max(std::sqrt(dx * dx + dz * dz), 1.0f);
    }
};

// The windows of cells

f32 Snap(f32 value) {
    return static_cast<f32>(static_cast<s32>(std::floor(value * (1.0f / SnapSize) + 0.5f))) * SnapSize;
}

/// The window's first cell; it stays until the position is clearly past the window's edge
s32 MoveWindow(s32 first, bool isPlaced, f32 position, s32 min, s32 cellSize) {
    const s32 offset = static_cast<s32>(position);
    const s32 wanted = (offset - min) / cellSize;
    if (!isPlaced || wanted == first) return wanted;
    const s32 edge = min + first * cellSize;
    const bool isPast = wanted > first ? offset >= edge + WindowMargin : offset <= edge - WindowMargin;
    return isPast ? wanted : first;
}

bool IsInWindow(s32 cell, s32 first, s32 count) {
    return first <= cell && cell < first + count;
}

// The candidates

/// The entries of a group, the last parent's first, until one refuses
template <typename T, typename Func>
void ForEachEntry(const ParamObjGroup<T>& group, Func&& func) {
    s32 depth = 0;
    for (const ParamObjGroup<T>* pGroup = group.pNext; pGroup != nullptr; pGroup = pGroup->pNext) ++depth;
    for (; depth >= 0; --depth) {
        const ParamObjGroup<T>* pGroup = &group;
        for (s32 i = 0; i < depth; ++i) pGroup = pGroup->pNext;
        for (s32 i = 0; i < static_cast<s32>(pGroup->count); ++i) {
            if (!func(*pGroup->ppObjs[i])) return;
        }
    }
}

struct FineWindow {
    s32 x;
    s32 z;
    s32 count;
};

/// The entry's file, when the position asks for it; null: it does not
template <typename T>
Candidate* AddFine(CandidateList& list, const T& entry, u8 flags, const StageBox& box, const FineWindow& window,
                   const Ground& position, bool isAlways) {
    const s32 x = entry.GetX();
    const s32 z = entry.GetZ();
    const Ground centre = box.GetCentre(x, z, FineGrid);
    if (!box.Contains(centre)) return nullptr;
    const f32 loadDistance = entry.GetLoadDistance();
    if (loadDistance > 0.0f) {
        const f32 dx = position.x - centre.x;
        const f32 dz = position.z - centre.z;
        if (!(dx * dx + dz * dz <= loadDistance * loadDistance)) return nullptr;
    } else if (!IsInWindow(x, window.x, window.count) || !IsInWindow(z, window.z, window.count)) {
        return nullptr;
    }
    if (list.IsFull()) return nullptr;
    const f32 priority = 1.0f / box.GetDistance(position, x, z, FineGrid);
    return &list.Add({x, z, 0, flags}, isAlways || loadDistance > 0.0f ? priority + AlwaysBonus : priority, 1.0f);
}

void AddCoarse(CandidateList& list, const StageBox& box, s32 firstX, s32 firstZ, s32 count, const Ground& position) {
    for (s32 z = firstZ; z < firstZ + count; ++z) {
        for (s32 x = firstX; x < firstX + count; ++x) {
            if (!box.Contains(box.GetCentre(x, z, CoarseGrid))) continue;
            if (list.IsFull()) return;
            list.Add({x, z, 1}, 1.0f / box.GetDistance(position, x, z, CoarseGrid), 0.0f);
        }
    }
}

// The slots

/// Keeps the wanted files' slots, frees the ones the loader has dropped
void KeepSlots(BakeStream& stream, Candidate* const* ppWanted, s32 wantedCount) {
    bool isKept[WantedCountMax] = {};
    Candidate* pKept[WantedCountMax] = {};
    const s32 slotCount = stream.slotUsed.size();
    for (s32 i = 0; i < wantedCount; ++i) {
        for (s32 slot = 0; slot < slotCount; ++slot) {
            if (stream.slotUsed[slot] != 1 || stream.slotKeys.get(slot) != ppWanted[i]->key) continue;
            const s32 kept = slot < WantedCountMax ? slot : 0;
            isKept[kept] = true;
            pKept[kept] = ppWanted[i];
            break;
        }
    }
    for (s32 slot = 0; slot < slotCount; ++slot) {
        if (stream.slotUsed[slot] != 1) continue;
        BakeFileSlot& file = stream.slots.get(slot);
        if (file.state == BakeFileSlot::State_Free) {
            stream.slotUsed[slot] = 0;
            continue;
        }
        const s32 kept = slot < WantedCountMax ? slot : 0;
        file.isWanted = isKept[kept] ? 1 : 0;
        if (isKept[kept] && pKept[kept] != nullptr) pKept[kept]->isTaken = 1;
    }
}

bool RequestFile(BakeStream& stream, BakeFileSlot& file, Candidate& wanted) {
    if ((wanted.key.flags & BakeFileKey::Flag_Extra) != 0) {
        stream.extraPath.terminate();
        return file.state == BakeFileSlot::State_Free && file.request.Request(stream.extraPath);
    }
    sead::FixedSafeString<256> path;
    stream.path.terminate();
    const char* pName = wanted.key.level < std::size(LevelNames) ? LevelNames[wanted.key.level] : "";
    if ((wanted.key.flags & BakeFileKey::Flag_Named) != 0) {
        wanted.name.terminate();
        pName = wanted.name.cstr();
    }
    path.format(stream.path.cstr(), pName, wanted.key.x, wanted.key.z);
    path.terminate();
    return file.state == BakeFileSlot::State_Free && file.request.Request(path);
}

/// Requests the files no slot holds, each in the first free slot
void RequestFiles(BakeStream& stream, Candidate* const* ppWanted, s32 wantedCount) {
    for (s32 i = 0; i < wantedCount; ++i) {
        Candidate& wanted = *ppWanted[i];
        if ((wanted.isTaken & 1) != 0) continue;
        s32 slot = 0;
        while (slot < stream.slotUsed.size() && stream.slotUsed[slot] == 1) ++slot;
        if (slot >= stream.slotUsed.size()) return;
        stream.slotKeys.get(slot) = wanted.key;
        BakeFileSlot& file = stream.slots.get(slot);
        if (RequestFile(stream, file, wanted)) {
            file.state = BakeFileSlot::State_Requested;
            file.isWanted = 1;
            stream.slotUsed.get(slot) = 1;
        }
        wanted.isTaken = 1;
    }
}

bool IsPosition(const nn::util::Float3& position) {
    return std::bit_cast<u32>(position.x) != NoPosition;
}

const BakeSceneLayerConfig* GetConfig(const GameBancParamResource& resource) {
    return static_cast<const BakeSceneLayerConfig*>(
        static_cast<const agl::utl::ParameterObjHeader*>(resource.pParam));
}

}  // namespace

// The parameters

s32 BakeGridEntry::GetX() const {
    return agl::utl::GetInheritedValue(this, &BakeGridEntry::x, &BakeGridEntry::ownX, BakeGridEntryTypeId);
}

s32 BakeGridEntry::GetZ() const {
    return agl::utl::GetInheritedValue(this, &BakeGridEntry::z, &BakeGridEntry::ownZ, BakeGridEntryTypeId);
}

f32 BakeGridEntry::GetLoadDistance() const {
    return agl::utl::GetInheritedValue(this, &BakeGridEntry::loadDistance, &BakeGridEntry::ownLoadDistance,
                                       BakeGridEntryTypeId);
}

s32 BakeNamedEntry::GetX() const {
    return agl::utl::GetInheritedValue(this, &BakeNamedEntry::x, &BakeNamedEntry::ownX, BakeNamedEntryTypeId);
}

s32 BakeNamedEntry::GetZ() const {
    return agl::utl::GetInheritedValue(this, &BakeNamedEntry::z, &BakeNamedEntry::ownZ, BakeNamedEntryTypeId);
}

f32 BakeNamedEntry::GetLoadDistance() const {
    return agl::utl::GetInheritedValue(this, &BakeNamedEntry::loadDistance, &BakeNamedEntry::ownLoadDistance,
                                       BakeNamedEntryTypeId);
}

const char* BakeNamedEntry::GetName() const {
    return agl::utl::GetInheritedValue(this, &BakeNamedEntry::pName, &BakeNamedEntry::ownName, BakeNamedEntryTypeId);
}

const ParamObjGroup<BakeGridEntry>& BakeSceneLayerConfig::GetGrid() const {
    return agl::utl::GetInheritedValue(this, &BakeSceneLayerConfig::grid, &BakeSceneLayerConfig::ownGrid,
                                       BakeSceneLayerConfigTypeId);
}

const ParamObjGroup<BakeNamedEntry>& BakeSceneLayerConfig::GetNamed() const {
    return agl::utl::GetInheritedValue(this, &BakeSceneLayerConfig::named, &BakeSceneLayerConfig::ownNamed,
                                       BakeSceneLayerConfigTypeId);
}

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

void BakeStream::UpdateGrid(const nn::util::Float3& position) {
    const GameBancParam& stage = *pStage->pParam;
    const u8 hasCoarse = agl::utl::GetInheritedValue(&stage, &GameBancParam::isEnableBakeTextureLOD,
                                                     &GameBancParam::ownIsEnableBakeTextureLOD, GameBancParamTypeId);
    const s32 count = hasCoarse != 0 ? 3 : 4;
    const StageBox box(stage);
    const Ground snapped{Snap(position.x), Snap(position.z)};

    const bool isPlaced = hasWindows != 0;
    const f32 fineOffset = static_cast<f32>(FineGrid.size / 2 - count * FineGrid.size / 2);
    const f32 coarseOffset = static_cast<f32>((1 - count) * CoarseGrid.size / 2);
    fineX = MoveWindow(fineX, isPlaced, snapped.x + fineOffset, box.minX, FineGrid.size);
    fineZ = MoveWindow(fineZ, isPlaced, snapped.z + fineOffset, box.minZ, FineGrid.size);
    coarseX = MoveWindow(coarseX, isPlaced, snapped.x + coarseOffset, box.minX, CoarseGrid.size);
    coarseZ = MoveWindow(coarseZ, isPlaced, snapped.z + coarseOffset, box.minZ, CoarseGrid.size);
    hasWindows = 1;

    const FineWindow window{fineX, fineZ, count};
    const BakeSceneLayerConfig* pLayers = pConfig != nullptr ? GetConfig(*pConfig) : nullptr;
    CandidateList list;
    if (pLayers != nullptr) {
        ForEachEntry(pLayers->GetGrid(), [&](const BakeGridEntry& entry) {
            AddFine(list, entry, 0, box, window, snapped, false);
            return true;
        });
    }
    if ((hasCoarse & 1) != 0) AddCoarse(list, box, coarseX, coarseZ, count, snapped);
    if (pLayers != nullptr) {
        ForEachEntry(pLayers->GetNamed(), [&](const BakeNamedEntry& entry) {
            if (Candidate* pAdded = AddFine(list, entry, BakeFileKey::Flag_Named, box, window, snapped, true)) {
                pAdded->name.copy(entry.GetName());
            }
            return true;
        });
    }
    if (loadsExtra != 0) list.Add({0, 0, 0, BakeFileKey::Flag_Extra}, ExtraPriority, ExtraPriority);

    nn::util::Sort(list.orders, list.orders + list.count, IsBefore);
    const s32 wantedCount = std::min(list.count, WantedCountMax);
    Candidate* pWanted[WantedCountMax] = {};
    for (s32 i = 0; i < wantedCount; ++i) pWanted[i] = &list.candidates[list.orders[i].index];
    KeepSlots(*this, pWanted, wantedCount);
    RequestFiles(*this, pWanted, wantedCount);
}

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
