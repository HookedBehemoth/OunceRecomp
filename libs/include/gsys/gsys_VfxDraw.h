#pragma once

#include "engine/engine_Boundary.h"
#include "nn/util/util_EnumFlags.h"
#include "agl/agl_DrawContext.h"
#include "gsys/gsys_VfxCallback.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_State.h"
#include "nn/os/os_Mutex.h"
#include "nn/types.h"
#include "nn/vfx/vfx_Renderer.h"
#include "nn/vfx/vfx_System.h"
#include "sead/sead_BoundBox.h"
#include "sead/sead_Buffer.h"

namespace agl { struct DrawHolder; }

namespace gsys {

struct RenderPassConfig;
using VfxGfxContext = agl::JobHolder;

// The effect draw methods (the renderers' DrawPass values, tools/dump/ptcl.py's names; docs/graphics/vfx.md)
enum VfxDrawMethod : u32 {
    VfxDrawMethod_SceneTranslucent = 1,
    VfxDrawMethod_MidFogHalf = 3,
    VfxDrawMethod_SkyCloud = 5,          // and the env cube
    VfxDrawMethod_BeforeDof = 6,
    VfxDrawMethod_AfterDof = 7,
    VfxDrawMethod_8 = 8,                 // drawn into the view's second target set
    VfxDrawMethod_SceneOpaque = 0xc,
    VfxDrawMethod_SceneMask = 0xd,
    VfxDrawMethod_17 = 0x11,
    VfxDrawMethod_18 = 0x12,
    VfxDrawMethod_20 = 0x14,
    VfxDrawMethod_FogPrePassHalf = 0x15,
    VfxDrawMethod_FogPrePass = 0x16,     // drawn into the fog record's target
    VfxDrawMethod_23 = 0x17,             // drawn into the view's third target set
    VfxDrawMethod_SceneTranslucentHalf = 0x1a,
    VfxDrawMethod_AfterDofHalf = 0x1c,
    VfxDrawMethod_RadialBlur = 0x1d,
    VfxDrawMethod_30 = 0x1e,             // the camera of the view the groups name
    VfxDrawMethod_None = 0x20,           // no method (a per-view draw's camera block before its method is set)
};

// The per-view effect draws' kinds (None: a scene method draw)
enum class VfxViewKind : s32 {
    None = 0,
    Methods14And15 = 1,
    Methods11And12 = 2,
    WaterDepth = 3,
    Kind4 = 4,
};

struct VfxRenderTarget {
    u8 reserved00[0x68] = {};
    s32 textureSlot = 0;                     // +0x68
    u8 reserved6c[4] = {};
};
static_assert(NN_OFFSETOF(VfxRenderTarget, textureSlot) == 0x68);
static_assert(sizeof(VfxRenderTarget) == 0x70);

struct VfxPassTargetSlot {
    u8 reserved00[0x09] = {};
    s8 targetIndex = -1;                     // +0x09
    u8 reserved0a[0x06] = {};
};
static_assert(NN_OFFSETOF(VfxPassTargetSlot, targetIndex) == 0x09);
static_assert(sizeof(VfxPassTargetSlot) == 0x10);

struct VfxPassTargets {
    static constexpr u32 DefaultTargetIndex = 0x13;
    static constexpr u32 PrimaryAltTargetIndex = 0x14;
    static constexpr u32 SecondaryAltTargetIndex = 0x15;
    static constexpr u32 ColorTargetSlotIndex = 0x12;

    u8 reserved00[0x20] = {};
    const VfxRenderTarget* pTargets[0x16] = {};   // +0x020
    u8 reservedD0[0x180 - 0x0d0] = {};
    VfxPassTargetSlot slots[0x16] = {};           // +0x180
};
static_assert(NN_OFFSETOF(VfxPassTargets, pTargets) == 0x020);
static_assert(NN_OFFSETOF(VfxPassTargets, slots) == 0x180);

/// A pass context's flags
enum class VfxPassFlag : u32 {
    OwnTargets = 1u << 7,
    GeometryModeActive = 1u << 14,
};
NN_UTIL_ENUM_FLAGS(VfxPassFlag)

struct VfxPassContext {

