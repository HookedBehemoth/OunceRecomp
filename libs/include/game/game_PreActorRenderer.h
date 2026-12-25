#pragma once

#include "engine/engine_Boundary.h"
#include "game/game_ActorJudge.h"
#include "game/game_PreActorBakes.h"
#include "game/game_TaskQueue.h"
#include "gsys/gsys_ModelViews.h"
#include "nn/os/os_Mutex.h"
#include "nn/os/os_ReaderWriterLock.h"
#include "nn/types.h"
#include "nn/util/util_EnumFlags.h"
#include "sead/sead_Buffer.h"

namespace gsys {
struct ModelGroup;      // gsys_ModelGroup.h
struct ModelUnit;       // gsys_ModelUnit.h
struct ResourceSlot;    // gsys_ModelUnit.h
}

namespace game {

/// The flags of a range's count word (countAndFlags), above its count
enum class PreActorRangeFlag : u16 {
    ModelReady = 0x4000,    // the group's type model was ready (the group's word only)
    HasParents = 0x8000,
};
NN_UTIL_ENUM_FLAGS(PreActorRangeFlag)

/// The collected placements of one type (a free one holds the next free one)
union PreActorGroup {
    static constexpr u16 CountMask = 0x3fff;

    struct Range {
        u16 typeIndex;       // +0x0
        u16 first;           // +0x2: its first placement in the collected list
        u16 countAndFlags;   // +0x4: the count (CountMask) and PreActorRangeFlag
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

/// The game's push to a loading queue: false when the queue has no room (TaskQueue::Push)
GUEST_CALL(actor_preactor_queue_push) bool PushPreActorTask(TaskQueue<PreActorRenderInfo>& queue, PreActorRenderInfo* pInfo);

/// The effect links of the collected placements (the effect link manager's part at +0x160; what it keeps of them is
/// the game's)
struct PreActorSlotObserver {
    /// A displayed placement that no other one hides
    GUEST_CALL(vfx_elink_preactor_add) void Add(ActorSlot& slot);
    /// After the frame's placements
    GUEST_CALL(vfx_elink_preactor_update) void Update();
    /// Once a frame, before the placements
    void BeginFrame();

    u32 unk00 = 0;       // unk04 below it: the frames count, else it stops (no writer known)
    u32 unk04 = 0;       // (no writer known)
    u32 frame = 0;       // +0x08
    u8 isStopped = 0;    // +0x0c: 1 once unk04 reaches unk00
};
static_assert(NN_OFFSETOF(PreActorSlotObserver, isStopped) == 0xc);

/// The effect link manager (its own parts are not ported)
struct PreActorEffectLinks {
    u8 reserved000[0x160] = {};
    PreActorSlotObserver observer;   // +0x160
};
static_assert(NN_OFFSETOF(PreActorEffectLinks, observer) == 0x160);

/// A model that placements are attached to
struct PreActorAttachment;
struct PreActorParent {
    u8 reserved000[0xe8] = {};
    nn::util::MatrixRowMajor4x3f outer{};    // +0xe8: applied last
    u8 reserved118[0x1a8 - 0x118] = {};
    nn::util::MatrixRowMajor4x3f inner{};    // +0x1a8
    const PreActorAttachment* pAttachedA = nullptr;   // +0x1d8: either set: a model unit on it is hidden
    const PreActorAttachment* pAttachedB = nullptr;   // +0x1e0
};
static_assert(NN_OFFSETOF(PreActorParent, pAttachedA) == 0x1d8);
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

/// What the pre-actors read of the physics system (engine::pPhysicsSystem): its world's list of parents
struct PreActorPhysicsWorld {
    u8 reserved000[0x30] = {};
    f32 timeStep = 0.0f;                      // +0x030: the step the bodies' motion is scaled by
    u8 reserved034[0x130 - 0x34] = {};
    PreActorParentList* pParents = nullptr;   // +0x130
};
struct PreActorPhysicsSystem {
    u8 reserved000[0xc0] = {};
    PreActorPhysicsWorld* pWorld = nullptr;   // +0xc0
};
static_assert(NN_OFFSETOF(PreActorPhysicsWorld, pParents) == 0x130);
static_assert(NN_OFFSETOF(PreActorPhysicsSystem, pWorld) == 0xc0);

/// Where a placement's instance is: its matrix (with its parent's, when it has one) and its scale
void PlaceInstance(gsys::ModelInstance& instance, const ActorSlot& slot, PreActorParentList* pParents);

/// The placement a pre-actor's instance holds where other instances hold their resource
inline ActorSlot* GetInstanceSlot(const gsys::ModelInstance& instance) {
    return reinterpret_cast<ActorSlot*>(const_cast<gsys::LodInstanceResource*>(instance.pResource));
}
/// A number from 0 to 1 that belongs to a placement: the hash of its id's decimal digits
GUEST_REPLACE(actor_placement_random) f32 CalcPlacementRandom(u64 id);

/// A type's placements in a list
struct PreActorRange {
    static constexpr u16 CountMask = 0x3fff;

