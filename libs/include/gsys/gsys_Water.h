#pragma once

#include <limits>

#include "agl/agl_GPUMemBlock.h"
#include "gsys/gsys_Env.h"
#include "nn/types.h"
#include "sead/sead_Frustum.h"

namespace gsys {

// ---- Water volume view list (water/water_volume_list) -----------------------

namespace WaterObjectFlag {
constexpr u8 kEnabled = 1u << 0;
}  // namespace WaterObjectFlag

namespace WaterVolumeItemFlag {
constexpr u16 kFromModel = 1u << 3;
constexpr u16 kIsMainVolume = 1u << 6;
constexpr u16 kFollowMainHeight = 1u << 7;
}  // namespace WaterVolumeItemFlag

namespace WaterInstanceFlag {
constexpr u16 kDraw = 1u << 0;
}  // namespace WaterInstanceFlag

constexpr s32 WaterModelIndexBase = 0x40;
constexpr u32 WaterVolumeBlockSize = 0x70;
constexpr u64 WaterFlushGranule = 0x40;
constexpr u32 WaterDefaultUboAlignment = 0x100;

struct WaterBlockMemberEntry {
    u32 count = 0;   // +0x00
    u32 offset = 0;  // +0x04
};
static_assert(sizeof(WaterBlockMemberEntry) == 0x08);

struct WaterBlockLayout {
    const WaterBlockMemberEntry* pEntries = nullptr;
};

struct WaterGpuBlock {
    const WaterBlockLayout* pLayout = nullptr;
    u8* pCurrentCpu = nullptr;
    u8* pCpuBase = nullptr;
    u64 offset = 0;
    agl::detail::MemoryPool* pMemoryPool = nullptr;
    u32 copySize = 0;
    u16 copyStride = 1;
    u8 copyState = 0;  // low nibble: copy count, high nibble: current copy
    u32 alignment = WaterDefaultUboAlignment;
};

struct WaterVolumeBlock {
    f32 world[3][4] = {};    // +0x00: rows 0-2
    f32 surface[3][4] = {};  // +0x30: rows 3-5
    f32 index[4] = {};       // +0x60: (f32(idx), 0, 0, 0)
};
static_assert(sizeof(WaterVolumeBlock) == WaterVolumeBlockSize);

struct WaterVolumeModel {
    void (*pGetWorldMatrix)(WaterVolumeModel& model, WaterVolumeBlock& out) = nullptr;
    u32 viewMask = 0;
    u32 viewResult = 0;
    bool hasInstanceSet = false;
    const f32* pSphere = nullptr;  // (x, y, z, r)
};

struct WaterVolumeInstance {
    const f32* pWorldSphere = nullptr;  // (x, y, z, r)
    f32 matrix[3][4] = {};
    f32 scale[3] = {1.0f, 1.0f, 1.0f};
    u32 viewMask = 0;
    u16 flags = 0;
};

struct WaterVolumeItem {
    u32 slot = 0;
    bool isModelItem = false;  // false => actor item, true => model item (+0x40)
    f32 world[3][4] = {};
    f32 sphere[4] = {};
    s32 fogType = 0;
    f32 causticsRatio = 1.0f;
    WaterVolumeModel* pModel = nullptr;
    const WaterVolumeInstance* pInstance = nullptr;
    u16 flags = 0;
};

struct ViewVolumeList {
    s32 count = 0;
    s32 capacity = 0;
    WaterVolumeItem** ppItems = nullptr;
    WaterGpuBlock* const* ppVolumeBlocks = nullptr;
    WaterGpuBlock table{};
    u8 plainListed = 0;
    u8 modelListed = 0;
};

struct WaterVolumeObject {
    u32 viewCount = 0;
    ViewVolumeList* pViewLists = nullptr;
    s32 itemCount = 0;
    WaterVolumeItem* const* ppItems = nullptr;
    u8 flags = 0;
};

void CalcScaledInstanceMatrix(const WaterVolumeInstance& inst, f32 out[3][4], const f32 (*post)[4] = nullptr);
void BuildWaterVolumeViewList(WaterVolumeObject& obj, u32 view, const sead::Frustum& frustum);

// ---- View system texture slots (view_system_slots_env_write) --------------------------------------------------------

/// The slots of a view's system texture table (RmViewRecord::pTextures) the scene's environment sets
namespace SystemTextureSlot {
constexpr s32 kUnk12 = 12;
constexpr s32 kGbufferShadow = 13;   // the water surface simulation's output
constexpr s32 kUnk14 = 14;
constexpr s32 kUnk16 = 16;
constexpr s32 kUnk22 = 22;
constexpr s32 kUser0 = 24;           // the sky's lookup texture
constexpr s32 kUser1 = 25;
constexpr s32 kUnk26 = 26;
}  // namespace SystemTextureSlot

/// A texture view (its contents are not read here)
struct SlotTextureView {
    u8 reserved00[8] = {};
};

/// [scene+0xbe0]
struct SlotSource {
    static constexpr u16 Flag_OwnTexture = 1u << 0;   // slot 26 is this object's texture
    static constexpr u16 Flag_NoSlot22 = 1u << 1;