    u8 reserved00[0x18] = {};
    const VfxPassTargets* pTargets = nullptr;     // +0x18
    u8 reserved20[0x08] = {};
    VfxGfxContext* pGfx = nullptr;                // +0x28
    const agl::UniformBlock* pCameraBlock = nullptr;   // +0x30
    u8 reserved38[0x3b - 0x38] = {};
    u8 geometryModeDirty = 0;                     // +0x3b
    u8 reserved3c[0x5c - 0x3c] = {};
    VfxPassFlag flags = {};                       // +0x5c
    u8 reserved60[3] = {};
    u8 cameraIndex = 0;                           // +0x63
    u8 reserved64[0x9c - 0x64] = {};
    s32 passKey = 0;                              // +0x9c
    u8 reservedA0[0xb8 - 0xa0] = {};
    nn::gfx::DescriptorSlot texture{};            // +0xb8
};
static_assert(NN_OFFSETOF(VfxPassContext, pTargets) == 0x18);
static_assert(NN_OFFSETOF(VfxPassContext, pGfx) == 0x28);
static_assert(NN_OFFSETOF(VfxPassContext, geometryModeDirty) == 0x3b);
static_assert(NN_OFFSETOF(VfxPassContext, flags) == 0x5c);
static_assert(NN_OFFSETOF(VfxPassContext, cameraIndex) == 0x63);
static_assert(NN_OFFSETOF(VfxPassContext, passKey) == 0x9c);
static_assert(NN_OFFSETOF(VfxPassContext, texture) == 0xb8);
static_assert(sizeof(VfxPassContext) == 0xc0);

using VfxCameraRecord = agl::ViewCamera;

void CopyCameraToVfxBlock(const agl::ViewCamera& cam, nn::vfx::CameraBlock& cb);
nn::gfx::DescriptorSlot GetVfxTableSlot(const ViewTextureTable& table);

// The view set record's water object: the masks of the water surfaces in view (low 5 bits)
struct VfxWaterObject {
    u8 reserved000[0x510] = {};
    u32 surfaceMaskA = 0;                         // +0x510
    u8 reserved514[0xaa8 - 0x514] = {};
    u32 surfaceMaskB = 0;                         // +0xaa8
};
static_assert(NN_OFFSETOF(VfxWaterObject, surfaceMaskA) == 0x510);
static_assert(NN_OFFSETOF(VfxWaterObject, surfaceMaskB) == 0xaa8);

struct VfxAltTargetEntry {
    VfxRenderTarget target{};                     // +0x000
    u8 reserved070[0x780 - 0x070] = {};
    s32 colorTextureSlot = 0;                     // +0x780
    u8 reserved784[0xa18 - 0x784] = {};
};
static_assert(NN_OFFSETOF(VfxAltTargetEntry, colorTextureSlot) == 0x780);
static_assert(sizeof(VfxAltTargetEntry) == 0xa18);

struct VfxViewportSlot {
    sead::BoundBox2f viewport{};                  // +0x000
    u8 reserved010[0x1d0 - 0x010] = {};
    s32 coreSlot = 0;                             // +0x1d0
    u8 reserved1d4[0x4a0 - 0x1d4] = {};
};
static_assert(NN_OFFSETOF(VfxViewportSlot, viewport) == 0x000);
static_assert(NN_OFFSETOF(VfxViewportSlot, coreSlot) == 0x1d0);
static_assert(sizeof(VfxViewportSlot) == 0x4a0);

struct VfxViewRecord {
    u8 reserved0000[0x2e0] = {};
    VfxRenderTarget defaultTarget{};              // +0x02e0
    u8 reserved0350[0x5e0 - 0x350] = {};
    VfxAltTargetEntry altTargets[3] = {};         // +0x05e0
    u8 reserved2428[0x3a10 - 0x2428] = {};
    VfxViewportSlot viewportSlots[3] = {};        // +0x3a10
    u8 reserved47f0[0x5338 - 0x47f0] = {};
    const VfxWaterObject* pWater = nullptr;       // +0x5338
    u8 reserved5340[0x53d8 - 0x5340] = {};
};
static_assert(NN_OFFSETOF(VfxViewRecord, defaultTarget) == 0x02e0);
static_assert(NN_OFFSETOF(VfxViewRecord, altTargets) == 0x05e0);
static_assert(NN_OFFSETOF(VfxViewRecord, viewportSlots) == 0x3a10);
static_assert(NN_OFFSETOF(VfxViewRecord, pWater) == 0x5338);
static_assert(sizeof(VfxViewRecord) == 0x53d8);

struct VfxFogRecord {
    u8 reserved00[0x18] = {};
    const VfxRenderTarget* pTarget = nullptr;     // +0x18
    u8 reserved20[0xb90 - 0x20] = {};
};
static_assert(NN_OFFSETOF(VfxFogRecord, pTarget) == 0x18);
static_assert(sizeof(VfxFogRecord) == 0xb90);

struct VfxTextureTable {
    sead::Buffer<const nn::gfx::DescriptorSlot> textures{};   // +0x00
    u8 current = 0;                               // +0x10
    u8 reserved11[7] = {};

