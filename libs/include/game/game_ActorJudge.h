#pragma once

#include "engine/engine_Boundary.h"
#include "game/game_ActorFrameStamp.h"
#include "game/game_GameData.h"
#include "game/game_PrecomputedCulling.h"
#include "nn/os/os_Mutex.h"
#include "nn/types.h"
#include "nn/util/util_EnumFlags.h"
#include "nn/util/util_MathTypes.h"
#include "sead/sead_OffsetList.h"

namespace gsys {
struct ModelInstance;   // gsys_ModelViews.h
struct ModelUnit;       // gsys_ModelUnit.h
struct ResourceHandle;
}

namespace game {

/// How a placement's scale changes its radius (a row's ApplyScaleType)
enum class ActorScaleType : u32 {
    kMultiplyMax100 = 0,   // times the largest scale, at most 100
    kMultiplyMax10 = 1,
    kMultiplyMax2 = 2,
    kMultiplyLength = 4,
    kAddMax = 5,
    kAddLength = 6,
    kAddXY = 7,
    kNone = 8,
};

/// How a distance is measured (a row's ...DistanceType; any other value: kSphere)
enum class ActorDistanceType : u32 {
    kSphere = 0,
    kCylinder = 1,        // x and z
    kManhattan = 4,
    kManhattanXZ = 5,
    kChebyshev = 8,
    kChebyshevXZ = 9,
};

/// An ActorInfo row
struct ActorInfoRow {
    u8 reserved00[0x58] = {};
    const char* pElinkUserName = nullptr;                                    // +0x58
    u8 reserved60[0x78 - 0x60] = {};
    const char* pSlinkUserName = nullptr;                                    // +0x78
    ActorScaleType applyScaleType = ActorScaleType::kMultiplyMax100;         // +0x80
    u32 reserved84 = 0;
    f32 calcRadius = 0.0f;                                                   // +0x88
    ActorDistanceType calcRadiusDistanceType = ActorDistanceType::kSphere;   // +0x8c
    u32 reserved90 = 0;
    f32 createRadiusOffset = 0.0f;                                           // +0x94
    u8 reserved98[0xa8 - 0x98] = {};
    f32 displayRadius = 0.0f;                                                // +0xa8
    ActorDistanceType displayRadiusDistanceType = ActorDistanceType::kSphere;   // +0xac
    u32 reservedb0 = 0;
    f32 loadRadius = 0.0f;                                                   // +0xb4: below 0: loaded at any distance
    ActorDistanceType loadRadiusDistanceType = ActorDistanceType::kSphere;   // +0xb8
    nn::util::Float3 boxMax = {};                                            // +0xbc: the model's box
    nn::util::Float3 boxMin = {};                                            // +0xc8
};
static_assert(NN_OFFSETOF(ActorInfoRow, pElinkUserName) == 0x58);
static_assert(NN_OFFSETOF(ActorInfoRow, applyScaleType) == 0x80);
static_assert(NN_OFFSETOF(ActorInfoRow, createRadiusOffset) == 0x94);
static_assert(NN_OFFSETOF(ActorInfoRow, displayRadius) == 0xa8);
static_assert(NN_OFFSETOF(ActorInfoRow, loadRadius) == 0xb4);

struct ActorParam {
    u8 reserved00[0x58] = {};
    u32 hiddenModes = 0;          // +0x58: a bit per world mode the actor is not in
    u8 reserved5c[8] = {};
    f32 verticalRange = 0.0f;     // +0x64: 0: no vertical test
};
static_assert(NN_OFFSETOF(ActorParam, verticalRange) == 0x64);

/// ActorInfo::flags: the type's flags
enum class ActorInfoFlag : u32 {
    None = 0,
    PlacementScaleType = 1u << 0,   // the slot's radius flags choose the scale type
    NoAreaTest = 1u << 3,
    RangeBelow = 1u << 7,           // the vertical range reaches further down than up
    RangeAbove = 1u << 8,
    UsePreActorRenderer = 1u << 15,
    FarActor = 1u << 17,   // the row's IsFarActor: it stands on what refers to it
    PreActorAlways = 1u << 18,      // a pre-actor whatever its render info
    NotTurnToActor = 1u << 20,   // the row's IsNotTurnToActor
    LoadByReference = 1u << 23,     // the placement it refers to decides its load
    LoadFirst = 1u << 24,
    LoadEarly = 1u << 25,           // before the types without this flag
};
NN_UTIL_ENUM_FLAGS(ActorInfoFlag)

struct ActorInfo {
    const ActorParam* pParam = nullptr;       // +0x00
    u8 reserved08[8] = {};
    u32 typeIndex = 0;                        // +0x10
    u8 reserved14[0xa0 - 0x14] = {};
    const char* pModelProjectName = nullptr;   // +0xa0
    u8 reservedA8[0xb0 - 0xa8] = {};
    nn::util::Float3 modelScale = {};         // +0xb0
    ActorInfoFlag flags{};                    // +0xbc
    u16 hasLoadRadius = 0;                    // +0xc0: 0 when the row's loadRadius is 0
    u8 reservedC2[6] = {};
    const ActorInfoRow* pRow = nullptr;       // +0xc8
    s32 tagIndex = 0;                         // +0xd0: its parameter file's place among the tagged ones (negative: none)
    u8 reservedd4[4] = {};
};
static_assert(sizeof(ActorInfo) == 0xd8);
static_assert(NN_OFFSETOF(ActorInfo, pModelProjectName) == 0xa0);
static_assert(NN_OFFSETOF(ActorInfo, flags) == 0xbc);
static_assert(NN_OFFSETOF(ActorInfo, pRow) == 0xc8);

/// PreActorRenderInfo::flags (set atomically)
enum class PreActorRenderInfoFlag : u32 {
    None = 0,
    Drawable = 1u << 8,
    LoadQueued = 1u << 9,
    FinishQueued = 1u << 10,
    Loaded = 1u << 11,       // not queued for a load
    Unk14 = 1u << 14,        // not queued for its finish (its types count as pending while it is set)
    HidesReference = 1u << 16,   // its model is there (gsys::ResourceSlotReady)
    Unk17 = 1u << 17,        // with effects: nothing to finish
};
NN_UTIL_ENUM_FLAGS(PreActorRenderInfoFlag)

struct PreActorRenderInfo {
    /// Whether a load of its model's files has ended and is not final yet (or it has no model), and its effects are
    /// loaded: there is something to finish
    GUEST_REPLACE() bool IsLoadFinished() const;
    /// Its model; null: not loaded
    gsys::ModelUnit* GetModel() const;
    /// The placement's opacity while its pre-actor fades in, and its instance's (the instance holds its placement in
    /// pResource; the render info itself is not read)
    GUEST_REPLACE() void UpdateInstanceFade(gsys::ModelInstance& instance) const;