    u8 reserved00[0xa] = {};
    u16 flags = 0;                // +0x0a: Flag_*
    u8 reserved0c[4] = {};
    SlotTextureView texture;      // +0x10
};
static_assert(NN_OFFSETOF(SlotSource, flags) == 0x0a);
static_assert(NN_OFFSETOF(SlotSource, texture) == 0x10);

/// [scene+0xbd0]: entries of 0x1e0 bytes; slot 25 is the second one's texture when there are several, else the first's
struct SlotBd0Texture {
    u8 reserved00[0xf8] = {};
    SlotTextureView view;         // +0xf8
};
static_assert(NN_OFFSETOF(SlotBd0Texture, view) == 0xf8);
struct SlotBd0Entry {
    const SlotBd0Texture* pTexture = nullptr;   // +0x00
    u8 reserved08[0xc0] = {};
    SlotTextureView view;                       // +0xc8
    u8 reservedD0[0x110] = {};
};
static_assert(NN_OFFSETOF(SlotBd0Entry, view) == 0xc8);
static_assert(sizeof(SlotBd0Entry) == 0x1e0);
struct SlotObjectBd0 {
    u8 reserved00[8] = {};
    u32 count = 0;                              // +0x08
    u8 pad0c[4] = {};
    const SlotBd0Entry* pEntries = nullptr;     // +0x10
};
static_assert(NN_OFFSETOF(SlotObjectBd0, pEntries) == 0x10);

/// [scene+0xbd8]: an entry per view
struct SlotBd8Texture {
    u8 reserved000[0x200] = {};
    SlotTextureView view;         // +0x200
};
static_assert(NN_OFFSETOF(SlotBd8Texture, view) == 0x200);
struct SlotBd8Entry {
    u8 reserved00[0x10] = {};
    const SlotBd8Texture* pTexture = nullptr;   // +0x10
    u8 reserved18[8] = {};
};
static_assert(NN_OFFSETOF(SlotBd8Entry, pTexture) == 0x10);
static_assert(sizeof(SlotBd8Entry) == 0x20);
struct SlotObjectBd8 {
    u8 reserved00[8] = {};
    u32 count = 0;                              // +0x08
    u8 pad0c[4] = {};
    const SlotBd8Entry* pEntries = nullptr;     // +0x10
};
static_assert(NN_OFFSETOF(SlotObjectBd8, pEntries) == 0x10);

/// [scene+0xbf0]
struct SlotObjectBf0 {
    static constexpr u8 Flag_HasTexture = 1u << 0;

    u8 reserved00[0x10] = {};
    const SlotTextureView* pTexture = nullptr;  // +0x10: slot 22
    u8 reserved18[0x28] = {};
    u8 flags = 0;                               // +0x40: Flag_*
};
static_assert(NN_OFFSETOF(SlotObjectBf0, pTexture) == 0x10);
static_assert(NN_OFFSETOF(SlotObjectBf0, flags) == 0x40);

/// [scene+0xc98]: the sky
struct SlotSkyTexture {
    u8 reserved00[8] = {};
    SlotTextureView view;         // +0x08
};
struct SlotSky {
    static constexpr u32 Flag_Unk2 = 1u << 2;      // with either of the next two: the sky's texture is slot 24
    static constexpr u32 Flag_Unk5 = 1u << 5;
    static constexpr u32 Flag_Unk6 = 1u << 6;