    nn::gfx::DescriptorSlot GetCurrentTexture() const {
        const u32 count = static_cast<u32>(textures.size());
        const u32 idx = current < count ? current : 0u;
        return textures[static_cast<s32>(idx)];
    }
};
static_assert(sizeof(VfxTextureTable) == 0x18);

using VfxDrawView = RmViewRecord;

struct VfxViewSet {
    u8 reserved00[0x08] = {};
    sead::Buffer<const VfxViewRecord> records{};  // +0x08

    const VfxViewRecord& GetRecord(u32 index) const {
        const u32 count = static_cast<u32>(records.size());
        const u32 clamped = index < count ? index : 0u;
        return records[static_cast<s32>(clamped)];
    }
};
static_assert(NN_OFFSETOF(VfxViewSet, records) == 0x08);

struct VfxFogSet {
    u8 reserved00[0x08] = {};
    sead::Buffer<const VfxFogRecord> records{};   // +0x08
    u8 reserved18[2] = {};
    u8 active = 0;                                // +0x1a
    u8 reserved1b[5] = {};

    const VfxFogRecord& GetRecord(u32 index) const {
        const u32 count = static_cast<u32>(records.size());
        const u32 clamped = index < count ? index : 0u;
        return records[static_cast<s32>(clamped)];
    }
};
static_assert(NN_OFFSETOF(VfxFogSet, records) == 0x08);
static_assert(NN_OFFSETOF(VfxFogSet, active) == 0x1a);

// The manager's bind function (+0x1380): the system binds of a draw's camera block. The game's manager starts with
// vfx_manager_bind_default (BindNoVfxSystem), and gsys sets vfx_gsys_bind (engine::addresses.pVfxBindFunction: BindVfxSystemResources)
using VfxBindFunction = void (*)(nn::vfx::System* pSystem, nn::vfx::CameraBlock& cb);
/// A bind function of the game's, called as the manager's draw calls it
GUEST_CODE(vfx_gsys_bind, vfx_manager_bind_default) void CallVfxBind(engine::GuestCode code, nn::vfx::System* pSystem, nn::vfx::CameraBlock& cb);

// Values that the manager copies when it is made: most are unnamed
struct VfxManagerConfig {
    s32 values[18] = {};                          // +0x00: the engine's own start at 8, 1, 8, 8
};
static_assert(sizeof(VfxManagerConfig) == 0x48);


// f_8087c530: names of 0x100 and 0x80 characters, and numbers
struct VfxManagerNames {
    s32 unk00 = 0x10000;
    u8 unk04 = 0;
    u8 reserved05[3] = {};
    s32 unk08 = 0;
    s32 unk0c = -1;
    u64 unk10 = 0;
    u64 unk18 = 0;
    s32 unk20 = 0;
    s32 unk24[2] = {1, 5};
    s32 unk2c[2] = {0x15, 0x15};
    u8 reserved34[4] = {};
    u64 unk38 = 0;
    s64 unk40 = -1;
    s32 unk48 = -1;
    u8 reserved4c[4] = {};
    s32 unk50 = 1;
    f32 unk54 = 10.0f;
    u64 unk58 = 0;
    s32 unk60 = 0;
    u8 reserved64[4] = {};
    u64 unk68[6] = {};
    char* pNameA = nullptr;                       // +0x98
    s32 nameACapacity = 0;
    char nameA[0x100] = {};                       // +0xa4
    u8 reserved1a4[4] = {};
    char* pNameB = nullptr;                       // +0x1a8
    s32 nameBCapacity = 0;
    char nameB[0x80] = {};                        // +0x1b4
    u8 reserved234[4] = {};
    u64 unk238 = 0;
    u64 unk240 = 0;

