// Which baked-light files are loaded: the fine cells (125 units) and the coarse cells (1000 units) around the player.
// A cell's centre (for the stage's bounds and the load distance) is counted from minus half the stage's size, the
// distance that orders the files from the stage's corner: they agree when the stage lies around the origin.
#pragma once

#include "agl/agl_Parameter.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_LightProbeStorage.h"
#include "gsys/gsys_ResourceLoad.h"
#include "nn/os/os_Mutex.h"
#include "nn/util/util_MathTypes.h"
#include "sead/sead_Buffer.h"
#include "sead/sead_Heap.h"
#include "sead/sead_PtrArray.h"
#include "sead/sead_SafeString.h"
#include "sead/sead_Thread.h"
#include "nn/util/util_EnumFlags.h"
#include "settings/SceneExtraSubareaInfo.h"
#include "settings/SceneLayerConfig.h"
#include "settings/SceneSubareaInfo.h"

namespace gsys {

using game::bake::SceneSubareaInfo;
using game::bake::SceneExtraSubareaInfo;
using game::bake::SceneLayerConfig;

/// BakeFileKey::flags
enum class BakeFileKeyFlag : u8 {
    None = 0,
    Named = 1u << 0,
    Extra = 1u << 1,  // BakeStream::extraPath
};
NN_UTIL_ENUM_FLAGS(BakeFileKeyFlag)

/// The file of a cell
struct BakeFileKey {
    s32 x = 0;
    s32 z = 0;
    u32 level = 0;   // 0: fine, 1: coarse
    BakeFileKeyFlag flags = BakeFileKeyFlag::None;
    u8 pad[3] = {};

    bool operator==(const BakeFileKey&) const = default;
};
static_assert(sizeof(BakeFileKey) == 0x10);

/// Who made a file's object
struct BakeFileOwner {
    void Destroy(void* pObject);   // its virtual function (not ported)
};

/// A resource handle of a file (not ported)
struct BakeFileHandle {
    void Release();   // f_80c35060

    u8 reserved00[0x20] = {};
};

/// A file and how far it is loaded
struct BakeFileRequest {
    enum class State : s32 { Idle, Queued, Loading, Loaded };

    /// Asks for a file: true when it is the one already asked for, or was queued. Another file in the queue or loaded
    /// is dropped first, then it takes a second call.
    bool Request(const sead::BufferedSafeString& path);

    u8 reserved000[8] = {};
    State state = State::Idle;                 // +0x008
    u8 pad00c[4] = {};
    nn::os::MutexType mutex;                   // +0x010
    u8 reserved030[8] = {};
    void* unk38 = nullptr;                     // +0x038
    BakeFileHandle handles[2];                 // +0x040
    ResourceLoadHandle load;                   // +0x080
    void* pObject = nullptr;                   // +0x0a8
    BakeFileOwner* pOwner = nullptr;           // +0x0b0
    BakeFileOwner* pDefaultOwner = nullptr;    // +0x0b8
    sead::FixedSafeString<128> name;           // +0x0c0

private:
    bool IsFile(const sead::BufferedSafeString& path);
    void Unload();
};
static_assert(NN_OFFSETOF(BakeFileRequest, handles) == 0x40);
static_assert(NN_OFFSETOF(BakeFileRequest, pObject) == 0xa8);
static_assert(NN_OFFSETOF(BakeFileRequest, name) == 0xc0);
static_assert(sizeof(BakeFileRequest) == 0x150);

/// The files that wait for the loading thread
struct BakeFileQueue {
    struct Entry {
        BakeFileRequest* pRequest = nullptr;
        u64 sequence = 0;
    };

    u8 reserved00[0x10] = {};
    nn::os::MutexType mutex;        // +0x10
    u8 reserved30[0x20] = {};
    const void* unk50 = nullptr;    // +0x50: null: not running
    s32 capacity = 0;               // +0x58: a power of two; 0: one entry
    u8 pad5c[4] = {};
    Entry* pEntries = nullptr;      // +0x60
    u64 read = 0;                   // +0x68
    u64 write = 0;                  // +0x70