    u16 first = 0;           // +0x0
    u16 countAndFlags = 0;   // +0x2: the count (CountMask) and PreActorRangeFlag::HasParents
};
static_assert(sizeof(PreActorRange) == 4);

/// The displayed placements of a frame. One list is drawn while the other one is filled.
struct PreActorList {
    static constexpr s32 AnimatedMax = 256;

    gsys::ModelGroup* pGroup = nullptr;                     // +0x000: the types' models
    nn::os::MutexType mutex;                                // +0x008
    sead::Buffer<PreActorRecord> records{};                 // +0x028
    sead::Buffer<gsys::ModelInstance> instances{};          // +0x038: the placements' without a parent
    sead::Buffer<gsys::ModelInstance> parentInstances{};    // +0x048: the ones' with a parent
    sead::Buffer<gsys::ModelInstance*> instancePointers{};  // +0x058: by record
    sead::Buffer<PreActorRange> ranges{};                   // +0x068: by type
    u16 animatedHeads[AnimatedMax] = {};                    // +0x078: the group's heads of the animated models
    u16 animatedCount = 0;                                  // +0x278
    u8 reserved27a[6] = {};

    /// The records from the first on are no placement's.
    void ClearRecords(s32 first);
};
static_assert(NN_OFFSETOF(PreActorList, records) == 0x28);
static_assert(NN_OFFSETOF(PreActorList, ranges) == 0x68);
static_assert(NN_OFFSETOF(PreActorList, animatedCount) == 0x278);
static_assert(sizeof(PreActorList) == 0x280);

/// The records a list callback is told of (the padding is left as it is)
struct PreActorRecordSpan {
    s32 count;                  // +0x00
    u32 reserved04;
    PreActorRecord* pRecords;   // +0x08: null with no record
};
static_assert(sizeof(PreActorRecordSpan) == 0x10);

/// Told of the list's records when it is filled (an engine object; its class is not known)
struct GUEST_CLASS() PreActorListCallback {
    GUEST_VIRTUAL(0x0) void Invoke(PreActorRecordSpan* pSpan);
    GUEST_VIRTUAL(0x8) bool IsSet();

    u8 reserved00[8] = {};   // +0x00: the game's table
};

struct ActorLinkUnits;

/// The placement manager's flags (+0x268)
enum class PlacementManagerFlag : u8 {
    EveryLoadByReference = 1u << 0,
};
NN_UTIL_ENUM_FLAGS(PlacementManagerFlag)

/// The placements' manager (PlacementMgr; gsys's SceneModelManager is the same object): their types and links
struct PlacementManager {
    /// A type's model when it is loaded and ready; null: none
    GUEST_CALL(actor_preactor_type_model) gsys::ModelUnit* GetTypeModel(u32 typeIndex) const;

    u8 reserved000[8] = {};
    ActorLinkUnits* pLinkUnits = nullptr;          // +0x008: actor_link_unit_view_bit0's
    u8 reserved010[0xa0 - 0x10] = {};
    sead::Buffer<ActorInfo> infos{};               // +0x0a0: by type
    sead::Buffer<gsys::ResourceSlot> types{};      // +0x0b0: the types' models
    u8 reserved0c0[0x260 - 0xc0] = {};
    const ActorLinkTable* pLinks = nullptr;        // +0x260
    PlacementManagerFlag flags268{};               // +0x268
};
static_assert(NN_OFFSETOF(PlacementManager, pLinkUnits) == 0x08);
static_assert(NN_OFFSETOF(PlacementManager, infos) == 0xa0);
static_assert(NN_OFFSETOF(PlacementManager, types) == 0xb0);
static_assert(NN_OFFSETOF(PlacementManager, pLinks) == 0x260);
static_assert(NN_OFFSETOF(PlacementManager, flags268) == 0x268);

__attribute__((weak)) extern const PlacementManager* const s_pPlacementManager;
__attribute__((weak)) extern PreActorEffectLinks* const s_pPreActorEffectLinks;

/// The pre-actor renderer's flags (+0x600)
enum class PreActorRendererFlag : u32 {
    NoLoads = 1u << 2,
    Unk7 = 1u << 7,         // cleared when a list is finished (and NoModels is not set)
    NoModels = 1u << 8,     // the group stays as it is
};
NN_UTIL_ENUM_FLAGS(PreActorRendererFlag)

/// The pre-actors' renderer: loads the types and groups the displayed placements by type into the list that is not
/// drawn
class PreActorRenderer {
public:
    /// actor_preactor_render_update: the frame's placements collected and their types' loads queued; when the drawn
    /// list is taken, the other one filled from them. False when no list was filled (or there is no manager).
    GUEST_REPLACE(actor_preactor_render_update) bool Update(const sead::Buffer<ActorSlot*>& frameSlots);