    void Init();
};
static_assert(NN_OFFSETOF(VfxManagerNames, pNameA) == 0x98);
static_assert(NN_OFFSETOF(VfxManagerNames, pNameB) == 0x1a8);
static_assert(sizeof(VfxManagerNames) == 0x248);

// A blend state's target-state memory (one target: 8 of its bytes used)
struct VfxBlendTargetMemory {
    u16 unk00 = 0;
    u8 unk02 = 0;
    u8 reserved03[0x1d] = {};
};
static_assert(sizeof(VfxBlendTargetMemory) == 0x20);

struct PipelineEffects;

/// The pipelines' effects that are in an emitter group
struct VfxGroupEffects {
    static constexpr s32 Capacity = 8;

    PipelineEffects* pItems[Capacity] = {};   // +0x00
    s32 count = 0;                            // +0x40
    u32 unk44[3] = {};

    /// Adds the effects unless they are in the group already
    void Add(PipelineEffects& effects);
};
static_assert(sizeof(VfxGroupEffects) == 0x50);

/// The effect manager's flags (+0x1378)
enum class VfxManagerFlag : u32 {
    AltTargets = 1u << 0,
    NoDraw = 1u << 1,
    ViewMethods14And15 = 1u << 3,   // pass_water: the per-view methods 14 and 15
    ComputeEarly = 1u << 10,        // the compute dispatch runs before the opaque step (neither bit: after it)
    ComputeInGBuffer = 1u << 11,    // or in the G-buffer step
    NoTailCall = 1u << 17,          // (clear: the compute dispatch's binds end in an empty call of the game's)
    TailFlag = 1u << 18,
    WaterEffectsAlways = 1u << 20,  // pass_water: the kind 1 / 2 pairs despite a water mask
    CalcItems = 1u << 21,           // the calc runs the groups' items and PrepareCalc first, without the profile
    NoCalcItems = 1u << 23,         // CalcItems has no effect
    NoViewMethods = 1u << 24,       // the kind 1 / 2 pairs: none
};
NN_UTIL_ENUM_FLAGS(VfxManagerFlag)

/// The effects' profile's slots, of the manager's ticks
enum class VfxProfileSlot : s32 {
    None = -1,   // a core's: nothing timed
    Calc = 1,
    Draw = 2,    // the method draws
    Bind = 3,    // the compute calcs' binds
    Compute = 4,
};

struct VfxManager {
    static constexpr s32 GroupCount = 16;
    static constexpr s32 MaxCores = 6;

