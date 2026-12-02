// Which baked-light files are loaded: the fine cells (125 units) and the coarse cells (1000 units) around the player.
// A cell's centre (for the stage's bounds and the load distance) is counted from minus half the stage's size, the
// distance that orders the files from the stage's corner: they agree when the stage lies around the origin.
#pragma once

#include "agl/agl_Parameter.h"
#include "gsys/gsys_Env.h"
#include "nn/os/os_Mutex.h"
#include "nn/util/util_MathTypes.h"
#include "sead/sead_Buffer.h"
#include "sead/sead_Heap.h"
#include "sead/sead_SafeString.h"

namespace gsys {

extern const agl::utl::ParameterTypeId BakeSceneLayerConfigTypeId;
extern const agl::utl::ParameterTypeId BakeGridEntryTypeId;
extern const agl::utl::ParameterTypeId BakeNamedEntryTypeId;

/// A fine cell that has a file
struct BakeGridEntry : agl::utl::ParameterObjHeader {
    u8 reserved28[0x10] = {};
    f32 loadDistance = 0.0f;   // +0x38: 0: while the cell is in the window
    s32 x = 0;                 // +0x3c
    s32 z = 0;                 // +0x40
    u8 ownX = 0;               // +0x44
    u8 ownZ = 0;               // +0x45
    u8 ownLoadDistance = 0;    // +0x46
    u8 pad47 = 0;

    s32 GetX() const;
    s32 GetZ() const;
    f32 GetLoadDistance() const;
};
static_assert(NN_OFFSETOF(BakeGridEntry, loadDistance) == 0x38);
static_assert(NN_OFFSETOF(BakeGridEntry, ownX) == 0x44);

/// A fine cell with a file of its own name
struct BakeNamedEntry : agl::utl::ParameterObjHeader {
    u8 reserved28[0x10] = {};
    const char* pName = nullptr;   // +0x38
    f32 loadDistance = 0.0f;       // +0x40
    s32 x = 0;                     // +0x44
    s32 z = 0;                     // +0x48
    u8 ownX = 0;                   // +0x4c
    u8 ownZ = 0;                   // +0x4d
    u8 ownName = 0;                // +0x4e
    u8 ownLoadDistance = 0;        // +0x4f

    s32 GetX() const;
    s32 GetZ() const;
    f32 GetLoadDistance() const;
    const char* GetName() const;
};
static_assert(NN_OFFSETOF(BakeNamedEntry, pName) == 0x38);
static_assert(NN_OFFSETOF(BakeNamedEntry, ownX) == 0x4c);

/// Game/BakeSceneLayerConfig
struct BakeSceneLayerConfig : agl::utl::ParameterObjHeader {
    u8 reserved28[0x10] = {};
    ParamObjGroup<BakeNamedEntry> named;   // +0x38
    u8 reserved58[8] = {};
    ParamObjGroup<BakeGridEntry> grid;     // +0x60
    u8 reserved80[8] = {};
    u8 ownGrid = 0;                        // +0x88
    u8 ownNamed = 0;                       // +0x89

    const ParamObjGroup<BakeGridEntry>& GetGrid() const;
    const ParamObjGroup<BakeNamedEntry>& GetNamed() const;
};
static_assert(NN_OFFSETOF(BakeSceneLayerConfig, named) == 0x38);
static_assert(NN_OFFSETOF(BakeSceneLayerConfig, grid) == 0x60);
static_assert(NN_OFFSETOF(BakeSceneLayerConfig, ownGrid) == 0x88);

/// The file of a cell
struct BakeFileKey {
    static constexpr u8 Flag_Named = 1u << 0;
    static constexpr u8 Flag_Extra = 1u << 1;   // BakeStream::extraPath

    s32 x = 0;
    s32 z = 0;
    u32 level = 0;   // 0: fine, 1: coarse
    u8 flags = 0;
    u8 pad[3] = {};

    bool operator==(const BakeFileKey&) const = default;
};
static_assert(sizeof(BakeFileKey) == 0x10);

/// A request's file and its state (not ported)
struct BakeFileRequest {
    u8 reserved000[0x150] = {};

    bool Request(const sead::BufferedSafeString& path);   // f_80841fb0
};
static_assert(sizeof(BakeFileRequest) == 0x150);

struct BakeFileSlot {
    static constexpr u8 State_Free = 0;
    static constexpr u8 State_Requested = 2;

    u8 state = 0;             // +0x000
    u8 isWanted = 0;          // +0x001
    u8 reserved002[6] = {};
    BakeFileRequest request;  // +0x008
};
static_assert(sizeof(BakeFileSlot) == 0x158);

/// The resource of the config while it loads
struct BakeConfigHandle {
    static constexpr s32 State_Loading = 1;

