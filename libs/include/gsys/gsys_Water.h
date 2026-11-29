#pragma once

#include <limits>

#include "nn/types.h"
#include "sead/sead_Frustum.h"

namespace gsys {

// ---- Water volume view list (water/water_volume_list) -----------------------

namespace WaterPoolFlag {
constexpr u32 kCpuCached = 1u << 2;
}  // namespace WaterPoolFlag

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

struct WaterMemoryPool {
    u32 flags = 0;
    void (*pFlushMappedRange)(WaterMemoryPool* pPool, u64 offset, u64 size) = nullptr;
};

struct WaterGpuBlock {
    const WaterBlockLayout* pLayout = nullptr;
    u8* pCurrentCpu = nullptr;
    u8* pCpuBase = nullptr;
    u64 offset = 0;
    WaterMemoryPool* pMemoryPool = nullptr;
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

// ---- View system texture slots (water/view_slots_env_write) -----------------

namespace SystemTextureSlot {
constexpr s32 kUnk12 = 12;
constexpr s32 kGbufferShadow = 13;
constexpr s32 kUnk14 = 14;
constexpr s32 kUnk16 = 16;
constexpr s32 kUnk22 = 22;
constexpr s32 kUser0 = 24;
constexpr s32 kUser1 = 25;
constexpr s32 kUnk26 = 26;
constexpr s32 kCount = 45;
}  // namespace SystemTextureSlot

namespace ViewSlotsFlag {
constexpr u8 kLocked = 1u << 1;
}  // namespace ViewSlotsFlag

namespace SlotStateFlag {
constexpr u8 kDefault = 1u << 0;
}  // namespace SlotStateFlag

struct ViewSystemSlots {
    u8 reserved00[8] = {};
    u8 view = 0;                                   // +0x08
    u8 reserved09 = 0;                             // +0x09
    u8 flags = 0;                                  // +0x0a
    u8 reserved0b[0x15] = {};                      // +0x0b
    u64 texture[SystemTextureSlot::kCount] = {};   // +0x20
    struct State {
        u8 bits = 0;
        u8 reserved01[0x0f] = {};
    } state[SystemTextureSlot::kCount] = {};       // +0x188
};
static_assert(NN_OFFSETOF(ViewSystemSlots, view) == 0x08);
static_assert(NN_OFFSETOF(ViewSystemSlots, flags) == 0x0a);
static_assert(NN_OFFSETOF(ViewSystemSlots, texture) == 0x20);
static_assert(NN_OFFSETOF(ViewSystemSlots, state) == 0x188);

namespace SlotSourceFlag {
constexpr u16 kOwnSlot26 = 1u << 0;
constexpr u16 kNoSlot22 = 1u << 1;
}  // namespace SlotSourceFlag

struct SlotSource {
    u16 flags = 0;
    u64 ownSlot26Texture = 0;
};

struct SlotObjectBd0 {
    u32 count = 0;
    u64 entriesBase = 0;
    u64 firstEntryTexture = 0;
};

struct SlotObjectBd8Entry {
    u8 reserved00[0x10] = {};
    u64 textureBase = 0;  // +0x10
    u8 reserved18[0x08] = {};
};
static_assert(sizeof(SlotObjectBd8Entry) == 0x20);

struct SlotObjectBd8 {
    u32 count = 0;
    const SlotObjectBd8Entry* pEntries = nullptr;
};

struct SlotObjectBf0 {
    u64 texture = 0;
    u8 flags = 0;
};

struct SlotSky {
    u64 lut = 0;
    u32 flags = 0;
};

struct SlotScene {
    const SlotObjectBd0* pBd0 = nullptr;
    const SlotObjectBd8* pBd8 = nullptr;
    const SlotObjectBf0* pBf0 = nullptr;
    const SlotSky* pSky = nullptr;
};

struct SlotCtxObject {
    u8 flags = 0;
};

struct SlotCtxSub {
    const SlotCtxObject* pObject = nullptr;
};

struct SlotCtx {
    SlotCtxSub sub{};
};

struct SystemTextureSet {
    u64 waterSimDefault = 0;
    u64 slot26Default = 0;
    u64 slot22[2] = {};
    u64 slot16 = 0;
};

constexpr u64 WaterSimRecordSize = 0x8b8;
constexpr u64 WaterSimRecordOutputView = 0x718;

struct SlotWaterSim {
    u32 viewCount = 0;
    u64 records = 0;
    f32 timer = 0.0f;
};

void WriteViewSystemSlotsEnv(const SlotSource* pSrc,
                             const SlotScene* pScene,
                             const SlotCtx* pCtx,
                             ViewSystemSlots* pSlots,
                             const SlotWaterSim* pSim,
                             const SystemTextureSet* pSystemTextures);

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