    const void* pVtable = nullptr;
    u64 unk0008 = 0;
    u64 unk0010 = 0;
    u8 reserved0018[0x1018 - 0x18] = {};
    u64 unk1018 = 0;
    u8 unk1020 = 0;
    u8 reserved1021[3] = {};
    u32 unk1024[2] = {};
    u8 reserved102c[4] = {};
    nn::vfx::System* pSystem = nullptr;           // +0x1030
    u64 unk1038 = 0;
    VfxManagerNames names{};                      // +0x1040
    nn::gfx::BlendState blendStates[3] = {};                 // +0x1288: alpha, additive, max/min (InitBlendStates)
    VfxBlendTargetMemory blendTargetMemory[3] = {};          // +0x1300: their target states
    s32 unk1360 = 0;
    u8 unk1364 = 1;
    u8 reserved1365[0xb] = {};
    u64 esetMask = 0;                             // +0x1370
    VfxManagerFlag flags = {};                    // +0x1378
    u8 reserved137c[4] = {};
    VfxBindFunction pBindFunction = nullptr;      // +0x1380
    u64 unk1388 = 0;
    u16 unk1390 = 0;
    u8 unk1392 = 0;
    u8 reserved1393 = 0;
    u8 unk1394[0x44] = {};
    const void* pUnk13d8 = nullptr;
    f32 unk13e0 = 1.0f;
    s32 unk13e4 = 0xc00;
    s32 unk13e8 = -0xc01;
    u32 methodEnable = 0;                         // +0x13ec
    f32 unk13f0[5] = {};
    u32 waterVariation = 1;                       // +0x1404 (the variation selector of view kinds 1..3)
    u32 kind4Variation = 1;                       // +0x1408 (the variation selector of view kind 4)
    s32 unk140c = -1;
    f32 tailParam = 0.0f;                         // +0x1410
    s32 unk1414 = -1;
    s32 unk1418 = 0;
    s32 unk141c = 0;
    u8 reserved1420[0x1460 - 0x1420] = {};
    VfxGroupEffects groups[GroupCount];           // +0x1460
    u64 profileTicks[10] = {};                    // +0x1960
    u64 profileStart[MaxCores] = {};              // +0x19b0
    VfxProfileSlot profileSlot[MaxCores] = {};    // +0x19e0: what each core times
    u8 profileOff[MaxCores] = {};                 // +0x19f8

    u64& ProfileTicks(VfxProfileSlot slot) { return profileTicks[static_cast<s32>(slot)]; }
    u8 reserved19fe[2] = {};
    u64 tickA = 0;                                // +0x1a00
    u8 unk1a08 = 0;
    u8 reserved1a09[7] = {};
    u64 calcStart = 0;                            // +0x1a10: the calc's time is taken
    u8 isCalcTimed = 0;                           // +0x1a18: bit 0
    u8 reserved1a19[3] = {};
    u32 unk1a1c[4] = {};
    f32 unk1a2c[2] = {30.0f, 30.0f};
    u8 reserved1a34[4] = {};
    const char* pName = nullptr;                  // +0x1a38: "particle", in Japanese
    s32 unk1a40 = 0;
    u8 reserved1a44[4] = {};
    nn::os::MutexType groupsMutex;                // +0x1a48
    nn::util::Float4 unk1a68[2] = {{}, {0.0f, 0.0f, 0.0f, 1.0f}};
    s64 unk1a88[5] = {-1, -1, -1, -1, -1};
    u64 unk1ab0[5] = {};
    s64 unk1ad8 = -1;
    s32 unk1ae0 = -1;
    u8 reserved1ae4[4] = {};
    u64 unk1ae8[2] = {};
    s32 unk1af8 = -1;
    u8 reserved1afc[4] = {};
    VfxManagerConfig config{};                    // +0x1b00

    /// vfx_manager_init f_8087c1d0, the constructor without the vtable pointer
    void Init(const VfxManagerConfig& startConfig);
    /// f_80880350: the three blend states (alpha, additive, max/min), on the global gfx device (from gsys_vfx_mgr_init)
    void InitBlendStates(const nn::gfx::Device* pDevice);


