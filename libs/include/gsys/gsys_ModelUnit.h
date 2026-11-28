#pragma once

#include "nn/g3d/g3d_ShapeObj.h"
#include "nn/types.h"

namespace gsys {

// ---- Material parameter & model unit ----------------------------------------

namespace MaterialDirtyFlag {
constexpr u8 SharedPending = 1u << 0;
}  // namespace MaterialDirtyFlag

struct MaterialParamRecord {
    u64 converter = 0;         // +0x00
    const char* pName = nullptr;  // +0x08
    u16 valueOffset = 0;       // +0x10
    u8 type = 0;               // +0x12
    u8 pad13[5] = {};          // +0x13
};
static_assert(sizeof(MaterialParamRecord) == 0x18);
static_assert(NN_OFFSETOF(MaterialParamRecord, valueOffset) == 0x10);
static_assert(NN_OFFSETOF(MaterialParamRecord, type) == 0x12);

struct MaterialParamTable {
    u8 reserved00[0x20] = {};                   // +0x00
    const MaterialParamRecord* pRecords = nullptr;  // +0x20
    u8 reserved28[0x22] = {};                   // +0x28
    u16 count = 0;                              // +0x4a
    u8 pad4c[4] = {};                           // +0x4c

    s32 FindParamIndex(const char* pName) const;
};
static_assert(sizeof(MaterialParamTable) == 0x50);
static_assert(NN_OFFSETOF(MaterialParamTable, pRecords) == 0x20);
static_assert(NN_OFFSETOF(MaterialParamTable, count) == 0x4a);

struct ShadingParamCache {
    u8 reserved00[0x0c] = {};   // +0x00
    s16 viewParam = -1;         // +0x0c
    u8 reserved0e[0x14f] = {};  // +0x0e
    u8 flags15d = 0;            // +0x15d
    u8 reserved15e[2] = {};     // +0x15e
    u8 flags160 = 0;            // +0x160
    u8 flags161 = 0;            // +0x161
    u8 reserved162[0xa6] = {};  // +0x162
    u8 flags208 = 0;            // +0x208
    u8 flags209 = 0;            // +0x209
};
static_assert(NN_OFFSETOF(ShadingParamCache, viewParam) == 0x0c);
static_assert(NN_OFFSETOF(ShadingParamCache, flags15d) == 0x15d);
static_assert(NN_OFFSETOF(ShadingParamCache, flags160) == 0x160);
static_assert(NN_OFFSETOF(ShadingParamCache, flags208) == 0x208);

struct MaterialShading {
    u8 reserved00[0x10] = {};                          // +0x00
    const MaterialParamTable* const* ppTable = nullptr;  // +0x10
    u8 reserved18[0x48] = {};                          // +0x18
    const s32* pBlockOffsets = nullptr;                // +0x60
    u8 reserved68[0x18] = {};                          // +0x68
    const u32* pSharedMask = nullptr;                  // +0x80
    const ShadingParamCache* pParams = nullptr;        // +0x88
    u8 reserved90[0x14] = {};                          // +0x90
    u16 alwaysWrite = 0;                               // +0xa4
    u8 padA6[2] = {};                                  // +0xa6
};
static_assert(NN_OFFSETOF(MaterialShading, ppTable) == 0x10);
static_assert(NN_OFFSETOF(MaterialShading, pBlockOffsets) == 0x60);
static_assert(NN_OFFSETOF(MaterialShading, pSharedMask) == 0x80);
static_assert(NN_OFFSETOF(MaterialShading, pParams) == 0x88);
static_assert(NN_OFFSETOF(MaterialShading, alwaysWrite) == 0xa4);

struct MaterialDirty {
    u32* pShared = nullptr;  // +0x00
    u32* pCopies = nullptr;  // +0x08
    s32 copyCount = 0;       // +0x10
    s32 words = 0;           // +0x14
    s32 unk18 = 0;           // +0x18
    u8 flags = 0;            // +0x1c
    u8 copyDirty = 0;        // +0x1d
    u8 pad1e[2] = {};        // +0x1e
};
static_assert(sizeof(MaterialDirty) == 0x20);
static_assert(NN_OFFSETOF(MaterialDirty, flags) == 0x1c);

struct Material {
    const MaterialShading* pShading = nullptr;  // +0x00
    u8 reserved08[0x08] = {};                   // +0x08
    MaterialDirty dirty{};                      // +0x10
    u8 reserved30[0x10] = {};                   // +0x30
    const void* pBuffers = nullptr;             // +0x40
    u8* pValues = nullptr;                      // +0x48
    u8 reserved50[0x10] = {};                   // +0x50
    u64 blockSize = 0;                          // +0x60
    u64 unk68 = 0;                              // +0x68
    u8 reserved70[0x10] = {};                   // +0x70