    bool Push(BakeFileRequest& request);   // f_80dcbe70 (not ported)
    /// Empties every entry of the request
    void Remove(const BakeFileRequest& request);
};
static_assert(NN_OFFSETOF(BakeFileQueue, unk50) == 0x50);
static_assert(NN_OFFSETOF(BakeFileQueue, write) == 0x70);

/// The engine's queue (*[g_84ca9c10])
BakeFileQueue& GetBakeFileQueue();

struct BakeFileSlot {
    static constexpr u8 State_Free = 0;
    static constexpr u8 State_Requested = 2;

    u8 state = 0;             // +0x000
    u8 isWanted = 0;          // +0x001
    u8 reserved002[6] = {};
    BakeFileRequest request;  // +0x008
};
static_assert(sizeof(BakeFileSlot) == 0x158);

/// Which config is loaded
struct BakeConfigRequest {
    u8 unk00 = 2;
    u8 reserved01 = 0;
    u8 pad02[6] = {};
    const char* pPath = nullptr;   // +0x08
    const char* pType = nullptr;   // +0x10
};
static_assert(sizeof(BakeConfigRequest) == 0x18);

/// The resource of the config while it loads
struct BakeConfigHandle {
    static constexpr s32 State_Loading = 1;

    s32 state = 0;                              // +0x00
    u8 pad04[4] = {};
    void* pRequest = nullptr;                   // +0x08
    u8 reserved10[8] = {};
    GameBancParamResource* pResource = nullptr; // +0x18: its object is a SceneLayerConfig

    /// False while it loads; else pushes the resource's own load on
    bool Poll(ResourceReleaseQueue* pQueue);
    void Cancel();                             // f_8071e280 (not ported)
    void Load(const BakeConfigRequest& request);   // f_801b4870 (not ported)
};
static_assert(NN_OFFSETOF(BakeConfigHandle, pResource) == 0x18);

/// Pushes a resource's load on (f_801ac960, not ported)
void PushResourceLoad(void* pLoad);

/// The scene's cells of probes
struct ProbeGrid {
    u8 reserved000[8] = {};
    u32 width = 0;           // +0x008: in cells
    u32 height = 0;          // +0x00c
    u8 reserved010[0x160 - 0x10] = {};
    nn::util::Float3 origin{};   // +0x160: the first cell's corner
    f32 cellSize = 0.0f;     // +0x16c
    s32 cellCounts[3] = {};  // +0x170

    s32 GetCellCount() const { return cellCounts[0] * cellCounts[1] * cellCounts[2]; }
};
static_assert(NN_OFFSETOF(ProbeGrid, width) == 0x8);
static_assert(NN_OFFSETOF(ProbeGrid, cellCounts) == 0x170);

__attribute__((weak)) extern const void* const s_ProbeStreamStateVirtuals[];

/// What the probes' streaming keeps for the bake files' position
struct GUEST_CLASS(vt_probe_stream_state, vt_probe_ahead_state) ProbeStreamState {
    /// The level each cell wants by its distance from the position (probe_stream_wanted_levels)
    GUEST_VIRTUAL(0x10) void Update();
    void Initialize(const ProbeGrid& grid, sead::Heap* pHeap);
    void Finalize();