    u8 reserved000[8] = {};
    nn::os::MutexType listMutex;               // +0x008: of the two list indices
    PreActorList lists[2];                     // +0x028
    u8 drawnList = 0;                          // +0x528
    u8 filledList = 0;                         // +0x529
    u8 isListLocked = 0;                       // +0x52a: 1: no list is filled
    u8 reserved52b[0x538 - 0x52b] = {};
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
    PreActorRendererFlag flags600{};     // +0x600
    u8 reserved604[0x6a8 - 0x604] = {};
    PreActorListCallback listCallback;   // +0x6a8

private:
    /// The placements to display and the types to load, of the frame's placements
    void CollectSlots(const sead::Buffer<ActorSlot*>& frameSlots, ActorJudge& judge, PreActorSlotObserver* pObserver);
    void JudgeTypeLoad(ActorSlot& slot, ActorJudge& judge);
    /// The placement is displayed and the one that refers to it hides it
    bool IsHiddenByReference(const ActorSlot& slot) const;
    /// (the collected placements sorted)
    bool ContainsSlot(const ActorSlot& slot) const;
    /// The types to load, the nearest first, to the loading thread
    void QueueLoads();
    /// The collected placements by type, then by address, both descending
    void SortSlots();
    /// A group for each type
    void GroupSlots();
    void AddGroup(u32 typeIndex, s32 first, s32 count, bool hasParents, s32 parentsBefore);
    /// The types whose files are read to the loading thread
    void QueueFinishes();

    /// The list's records and instances from the groups; returns the number of records
    s32 FillList(u32 listIndex, PreActorParentList* pParents, PreActorBakes& bakes);
    void FillGroup(PreActorGroup& group, u32 listIndex, PreActorParentList* pParents, PreActorBakes& bakes);
    void FillRecord(PreActorRecord& record, gsys::ModelInstance& instance, ActorSlot& slot, bool hasModel,
                    u32 listIndex) const;
    /// The instance's draw flag, and the placement's State_Unk14 when the placement that refers to it hides it
    void SetDrawn(gsys::ModelInstance& instance, ActorSlot& slot) const;
    /// The callback told, and the filled list's models into its group
    void FinishList(u32 listIndex, s32 recordCount);
    void RegisterModels(PreActorList& list);

    f32 GetLoadRank(const PreActorRenderInfo& info) const;
    u32 GetTypeSlot(u32 typeIndex) const { return typeIndex < static_cast<u32>(typeCount) ? typeIndex : 0; }
};
static_assert(NN_OFFSETOF(PreActorRenderer, lists) == 0x28);
static_assert(NN_OFFSETOF(PreActorRenderer, drawnList) == 0x528);
static_assert(NN_OFFSETOF(PreActorRenderer, isListLocked) == 0x52a);
static_assert(NN_OFFSETOF(PreActorRenderer, infoCount) == 0x568);
static_assert(NN_OFFSETOF(PreActorRenderer, pTypeDistances) == 0x590);
static_assert(NN_OFFSETOF(PreActorRenderer, mutex) == 0x5a8);
static_assert(NN_OFFSETOF(PreActorRenderer, ppSlots) == 0x5d0);
static_assert(NN_OFFSETOF(PreActorRenderer, pFreeGroups) == 0x5e8);
static_assert(NN_OFFSETOF(PreActorRenderer, flags600) == 0x600);
static_assert(NN_OFFSETOF(PreActorRenderer, listCallback) == 0x6a8);

}  // namespace game