    s32 FindParamIndex(const char* pName) const;
};
static_assert(sizeof(Material) == 0x80);
static_assert(NN_OFFSETOF(Material, dirty) == 0x10);
static_assert(NN_OFFSETOF(Material, pValues) == 0x48);
static_assert(NN_OFFSETOF(Material, blockSize) == 0x60);

constexpr u32 ModelDirtyCopiesShift = 7u;
constexpr u32 ModelDirtyCopiesMask = 7u << ModelDirtyCopiesShift;
constexpr s32 NoMaterialParam = -1;

struct ModelUnit {
    u8 reserved00[0x14] = {};                 // +0x00
    u16 ring = 0;                             // +0x14
    u8 reserved16[0xf2] = {};                 // +0x16
    Material* pMaterials = nullptr;           // +0x108
    Material* const* ppMaterials = nullptr;   // +0x110

    Material* GetMaterial(s32 index) const {
        return ppMaterials ? ppMaterials[index] : (pMaterials + index);
    }
};
static_assert(NN_OFFSETOF(ModelUnit, ring) == 0x14);
static_assert(NN_OFFSETOF(ModelUnit, pMaterials) == 0x108);
static_assert(NN_OFFSETOF(ModelUnit, ppMaterials) == 0x110);

void SetModelUnitMaterialParam(ModelUnit& unit, f32 value, s32 material, s32 param);
void SetModelUnitMaterialParamByName(ModelUnit& unit, s32 materialCount, f32 value, const char* pName);

// ---- World matrix & ring copies ---------------------------------------------

void RefreshRingCopies(nn::g3d::ShapeInstance& inst,
                       const nn::g3d::ShapeMemberTable& tab);

void SetModelWorldMatrixFull(f32 radius,
                             nn::g3d::ShapeInstance& inst,
                             const f32* pCenter,
                             const f32* pModelMtx,
                             u32 flags,
                             const nn::g3d::ShapeMemberTable& tab);

// ---- Pass bits, variant flags, cascade masks --------------------------------

struct PassUnit;
struct PassShape;

namespace ShadowQualityFlag {
constexpr u32 ThreeCascades = 1u << 8;
constexpr u32 OptionNoCast = 1u << 12;
constexpr u32 PerShape = 1u << 20;
constexpr u32 PerShapeClass1 = 1u << 22;
constexpr u32 PerShapeBox = 1u << 24;
}  // namespace ShadowQualityFlag

constexpr u8 ShadowQualityFarActors = 1u << 0;
constexpr s32 QualityCascadeCount = 4;

struct ShadowQuality {
    u8 unk20 = 0;
    u32 flags = 0;
    f32 minExtent[QualityCascadeCount] = {};
    f32 minRatio[QualityCascadeCount] = {};
    u8 flags8a = 0;
};

namespace MaterialState {
constexpr u32 CastMask = 0x3u;
constexpr u32 SkipCascades = 1u << 3;
constexpr u32 DrawClear = 0xau;
constexpr u32 Summary20 = 0xcu;
constexpr s32 Summary2Bit = 4;
constexpr s32 SummaryExcludedBit = 6;
constexpr s32 CasterClassBit = 12;
constexpr s32 Summary40Bit = 24;
}  // namespace MaterialState

namespace MaterialFlag {
constexpr u32 Summary8 = 1u << 0;
constexpr u32 Rebuild = 1u << 1;
constexpr u32 PositiveParam = 1u << 2;
constexpr u32 Summary10 = 1u << 3;
constexpr s32 PassFirstBit = 6;
constexpr s32 PassLastBit = 17;
}  // namespace MaterialFlag

struct MaterialSetEntry {
    u32 state = 0;         // +0x00
    u32 flags = 0;         // +0x04
    u32 passBits = 0;      // +0x08
    u16 reserved0c = 0;    // +0x0c
    u16 passFlags = 0;     // +0x0e
    u8 stateClass = 0;     // +0x10
    u8 reserved11 = 0;     // +0x11
    u8 cascadeMask = 0;    // +0x12
    u8 pad13 = 0;          // +0x13
};
static_assert(sizeof(MaterialSetEntry) == 0x14);
static_assert(NN_OFFSETOF(MaterialSetEntry, passBits) == 0x08);
static_assert(NN_OFFSETOF(MaterialSetEntry, passFlags) == 0x0e);
static_assert(NN_OFFSETOF(MaterialSetEntry, stateClass) == 0x10);
static_assert(NN_OFFSETOF(MaterialSetEntry, cascadeMask) == 0x12);

namespace ViewEntryFlag {
constexpr u32 CastMask = 0x3u;
constexpr s32 ParamCast = 0;
constexpr s32 FarCast = 1;
constexpr s32 DrawClearBit = 1;
constexpr s32 Pass0Bit = 2;
constexpr s32 PassBit2Bit = 3;
constexpr s32 TranslucentBit = 4;
constexpr s32 PassFirstBit = 5;
constexpr s32 PassLastBit = 16;
}  // namespace ViewEntryFlag

namespace CastBits {
constexpr u8 CascadeMask = 0xfu;
constexpr u8 StaticCast = 0x10u;
constexpr u8 Cascades = 0x20u;
}  // namespace CastBits

struct MaterialViewEntry {
    u32 flags = 0;       // +0x00
    u8 drawFlags = 0;    // +0x04
    u8 castBits = 0;     // +0x05
    u8 pad06[2] = {};    // +0x06
    u32 passBits = 0;    // +0x08
};
static_assert(sizeof(MaterialViewEntry) == 0x0c);
static_assert(NN_OFFSETOF(MaterialViewEntry, drawFlags) == 0x04);
static_assert(NN_OFFSETOF(MaterialViewEntry, castBits) == 0x05);
static_assert(NN_OFFSETOF(MaterialViewEntry, passBits) == 0x08);

constexpr u8 MaterialSetRebuildFlag = 1u << 0;
constexpr u64 ViewCacheStride = 0x78u;
constexpr u64 ViewCacheRebuildOffset = 0x74u;
constexpr s32 AllViews = -1;

struct PassMaterialSet {
    u8* pViewCaches = nullptr;              // +0x00
    MaterialSetEntry* pMaterials = nullptr; // +0x08
    MaterialViewEntry* pViews = nullptr;    // +0x10
    u32 unk18 = 0;                          // +0x18
    u16 materialCount = 0;                  // +0x1c
    u8 pad1e[2] = {};                       // +0x1e
    u8 viewCount = 0;                       // +0x20
    u8 flags = 0;                           // +0x21
    u8 pad22[2] = {};                       // +0x22
    u32 summary = 0;                        // +0x24
    u16 pad28 = 0;                          // +0x28
    u16 passFlagsAny = 0;                   // +0x2a
    u32 cullBits = 0;                       // +0x2c
    u8 cascadeMaskAny = 0;                  // +0x30
    u8 pad31[7] = {};                       // +0x31
};
static_assert(sizeof(PassMaterialSet) == 0x38);
static_assert(NN_OFFSETOF(PassMaterialSet, materialCount) == 0x1c);
static_assert(NN_OFFSETOF(PassMaterialSet, viewCount) == 0x20);
static_assert(NN_OFFSETOF(PassMaterialSet, flags) == 0x21);
static_assert(NN_OFFSETOF(PassMaterialSet, summary) == 0x24);
static_assert(NN_OFFSETOF(PassMaterialSet, passFlagsAny) == 0x2a);
static_assert(NN_OFFSETOF(PassMaterialSet, cullBits) == 0x2c);
static_assert(NN_OFFSETOF(PassMaterialSet, cascadeMaskAny) == 0x30);

namespace MaterialShadowOption {
constexpr u16 AllCascades = 1u << 0;
constexpr u16 LastOnly = 1u << 1;
constexpr u16 NotLast = 1u << 2;
constexpr u16 FarMaterial = 1u << 3;
constexpr u16 NoCast = 1u << 4;
constexpr u16 ModelShading = 1u << 5;
constexpr u16 FarModelMaterial = FarMaterial | ModelShading;
}  // namespace MaterialShadowOption

struct MaterialOptions {
    u8 reserved00[0x08] = {};  // +0x00
    u16 shadow = 0;            // +0x08
    u8 pad0a[2] = {};          // +0x0a
};
static_assert(sizeof(MaterialOptions) == 0x0c);
static_assert(NN_OFFSETOF(MaterialOptions, shadow) == 0x08);

namespace UnitInfoFlag {
constexpr u32 AllCascades = 1u << 7;
constexpr u32 FarActor = 1u << 20;
}  // namespace UnitInfoFlag

struct UnitInfo {
    u8 reserved00[0x10] = {};                 // +0x00
    u32 optionCount = 0;                      // +0x10
    u8 pad14[4] = {};                         // +0x14
    const MaterialOptions* pOptions = nullptr;  // +0x18
    u8 reserved20[0x68] = {};                 // +0x20
    u32 flags = 0;                            // +0x88
    u8 pad8c[4] = {};                         // +0x8c
};
static_assert(NN_OFFSETOF(UnitInfo, optionCount) == 0x10);
static_assert(NN_OFFSETOF(UnitInfo, pOptions) == 0x18);
static_assert(NN_OFFSETOF(UnitInfo, flags) == 0x88);

struct ShapeRecord {
    u8 reserved00[0x38] = {};           // +0x00
    const f32* pWorldSphere = nullptr;  // +0x38
    u8 reserved40[0x30] = {};           // +0x40
};
static_assert(sizeof(ShapeRecord) == 0x70);
static_assert(NN_OFFSETOF(ShapeRecord, pWorldSphere) == 0x38);

constexpr u16 ShapeKindMask = 0xc000u;
constexpr u16 ShapeKindKeep = 0x3fffu;

struct PassShape {
    PassUnit* pUnit = nullptr;
    u16 record = 0;
    u16 material = 0;
    u16 flags = 0;
    const void* pMaterialResource = nullptr;