    const ActorInfo* pInfo = nullptr;   // +0x00
    const gsys::ResourceHandle* pHandle = nullptr;   // +0x08: its model's files
    u8 reserved10[0x38 - 0x10] = {};
    s32 unusedFrames = 0;               // +0x38: below 0: not to be displayed
    PreActorRenderInfoFlag flags{};     // +0x3c
};
static_assert(NN_OFFSETOF(PreActorRenderInfo, unusedFrames) == 0x38);
static_assert(NN_OFFSETOF(PreActorRenderInfo, flags) == 0x3c);

/// Told when its placement comes or goes
class ActorSlotListener {
public:
    virtual void UnkVirtual00() = 0;
    virtual void UnkVirtual08() = 0;
    virtual void UnkVirtual10() = 0;
    virtual void UnkVirtual18() = 0;
    virtual void UnkVirtual20() = 0;
    virtual void UnkVirtual28() = 0;
    virtual void UnkVirtual30() = 0;
    virtual void OnPresenceChanged(bool isPresent) = 0;
};

struct PreActorRecord;   // game_PreActorBakes.h

struct ActorLinkUnits;

/// ActorSlot::stateFlags: what hides the placement, how it is drawn (set atomically)
enum class ActorSlotState : u32 {
    None = 0,
    SaveHidden = 1u << 0,        // the save table hides it
    ConditionHidden = 1u << 1,   // its condition hides it
    Unk2 = 1u << 2,   // present at any distance
    Unk7 = 1u << 7,   // a reset of mode 0 clears it; in mode 2 it keeps the state
    Placed = 1u << 11,
    PreActor = 1u << 13,         // a pre-actor draws it
    HiddenByReference = 1u << 14,   // the placement that refers to it hides its pre-actor
    Unk15 = 1u << 15,   // displayed at any distance
    Unk18 = 1u << 18,   // its state cannot be reset now (kBusy)
    Unk19 = 1u << 19,   // the same when it has an actor; not placed, it ignores the stack links
    NotTurnToActor = 1u << 21,   // its info's ActorInfoFlag::NotTurnToActor
    Unk22 = 1u << 22,   // no stack links and no area test
    Unk23 = 1u << 23,   // present at any distance, but not displayed or collected
    Baked = 1u << 28,            // it has baked lighting
    ModelSwitchOff = 1u << 30,   // its actor's model switch is not linked
    Unk31 = 1u << 31,   // not present either (IsHidden)
    HiddenMask = 0x800783,       // any: not present
    DisplayMask = 0x800f83,      // displayed: DisplayValue
    DisplayValue = 0x800,
    CollectMask = 0x803681,      // the render update takes the slots with CollectValue
    CollectValue = 0x3000,
    KeepsStateMask = 0x800401,   // any: its state is not reset
    ResetMask = 0x9c8681,        // what a reset clears
    NotToldMask = 0x848681,      // any: no note that it is there, unless it has an actor
};
NN_UTIL_ENUM_FLAGS(ActorSlotState)

/// ActorSlot::flags: its condition, its save table, its stacking (set atomically, 22 bits)
enum class ActorSlotFlag : u32 {
    None = 0,
    ConditionIsExpression = 1u << 0,
    ConditionInverted = 1u << 1,
    HasCondition = 1u << 2,
    InSaveTable = 1u << 3,
    NoStackLink = 1u << 7,
    Unk8 = 1u << 8,   // what is stacked on it is not present
};
NN_UTIL_ENUM_FLAGS(ActorSlotFlag)

/// What is kept of a placement while it has no actor
struct ActorSlotStamp {
    u8 reserved00[0x28];
    ActorFrameStamp stamp;                         // +0x28
};

/// A placement
struct ActorSlot {
    /// How its radii are measured
    enum RadiusFlag : u16 {
        Radius_LoadDistanceZero = 1u << 0,
        Radius_FarOffset = 1u << 4,
        Radius_DisplayOnly = 1u << 6,
        Radius_NearOffset = 1u << 12,
    };
    static constexpr u16 ScaleTypeShift = 1;   // the radius flags' bits 1-3: an ActorScaleType
    static constexpr u32 NoUnit = 0xffffffff;
    static constexpr u32 NoUnit2 = 0x80000000;
    static constexpr u16 NoMapRange = 0xffff;
    static constexpr u16 NoBakeIndex = 0xffff;

