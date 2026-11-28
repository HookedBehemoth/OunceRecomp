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
    u8 reserved00[0x0a] = {};
    u16 flags = 0;          // +0x0a
    u8 reserved0c[4] = {};  // +0x0c
    u8 texture10[8] = {};   // +0x10
};
static_assert(NN_OFFSETOF(SlotSource, flags) == 0x0a);
static_assert(NN_OFFSETOF(SlotSource, texture10) == 0x10);

struct SlotObjectBd0 {
    u8 reserved00[8] = {};
    u32 count = 0;          // +0x08
    u8 reserved0c[4] = {};  // +0x0c
    u64 entries = 0;        // +0x10
};
static_assert(NN_OFFSETOF(SlotObjectBd0, entries) == 0x10);

struct SlotObjectBd8 {
    u8 reserved00[8] = {};
    u32 count = 0;          // +0x08
    u8 reserved0c[4] = {};  // +0x0c
    u64 entries = 0;        // +0x10
};
static_assert(NN_OFFSETOF(SlotObjectBd8, entries) == 0x10);

struct SlotObjectBf0 {
    u8 reserved00[0x10] = {};
    u64 texture = 0;          // +0x10
    u8 reserved18[0x28] = {};
    u8 flags = 0;             // +0x40
};
static_assert(NN_OFFSETOF(SlotObjectBf0, texture) == 0x10);
static_assert(NN_OFFSETOF(SlotObjectBf0, flags) == 0x40);

struct SlotSky {
    u8 reserved00[0x528] = {};
    u64 lut = 0;                // +0x528
    u8 reserved530[0x690] = {};
    u32 flags = 0;              // +0xbc0
};
static_assert(NN_OFFSETOF(SlotSky, lut) == 0x528);
static_assert(NN_OFFSETOF(SlotSky, flags) == 0xbc0);

struct SlotScene {
    u8 reserved00[0xbd0] = {};
    const SlotObjectBd0* pBd0 = nullptr;  // +0xbd0
    const SlotObjectBd8* pBd8 = nullptr;  // +0xbd8
    u8 reservedBe0[0x10] = {};
    const SlotObjectBf0* pBf0 = nullptr;  // +0xbf0
    u8 reservedBf8[0xa0] = {};
    const SlotSky* pSky = nullptr;        // +0xc98
};
static_assert(NN_OFFSETOF(SlotScene, pBd0) == 0xbd0);
static_assert(NN_OFFSETOF(SlotScene, pBd8) == 0xbd8);
static_assert(NN_OFFSETOF(SlotScene, pBf0) == 0xbf0);
static_assert(NN_OFFSETOF(SlotScene, pSky) == 0xc98);

struct SlotCtxObject {
    u8 reserved00[0x472] = {};
    u8 flags = 0;  // +0x472
};
static_assert(NN_OFFSETOF(SlotCtxObject, flags) == 0x472);

struct SlotCtxSub {
    u8 reserved00[0x1f0] = {};
    u64 object = 0;  // +0x1f0
};
static_assert(NN_OFFSETOF(SlotCtxSub, object) == 0x1f0);

struct SlotCtx {
    u8 reserved00[0x2f00] = {};
    SlotCtxSub sub{};  // +0x2f00
};
static_assert(NN_OFFSETOF(SlotCtx, sub) == 0x2f00);

struct SystemTextureSet {
    u8 reserved00[0x18] = {};
    u64 waterSimDefault = 0;  // +0x18
    u64 slot26Default = 0;    // +0x20
    u8 reserved28[8] = {};
    u64 slot22[2] = {};       // +0x30 / +0x38
    u64 slot16 = 0;           // +0x40
};
static_assert(NN_OFFSETOF(SystemTextureSet, waterSimDefault) == 0x18);
static_assert(NN_OFFSETOF(SystemTextureSet, slot22) == 0x30);
static_assert(NN_OFFSETOF(SystemTextureSet, slot16) == 0x40);

constexpr u64 WaterSimRecordSize = 0x8b8;
constexpr u64 WaterSimRecordOutputView = 0x718;

struct SlotWaterSim {
    u8 reserved00[0x20] = {};
    u32 viewCount = 0;         // +0x20
    u8 reserved24[4] = {};
    u64 records = 0;           // +0x28
    u8 reserved30[0x1b4] = {};
    f32 timer = 0.0f;          // +0x1e4
};
static_assert(NN_OFFSETOF(SlotWaterSim, records) == 0x28);
static_assert(NN_OFFSETOF(SlotWaterSim, timer) == 0x1e4);