    const void* pVirtuals = s_ProbeStreamStateVirtuals;   // +0x00: the image's
    const ProbeGrid* pGrid = nullptr;   // +0x08
    s32 cellCount = 0;                  // +0x10
    u8 pad14[4] = {};
    s32* pCellLevels = nullptr;         // +0x18: the level each cell wants
    nn::util::Float3 position{};   // +0x20
    u32 reserved2c = 0;
    u64 reserved30 = 0;
    u8 unk38 = 1;
    u8 hasLargeProbeLevels = 0;
    u8 pad3a[6] = {};
};
static_assert(NN_OFFSETOF(ProbeStreamState, position) == 0x20);
static_assert(NN_OFFSETOF(ProbeStreamState, hasLargeProbeLevels) == 0x39);
static_assert(sizeof(ProbeStreamState) == 0x40);

struct ProbeRequestOrder;
struct ProbeStream;

/// A cell to load or to release
struct ProbeCellRequest {
    enum class Type : u32 {
        Load,
        Release,
        LoadAhead,      // for the position asked for (ProbeStream::askedPosition), before the camera is there
        LoadResident,   // the level that always stays (no cell: -1)
        LoadAll,        // (a guess: every cell's places are found anew)
    };
    static constexpr s32 TypeCount = 5;

    Type type = Type::Load;                // +0x00
    u32 x = 0;                             // +0x04
    u32 y = 0;                             // +0x08
    u32 z = 0;                             // +0x0c
    s32 level = 0;                         // +0x10
    s32 priority = -1;                     // +0x14: ProbeRequestOrder's
    const ProbeRequestOrder* pOrder = nullptr;   // +0x18

    bool IsSameCell(const ProbeCellRequest& other) const {
        return x == other.x && y == other.y && z == other.z && level == other.level;
    }
};
static_assert(NN_OFFSETOF(ProbeCellRequest, priority) == 0x14);
static_assert(sizeof(ProbeCellRequest) == 0x20);

/// Which request goes first (the stream's second base)
struct ProbeRequestOrder {
    const void* pVirtuals = nullptr;       // +0x00: the image's
    ProbeStream* pStream = nullptr;        // +0x08: the stream it is in

    /// By the level and the type; within them the nearer the cell is to the stream's position (for LoadAhead: to the
    /// asked one) the higher, over a kilometre (probe_request_priority)
    GUEST_REPLACE(probe_request_priority) s32 CalcPriority(const ProbeCellRequest& request) const;
};

/// The requests that wait for the probes' thread
struct ProbeRequestQueue {
    u8 reserved00[0xc8] = {};
    nn::os::MutexType mutex;                // +0xc8
    ProbeCellRequest* pRequests = nullptr;  // +0xe8: a heap (1-based), the highest priority first
    s32 capacity = 0;                       // +0xf0
    s32 count = 0;                          // +0xf4
    s32 isWaiting = 0;                      // +0xf8: 1: there are requests (the thread clears it)

    /// The request in its place: a cell's release takes back the load that has not begun, if there is one. Whether it
    /// went in (or took one back); no when the queue is full (probe_stream_request_push)
    GUEST_REPLACE(probe_stream_request_push) bool Push(const ProbeCellRequest& request);

private:
    s32 SiftUp(s32 index);
    void SiftDown(s32 index);
    void Remove(s32 index);
};
static_assert(NN_OFFSETOF(ProbeRequestQueue, mutex) == 0xc8);
static_assert(NN_OFFSETOF(ProbeRequestQueue, isWaiting) == 0xf8);

/// The probes' thread ("BakeProbe", a sead::DelegateThread made by probe_bake_load)
struct ProbeWorker : sead::Thread {
    static constexpr s64 Message_Wake = 1;

    void Wake() { SendMessage(Message_Wake, sead::MessageQueue::BlockType::NoBlock); }
};

struct ProbeStreamLevel {
    static constexpr s32 Cell_Free = 0;
    static constexpr s32 Cell_Loaded = 1;

    sead::Buffer<s32> cells{};              // +0x00
    u8 reserved10[4] = {};
    s32 level = 0;                          // +0x14
    const ProbeStream* pStream = nullptr;   // +0x18
    u8 reserved20[8] = {};