    s32 state = 0;                              // +0x00
    u8 pad04[4] = {};
    void* pRequest = nullptr;                   // +0x08
    u8 reserved10[8] = {};
    GameBancParamResource* pResource = nullptr; // +0x18: its object is a BakeSceneLayerConfig

    /// False while it loads; else pushes the resource's own load on
    bool Poll(ResourceReleaseQueue* pQueue);
};
static_assert(NN_OFFSETOF(BakeConfigHandle, pResource) == 0x18);

/// Pushes a resource's load on (f_801ac960, not ported)
void PushResourceLoad(void* pLoad);

/// What the probes' streaming keeps for the bake files' position
struct ProbeStreamState {
    virtual ~ProbeStreamState() = default;
    virtual void Update();   // not ported

    u64 unk08 = 0;
    u64 unk10 = 0;
    u64 unk18 = 0;
    nn::util::Float3 position{};   // +0x20
    u32 unk2c = 0;
    u64 unk30 = 0;
    u8 unk38 = 1;
    u8 unk39 = 0;
    u8 pad3a[6] = {};
};
static_assert(NN_OFFSETOF(ProbeStreamState, position) == 0x20);
static_assert(NN_OFFSETOF(ProbeStreamState, unk39) == 0x39);
static_assert(sizeof(ProbeStreamState) == 0x40);

struct ProbeStreamLevel {
    u8 reserved00[0x28] = {};
};

struct ProbeStream {
    u8 reserved00[0x28] = {};
    nn::os::MutexType mutex;                  // +0x28
    nn::util::Float3 position{};              // +0x48
    u8 reserved54[0x44] = {};
    s32 levelCount = 0;                       // +0x98
    u8 reserved9c[0xc] = {};
    sead::Buffer<ProbeStreamLevel> levels{};  // +0xa8
};
static_assert(NN_OFFSETOF(ProbeStream, position) == 0x48);
static_assert(NN_OFFSETOF(ProbeStream, levelCount) == 0x98);
static_assert(NN_OFFSETOF(ProbeStream, levels) == 0xa8);

/// The scene's probes
struct ProbeScene {
    static constexpr s32 State_Ready = 2;

    const void* pData = nullptr;     // +0x000
    u8 reserved008[0x10] = {};
    ProbeStream* pStream = nullptr;  // +0x018
    u8 reserved020[0x148] = {};
    s32 state = 0;                   // +0x168
};
static_assert(NN_OFFSETOF(ProbeScene, pStream) == 0x18);
static_assert(NN_OFFSETOF(ProbeScene, state) == 0x168);

/// *[g_84ca0fa8]
struct ProbeManager {
    u8 reserved00[0xa0] = {};
    ProbeScene* pScene = nullptr;   // +0xa0
};
static_assert(NN_OFFSETOF(ProbeManager, pScene) == 0xa0);

/// f_80844480 and probe_stream_level_update (not ported)
void InitializeProbeStreamState(ProbeStreamState& state, const void* pData, sead::Heap* pHeap);
void UpdateProbeStreamLevel(ProbeStreamLevel& level, ProbeStreamState& state);

/// The focus of the streaming (*[g_84c9f3e0]); the engine's virtual functions (not ported)
struct BakeFocusOwner {
    nn::util::Float3 GetPosition() const;
};

struct BakeStreamGlobals {
    const StageParamOwner* pStageOwner = nullptr;   // *[g_84c9e8a0]
    ResourceReleaseQueue* pReleaseQueue = nullptr;  // *[g_84ca0448]
    const BakeFocusOwner* pFocus = nullptr;         // *[g_84c9f3e0]
    const ProbeManager* pProbes = nullptr;          // *[g_84ca0fa8]
};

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
    u8 unk3f8 = 0;                                  // +0x3f8

    /// bake_scene_stream_update
    void Update(const BakeStreamGlobals& globals);

    /// Drops every file; true once none is left (f_80b59d10, not ported)
    bool ReleaseFiles();
    /// Takes the new stage's paths and mode (f_80845540, not ported)
    void SetUpStage();

private:
    void UpdateGrid(const nn::util::Float3& position);
    void RequestSceneFile();
    void UpdateProbes(const BakeStreamGlobals& globals);
};
static_assert(NN_OFFSETOF(BakeStream, pStage) == 0x130);
static_assert(NN_OFFSETOF(BakeStream, configHandle) == 0x250);
static_assert(NN_OFFSETOF(BakeStream, slotUsed) == 0x270);
static_assert(NN_OFFSETOF(BakeStream, mode) == 0x2a0);
static_assert(NN_OFFSETOF(BakeStream, mutex) == 0x2b8);
static_assert(NN_OFFSETOF(BakeStream, extraPath) == 0x2d8);
static_assert(NN_OFFSETOF(BakeStream, pProbeState) == 0x3f0);

}  // namespace gsys