inline const SlotCtxObject* GetViewCtxObject(const SlotCtxSub* pSub) {
    const u64 o = pSub->object;
    return o == 0 ? nullptr : reinterpret_cast<const SlotCtxObject*>(o + 0x848);
}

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

namespace WaterSimParamOwn {
constexpr u32 kVelocityDamping = 0x6c;
constexpr u32 kHeightDamping = 0x6d;
constexpr u32 kSubStep = 0x6e;
constexpr u32 kSimulationSpeed = 0x6f;
constexpr u32 kVelocityDiff = 0x70;
constexpr u32 kHeightDiff = 0x71;
constexpr u32 kWaterDepth = 0x72;
constexpr u32 kNormalHeight = 0x73;
constexpr u32 kNormalOffset = 0x74;
}  // namespace WaterSimParamOwn

enum class WaterParamType : u8 {
    EnvParam,
    StageParam,
    WaterSimParam,
};

struct WaterParamLinkBlock {
    const void* pObject = nullptr;  // +0x00
    u8 reserved08[4] = {};
    u32 generation = 0;             // +0x0c
};
static_assert(NN_OFFSETOF(WaterParamLinkBlock, generation) == 0x0c);

struct WaterParamHeader {
    const void* pTypeInfo = nullptr;              // +0x00
    u8 reserved08[8] = {};                        // +0x08
    u64 hasParent = 0;                            // +0x10
    const WaterParamLinkBlock* pLink = nullptr;   // +0x18
    u32 generation = 0;                           // +0x20
    u32 pad24 = 0;                                // +0x24
};
static_assert(NN_OFFSETOF(WaterParamHeader, hasParent) == 0x10);
static_assert(NN_OFFSETOF(WaterParamHeader, generation) == 0x20);

struct WaterSimParam {
    WaterParamHeader header{};
    u8 reserved28[0x10] = {};
    f32 heightDamping = 0.0f;    // +0x38
    f32 heightDiff = 0.0f;       // +0x3c
    f32 normalHeight = 0.0f;     // +0x40
    u32 normalOffset = 0;        // +0x44
    f32 simulationSpeed = 0.0f;  // +0x48
    s32 subStep = 1;             // +0x4c
    f32 velocityDamping = 0.0f;  // +0x50
    f32 velocityDiff = 0.0f;     // +0x54
    f32 waterDepth = 0.0f;       // +0x58
    u8 reserved5c[0x10] = {};
    u8 own[9] = {};              // +0x6c
};
static_assert(NN_OFFSETOF(WaterSimParam, heightDamping) == 0x38);
static_assert(NN_OFFSETOF(WaterSimParam, waterDepth) == 0x58);
static_assert(NN_OFFSETOF(WaterSimParam, own) == 0x6c);

struct WaterSimParamHolder {
    u8 reserved00[0x150] = {};
    WaterSimParam* pParam = nullptr;  // +0x150
};
static_assert(NN_OFFSETOF(WaterSimParamHolder, pParam) == 0x150);

struct WaterIntParam {
    s32 (*pGetValue)(const WaterIntParam* pSelf) = nullptr;  // +0x00 (null => read value)
    u8 reserved08[8] = {};                                   // +0x08
    const WaterIntParam* pParent = nullptr;                  // +0x10
    u8 reserved18[0x0c] = {};                                // +0x18
    s32 value = 0;                                           // +0x24
};
static_assert(NN_OFFSETOF(WaterIntParam, pParent) == 0x10);
static_assert(NN_OFFSETOF(WaterIntParam, value) == 0x24);

struct WaterEnvNode {
    WaterParamHeader header{};
    u8 reserved28[0x10] = {};
    const char* pString38 = nullptr;  // +0x38
    WaterIntParam int40{};            // +0x40
    u8 reserved68[0x1e] = {};
    u8 own86 = 0;                     // +0x86
    u8 reserved87 = 0;                // +0x87
    u8 own88 = 0;                     // +0x88
};
static_assert(NN_OFFSETOF(WaterEnvNode, pString38) == 0x38);
static_assert(NN_OFFSETOF(WaterEnvNode, int40) == 0x40);
static_assert(NN_OFFSETOF(WaterEnvNode, own86) == 0x86);
static_assert(NN_OFFSETOF(WaterEnvNode, own88) == 0x88);