    /// Releases the cells that want another level, then asks for the ones that want this one
    /// (probe_stream_level_update)
    GUEST_REPLACE(probe_stream_level_update) void Update(const ProbeStreamState& state);
    /// Asks for the cells that are not loaded and that the state wants of this level (f_83ad8910)
    void LoadAhead(const ProbeStreamState& state) const;

private:
    u32 GetCellCount() const;
    void Send(ProbeCellRequest::Type type, u32 cell) const;
};
static_assert(NN_OFFSETOF(ProbeStreamLevel, pStream) == 0x18);
static_assert(sizeof(ProbeStreamLevel) == 0x28);

struct ProbeStream {
    const void* pVirtuals = nullptr;          // +0x00: the image's
    const ProbeGrid* pGrid = nullptr;         // +0x08
    ProbeRequestQueue* pQueue = nullptr;      // +0x10
    ProbeRequestOrder order;                  // +0x18
    nn::os::MutexType mutex;                  // +0x28
    nn::util::Float3 position{};              // +0x48
    u8 reserved54[4] = {};
    nn::os::MutexType askedMutex;             // +0x58
    nn::util::Float3 askedPosition{};         // +0x78
    u8 reserved84[4] = {};
    s32 isAsked = 0;                          // +0x88: 1: the cells around askedPosition are to be loaded
    s32 cellCounts[3] = {};                   // +0x8c: the grid's
    s32 levelCount = 0;                       // +0x98
    u8 reserved9c[0xc] = {};
    sead::Buffer<ProbeStreamLevel> levels{};  // +0xa8
    ProbeStreamState* pState = nullptr;       // +0xb8
    ProbeStreamState* pAskedState = nullptr;  // +0xc0: null: nothing is loaded ahead

    void LoadAhead();
};
static_assert(NN_OFFSETOF(ProbeStream, order) == 0x18);
static_assert(NN_OFFSETOF(ProbeStream, askedPosition) == 0x78);
static_assert(NN_OFFSETOF(ProbeStream, isAsked) == 0x88);
static_assert(sizeof(ProbeStream) == 0xc8);
static_assert(NN_OFFSETOF(ProbeStream, position) == 0x48);
static_assert(NN_OFFSETOF(ProbeStream, levelCount) == 0x98);
static_assert(NN_OFFSETOF(ProbeStream, levels) == 0xa8);

/// The scene's probes
/// (what the scene's +0x10 names: the second of the storage's siblings)
struct ProbeSceneUnk010 {
    u8 reserved000[0xf8];
    s32 unkf8;   // +0x0f8: the storage is taken only while 0
};

struct ProbeScene {
    static constexpr s32 State_Ready = 2;

    static constexpr s32 State_CreateStorage = 1;

    const ProbeGrid* pGrid = nullptr;   // +0x000
    LightProbeStorage* pStorage = nullptr;   // +0x008: made by CreateStorage
    const ProbeSceneUnk010* pUnk010 = nullptr;   // +0x010
    ProbeStream* pStream = nullptr;  // +0x018
    u8 reserved020[0x148] = {};
    s32 state = 0;                   // +0x168

