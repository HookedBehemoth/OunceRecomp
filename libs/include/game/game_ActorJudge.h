#pragma once

#include "game/game_PrecomputedCulling.h"
#include "nn/os/os_Mutex.h"
#include "nn/types.h"
#include "nn/util/util_MathTypes.h"
#include "sead/sead_OffsetList.h"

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
    const char* pUnk58 = nullptr;                                            // +0x58
    u8 reserved60[0x78 - 0x60] = {};
    const char* pUnk78 = nullptr;                                            // +0x78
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
};
static_assert(NN_OFFSETOF(ActorInfoRow, pUnk58) == 0x58);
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

struct ActorInfo {
    static constexpr u32 Flag_PlacementScaleType = 1u << 0;   // the slot's flags9c choose the scale type
    static constexpr u32 Flag_NoAreaTest = 1u << 3;
    static constexpr u32 Flag_RangeBelow = 1u << 7;           // the vertical range reaches further down than up
    static constexpr u32 Flag_RangeAbove = 1u << 8;
    static constexpr u32 Flag_UsePreActorRenderer = 1u << 15;
    static constexpr u32 Flag_StackedOnReference = 1u << 17;
    static constexpr u32 Flag_PreActorAlways = 1u << 18;      // a pre-actor whatever its render info
    static constexpr u32 Flag_Unk20 = 1u << 20;
    static constexpr u32 Flag_LoadByReference = 1u << 23;    // the placement it refers to decides its load
    static constexpr u32 Flag_LoadFirst = 1u << 24;
    static constexpr u32 Flag_LoadEarly = 1u << 25;          // before the types without this flag

    const ActorParam* pParam = nullptr;       // +0x00
    u8 reserved08[8] = {};
    u32 typeIndex = 0;                        // +0x10
    u8 reserved14[0xa0 - 0x14] = {};
    const char* pUnkA0 = nullptr;             // +0xa0
    u8 reservedA8[0xb0 - 0xa8] = {};
    nn::util::Float3 modelScale = {};         // +0xb0
    u32 flags = 0;                            // +0xbc: Flag_*
    u16 unkC0 = 0;                            // +0xc0
    u8 reservedC2[6] = {};
    const ActorInfoRow* pRow = nullptr;       // +0xc8
};
static_assert(NN_OFFSETOF(ActorInfo, pUnkA0) == 0xa0);
static_assert(NN_OFFSETOF(ActorInfo, flags) == 0xbc);
static_assert(NN_OFFSETOF(ActorInfo, pRow) == 0xc8);

struct PreActorRenderInfo {
    static constexpr u32 Flag_Drawable = 1u << 8;
    static constexpr u32 Flag_LoadQueued = 1u << 9;
    static constexpr u32 Flag_FinishQueued = 1u << 10;
    static constexpr u32 Flag_Loaded = 1u << 11;       // not queued for a load
    static constexpr u32 Flag_Unk14 = 1u << 14;        // not queued for its finish
    static constexpr u32 Flag_HidesReference = 1u << 16;

    /// (not ported) True when its files are read
    bool IsLoadFinished() const;

    const ActorInfo* pInfo = nullptr;   // +0x00
    u8 reserved08[0x38 - 0x08] = {};
    s32 unusedFrames = 0;               // +0x38: below 0: not to be displayed
    u32 flags = 0;                      // +0x3c: Flag_*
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

/// A placement
struct ActorSlot {
    static constexpr u32 Flag14_ConditionIsExpression = 1u << 0;
    static constexpr u32 Flag14_ConditionInverted = 1u << 1;
    static constexpr u32 Flag14_HasCondition = 1u << 2;
    static constexpr u32 Flag14_InSaveTable = 1u << 3;
    static constexpr u32 Flag14_NoStackLink = 1u << 7;
    static constexpr u32 Flag14_Unk8 = 1u << 8;
    static constexpr u32 Flag98_SaveHidden = 1u << 0;        // the save table hides it
    static constexpr u32 Flag98_ConditionHidden = 1u << 1;   // its condition hides it
    static constexpr u32 Flag98_Unk2 = 1u << 2;
    static constexpr u32 Flag98_Placed = 1u << 11;
    static constexpr u32 Flag98_PreActor = 1u << 13;         // a pre-actor draws it
    static constexpr u32 Flag98_Unk14 = 1u << 14;
    static constexpr u32 Flag98_Unk15 = 1u << 15;
    static constexpr u32 Flag98_Unk19 = 1u << 19;
    static constexpr u32 Flag98_Unk21 = 1u << 21;
    static constexpr u32 Flag98_Unk22 = 1u << 22;
    static constexpr u32 Flag98_Unk23 = 1u << 23;
    static constexpr u32 Flag98_HiddenMask = 0x800783;       // any: not present
    static constexpr u32 Flag98_DisplayMask = 0x800f83;      // displayed: DisplayValue
    static constexpr u32 Flag98_DisplayValue = 0x800;
    static constexpr u32 Flag98_CollectMask = 0x803681;      // the render update takes the slots with CollectValue
    static constexpr u32 Flag98_CollectValue = 0x3000;
    static constexpr u32 Flag98_Unk18 = 1u << 18;
    static constexpr u32 Flag98_Unk31 = 1u << 31;
    static constexpr u32 Flag98_KeepsStateMask = 0x800401;   // any: its state is not reset
    static constexpr u32 Flag98_Unk7 = 1u << 7;
    static constexpr u32 Flag98_StateMask = 0x9c8681;        // the state: what a reset clears
    static constexpr u32 Flag98_NotToldMask = 0x848681;      // any: no note that it is there, unless it has an actor
    static constexpr u16 NoMapRange = 0xffff;
    static constexpr u16 Flag9c_LoadDistanceZero = 1u << 0;
    static constexpr u16 Flag9c_ScaleTypeShift = 1;          // 3 bits
    static constexpr u16 Flag9c_FarOffset = 1u << 4;
    static constexpr u16 Flag9c_DisplayRadiusOnly = 1u << 6;
    static constexpr u16 Flag9c_NearOffset = 1u << 12;