    u8 reserved00[0xc] = {};
    u32 conditionHash = 0;                         // +0x0c: 0: none
    f32 radiusOffset = 0.0f;                       // +0x10: NaN: none
    ActorSlotFlag flags{};                         // +0x14
    nn::util::Float3 position = {};                // +0x18
    f32 rotation[3][3] = {};                       // +0x24
    nn::util::Float3 scale = {};                   // +0x48
    u8 reserved54[4] = {};
    const ActorInfo* pInfo = nullptr;              // +0x58
    u64 actor = 0;                                 // +0x60: its actor (0: none; bit 0: not an address)
    PreActorRenderInfo* pRenderInfo = nullptr;     // +0x68
    PreActorRecord* pRecords[2] = {};              // +0x70: by the frame's parity
    ActorSlotListener* pListener = nullptr;        // +0x80
    u64 hash = 0;                                  // +0x88
    u8 reserved90[4] = {};
    u16 flags94 = 0;                               // +0x94: bits 0, 1 the info's hasLoadRadius
    u16 bakeIndex = NoBakeIndex;                   // +0x96: its place in PreActorBakes
    ActorSlotState stateFlags{};                   // +0x98
    u16 radiusFlags = 0;                           // +0x9c: RadiusFlag
    u8 fade = 0;                                   // +0x9e: the frames the pre-actor has faded in for (255: not fading)
    u8 reserved9f = 0;
    u32 stageUnitId = 0;                           // +0xa0: the part of the map it belongs to; NoUnit, NoUnit2: none
    u8 reserveda4[4] = {};
    u32 mapId = 0;                                 // +0xa8
    s16 parentIndex = -1;                          // +0xac: -1: none
    u16 mapRangeIndex = NoMapRange;                // +0xae
    u8 reservedb0[0xe8 - 0xb0] = {};
    ActorSlotStamp* pStamp = nullptr;              // +0xe8
    u32 firstLink = 0;                             // +0xf0: the links from this slot
    u32 firstLinkTo = 0;                           // +0xf4: the links to this slot
};
static_assert(NN_OFFSETOF(ActorSlot, position) == 0x18);
static_assert(NN_OFFSETOF(ActorSlot, scale) == 0x48);
static_assert(NN_OFFSETOF(ActorSlot, pInfo) == 0x58);
static_assert(NN_OFFSETOF(ActorSlot, hash) == 0x88);
static_assert(NN_OFFSETOF(ActorSlot, stateFlags) == 0x98);
static_assert(NN_OFFSETOF(ActorSlot, stageUnitId) == 0xa0);
static_assert(NN_OFFSETOF(ActorSlot, parentIndex) == 0xac);
static_assert(NN_OFFSETOF(ActorSlot, pStamp) == 0xe8);
static_assert(NN_OFFSETOF(ActorSlot, firstLink) == 0xf0);

/// A link between two placements
struct ActorLink {
    static constexpr u32 None = 0x7fffffff;