    /// The frame's single calc: every emitter group (gsys_VfxCalc.cpp)
    void Calc();
    void CalcGroups();
    /// (not ported) What Calc does before the groups
    void PrepareCalc();

    /// The effects' compute pass of a view at a point of the scene (gsys_vfx_compute): a camera block of the view's first
    /// camera, which the bind function binds, then the system's compute dispatches
    GUEST_REPLACE(gsys_vfx_compute) void DispatchCompute(agl::DrawHolder& holder, const RmViewRecord& view,
                                                         const RenderPassConfig& config, u32 point);

    /// The bind function (+0x1380) on a camera block: libs' own for the two it knows (vfx_gsys_bind, BindNoVfxSystem)
    void CallBindFunction(nn::vfx::CameraBlock& cb);

    GUEST_REPLACE(draw_method_dispatch) void DrawMethodDispatch(VfxGfxContext* pGfx, const s32* pGroups, s32 groupCount, u32 methodMask,
                            nn::vfx::CameraBlock& cb, bool includeLastGroup);

    void DrawByMethod(const VfxFogSet& fog, VfxGfxContext* pGfx, u32 index, u32 method, const VfxDrawView& view,
                      const VfxViewSet& views, u32 width, u32 height);

    static void DrawSceneMethod(const VfxDrawView& view, VfxGfxContext* pGfx, const VfxViewSet& views, u32 method,
                                u32 variation, VfxPassContext* pPassCtx, VfxViewKind kind, const VfxManager* pGateMgr,
                                VfxManager* pMgr);
    /// The same of the game's manager; the game's function has a parameter before the pass context it does not read
    /// (vfx_draw_scene_method)
    GUEST_REPLACE(vfx_draw_scene_method) static void DrawSceneMethod(const VfxDrawView& view, VfxGfxContext* pGfx, const VfxViewSet& views,
                                                                u32 method, u32 variation, const void* pUnused,
                                                                VfxPassContext* pPassCtx, VfxViewKind kind);
};

/// Whether a view's groups, or the system's last group, have an emitter of the draw methods in the mask
inline bool ViewHasEmitters(const VfxManager& mgr, const VfxGroupSet& groups, u32 mask) {
    for (s32 i = 0; i < groups.vfxGroupCount; ++i) {
        if (mgr.pSystem->HasGroupEmitters(groups.vfxGroups[i], mask)) return true;
    }
    return mgr.pSystem->HasGroupEmitters(mgr.pSystem->GetLastGroup(), mask);
}
static_assert(NN_OFFSETOF(VfxManager, pSystem) == 0x1030);
static_assert(NN_OFFSETOF(VfxManager, esetMask) == 0x1370);
static_assert(NN_OFFSETOF(VfxManager, flags) == 0x1378);
static_assert(NN_OFFSETOF(VfxManager, pBindFunction) == 0x1380);
static_assert(NN_OFFSETOF(VfxManager, methodEnable) == 0x13ec);
static_assert(NN_OFFSETOF(VfxManager, waterVariation) == 0x1404);
static_assert(NN_OFFSETOF(VfxManager, kind4Variation) == 0x1408);
static_assert(NN_OFFSETOF(VfxManager, tailParam) == 0x1410);
static_assert(NN_OFFSETOF(VfxManager, profileTicks) == 0x1960);
static_assert(NN_OFFSETOF(VfxManager, profileStart) == 0x19b0);
static_assert(NN_OFFSETOF(VfxManager, profileSlot) == 0x19e0);
static_assert(NN_OFFSETOF(VfxManager, profileOff) == 0x19f8);
static_assert(NN_OFFSETOF(VfxManager, names) == 0x1040);
static_assert(NN_OFFSETOF(VfxManager, blendStates) == 0x1288);
static_assert(NN_OFFSETOF(VfxManager, blendTargetMemory) == 0x1300);
static_assert(NN_OFFSETOF(VfxManager, unk1394) == 0x1394);
static_assert(NN_OFFSETOF(VfxManager, groups) == 0x1460);
static_assert(NN_OFFSETOF(VfxManager, calcStart) == 0x1a10);
static_assert(NN_OFFSETOF(VfxManager, groupsMutex) == 0x1a48);
static_assert(NN_OFFSETOF(VfxManager, unk1a68) == 0x1a68);
static_assert(NN_OFFSETOF(VfxManager, unk1ad8) == 0x1ad8);
static_assert(NN_OFFSETOF(VfxManager, config) == 0x1b00);
static_assert(sizeof(VfxManager) == 0x1b48);

/// vfx_manager_bind_default: the bind function a new manager has
void BindNoVfxSystem(nn::vfx::System* pSystem, nn::vfx::CameraBlock& cb);
/// The engine's (not ported): f_80d33650, the mutex's setup
void InitVfxManagerMutex(nn::os::MutexType& mutex);
/// The engine's constants: the block at g_83f04f8c (what it is for is not known), and the manager's name
extern const u8 VfxManagerUnk13d8[];
extern const char VfxManagerName[];

/// A pipeline's effects: the emitter groups its views draw
struct PipelineEffects {
    u8 reserved00[4] = {};
    u32 viewCount = 0;                             // +0x04
    u32 groupViews[VfxManager::GroupCount] = {};   // +0x08: by group: a bit per view
    u8 reserved48[0x18] = {};
    class RenderPipeline* pPipeline = nullptr;     // +0x60