    u8 reserved00[0xc] = {};
    u32 conditionHash = 0;                         // +0x0c: 0: none
    f32 radiusOffset = 0.0f;                       // +0x10: NaN: none
    u32 flags14 = 0;                               // +0x14: Flag14_* (22 bits)
    nn::util::Float3 position = {};                // +0x18
    f32 rotation[3][3] = {};                       // +0x24
    nn::util::Float3 scale = {};                   // +0x48
    u8 reserved54[4] = {};
    const ActorInfo* pInfo = nullptr;              // +0x58
    u64 actor = 0;                                 // +0x60: its actor (0: none; bit 0: not an address)
    PreActorRenderInfo* pRenderInfo = nullptr;     // +0x68
    u8 reserved70[0x80 - 0x70] = {};
    ActorSlotListener* pListener = nullptr;        // +0x80
    u64 hash = 0;                                  // +0x88
    u8 reserved90[4] = {};
    u16 flags94 = 0;                               // +0x94: bits 0, 1 the info's unkC0
    u8 reserved96[2] = {};
    u32 flags98 = 0;                               // +0x98: Flag98_*
    u16 flags9c = 0;                               // +0x9c: Flag9c_*
    u8 reserved9e[0xa8 - 0x9e] = {};
    u32 mapId = 0;                                 // +0xa8
    s16 parentIndex = -1;                          // +0xac: -1: none
    u16 mapRangeIndex = NoMapRange;                // +0xae
    u8 reservedb0[0xf0 - 0xb0] = {};
    u32 firstLink = 0;                             // +0xf0: the links from this slot
    u32 firstLinkTo = 0;                           // +0xf4: the links to this slot
};
static_assert(NN_OFFSETOF(ActorSlot, position) == 0x18);
static_assert(NN_OFFSETOF(ActorSlot, scale) == 0x48);
static_assert(NN_OFFSETOF(ActorSlot, pInfo) == 0x58);
static_assert(NN_OFFSETOF(ActorSlot, hash) == 0x88);
static_assert(NN_OFFSETOF(ActorSlot, flags98) == 0x98);
static_assert(NN_OFFSETOF(ActorSlot, parentIndex) == 0xac);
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

struct ActorSaveEntry {
    u64 hash = 0;
    u32 unk08 = 0;
    u8 isHidden = 0;   // +0x0c
};
static_assert(sizeof(ActorSaveEntry) == 0x10);

/// A named flag
struct GameDataBool {
    u8 reserved00[0x16] = {};
    u8 value = 0;   // +0x16
    u8 reserved17 = 0;
};
static_assert(sizeof(GameDataBool) == 0x18);

/// A named array of flags
class GameDataBoolArray {
public:
    virtual void UnkVirtual00() = 0;
    virtual void UnkVirtual08() = 0;
    virtual void UnkVirtual10() = 0;
    virtual void UnkVirtual18() = 0;
    virtual s32 GetCount() const = 0;

    u8 reserved08[0x20] = {};
    const u8* pBits = nullptr;   // +0x28
    u8 reserved30[0x10] = {};
};
static_assert(sizeof(GameDataBoolArray) == 0x40);

/// A table from a name's hash to an index (open addressing by hash mod capacity, 0: empty)
struct GameDataNameTable {
    struct Entry {
        u32 nameHash;
        u32 index;
    };

    const Entry* pEntries = nullptr;
    u32 unk08 = 0;
    u32 capacity = 0;   // +0x0c