    u32 next = None;                 // +0x00: of the same source
    u32 nextTo = None;               // +0x04 (31 bits): of the same target
    ActorSlot* pSource = nullptr;    // +0x08
    ActorSlot* pTarget = nullptr;    // +0x10
    const char* pName = nullptr;     // +0x18
};
static_assert(sizeof(ActorLink) == 0x20);

struct ActorLinkTable {
    u8 reserved00[0x20] = {};
    u32 count = 0;                   // +0x20
    ActorLink* pLinks = nullptr;     // +0x28
};
static_assert(NN_OFFSETOF(ActorLinkTable, pLinks) == 0x28);

/// Boxes in which nothing is displayed: each a world to box matrix, the box -0.5 .. 0.5
struct ActorHideBoxes {
    u8 reserved000[0x4b8] = {};
    nn::os::MutexType mutex;                                          // +0x4b8
    u8 reserved4d8[0x570 - 0x4d8] = {};
    const nn::util::MatrixRowMajor4x3f* const* ppBoxes = nullptr;     // +0x570: a ring
    s32 capacity = 0;                                                 // +0x578
    s32 first = 0;                                                    // +0x57c
    s32 count = 0;                                                    // +0x580

    bool Contains(const nn::util::Float3& position);
};
static_assert(NN_OFFSETOF(ActorHideBoxes, mutex) == 0x4b8);
static_assert(NN_OFFSETOF(ActorHideBoxes, count) == 0x580);

/// The points the judge measures distances from: two copies of each, the current one by a bit of `current`
class ActorJudgePoints {
public:
    static constexpr s32 Count = 7;

    virtual ~ActorJudgePoints() = default;

    /// Writes the copy readers do not use and makes it the current one; a point without a value becomes 0.
    void Set(const nn::util::Float3& position, s32 index);
    /// False when the point has no value.
    bool Get(nn::util::Float3* pOut, s32 index) const;

    nn::util::Float3 points[2 * Count] = {};   // +0x08
    u32 current = 0;                           // +0xb0
};
static_assert(NN_OFFSETOF(ActorJudgePoints, current) == 0xb0);

/// The placements' judge (J, the judge holder's): which placements are displayed, present and loaded
class GUEST_CLASS(vt_actor_judge) ActorJudge {
public:
    enum Flag : u8 {
        Flag_FarOffset = 1u << 0,
    };