    /// A view's group: the pipeline's effects are in it
    void AddGroup(VfxManager& manager, s32 group, u32 view);
    /// (not ported) The update once the groups are known, and the calc's
    void UpdateGroups();
    void Calc();
};
static_assert(NN_OFFSETOF(PipelineEffects, pPipeline) == 0x60);

/// (not ported) The calc of a group's emitters
void CalcVfxGroup(nn::vfx::System& system, s32 group, s32 drawPass);

s32 GetVfxCoreNumber();
u64 GetVfxSystemTick();
// ---- the water pass's effect draws (gsys_VfxWaterPass.cpp) ----

// An agl texture of the primitive texture set: only what the effect draws read
struct VfxPrimitiveTexture {
    u8 reserved00[0x40] = {};
    u16 width = 0;                                // +0x40
    u16 height = 0;                               // +0x42
    u8 reserved44[0x4a - 0x44] = {};
    u16 type = 0;                                 // +0x4a (3: the height is the layer count, not clamped)
    u8 reserved4c[0x68 - 0x4c] = {};
    s32 descriptorSlot = 0;                       // +0x68
};
static_assert(NN_OFFSETOF(VfxPrimitiveTexture, width) == 0x40);
static_assert(NN_OFFSETOF(VfxPrimitiveTexture, type) == 0x4a);
static_assert(NN_OFFSETOF(VfxPrimitiveTexture, descriptorSlot) == 0x68);

// agl's primitive texture set (White2D, Depth32_1, ...)
struct VfxPrimitiveTextures {
    u8 reserved00[0x40] = {};
    const VfxPrimitiveTexture* pWhite2D = nullptr;   // +0x40
    u8 reserved48[0xd0 - 0x48] = {};
    const VfxPrimitiveTexture* pDepth32 = nullptr;   // +0xd0 (Depth32_1)
};
static_assert(NN_OFFSETOF(VfxPrimitiveTextures, pWhite2D) == 0x40);
static_assert(NN_OFFSETOF(VfxPrimitiveTextures, pDepth32) == 0xd0);


struct VfxViewSetHolder {
    u8 reserved00[0x18] = {};
    const VfxViewSet* pViews = nullptr;           // +0x18
};
static_assert(NN_OFFSETOF(VfxViewSetHolder, pViews) == 0x18);

struct VfxWaterScene {
    u8 reserved0000[0x1b58] = {};
    VfxViewSetHolder viewSetHolder{};             // +0x1b58
};
static_assert(NN_OFFSETOF(VfxWaterScene, viewSetHolder) == 0x1b58);

// The water pass's drawer (the render job's vfx item owner)
struct VfxWaterDrawer {
    u8 reserved000[0x128] = {};
    const VfxWaterScene* pScene = nullptr;        // +0x128
    u8 reserved130[8] = {};
    // Functions of the game around the draws (0: none). libs knows those two the game sets: an empty one and a wait
    engine::GuestCode beforeKind3{};              // +0x138
    engine::GuestCode afterKind3{};               // +0x140
    engine::GuestCode beforeKind4{};              // +0x148: the empty one
    engine::GuestCode preDraw{};                  // +0x150: the wait
    engine::GuestCode beforeShadow{};             // +0x158