    const Entry* Find(u32 nameHash) const;
};
static_assert(sizeof(GameDataNameTable) == 0x10);

/// The game data, its part the judges read: the flags and the save table, sorted by hash
struct GameData {
    u8 reserved000[0x10] = {};
    u32 boolCount = 0;                               // +0x10
    const GameDataBool* pBools = nullptr;            // +0x18
    GameDataNameTable boolNames;                     // +0x20
    u8 reserved030[0x70 - 0x30] = {};
    u32 boolArrayCount = 0;                          // +0x70
    const GameDataBoolArray* pBoolArrays = nullptr;  // +0x78
    GameDataNameTable boolArrayNames;                // +0x80
    u8 reserved090[0xc58 - 0x90] = {};
    u32 saveEntryCount = 0;                          // +0xc58
    const ActorSaveEntry* pSaveEntries = nullptr;    // +0xc60

    const ActorSaveEntry* FindSaveEntry(u64 hash) const;
    /// The flag of this name hash, or the first flag of the array of this name hash. False when there is none.
    bool GetBool(bool* pOut, u32 nameHash) const;
    /// (not ported) The expression of this name hash. False when there is none.
    bool EvaluateExpression(bool* pOut, u32 nameHash) const;
};
static_assert(NN_OFFSETOF(GameData, boolNames) == 0x20);
static_assert(NN_OFFSETOF(GameData, boolArrayNames) == 0x80);
static_assert(NN_OFFSETOF(GameData, pSaveEntries) == 0xc60);

class ActorJudge {
public:
    static constexpr u8 Flag_FarOffset = 1u << 0;

    virtual ~ActorJudge() = default;

    /// True when a pre-actor displays the placement
    bool JudgeDisplay(ActorSlot& slot);
    /// True when the placement's real actor should exist
    bool JudgePresence(ActorSlot& slot);
    /// The distance part of it, for a position; testArea: also that no area excludes it
    bool JudgePresenceDistance(const ActorSlot& slot, const nn::util::Float3& position, bool testArea,
                               f32 radiusMargin) const;

    /// True when the placement's model should be loaded
    bool JudgeLoad(ActorSlot& slot);
    /// The distance to the nearest point, which ranks the loads
    f32 GetLoadDistance(const ActorSlot& slot) const;

    ActorJudgePoints points;                  // +0x08
    u8 reservedC0[8] = {};
    ActorHideBoxes* pHideBoxes = nullptr;     // +0xc8
    u8 reservedD0[0xe8 - 0xd0] = {};
    u8 isDisabled = 0;                        // +0xe8: 1: no distance test
    u8 flags = 0;                             // +0xe9: Flag_*
};
static_assert(NN_OFFSETOF(ActorJudge, points) == 0x08);
static_assert(NN_OFFSETOF(ActorJudge, pHideBoxes) == 0xc8);
static_assert(NN_OFFSETOF(ActorJudge, flags) == 0xe9);

/// True when the point is within the radius of the position
bool TestActorPointDistance(f32 radius, const nn::util::Float3& point, const nn::util::Float3& position,
                            ActorDistanceType type);
/// The radius with the placement's scale applied
f32 ScaleActorRadius(f32 radius, const nn::util::Float3& scale, const ActorSlot& slot);
/// The placement's condition into its Flag98_ConditionHidden, its listeners told when that shows or hides it
void UpdateActorCondition(ActorSlot& slot);
/// Binds the placement to its type's info and render info
void BindPreActor(ActorSlot& slot, const ActorInfo* pInfo, PreActorRenderInfo* pRenderInfo);

/// Where actors may not be: two shapes, the current one is tested
struct ActorArea {
    static constexpr u32 Flag_InsideBox = 1u << 3;      // excluded: what is inside the box (its matrix: world to -0.5 .. 0.5)
    static constexpr u32 Flag_OutsideBox = 1u << 0;
    static constexpr u32 Flag_OutsideCylinder = 1u << 1;   // (its matrix: world to radius 1, height 0 .. 1)
    static constexpr u32 Flag_InsideCylinder = 1u << 2;
    static constexpr u32 Flag_BelowHeight = 1u << 11;   // (matrix[0][0]: the height)
    static constexpr u32 Flag_AboveHeight = 1u << 12;
    static constexpr u32 Flag_BelowHeightAndZ = 1u << 13;  // (matrix[0][1]: the z)
    static constexpr u32 Flag_PlacementsA = 1u << 21;   // excluded: some placements, by hash
    static constexpr u32 Flag_PlacementsB = 1u << 22;

    struct Shape {
        nn::util::MatrixRowMajor4x3f matrix{};
        u32 flags = 0;   // +0x30: Flag_*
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
/// Clears the placement's state flags; mode 0 clears Flag98_Unk7 too, and with mode 2 that flag keeps the state.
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
const GameData& GetGameData();
const ActorLinkTable& GetActorLinkTable();
/// The engine's: true: every placement's load is decided by the placement it refers to (ActorInfo::Flag_LoadByReference)
bool IsEveryLoadByReference();
ActorJudge& GetActorJudge();
PrecomputedCulling* GetPrecomputedCulling();

}  // namespace game