    /// True when a pre-actor displays the placement
    bool JudgeDisplay(ActorSlot& slot);
    /// True when the placement's real actor should exist
    bool JudgePresence(ActorSlot& slot);
    /// The distance part of it, for a position; testArea: also that no area excludes it
    bool JudgePresenceDistance(const ActorSlot& slot, const nn::util::Float3& position, bool testArea,
                               f32 radiusMargin) const;

    /// True when the placement's model should be loaded (the judge's virtual)
    GUEST_VIRTUAL(0x38) bool JudgeLoad(ActorSlot& slot);
    /// The distance to the nearest point, which ranks the loads (the judge's virtual)
    GUEST_VIRTUAL(0x40) f32 GetLoadDistance(const ActorSlot& slot) const;
    /// The judge's own JudgeLoad and GetLoadDistance (its vtable's +0x38 and +0x40; not connected)
    bool JudgeLoadOwn(ActorSlot& slot);
    f32 GetLoadDistanceOwn(const ActorSlot& slot) const;

    /// The placement's opacity while its pre-actor fades in, under 1 until it is whole
    GUEST_VIRTUAL_DEFAULT(0x50, CalcSlotOpacity) f32 GetSlotOpacity(const ActorSlot& slot) const;
    /// The default one: whole after ten frames
    f32 CalcSlotOpacity(const ActorSlot& slot) const { return static_cast<f32>(slot.fade) * 0.1f; }

    u8 reserved00[8] = {};                    // +0x00: the game's table
    ActorJudgePoints points;                  // +0x08
    u8 reservedC0[8] = {};
    ActorHideBoxes* pHideBoxes = nullptr;     // +0xc8
    u8 reservedD0[0xe8 - 0xd0] = {};
    u8 isDisabled = 0;                        // +0xe8: 1: no distance test
    u8 flags = 0;                             // +0xe9: Flag
};
static_assert(NN_OFFSETOF(ActorJudge, points) == 0x08);
static_assert(NN_OFFSETOF(ActorJudge, pHideBoxes) == 0xc8);
static_assert(NN_OFFSETOF(ActorJudge, flags) == 0xe9);

/// True when the point is within the radius of the position
bool TestActorPointDistance(f32 radius, const nn::util::Float3& point, const nn::util::Float3& position,
                            ActorDistanceType type);
/// The radius with the placement's scale applied
f32 ScaleActorRadius(f32 radius, const nn::util::Float3& scale, const ActorSlot& slot);
/// The placement's condition into its State_ConditionHidden, its listeners told when that shows or hides it
void UpdateActorCondition(ActorSlot& slot);
/// Whether the placement is displayed to its pre-actor's instances and its type's model (what a placement that stands on
/// another shows is the other's). The placements' links are not read of the first argument
GUEST_REPLACE() void UpdateSlotShown(ActorLinkUnits* pUnits, ActorSlot& slot);
/// Binds the placement to its type's info and render info
void BindPreActor(ActorSlot& slot, const ActorInfo* pInfo, PreActorRenderInfo* pRenderInfo);

/// ActorArea::Shape::flags: what the area excludes
enum class ActorAreaFlag : u32 {
    None = 0,
    OutsideBox = 1u << 0,
    OutsideCylinder = 1u << 1,      // (its matrix: world to radius 1, height 0 .. 1)
    InsideCylinder = 1u << 2,
    InsideBox = 1u << 3,            // what is inside the box (its matrix: world to -0.5 .. 0.5)
    BelowHeight = 1u << 11,         // (matrix[0][0]: the height)
    AboveHeight = 1u << 12,
    BelowHeightAndZ = 1u << 13,     // (matrix[0][1]: the z)
    PlacementsA = 1u << 21,         // some placements, by hash
    PlacementsB = 1u << 22,
};
NN_UTIL_ENUM_FLAGS(ActorAreaFlag)

/// Where actors may not be: two shapes, the current one is tested
struct ActorArea {
    struct Shape {
        nn::util::MatrixRowMajor4x3f matrix{};
        ActorAreaFlag flags{};   // +0x30
        u8 reserved34[0xc] = {};
    };

