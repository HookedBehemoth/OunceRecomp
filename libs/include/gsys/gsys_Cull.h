#pragma once

#include "agl/agl_Parameter.h"
#include "gsys/gsys_Occluder.h"
#include "nn/types.h"
#include "sead/sead_Frustum.h"

namespace gsys {

// ---- Culling flags & masks --------------------------------------------------

namespace CullViewMask {
constexpr u32 kView = 1u << 0;
constexpr u32 kSecondCameraBit = 1;
constexpr u32 kSecondCamera = 1u << kSecondCameraBit;
constexpr u32 kCascade0Bit = 5;
constexpr u32 kCascade0 = 1u << kCascade0Bit;
constexpr u32 kCascades = 0xffu << kCascade0Bit;
}  // namespace CullViewMask

namespace CullFlag {
constexpr s32 kOccluderBit = 4;
constexpr u32 kOccluder = 1u << kOccluderBit;
constexpr u32 kLodCount = 1u << 5;
}  // namespace CullFlag

namespace CullRecordFlag {
constexpr s32 kCascadeTestBit = 2;
constexpr u8 kCascadeTest = 1u << kCascadeTestBit;
constexpr u8 kKeepLod = 1u << 1;
}  // namespace CullRecordFlag

namespace CullInstanceFlag {
constexpr u16 kDraw = 1u << 0;
constexpr u16 kContext = 1u << 3;
constexpr u16 kLodChanged = 1u << 5;
constexpr u16 kHasRecords = 1u << 6;
constexpr u16 kEntryFrom90 = 1u << 9;
}  // namespace CullInstanceFlag

namespace CullOccluderResult {
constexpr u32 kNotProvenVisible = 1u << 0;
constexpr u32 kCellBits = 0x06u;
}  // namespace CullOccluderResult

// ---- Per-view LOD nibble & visible list (cull/lod_nibble, cull/visible_list) ----

struct InstanceViewRecord {
    u32 visibilityMask = 0;
    f32 viewDepth = 0.0f;
    f32 screenSize = 0.0f;
    u8 flags = 0;
    u8 lod = 0;
    u8 occluderBits = 0;
    const u8* pLodSource = nullptr;
    u64 queryBlock = 0;
    u32 querySlotCount = 0;
};

struct CullInstance {
    u64 unk10 = 0;
    const f32* pWorldSphere = nullptr;
    u32 viewMask = 0;
    u64 unk80 = 0;
    u16 unk84 = 0;
    u16 flags = 0;
    u16 unk88 = 0;
    u64 unk90 = 0;
    u32 lodNibbles = 0;
    bool resourceReady = true;
    InstanceViewRecord* pViewRecords = nullptr;
};

struct VisibleEntry {
    u64 unk00 = 0;
    u64 unk08 = 0;
    u32 visibilityMask = 0;
    u8 lod = 0;
    u16 slot = 0;
    u64 unk20 = 0;
    u64 queryBlock = 0;
    u32 querySlotCount = 0;
};

struct VisibleList {
    s32 count = 0;
    VisibleEntry* pEntries = nullptr;
};

void StoreInstanceLodNibble(CullInstance& inst, u8 lod, u32 view, u32 parity);
void AddVisibleListEntry(VisibleList& list, const CullInstance& inst, s32 view, u32 mask, u8 lod);

// ---- Cube shadow culling & records (cull/cube_record, cull/visible_list) ----

constexpr u64 CubeMaterialStride = 0x20u;
constexpr u8 CubeMaterialCastsMask = 1u << 0;
constexpr u32 CubeListBit0 = 1u << 0;

struct CubeMaterialEntry {
    u8 reserved00[0x10] = {};
    u8 stateClass = 0;
    u8 reserved11[0x0f] = {};
};
static_assert(sizeof(CubeMaterialEntry) == CubeMaterialStride);

struct CubeModelParams {
    const CubeMaterialEntry* pMaterials = nullptr;
    u32 cubeLists = 0;
};

struct CubeModelRef {
    CubeModelParams* pParams = nullptr;
};

struct CubeShape {
    u16 drawFlags = 0;
    u8 sortSubKey = 0;
    u16 sortGroup = 0;
    u32 materialIndex = 0;
    const CubeModelRef* pModel = nullptr;
    s32 keyMiddle = 0;
};

struct CubeShadowRecord {
    const CubeShape* pShape = nullptr;
    u32 faceMask = 0;
    u32 reserved0c = 0;
    u64 key = 0;
    u16 lodMaterial = 0;
};

struct CubeRecordBuffer {
    s32 capacity = 0;
    CubeShadowRecord* pRecords = nullptr;
};

struct CubeKeyList {
    s32 count = 0;
    CubeShadowRecord** ppEntries = nullptr;
};

struct CubeFaceSet {
    s32 faceCount = 0;
    s32 lodLimit = 0;
    const sead::Frustum* const* ppFaceCameras = nullptr;
    s32* pRecordCounter = nullptr;
    CubeRecordBuffer* pRecordBuffer = nullptr;
    CubeKeyList* pKeyLists[2] = {};
};

bool TestCubeSphere(const sead::Frustum& cam, const f32 sphere[4]);
s32 AddCubeRecord(CubeFaceSet& set, const CubeShape& shape, u32 mask, u32 lod);

// ---- Shadow cascade box & sphere tests (cull/cascade_box, cascade_sphere, model_sphere) ----

constexpr s32 MaxCascadePlanes = 0x18;

struct ShadowCascadePlanes {
    s32 planeCount = 0;
    f32 planes[MaxCascadePlanes][4] = {};
};

struct SunShadowCullSet {
    s32 cascadeCount = 0;
    u32 planesCount = 0;
    const ShadowCascadePlanes* pCascadePlanes = nullptr;
};

struct ShadowCullContext {
    u32 shadowCount = 0;
    const SunShadowCullSet* pShadows = nullptr;
    const f32* pCascadeSkipLimits = nullptr;  // stride 1 float per cascade
};

u32 TestCascadeBox(const ShadowCullContext& ctx, f32 sizeMetric, u32 view, const f32 box[6], u32 mask);
u32 TestCascadeSphere(const ShadowCullContext& ctx, u32 view, u32 activeMask, const f32 sphere[4]);

struct ModelCullParams {
    u8 cameraIndex = 0;
    u8 cullBits = 0;
};

struct CullView {
    u16 viewIndex = 0;
    f32 viewDepthLimit = 0.0f;
    const sead::Frustum* const* ppCameras = nullptr;
    const sead::Frustum* pSecondCamera = nullptr;
    const GridOccluder* pOccluder = nullptr;
};

struct ViewCullRecord {
    const CullView* pView = nullptr;
    const ModelCullParams* pModelParams = nullptr;
    u32 mask = 0;
    u32 fullMask = 0;
    u8 flags = 0;
    u32 occluderBits = 0;
};

void TestModelSphereView(f32 viewZ, ViewCullRecord& rec, const f32 sphere[4], u32 cullFlags);
void CalcCascadeMaskSphere(f32 sizeMetric, ViewCullRecord& rec, const ShadowCullContext& ctx, const f32 sphere[4]);
void CalcCascadeMaskBox(f32 sizeMetric, ViewCullRecord& rec, const ShadowCullContext& ctx, const f32 box[6]);
void CalcCascadeMaskInstance(f32 sizeMetric, ViewCullRecord& rec, const ShadowCullContext& ctx, const f32 sphere[4]);

// ---- Cull view slot setup (cull/view_setup) ---------------------------------

struct CullViewPassRecord {
    u64 sortKeyMask = 0;       // +0x00
    u64 entryList = 0;         // +0x08
    u8 reserved10[0x08] = {};  // +0x10
    s32 activeCount = 0;       // +0x18
    u32 drawCount = 0;         // +0x1c
    u8 reserved20[0x10] = {};  // +0x20
    u32 batchCount = 0;        // +0x30
    u8 reserved34[0xcc] = {};  // +0x34
};
static_assert(sizeof(CullViewPassRecord) == 0x100);

struct CullViewSlot {
    u16 viewIndex = 0;                   // +0x000
    u8 flags = 0;                        // +0x002
    u8 lodMode = 0;                      // +0x003
    u32 nearFlagDepth = 0;               // +0x004
    u32 viewDepthLimit = 0;              // +0x008
    u32 cullMaskBits = 0;                // +0x00c
    u32 cullBits = 0;                    // +0x010
    u32 reserved14 = 0;                  // +0x014
    u64 frustums[28] = {};               // +0x018
    u64 passFrustums[28] = {};           // +0x0f8
    u8 reserved1d8[0x10] = {};           // +0x1d8
    CullViewPassRecord passes[6] = {};   // +0x1e8
    u8 reserved7e8[0x30] = {};           // +0x7e8
    u64 occluder = 0;                    // +0x818
    u64 cameraRecords = 0;               // +0x820
    u64 cameraRecords1a8 = 0;            // +0x828
};
static_assert(NN_OFFSETOF(CullViewSlot, frustums) == 0x018);
static_assert(NN_OFFSETOF(CullViewSlot, passFrustums) == 0x0f8);
static_assert(NN_OFFSETOF(CullViewSlot, passes) == 0x1e8);
static_assert(NN_OFFSETOF(CullViewSlot, passes) + 5 * sizeof(CullViewPassRecord) +
                  NN_OFFSETOF(CullViewPassRecord, activeCount) ==
              0x700);
static_assert(NN_OFFSETOF(CullViewSlot, occluder) == 0x818);
static_assert(sizeof(CullViewSlot) == 0x830);

struct CullViewList {
    u32 counter = 0;
    u32 count = 0;
    CullViewSlot* pViews = nullptr;
};

struct ViewSetupSettings {
    u8 enableViewCull = 0;
    u8 enableStaticShadow = 0;
    u8 enableDynamicCull = 0;
    u8 disableDynamicCull = 0;
};

struct ViewSetupScene {
    u8 useAltNearDepth = 0;
    const ViewSetupSettings* pSettings = nullptr;
    u16 sceneStateFlags = 0;
    u32 activeViewMask = 0;
    u32 primaryViewMask = 0;
    u8 staticShadowBits = 0;
    u8 enablePass5Flag = 0;
    u8 enableShadowFlag = 0;
    u64 shadowResourceHandle = 0;
    u8 lodMode = 0;
    u32 cullMaskBits = 0;
    u64 nearOverride = 0;
};

struct ViewSetupViewData {
    u8 viewIndex = 0;
    u64 cameraRecords = 0;
    u32 nearDepthAlt = 0;
    u32 viewDepth = 0;
    u16 flags = 0;
};

struct ViewSetupRecords {
    u32 nearDepth = 0;
    u64 occluder = 0;
};

CullViewSlot& SetupCullView(CullViewList& list,
                            const ViewSetupScene& scene,
                            const ViewSetupViewData& vd,
                            const ViewSetupRecords& vr);

// ---- Instance LOD selection (lod/instance_lod) ------------------------------

namespace SceneLodFlag {
constexpr u64 kScreenSizeRule = 1ull << 22;
constexpr u32 kKeepStartLod = 1u << 3;
constexpr u8 kForceKind3 = 1u << 4;
constexpr u8 kForceKind0 = 1u << 5;
constexpr u8 kForceKind1 = 1u << 6;
constexpr u8 kForceKind2 = 1u << 7;
}  // namespace SceneLodFlag

namespace ModelLodFlag {
constexpr u32 kCubeMapLod = 1u << 22;
constexpr u32 kHandheld1080 = 1u << 23;
constexpr u32 kFovyRule = 1u << 24;
}  // namespace ModelLodFlag

constexpr u32 MaxDeviationLods = 15;
constexpr s32 NoForcedLod = -1;

struct ModelLodParams {
    s32 raisedStartLod = 0;
    u8 raiseStart = 0;
    f32 startCoefficient = 1.0f;
    f32 maxLevelScale = 1.0f;
    f32 maxDeviation[MaxDeviationLods] = {};
    s8 forcedLod = static_cast<s8>(NoForcedLod);
    u8 kind = 0;
    u32 flags = 0;
};

struct SceneLodSettings {
    const agl::utl::ParameterNode* pModelLodParam = nullptr;
    f32 distanceOffset = 0.0f;
    f32 fovy = 0.0f;
    f32 distanceLimit = 0.0f;
    f32 startScale = 1.0f;
    u64 renderFlags = 0;
    u32 lodFlags = 0;
    u8 forcedMaxKinds = 0;
    f32 screenHeight = 1080.0f;
    f32 screenScale = 1.0f;
    f32 kindSizeFactor[4] = {1.0f, 1.0f, 1.0f, 1.0f};
};

struct LodTable {
    f32 distance = 0.0f;
    f32 stepScale = 0.0f;
    u8 cascadeCut = 0xff;
    f32 sizeThresholds[8] = {};
};

struct LodQuery {
    const SceneLodSettings* pOwner = nullptr;
    const ModelLodParams* pModelLod = nullptr;
    const LodTable* pLodTable = nullptr;
    s32 lodCount = 1;
    s32 minLod = 0;
    f32 viewDepthLimit = 0.0f;
    f32 sphere[4] = {};
    u32 occluderBits = 0;
    bool resourceReady = true;
};

struct LodRuleConfig {
    bool ownerlessDistanceRule = true;
    agl::utl::ParameterTypeId paramType{};
    agl::utl::ParameterCastFn paramCast = nullptr;
};

void ChooseInstanceLod(InstanceViewRecord& rec, const LodQuery& query, const LodRuleConfig& cfg);

struct InstanceSet {
    CullInstance* const* ppInstances = nullptr;
    u16 instanceCount = 0;
    u32 viewCount = 0;
    VisibleList* pVisibleLists = nullptr;
};

struct InstanceCullModel {
    u8 lodCount = 0;
    const ModelCullParams* pParams = nullptr;
    const LodTable* pLodTables = nullptr;
    const ModelLodParams* pModelLod = nullptr;
    InstanceSet* pInstanceSet = nullptr;
    const SceneLodSettings* pLodOwner = nullptr;
};

struct InstanceCullContext {
    const CullView* pView = nullptr;
    const ModelCullParams* pModelParams = nullptr;
    u32 mask = 0;
    u8 flags = 0;
    f32 maxDepth = 0.0f;
    u32 fullMask = 0;
    f32 maxScreenSize = 0.0f;
    u8 minLod = 0;
    VisibleEntry* pArenaCursor = nullptr;
};

bool CullInstancesView(const InstanceCullModel& model,
                       InstanceCullContext& ctx,
                       u32 flags,
                       u32 frameParity,
                       const LodRuleConfig& lodCfg);

}  // namespace gsys