    u8 reserved000[0x528] = {};
    const SlotSkyTexture* pTexture = nullptr;   // +0x528
    u8 reserved530[0x690] = {};
    u32 flags = 0;                              // +0xbc0: Flag_*
};
static_assert(NN_OFFSETOF(SlotSky, pTexture) == 0x528);
static_assert(NN_OFFSETOF(SlotSky, flags) == 0xbc0);

/// The scene's objects the slots come from
struct SlotScene {
    u8 reserved000[0xbd0] = {};
    const SlotObjectBd0* pBd0 = nullptr;   // +0xbd0
    const SlotObjectBd8* pBd8 = nullptr;   // +0xbd8
    u8 reservedBe0[0x10] = {};
    const SlotObjectBf0* pBf0 = nullptr;   // +0xbf0
    u8 reservedBf8[0xa0] = {};
    const SlotSky* pSky = nullptr;         // +0xc98
};
static_assert(NN_OFFSETOF(SlotScene, pBd0) == 0xbd0);
static_assert(NN_OFFSETOF(SlotScene, pBd8) == 0xbd8);
static_assert(NN_OFFSETOF(SlotScene, pBf0) == 0xbf0);
static_assert(NN_OFFSETOF(SlotScene, pSky) == 0xc98);

/// The dispatcher's context: the object that picks slot 22's default
struct SlotContextOwner {
    u8 reserved000[0x848 + 0x472] = {};
    u8 flags = 0;                          // +0xcba: bit 0: the second default
};
static_assert(NN_OFFSETOF(SlotContextOwner, flags) == 0xcba);
struct SlotContext {
    u8 reserved0000[0x2f00 + 0x1f0] = {};
    const SlotContextOwner* pOwner = nullptr;   // +0x30f0
};
static_assert(NN_OFFSETOF(SlotContext, pOwner) == 0x30f0);

/// The system's default textures
struct SystemTextureSet {
    u8 reserved00[0x18] = {};
    const SlotTextureView* pWaterSim = nullptr;    // +0x18: slot 13 when the simulation is not running
    const SlotTextureView* pSlot26 = nullptr;      // +0x20
    u8 reserved28[8] = {};
    const SlotTextureView* pSlot22[2] = {};        // +0x30
    const SlotTextureView* pSlot16 = nullptr;      // +0x40
};
static_assert(NN_OFFSETOF(SystemTextureSet, pWaterSim) == 0x18);
static_assert(NN_OFFSETOF(SystemTextureSet, pSlot22) == 0x30);
static_assert(NN_OFFSETOF(SystemTextureSet, pSlot16) == 0x40);

/// The water surface simulation's fields the slots read
struct SlotWaterSimRecord {
    u8 reserved000[0x718] = {};
    SlotTextureView output;       // +0x718
    u8 reserved720[0x198] = {};
};
static_assert(NN_OFFSETOF(SlotWaterSimRecord, output) == 0x718);
static_assert(sizeof(SlotWaterSimRecord) == 0x8b8);
struct SlotWaterSim {
    u8 reserved00[0x20] = {};
    u32 viewCount = 0;                             // +0x20
    u8 pad24[4] = {};
    const SlotWaterSimRecord* pRecords = nullptr;  // +0x28: a record per view
    u8 reserved30[0x1b4] = {};
    f32 timer = 0.0f;                              // +0x1e4: how long the simulation still runs
};
static_assert(NN_OFFSETOF(SlotWaterSim, pRecords) == 0x28);
static_assert(NN_OFFSETOF(SlotWaterSim, timer) == 0x1e4);

/// Sets the environment's textures in a view's system texture table (nothing is set in a view that keeps its textures).
void WriteViewSystemSlotsEnv(const SlotSource& source, const SlotScene& scene, const SlotContext& context,
                             RmViewRecord& view, const SlotWaterSim& sim, const SystemTextureSet& systemTextures);

// ---- Water surface simulation update (water/surface_sim_update) -------------

namespace WaterSimFlag {
constexpr u32 kVariation3 = 1u << 2;
constexpr u32 kRun = 1u << 3;
constexpr u32 kPaused = 1u << 4;
constexpr u32 kBit5 = 1u << 5;
constexpr u32 kBit6 = 1u << 6;
}  // namespace WaterSimFlag

enum class WaterSimParamField : u32 {
    VelocityDamping = 0,
    HeightDamping = 1,
    SubStep = 2,
    SimulationSpeed = 3,
    VelocityDiff = 4,
    HeightDiff = 5,
    WaterDepth = 6,
    NormalHeight = 7,
    NormalOffset = 8,
    Count = 9,
};

struct WaterSimParam {
    const WaterSimParam* pParent = nullptr;
    f32 heightDamping = 0.0f;
    f32 heightDiff = 0.0f;
    f32 normalHeight = 0.0f;
    u32 normalOffset = 0;
    f32 simulationSpeed = 0.0f;
    s32 subStep = 1;
    f32 velocityDamping = 0.0f;
    f32 velocityDiff = 0.0f;
    f32 waterDepth = 0.0f;
    u8 own[static_cast<u32>(WaterSimParamField::Count)] = {};
};

struct WaterSimParamHolder {
    const WaterSimParam* pParam = nullptr;
};

struct WaterIntParam {
    const WaterIntParam* pParent = nullptr;
    s32 value = 0;
};

struct WaterSimRecord {
    WaterGpuBlock cubo{};
    s32 floorX = 0;
    s32 floorZ = 0;
    s32 originX = 0;
    s32 originZ = 0;
    f32 centreX = 0.0f;
    f32 height = 0.0f;
    f32 centreZ = 0.0f;
    u8 hasHeight = 0;
};

struct WaterSurfaceSim {
    u32 flags = 0;
    u8 state = 0;  // 1 => initialized
    u32 viewCount = 0;
    WaterSimRecord* pRecords = nullptr;
    f32 words[4] = {};  // origin / 16 (x, z), 1/16, 1/16
    f32 time = 0.0f;
    f32 timer = 0.0f;
    const WaterSimParamHolder* pParamHolder = nullptr;
};

struct WaterSimFrame {
    f32 timeStep = 0.0f;
};

struct WaterSimView {
    u8 index = 0;
};

struct WaterHeightSource {
    u32 flags = 0;
    f32 heightDefault = 0.0f;
    f32 height = std::numeric_limits<f32>::quiet_NaN();
};

struct WaterCameraRecord {
    f32 eye[3] = {};
    f32 look[3] = {};
};

struct WaterSimCubo {
    f32 delta[2] = {};         // 0x00: (new - old origin) * 16
    f32 origin[2] = {};        // 0x08: origin * 16
    f32 velocityDamping = 0.0f;// 0x10: step * (VelocityDamping - 1) + 1
    f32 heightDamping = 0.0f;  // 0x14
    f32 step = 0.0f;           // 0x18
    u32 normalOffset = 0;      // 0x1c
    f32 time = 0.0f;           // 0x20: sim->time before adding step
    f32 velocityDiff = 0.0f;   // 0x24
    f32 heightDiff = 0.0f;     // 0x28
    f32 one = 0.0f;            // 0x2c
    f32 normalHeight8 = 0.0f;  // 0x30: NormalHeight * 8
    u32 zero34 = 0;            // 0x34
    f32 waterDepth = 0.0f;     // 0x38
    f32 scale = 0.0f;          // 0x3c
    u32 zero40[4] = {};        // 0x40
    f32 heightMap[2][4] = {};  // 0x50
    f32 centreX = 0.0f;        // 0x70
    f32 height = 0.0f;         // 0x74
    f32 centreZ = 0.0f;        // 0x78
    u32 reserved7c = 0;        // 0x7c
};
static_assert(sizeof(WaterSimCubo) == 0x80);

struct WaterSimGlobals {
    WaterHeightSource* pHeightSource = nullptr;
    u32 extraFlags = 0;
    f32 cameraDistance = 0.0f;
    const WaterCameraRecord* pMainCamera = nullptr;
    const char* pStageName = nullptr;
    f32 envScale = 4.0f;
    u32 stageVariation = 0;
    bool forceScale10 = false;
    bool hasHeightMap = false;
    f32 heightMap[2][4] = {};
};

const WaterSimParam* ResolveWaterSimParam(const WaterSimParam* pParam, WaterSimParamField field);
s32 SumWaterIntParam(const WaterIntParam* pParam);

void UpdateWaterSurfaceSim(WaterSurfaceSim* pSim,
                           const WaterSimFrame* pFrame,
                           const WaterSimView* pView,
                           const WaterSimGlobals& globals,
                           WaterSimCubo& cubo);

}  // namespace gsys