    bool Finalize();   // f_80b59e60: true once nothing is left (not ported)
    /// The storage and its two siblings made (in State_CreateStorage): Ready, else 4
    GUEST_CALL(probe_calc_block_init) bool CreateStorage(sead::Heap* pHeap);
    /// In State_Ready: the cells asked for ahead, then the storage's frame (probe_calc_stream_gate)
    GUEST_REPLACE(probe_calc_stream_gate) void UpdateStream();
};
static_assert(NN_OFFSETOF(ProbeScene, pStorage) == 0x8);
static_assert(NN_OFFSETOF(ProbeScene, pStream) == 0x18);
static_assert(NN_OFFSETOF(ProbeScene, state) == 0x168);

/// The scene's probes to load
struct ProbeSceneRequest {
    const char* pFolder = nullptr;                            // +0x00
    s32 levelCount = 4;                                       // +0x08
    s32 levelSizes[9] = {27, 125, 343, 729, 1331, 2197, 3375, 500, 800};   // +0x0c
    s32 unk30 = 100;
    u8 unk34 = 1;
    u8 unk35 = 1;
    u8 pad36[2] = {};
    u64 reserved38 = 0;
};
static_assert(NN_OFFSETOF(ProbeSceneRequest, unk30) == 0x30);
static_assert(sizeof(ProbeSceneRequest) == 0x40);

/// *[g_84ca0fa8]: the probes' module; its block names the storage's blocks for the shaders (their GPU addresses)
struct ProbeManager {
    void LoadScene(const ProbeSceneRequest& request);   // f_80fd2c00 (not ported)
    /// A frame: the storage made and taken once the scene is ready, its frame (ProbeScene::UpdateStream), the
    /// addresses of its blocks (else the scene's storage's, s_pLightProbeStorage) into the other copy of the block
    GUEST_REPLACE(probe_calc_fields_write) void Update();
    /// The storage's blocks, its own or else the scene's
    const LightProbeStorage& GetStorage() const { return pStorage != nullptr ? *pStorage : *s_pLightProbeStorage; }

    agl::ShaderStorageBlock block;           // +0x00: two copies (the scene storage the draws bind)
    const void* pStorageHolderVirtuals = nullptr;   // +0x90: the holder of pStorage (a reference counted)
    LightProbeStorage* pStorage = nullptr;   // +0x98
    ProbeScene* pScene = nullptr;    // +0xa0
    ProbeWorker* pWorker = nullptr;  // +0xa8
    u8 reservedb0[0x50] = {};
    sead::Heap* pHeap = nullptr;     // +0x100
    sead::Heap* pStorageHeap = nullptr;   // +0x108: null: pHeap
    bool usesSceneStorage = false;   // +0x110: the block names the scene's storage
    bool usedSceneStorage = false;   // +0x111: the frame before's
};
static_assert(NN_OFFSETOF(ProbeManager, pStorage) == 0x98);
static_assert(NN_OFFSETOF(ProbeManager, pScene) == 0xa0);
static_assert(NN_OFFSETOF(ProbeManager, pHeap) == 0x100);
static_assert(NN_OFFSETOF(ProbeManager, usedSceneStorage) == 0x111);

/// The focus of the streaming (*[g_84c9f3e0]); the engine's virtual functions (not ported)
struct BakeFocusOwner {
    nn::util::Float3 GetPosition() const;
};

struct BakeLightLists;   // gsys_BakeLightDraw.h

/// The bake lights' resources
struct BakeLightResourceManager {
    enum class State : s32 { None = 0, Loading = 1, Loaded = 2, Release = 3 };

    void Request(const sead::BufferedSafeString& path);   // bake_light_resource_request (not ported)
    /// The loaded file's lights, or null while there are none (bake_light_lists)
    GUEST_REPLACE(bake_light_lists) const BakeLightLists* GetLists();

    u8 reserved00[8] = {};
    nn::os::MutexType mutex;   // +0x08
    State state = State::None;   // +0x28
    u8 pad2c[4] = {};
    engine::res::Handle handle = {};   // +0x30: the resource's
};
static_assert(NN_OFFSETOF(BakeLightResourceManager, state) == 0x28);

/// What the one-file mode switches
struct BakeSwitchItem {
    u8 reserved00[0xa4] = {};
    u8 isFixed = 0;   // +0xa4: bit 0: nothing is switched
};

struct BakeSwitchList {
    u8 reserved00[0x28] = {};
    sead::PtrArray<BakeSwitchItem> items{};    // +0x28
    const BakeSwitchItem* pDefault = nullptr;  // +0x38
    u8 reserved40[0xc] = {};
    u8 isSceneFile = 0;                        // +0x4c