    /// Stops the game when one of them is another
    void CheckCallbacks() const;
};
static_assert(NN_OFFSETOF(VfxWaterDrawer, beforeKind3) == 0x138);
static_assert(NN_OFFSETOF(VfxWaterDrawer, pScene) == 0x128);
static_assert(NN_OFFSETOF(VfxWaterDrawer, preDraw) == 0x150);

// The colour write mask of all eight targets (gsys_VfxColorMask.cpp)
void SetVfxColorWriteMask(nn::gfx::CommandBuffer* pCmd, u32 mask);

void SetVfxColorWritesEnabled(bool enabled, VfxGfxContext* pGfx);

void DrawVfxViewKindMethod(const VfxDrawView& view, VfxGfxContext* pGfx, u32 method, VfxViewKind kind,
                           const f32 viewRows[3][4], const f32 projection[4][4], const VfxCullCamera* pCamera,
                           s32 cullPlaneSetIndex, VfxManager* pMgr, const VfxPrimitiveTextures& prims);
/// The same of the game's manager and system textures (vfx_draw_view_kind_method)
GUEST_REPLACE(vfx_draw_view_kind_method) void DrawVfxViewKindMethod(const VfxDrawView& view, VfxGfxContext* pGfx, u32 method,
                                                                    VfxViewKind kind, const f32 viewRows[3][4],
                                                                    const f32 projection[4][4], const VfxCullCamera* pCamera,
                                                                    s32 cullPlaneSetIndex);
/// VfxManager::DrawByMethod of the game's manager (vfx_draw_by_method)
GUEST_REPLACE(vfx_draw_by_method) void DrawVfxByMethod(const VfxFogSet& fog, VfxGfxContext* pGfx, u32 index, u32 method,
                                                       const VfxDrawView& view, const VfxViewSet& views, u32 width, u32 height);

void DrawVfxMethods14And15(const VfxViewSetHolder& holder, VfxGfxContext* pGfx, VfxDrawView& view, bool drawView,
                           VfxManager* pMgr, const VfxPrimitiveTextures& prims);
void DrawVfxMethods11And12(const VfxViewSetHolder& holder, VfxGfxContext* pGfx, VfxDrawView& view, bool drawView,
                           VfxManager* pMgr, const VfxPrimitiveTextures& prims);

/// The wait before the water (job_sync_water_wait, the function the game sets in VfxWaterDrawer::preDraw): for what the
/// effects' compute lists made, the scene's effects event waited on in the holder
GUEST_REPLACE(job_sync_water_wait) void WaitForEffectLists(agl::DrawHolder& holder);

void DrawVfxWaterPass(const VfxWaterDrawer& drawer, VfxGfxContext* pGfx, const VfxViewSet& views, VfxDrawView& view,
                      u32 index, VfxPassContext* pPassCtx, VfxManager* pMgr, const VfxPrimitiveTextures& prims);

void DrawVfxWaterPassEntry(const VfxWaterDrawer& drawer, VfxGfxContext* pGfx, const VfxViewSet& views,
                           VfxDrawView& view, u32 index, VfxPassContext& passCtx, const VfxManager& gateMgr,
                           VfxManager* pMgr, const VfxPrimitiveTextures& prims);

}  // namespace gsys