struct WaterStageNode {
    WaterParamHeader header{};
    u8 reserved28[0xd8] = {};
    const char* pName = nullptr;        // +0x100
    u8 reserved108[0x60] = {};
    const WaterEnvNode* pEnv = nullptr; // +0x168
    u8 reserved170[0x154] = {};
    u32 word2c4 = 0;                    // +0x2c4
    u8 reserved2c8[0xa9] = {};
    u8 own371 = 0;                      // +0x371
    u8 reserved372[0x47] = {};
    u8 own3b9 = 0;                      // +0x3b9
    u8 reserved3ba[0x0b] = {};
    u8 own3c5 = 0;                      // +0x3c5
};
static_assert(NN_OFFSETOF(WaterStageNode, pName) == 0x100);
static_assert(NN_OFFSETOF(WaterStageNode, pEnv) == 0x168);
static_assert(NN_OFFSETOF(WaterStageNode, word2c4) == 0x2c4);
static_assert(NN_OFFSETOF(WaterStageNode, own371) == 0x371);
static_assert(NN_OFFSETOF(WaterStageNode, own3b9) == 0x3b9);
static_assert(NN_OFFSETOF(WaterStageNode, own3c5) == 0x3c5);

struct WaterStageHandle {
    const void* pVtable = nullptr;      // +0x00
    u8 reserved08[0x30] = {};
    char* pNameBuffer = nullptr;        // +0x38
    s32 nameLength = 0;                 // +0x40
    u8 reserved44[0x10c] = {};
    const WaterStageNode* pNode = nullptr;  // +0x150
    u8 reserved158[0x0c] = {};
    s32 refcount = 0;                   // +0x164
};
static_assert(NN_OFFSETOF(WaterStageHandle, pNameBuffer) == 0x38);
static_assert(NN_OFFSETOF(WaterStageHandle, pNode) == 0x150);
static_assert(NN_OFFSETOF(WaterStageHandle, refcount) == 0x164);

struct WaterStageHolder {
    u8 reserved00[0x38] = {};
    WaterStageHandle* pStage = nullptr;  // +0x38
};
static_assert(NN_OFFSETOF(WaterStageHolder, pStage) == 0x38);

struct WaterReleaseQueue {
    u8 reserved00[0x18] = {};
    const void* pFilter = nullptr;  // +0x18
    u8 reserved20[0x40] = {};
    s32 capacity = 0;               // +0x60
    u8 reserved64[4] = {};
    u64* pRing = nullptr;           // +0x68
    u32 head = 0;                   // +0x70
    u32 tail = 0;                   // +0x74
};
static_assert(NN_OFFSETOF(WaterReleaseQueue, capacity) == 0x60);
static_assert(NN_OFFSETOF(WaterReleaseQueue, head) == 0x70);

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
    u32 flags2fc = 0;
    f32 heightDefault = 0.0f;
    f32 height = std::numeric_limits<f32>::quiet_NaN();
};

struct WaterCameraRecord {
    f32 eye[3] = {};
    f32 look[3] = {};
};

struct WaterNamedCamera {
    const WaterCameraRecord* pRecord = nullptr;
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
    u32 extraFlags120 = 0;
    f32 extraValue2b0 = 0.0f;
    const void* pCameraManager = nullptr;
    const WaterStageHolder* pStageHolder = nullptr;
    u64 forceScale10Word = 0;
    WaterReleaseQueue* pReleaseQueue = nullptr;

    const void* (*pParamCast)(const void* pObject, WaterParamType type) = nullptr;
    const WaterNamedCamera* (*pFindCameraByName)(const void* pManager, const char* pName) = nullptr;
    void (*pHeightMapParams)(f32 out0[4], f32 out1[4], const WaterEnvNode* pEnv, f32 height) = nullptr;
    bool (*pReleaseAccepts)(const void* pFilter, const WaterStageHandle* pHandle) = nullptr;
    u64 (*pHandleHashSeed)(const WaterStageNode* pNode) = nullptr;
    u64 (*pHashMurmur64a)(const char* pString, u64 seed) = nullptr;
};

const void* GetWaterParamParent(const WaterParamHeader* pNode,
                                WaterParamType type,
                                const void* (*pParamCast)(const void*, WaterParamType));
const f32* GetWaterSimNormalHeight(const WaterSimParam* pParam,
                                   const void* (*pParamCast)(const void*, WaterParamType));
const u32* GetStageParamWord2c4(const WaterStageNode* pNode,
                                const void* (*pParamCast)(const void*, WaterParamType));
const char* const* GetStageParamName(const WaterStageNode* pNode,
                                     const void* (*pParamCast)(const void*, WaterParamType));
const char* const* GetEnvParamString(const WaterEnvNode* pNode,
                                     const void* (*pParamCast)(const void*, WaterParamType));
s32 SumWaterIntParam(const WaterIntParam* pParam);

void UpdateWaterSurfaceSim(WaterSurfaceSim* pSim,
                           const WaterSimFrame* pFrame,
                           const WaterSimView* pView,
                           const WaterSimGlobals& globals,
                           WaterSimCubo& cubo);

}  // namespace gsys