    void GetSphere(f32 out[4]) const;
};

struct PassUnit {
    PassMaterialSet* pMaterialSet = nullptr;
    const f32* pSphereOverride = nullptr;
    const UnitInfo* pInfo = nullptr;
    u16 shapeCount = 0;
    const ShapeRecord* pShapeRecords = nullptr;
    const Material* pMaterials = nullptr;
    const Material* const* ppMaterials = nullptr;
    PassShape* const* ppShapes = nullptr;

    s32 GetShapeCount() const { return static_cast<s32>(shapeCount); }
    PassShape* GetShape(s32 index) const { return ppShapes[index]; }
    s32 GetMaterialCount() const {
        return pMaterialSet ? static_cast<s32>(pMaterialSet->materialCount) : 0;
    }
    f32 GetViewParam(s32 material, s32 view) const;
    u32 GetMaterialViewFlag(s32 material, u32 flag, s32 view) const;
};

void SetModelVariantFlag(PassMaterialSet& set, s32 material, u32 flag, u32 value, s32 view);
u64 GetParamTypeSize(u32 type);
f32 GetUnitViewParamDefault(const PassUnit& unit, s32 material, s32 view);
void BuildModelShapePassBits(PassMaterialSet& set, PassUnit& unit);
void BuildModelCascadeMask(const ShadowQuality& q, PassUnit& unit, const f32 box[6]);

// ---- Instance LOD selection -------------------------------------------------

namespace LodViewMask {
constexpr u32 View = 1u << 0;
constexpr s32 Cascade0Bit = 5;
constexpr u32 Cascade0 = 1u << Cascade0Bit;
constexpr u32 Cascades = 0xfu << Cascade0Bit;
}  // namespace LodViewMask

namespace LodViewRecordFlag {
constexpr u8 KeepLod = 1u << 0;
}  // namespace LodViewRecordFlag

struct LodParamNode;

struct LodParamNodeLink {
    const LodParamNode* pObject = nullptr;  // +0x00
    u8 reserved08[4] = {};                  // +0x08
    u32 generation = 0;                     // +0x0c
};
static_assert(NN_OFFSETOF(LodParamNodeLink, generation) == 0x0c);

constexpr u8 LodParamOwnValue = 1u << 0;

struct LodParamNode {
    u8 reserved00[0x10] = {};                     // +0x00
    u64 hasParent = 0;                            // +0x10
    const LodParamNodeLink* pParentLink = nullptr;  // +0x18
    u32 linkGeneration = 0;                       // +0x20
    u8 reserved24[0x1c] = {};                     // +0x24
    f32 fovyScale = 0.0f;                         // +0x40
    u8 reserved44[0x0c] = {};                     // +0x44
    f32 maxLevelDistScale = 0.0f;                 // +0x50
    f32 staticOffset = 0.0f;                      // +0x54
    u8 reserved58[2] = {};                        // +0x58
    u8 ownStaticOffset = 0;                       // +0x5a
    u8 ownFovyScale = 0;                          // +0x5b
    u8 reserved5c = 0;                            // +0x5c
    u8 ownMaxLevelDistScale = 0;                  // +0x5d
    u8 pad5e[2] = {};                             // +0x5e
};
static_assert(NN_OFFSETOF(LodParamNode, hasParent) == 0x10);
static_assert(NN_OFFSETOF(LodParamNode, pParentLink) == 0x18);
static_assert(NN_OFFSETOF(LodParamNode, linkGeneration) == 0x20);
static_assert(NN_OFFSETOF(LodParamNode, fovyScale) == 0x40);
static_assert(NN_OFFSETOF(LodParamNode, maxLevelDistScale) == 0x50);
static_assert(NN_OFFSETOF(LodParamNode, staticOffset) == 0x54);
static_assert(NN_OFFSETOF(LodParamNode, ownStaticOffset) == 0x5a);
static_assert(NN_OFFSETOF(LodParamNode, ownFovyScale) == 0x5b);
static_assert(NN_OFFSETOF(LodParamNode, ownMaxLevelDistScale) == 0x5d);

struct LodSceneParams {
    const LodParamNode* pModelLodParam = nullptr;
};

namespace SceneLodFlag {
constexpr u64 ScreenSizeRule = 1ull << 22;
constexpr u32 KeepStartLod = 1u << 3;
constexpr s32 ForceKind3Bit = 4;
constexpr s32 ForceKind0Bit = 5;
constexpr s32 ForceKind1Bit = 6;
constexpr s32 ForceKind2Bit = 7;
constexpr u8 ForceKind3 = 1u << ForceKind3Bit;
constexpr u8 ForceKind0 = 1u << ForceKind0Bit;
constexpr u8 ForceKind1 = 1u << ForceKind1Bit;
constexpr u8 ForceKind2 = 1u << ForceKind2Bit;
}  // namespace SceneLodFlag

struct SceneLodSettings {
    bool useDefaultOwnerRule = true;
    const LodSceneParams* pParams = nullptr;
    f32 distanceOffset = 0.0f;
    f32 fovy = 0.0f;
    f32 distanceLimit = 0.0f;
    f32 startScale = 0.0f;
    u64 renderFlags = 0;
    u32 lodFlags = 0;
    u8 forcedMaxKinds = 0;
    f32 screenHeight = 0.0f;
    f32 screenScale = 0.0f;
    f32 kindSizeFactor[4] = {};
};

constexpr u32 MaxDeviationLods = 15u;
constexpr s32 NoForcedLod = -1;

namespace ModelLodKind {
constexpr u8 Kind0 = 0;
constexpr u8 Kind1 = 1;
constexpr u8 Kind2 = 2;
constexpr u8 Kind3 = 3;
constexpr u32 Count = 4u;
}  // namespace ModelLodKind

namespace ModelLodFlag {
constexpr s32 CubeMapLodBit = 22;
constexpr u32 CubeMapLod = 1u << CubeMapLodBit;
constexpr u32 Handheld1080 = 1u << 23;
constexpr u32 FovyRule = 1u << 24;
}  // namespace ModelLodFlag

struct ModelLodParams {
    s32 raisedStartLod = 0;
    u8 raiseStart = 0;
    f32 startCoefficient = 0.0f;
    f32 maxLevelScale = 0.0f;
    f32 maxDeviation[MaxDeviationLods] = {};
    u8 forcedLod = 0xffu;
    u8 kind = 0;
    u32 flags = 0;
};

struct LodModelUnitParams {
    const ModelLodParams* pLod = nullptr;
};

struct LodModelUnit {
    const LodModelUnitParams* pParams = nullptr;
};

enum class ResourceState : u32 {
    Busy = 7,
    HasData = 8,
    Complete = 0xe,
};

namespace ResourceStage {
constexpr u8 One = 1;
constexpr u8 FirstBusy = 2;
constexpr u8 Settled = 6;
}  // namespace ResourceStage

namespace ResourceStateBit {
constexpr u8 AltStage = 1u << 7;
constexpr u8 Pending = 1u << 4;
constexpr u8 CheckPending = 1u << 7;
}  // namespace ResourceStateBit

struct ResourceLoadState {
    u8 unk04 = 0;
    u8 unk0e = 0;
    ResourceState state = ResourceState{};
    u64 unk30 = 0;
    u8 stage = 0;
    u8 unk163 = 0;
};

namespace ResourceFlag {
constexpr u8 Tested = 1u << 1;
constexpr u8 HasState = 1u << 3;
}  // namespace ResourceFlag

struct ResourceDependency {
    u8 flags = 0;
    const ResourceLoadState* pState = nullptr;
    u32 unk10 = 0;
    u64 unk18 = 0;
};

struct ResourceHandle {
    const LodModelUnit* pUnit = nullptr;
    u8 flags = 0;
    const ResourceLoadState* pState = nullptr;
    u32 unk18 = 0;
    u64 unk20 = 0;
    s32 dependencyCount = 0;
    const ResourceDependency* pDependencies = nullptr;
};

struct ResourceOwner {
    const u8* pLoaded = nullptr;
};

constexpr u32 ResourceSlotReady = 1u << 16;

struct ResourceSlot {
    const ResourceOwner* pOwner = nullptr;
    const ResourceHandle* pHandle = nullptr;
    u32 status = 0;
};

struct LodInstanceResource {
    const ResourceSlot* pSlot = nullptr;
};

struct LodInstance {
    const LodInstanceResource* pResource = nullptr;
};

struct InstanceViewRecord {
    const u8* pLodSource = nullptr;  // +0x00
    u32 visibilityMask = 0;          // +0x08
    f32 screenSize = 0.0f;           // +0x0c
    f32 viewDepth = 0.0f;            // +0x10
    u8 lod = 0;                      // +0x14
    u8 occluderBits = 0;             // +0x15
    u8 flags = 0;                    // +0x16
    u8 pad17 = 0;                    // +0x17
    u64 queryBlock = 0;              // +0x18
    u8 reserved20[0x08] = {};        // +0x20
    u32 querySlotCount = 0;          // +0x28
    u8 reserved2c[0x14] = {};        // +0x2c
};
static_assert(sizeof(InstanceViewRecord) == 0x40);
static_assert(NN_OFFSETOF(InstanceViewRecord, visibilityMask) == 0x08);
static_assert(NN_OFFSETOF(InstanceViewRecord, screenSize) == 0x0c);
static_assert(NN_OFFSETOF(InstanceViewRecord, viewDepth) == 0x10);
static_assert(NN_OFFSETOF(InstanceViewRecord, lod) == 0x14);
static_assert(NN_OFFSETOF(InstanceViewRecord, occluderBits) == 0x15);
static_assert(NN_OFFSETOF(InstanceViewRecord, flags) == 0x16);
static_assert(NN_OFFSETOF(InstanceViewRecord, queryBlock) == 0x18);
static_assert(NN_OFFSETOF(InstanceViewRecord, querySlotCount) == 0x28);

constexpr u32 LodOccluderTestBits = 0x6u;
constexpr u32 LodTableDistance = 0x00u;
constexpr u32 LodTableStepScale = 0x08u;
constexpr u32 LodTableSizeThresholds = 0x08u;
constexpr u32 LodTableCascadeCut = 0x4cu;

struct LodQuery {
    const u8* pLodTable = nullptr;
    const void* pCamera = nullptr;
    const f32* pSphere = nullptr;
    const SceneLodSettings* pOwner = nullptr;
    u32 viewIndex = 0;
    u32 occluderBits = 0;
    s32 minLod = 0;
    s32 lodCount = 0;
    f32 viewDepthLimit = 0.0f;
    const void* pSubject = nullptr;
    u32 subjectIsInstance = 0;
};

struct LodGlobals {
    u8 ownerlessDistanceRule = 1;
    u64 loaderTlsLow = 0;
    u64 loaderTlsHigh = 0;
    u64 currentTls = 0;
};

void ChooseInstanceLod(InstanceViewRecord& rec,
                       const LodQuery& query,
                       const LodGlobals& globals);

}  // namespace gsys