    bool Excludes(const nn::util::Float3& position, u64 hash) const;

    u8 reserved00[0x20] = {};
    Shape shapes[2];      // +0x20
    u8 current = 0;       // +0xa0
};
static_assert(sizeof(ActorArea::Shape) == 0x40);
static_assert(NN_OFFSETOF(ActorArea, current) == 0xa0);

/// An object of a map that a placement may bring or take away
struct MapPlacementObject;
/// (not ported)
void ShowMapPlacementObject(MapPlacementObject& object);
void HideMapPlacementObject(MapPlacementObject& object);

/// The placements a map refers to
struct MapPlacements {
    struct Entry {
        u64 hash;
        MapPlacementObject* pObject;
        u8 isPresent;   // +0x10
        u8 reserved11[0x37];
    };
    struct Table {
        s32 count = 0;
        u32 reserved04 = 0;
        Entry* pEntries = nullptr;
        u64 reserved10 = 0;
    };

    void SetPresent(u64 hash, bool isPresent);

    u8 reserved000[0x110] = {};
    Table tables[64];               // +0x110
    const u64* pHashes = nullptr;   // +0x710: the placements' hashes, sorted
    s32 hashCount = 0;              // +0x718

private:
    bool Contains(u64 hash) const;
};
static_assert(sizeof(MapPlacements::Entry) == 0x48);
static_assert(sizeof(MapPlacements::Table) == 0x18);
static_assert(NN_OFFSETOF(MapPlacements, pHashes) == 0x710);

struct MapInstance {
    u64 reserved00 = 0;
    u32 id = 0;                            // +0x08
    MapPlacements* pPlacements = nullptr;  // +0x10
    sead::ListNode node = {};

    /// (not ported) Something of the range of its parts changes by -1 (a placement came) or 1.
    void AddToRange(u16 range, s32 change);
};
static_assert(NN_OFFSETOF(MapInstance, pPlacements) == 0x10);

struct MapList {
    u8 reserved000[0x250] = {};
    sead::OffsetList<MapInstance> maps;   // +0x250
    u8 reserved268[0x280 - 0x268] = {};
    nn::os::MutexType mutex;              // +0x280
};
static_assert(NN_OFFSETOF(MapList, mutex) == 0x280);

/// Why a placement's state cannot be reset
enum class ActorStateResult : u32 {
    kReset = 0,
    kBusy = 1,
    kHasActor = 2,
    kKept = 3,
};

/// The placement's listeners told it is present, or not
void NotifyActorShown(ActorSlot& slot);
void NotifyActorHidden(ActorSlot& slot);
/// Clears the placement's state flags; mode 0 clears State_Unk7 too, and with mode 2 that flag keeps the state.
ActorStateResult ResetActorState(ActorSlot& slot, u32 mode);
/// Whether an area excludes the placement
bool IsActorAreaExcluded(const nn::util::Float3& position, u64 hash);

/// The engine's: the area, the maps (null: none)
const ActorArea* GetActorArea();
MapList* GetMapList();
/// The engine's: marks the placement in every group that lists it (false: there are no groups)
void SetGroupPresence(u64 hash, bool isPresent);
/// The engine's: the world's mode (0, 1; 2: none), whether an event runs
u32 GetWorldMode();
bool IsEventRunning();
/// The placements' links (the placements' manager's, game_PreActorRenderer.h)
const ActorLinkTable& GetActorLinkTable();
/// True: every placement's load is decided by the placement it refers to (ActorInfoFlag::LoadByReference)
bool IsEveryLoadByReference();
/// The object that holds the judge (a sead singleton of 0x130 bytes; f_80d30bb0 makes it)
struct ActorJudgeHolder {
    ActorJudge* pJudge = nullptr;   // +0x00
};
extern ActorJudgeHolder* const s_pActorJudgeHolder;
inline ActorJudge& GetActorJudge() { return *s_pActorJudgeHolder->pJudge; }
PrecomputedCulling* GetPrecomputedCulling();

}  // namespace game