    void SetSceneFile(bool isOn);
};
static_assert(NN_OFFSETOF(BakeSwitchList, isSceneFile) == 0x4c);

/// BakeManager::flags
enum class BakeManagerFlag : u8 {
    None = 0,
    Unk3 = 1u << 3,                            // the list is left alone
};
NN_UTIL_ENUM_FLAGS(BakeManagerFlag)

/// *[g_84ca75f0]
struct BakeManager {
    u8 reserved000[0x118] = {};
    BakeManagerFlag flags = BakeManagerFlag::None;  // +0x118
    u8 reserved119[0xd7] = {};
    BakeSwitchList* pSwitchList = nullptr;    // +0x1f0
};
static_assert(NN_OFFSETOF(BakeManager, pSwitchList) == 0x1f0);

__attribute__((weak)) extern const BakeFocusOwner* const s_pBakeFocus;
__attribute__((weak)) extern ProbeManager* const s_pProbeManager;
__attribute__((weak)) extern const BakeManager* const s_pBakeManager;

struct BakeStream {
    static constexpr s32 Mode_SceneFile = 1;   // one file
    static constexpr s32 Mode_Grid = 2;

    u8 reserved000[0x20] = {};
    sead::FixedSafeString<256> path;                // +0x020: the file, or the files' format
    GameBancParamResource* pStage = nullptr;        // +0x130
    GameBancParamResource* pConfig = nullptr;       // +0x138
    sead::FixedSafeString<256> configPath;          // +0x140
    BakeConfigHandle configHandle;                  // +0x250
    sead::Buffer<u8> slotUsed{};                    // +0x270
    sead::Buffer<BakeFileKey> slotKeys{};           // +0x280
    sead::Buffer<BakeFileSlot> slots{};             // +0x290
    s32 mode = 0;                                   // +0x2a0
    s32 fineX = 0;                                  // +0x2a4: the windows' first cells
    s32 fineZ = 0;                                  // +0x2a8
    s32 coarseX = 0;                                // +0x2ac
    s32 coarseZ = 0;                                // +0x2b0
    u8 hasWindows = 0;                              // +0x2b4
    u8 loadsExtra = 0;                              // +0x2b5
    u8 isConfigTaken = 0;                           // +0x2b6
    u8 pad2b7 = 0;
    nn::os::MutexType mutex;                        // +0x2b8
    sead::FixedSafeString<256> extraPath;           // +0x2d8
    sead::Heap* pHeap = nullptr;                    // +0x3e8
    ProbeStreamState* pProbeState = nullptr;        // +0x3f0
    u8 hasLargeProbeLevels = 0;                     // +0x3f8

    /// bake_scene_stream_update
    void Update();

    /// Drops every file, the probes and the bake lights; true once none is left
    bool ReleaseFiles();
    /// Takes the new stage's mode and paths and asks for its config, probes and bake lights
    void SetUpStage();
    /// The grid mode's step: the wanted files around the position, each in a slot, the new ones requested
    void UpdateGrid(const nn::util::Float3& position);

private:
    void RequestSceneFile();
    void UpdateProbes();
    void SetUpMode(sead::BufferedSafeString& name);
    void SetUpConfig(const char* pName);
    void SetUpProbes(sead::BufferedSafeString& folder);
    void SetUpBakeLights(const char* pName);
};
static_assert(NN_OFFSETOF(BakeStream, pStage) == 0x130);
static_assert(NN_OFFSETOF(BakeStream, configHandle) == 0x250);
static_assert(NN_OFFSETOF(BakeStream, slotUsed) == 0x270);
static_assert(NN_OFFSETOF(BakeStream, mode) == 0x2a0);
static_assert(NN_OFFSETOF(BakeStream, mutex) == 0x2b8);
static_assert(NN_OFFSETOF(BakeStream, extraPath) == 0x2d8);
static_assert(NN_OFFSETOF(BakeStream, pProbeState) == 0x3f0);

}  // namespace gsys
