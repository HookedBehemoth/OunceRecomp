#pragma once

#include "game/game_ActorJudge.h"
#include "game/game_TaskQueue.h"
#include "gsys/gsys_ModelViews.h"
#include "nn/os/os_Mutex.h"
#include "nn/os/os_ReaderWriterLock.h"
#include "nn/types.h"

namespace game {

/// The collected placements of one type (a free one holds the next free one)
union PreActorGroup {
    static constexpr u16 CountMask = 0x3fff;
    static constexpr u16 Flag_HasParents = 0x8000;

    struct Range {
        u16 typeIndex;       // +0x0
        u16 first;           // +0x2: its first placement in the collected list
        u16 countAndFlags;   // +0x4
        u16 parentsBefore;   // +0x6: the placements with a parent in the groups before it
    };

    Range range;
    PreActorGroup* pNextFree;
};
static_assert(sizeof(PreActorGroup) == 8);

/// The loading thread's work
struct PreActorLoader {
    u8 reserved00[0x30] = {};
    TaskQueue<PreActorRenderInfo> loads;      // +0x30
    u8 reserved50[8] = {};
    TaskQueue<PreActorRenderInfo> finishes;   // +0x58
};
static_assert(NN_OFFSETOF(PreActorLoader, finishes) == 0x58);

/// An object told of every collected placement (what it keeps of them is not known)
struct PreActorSlotObserver {
    /// (not ported)
    void Add(ActorSlot& slot);
    void Update();
    /// Once a frame, before the placements
    void BeginFrame();

    u32 unk00 = 0;
    u32 unk04 = 0;
    u32 frame = 0;       // +0x08
    u8 isStopped = 0;    // +0x0c: 1 once unk04 reaches unk00
};
static_assert(NN_OFFSETOF(PreActorSlotObserver, isStopped) == 0xc);

/// A model that placements are attached to
struct PreActorParent {
    u8 reserved000[0xe8] = {};
    nn::util::MatrixRowMajor4x3f outer{};    // +0xe8: applied last
    u8 reserved118[0x1a8 - 0x118] = {};
    nn::util::MatrixRowMajor4x3f inner{};    // +0x1a8
};
static_assert(NN_OFFSETOF(PreActorParent, outer) == 0xe8);
static_assert(NN_OFFSETOF(PreActorParent, inner) == 0x1a8);

/// The models that placements are attached to, by ActorSlot::parentIndex
struct PreActorParentList {
    struct Entry {
        const PreActorParent* pParent;   // null: none
        u8 reserved08[0x18];
    };

    /// The parent's matrices; no such parent: the identity
    nn::util::MatrixRowMajor4x3f GetOuter(u32 index);
    nn::util::MatrixRowMajor4x3f GetInner(u32 index);

    u8 reserved00[8] = {};
    nn::os::MutexType mutex;          // +0x08
    u32 count = 0;                    // +0x28
    const Entry* pEntries = nullptr;  // +0x30

private:
    const PreActorParent* Find(u32 index);
};
static_assert(NN_OFFSETOF(PreActorParentList, count) == 0x28);
static_assert(NN_OFFSETOF(PreActorParentList, pEntries) == 0x30);

/// Where a placement's instance is: its matrix (with its parent's, when it has one) and its scale
void PlaceInstance(gsys::ModelInstance& instance, const ActorSlot& slot, PreActorParentList* pParents);

/// The placement's opacity while it appears or goes, and its instance's. pSlot null: nothing.
void UpdateInstanceFade(gsys::ModelInstance& instance, ActorSlot* pSlot, const nn::g3d::ShapeMemberTable& table);
/// (not ported: a virtual of an engine object) The slot's opacity, under 1 while it fades
f32 GetSlotOpacity(const ActorSlot& slot);
/// The default one: whole after ten frames
inline f32 CalcSlotOpacity(const ActorSlot& slot) { return static_cast<f32>(slot.fade) * 0.1f; }
/// A number from 0 to 1 that belongs to a placement: the hash of its id's decimal digits
f32 CalcPlacementRandom(u64 id);

/// The pre-actors' renderer, the part that loads the types and groups the displayed placements by type
class PreActorRenderer {
public:
    static constexpr u32 Flag600_NoLoads = 1u << 2;

    /// The placements to display and the types to load, of the frame's placements
    void CollectSlots(ActorSlot* const* ppFrameSlots, s32 frameSlotCount, ActorJudge& judge,
                      PreActorSlotObserver* pObserver);
    /// The types to load, the nearest first, to the loading thread
    void QueueLoads();
    /// The types whose files are read to the loading thread
    void QueueFinishes();
    /// The instance's draw flag, and the placement's Flag98_Unk14 when the placement that refers to it hides it
    void SetDrawn(gsys::ModelInstance& instance, ActorSlot& slot) const;
    /// (the collected placements sorted)
    bool ContainsSlot(const ActorSlot& slot) const;
    /// The collected placements by type, then by address, both descending
    void SortSlots();
    /// A group for each type
    void GroupSlots();

    u8 reserved000[0x538] = {};
    nn::os::ReaderWriterLockType infoLock;     // +0x538
    s32 infoCount = 0;                         // +0x568
    u8 reserved56c[4] = {};
    PreActorRenderInfo** ppInfos = nullptr;    // +0x570
    s32 loadCount = 0;                         // +0x578
    s32 loadCapacity = 0;                      // +0x57c
    PreActorRenderInfo** ppLoads = nullptr;    // +0x580
    s32 typeCount = 0;                         // +0x588
    u8 reserved58c[4] = {};
    f32* pTypeDistances = nullptr;             // +0x590: by type index: the load's rank, infinite: no placement
    u8 reserved598[0x10] = {};
    nn::os::MutexType mutex;             // +0x5a8
    s32 slotCount = 0;                   // +0x5c8
    s32 slotCapacity = 0;                // +0x5cc
    ActorSlot** ppSlots = nullptr;       // +0x5d0: the collected placements
    s32 groupCount = 0;                  // +0x5d8
    s32 groupCapacity = 0;               // +0x5dc
    PreActorGroup** ppGroups = nullptr;  // +0x5e0
    PreActorGroup* pFreeGroups = nullptr;   // +0x5e8
    u8 reserved5f0[8] = {};
    PreActorLoader* pLoader = nullptr;   // +0x5f8
    u32 flags600 = 0;                    // +0x600: Flag600_*

private:
    bool IsHiddenByReference(const ActorSlot& slot) const;
    void JudgeTypeLoad(ActorSlot& slot, ActorJudge& judge);
    u32 GetTypeSlot(u32 typeIndex) const { return typeIndex < static_cast<u32>(typeCount) ? typeIndex : 0; }
    f32 GetLoadRank(const PreActorRenderInfo& info) const;
    void AddGroup(u32 typeIndex, s32 first, s32 count, bool hasParents, s32 parentsBefore);
};
static_assert(NN_OFFSETOF(PreActorRenderer, infoCount) == 0x568);
static_assert(NN_OFFSETOF(PreActorRenderer, pTypeDistances) == 0x590);
static_assert(NN_OFFSETOF(PreActorRenderer, mutex) == 0x5a8);
static_assert(NN_OFFSETOF(PreActorRenderer, ppSlots) == 0x5d0);
static_assert(NN_OFFSETOF(PreActorRenderer, pFreeGroups) == 0x5e8);
static_assert(NN_OFFSETOF(PreActorRenderer, flags600) == 0x600);

}  // namespace game
