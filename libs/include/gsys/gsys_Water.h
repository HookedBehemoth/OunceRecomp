#pragma once

#include "agl/agl_GPUMemBlock.h"
#include "agl/agl_DrawContext.h"
#include "gsys/gsys_NamedCamera.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_HeightMap.h"
#include "gsys/gsys_ModelViews.h"
#include "nn/os/os_Mutex.h"
#include "nn/types.h"
#include "agl/agl_Parameter.h"
#include "sead/sead_Camera.h"
#include "sead/sead_Frustum.h"

namespace gsys {

struct ActorInfoRecord;         // gsys_ModelUnit.h
struct ModelControllerParams;   // gsys_ModelComponent.h

// ---- The water volumes' view lists (water_volume_view_list_build) ----------------------------------------------------

/// A volume's uniform block
struct WaterVolumeBlock {
    nn::util::MatrixRowMajor4x3f world{};    // +0x00
    nn::util::MatrixRowMajor4x3f surface{};  // +0x30: the water surface's matrix
    nn::util::Float4 index{};                // +0x60: the volume's index, 0, 0, 0
};
static_assert(NN_OFFSETOF(WaterVolumeBlock, surface) == 0x30);
static_assert(NN_OFFSETOF(WaterVolumeBlock, index) == 0x60);
static_assert(sizeof(WaterVolumeBlock) == 0x70);

/// A volume's entry in the view's table
struct WaterVolumeTableEntry {
    f32 fogType = 0.0f;
    f32 causticsRatio = 0.0f;
    f32 mainVolume = 0.0f;      // 1: the main volume, or one that follows its height
    f32 surfaceHeight = 0.0f;   // the surface matrix's y translation
};
static_assert(sizeof(WaterVolumeTableEntry) == 0x10);

/// The model a volume is made from
struct WaterVolumeModel {
    /// The model's world matrix (the vtable's +0x78)
    virtual void GetWorldMatrix(nn::util::MatrixRowMajor4x3f* pOut, const nn::util::MatrixRowMajor4x3f* pPost) const = 0;

    u32 viewMask = 0;                                // +0x08
    u32 viewResult = 0;                              // +0x0c: the views the model was not culled from
    u8 reserved10[0x38] = {};
    const ModelInstanceSet* pInstanceSet = nullptr;  // +0x48: set: the volume is one of its instances
    u8 reserved50[0x10] = {};
    const nn::util::Float4* pSphere = nullptr;       // +0x60: in world space
};
static_assert(NN_OFFSETOF(WaterVolumeModel, viewMask) == 0x08);
static_assert(NN_OFFSETOF(WaterVolumeModel, pInstanceSet) == 0x48);
static_assert(NN_OFFSETOF(WaterVolumeModel, pSphere) == 0x60);

/// A registered volume
/// The actor of a volume without a model unit
struct WaterVolumeSource {
    u8 reserved00[0x58] = {};
    const ActorInfoRecord* pInfo = nullptr;     // +0x58
    u8 reserved60[0x50] = {};
    agl::utl::BymlIter params;                  // +0xb0
};
static_assert(NN_OFFSETOF(WaterVolumeSource, params) == 0xb0);

struct WaterVolumeItem {
    static constexpr u16 Flag_Unk2 = 1u << 2;               // from the actor's resource row (meaning unknown)
    static constexpr u16 Flag_ModelVolume = 0xbu;           // Flag_FromModel and bits 0, 1 (meanings unknown)
    static constexpr u16 Flag_FromModel = 1u << 3;          // matrix and sphere are the model's (or its instance's)
    static constexpr u16 Flag_MainVolume = 1u << 6;
    static constexpr u16 Flag_FollowMainHeight = 1u << 7;
    static constexpr s32 ModelIndexBase = 0x40;             // the first index of the volumes with a model unit

    const void* pVtable = nullptr;              // +0x00
    s32 slot = 0;                               // +0x08
    u32 reserved0c = 0;
    const WaterVolumeSource* pSource = nullptr; // +0x10: an actor's volume: its actor
    const void* pModelUnit = nullptr;           // +0x18: null: an actor's volume
    nn::util::MatrixRowMajor4x3f world{};       // +0x20
    nn::util::Float4 sphere{};                  // +0x50: in world space
    u8 reserved60[8] = {};
    u64 unk68 = 0;                              // +0x68: from the actor's resource
    u8 reserved70[4] = {};
    s32 fogType = 0;                            // +0x74
    f32 causticsRatio = 1.0f;                   // +0x78
    u8 reserved7c[4] = {};
    f32 height = 0.0f;                          // +0x80 (I: -10000 without one)
    u8 reserved84[0x34] = {};
    const WaterVolumeModel* pModel = nullptr;   // +0xb8
    const ModelInstance* pInstance = nullptr;   // +0xc0
    u8 reservedC8[0x10] = {};
    u16 flags = 0;                              // +0xd8: Flag_*

    /// The volume's index: in the view's blocks and table
    s32 GetIndex() const { return pModelUnit == nullptr ? slot : slot + ModelIndexBase; }
};
static_assert(NN_OFFSETOF(WaterVolumeItem, slot) == 0x08);
static_assert(NN_OFFSETOF(WaterVolumeItem, pModelUnit) == 0x18);
static_assert(NN_OFFSETOF(WaterVolumeItem, sphere) == 0x50);
static_assert(NN_OFFSETOF(WaterVolumeItem, fogType) == 0x74);
static_assert(NN_OFFSETOF(WaterVolumeItem, pModel) == 0xb8);
static_assert(NN_OFFSETOF(WaterVolumeItem, flags) == 0xd8);

/// A view's list of the volumes it sees
struct WaterVolumeViewList {
    s32 count = 0;                                   // +0x00
    s32 capacity = 0;                                // +0x04
    WaterVolumeItem** ppItems = nullptr;             // +0x08
    u8 reserved10[8] = {};
    agl::UniformBlock* const* ppBlocks = nullptr;    // +0x18: by volume index
    u8 reserved20[0x10] = {};
    agl::ShaderStorageBlock table;                   // +0x30: a WaterVolumeTableEntry per volume index
    u8 hasActorVolume = 0;                           // +0xc0
    u8 hasModelVolume = 0;                           // +0xc1
    u8 reservedC2[6] = {};
};
static_assert(NN_OFFSETOF(WaterVolumeViewList, ppBlocks) == 0x18);
static_assert(NN_OFFSETOF(WaterVolumeViewList, table) == 0x30);
static_assert(NN_OFFSETOF(WaterVolumeViewList, hasActorVolume) == 0xc0);
static_assert(sizeof(WaterVolumeViewList) == 0xc8);

/// The water volumes ([scene+0xc60])
struct WaterVolumeObject {
    static constexpr u32 Flag_Enabled = 1u << 0;

    u8 reserved000[8] = {};
    u32 viewCount = 0;                           // +0x008
    u8 pad00c[4] = {};
    WaterVolumeViewList* pViewLists = nullptr;   // +0x010
    nn::os::MutexType mutex;                     // +0x018
    u8 reserved038[0x10] = {};
    s32 freeCount = 0;                           // +0x048
    u8 pad04c[4] = {};
    WaterVolumeItem** ppFree = nullptr;          // +0x050: the free items, the next one last
    s32 activeCount = 0;                         // +0x058
    s32 activeCapacity = 0;                      // +0x05c
    WaterVolumeItem** ppActive = nullptr;        // +0x060
    u8 reserved068[0x50] = {};
    s32 itemCount = 0;                           // +0x0b8
    u8 pad0bc[4] = {};
    WaterVolumeItem* const* ppItems = nullptr;   // +0x0c0
    u8 reserved0c8[0x1c8] = {};
    u32 flags = 0;                               // +0x290: Flag_*
    u8 reserved294[8] = {};
    f32 unk29c = 0.0f;                           // +0x29c (env 0x4f0)
};
static_assert(NN_OFFSETOF(WaterVolumeObject, pViewLists) == 0x010);
static_assert(NN_OFFSETOF(WaterVolumeObject, itemCount) == 0x0b8);
static_assert(NN_OFFSETOF(WaterVolumeObject, flags) == 0x290);
static_assert(NN_OFFSETOF(WaterVolumeObject, unk29c) == 0x29c);

/// The item's reset (its vtable's +0x10): empty
void ResetWaterVolumeItem(WaterVolumeItem& item, s32 unk);
/// The fog, the caustics and the volume's flags: from its model's controller or its actor's parameters
void SetWaterVolumeItemParams(WaterVolumeItem& item);

/// The parameters of a model whose resource has none: empty
const ModelControllerParams& GetDefaultControllerParams();


/// An instance's matrix with its scale, times `pPost` when there is one
void CalcScaledInstanceMatrix(nn::util::MatrixRowMajor4x3f* pOut, const ModelInstance& instance,
                              const nn::util::MatrixRowMajor4x3f* pPost);
/// Lists the volumes view `view` sees, and writes their blocks and table entries
void BuildWaterVolumeViewList(WaterVolumeObject& object, u32 view, const sead::Frustum& frustum);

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

/// Sets the environment's textures in a view's system texture table (nothing is set in a view that keeps its textures).
void WriteViewSystemSlotsEnv(const SlotSource& source, const SlotScene& scene, const SlotContext& context,
                             RmViewRecord& view, const EnvWaterSurface& surface, const SystemTextureSet& systemTextures);

// ---- The water surface simulation (water_surface_sim_update) ---------------------------------------------------------

extern const agl::utl::ParameterTypeId WaterSurfaceParamTypeId;

/// game::gfx::WaterSurfaceSimulationParam
struct WaterSurfaceParam : agl::utl::ParameterObjHeader {
    u8 reserved28[0x10] = {};
    f32 heightDamping = 0.0f;     // +0x38
    f32 heightDiff = 0.0f;        // +0x3c
    f32 normalHeight = 0.0f;      // +0x40
    s32 normalOffset = 0;         // +0x44
    f32 simulationSpeed = 0.0f;   // +0x48
    s32 subStep = 1;              // +0x4c
    f32 velocityDamping = 0.0f;   // +0x50
    f32 velocityDiff = 0.0f;      // +0x54
    f32 waterDepth = 0.0f;        // +0x58
    u8 reserved5c[0x10] = {};
    u8 ownVelocityDamping = 0;    // +0x6c
    u8 ownHeightDamping = 0;      // +0x6d
    u8 ownSubStep = 0;            // +0x6e
    u8 ownSimulationSpeed = 0;    // +0x6f
    u8 ownVelocityDiff = 0;       // +0x70
    u8 ownHeightDiff = 0;         // +0x71
    u8 ownWaterDepth = 0;         // +0x72
    u8 ownNormalHeight = 0;       // +0x73
    u8 ownNormalOffset = 0;       // +0x74
    u8 reserved75[3] = {};

    template <typename V>
    const V& Get(V WaterSurfaceParam::*pValue, u8 WaterSurfaceParam::*pOwn) const {
        return agl::utl::GetInheritedValue(this, pValue, pOwn, WaterSurfaceParamTypeId);
    }
};
static_assert(NN_OFFSETOF(WaterSurfaceParam, heightDamping) == 0x38);
static_assert(NN_OFFSETOF(WaterSurfaceParam, waterDepth) == 0x58);
static_assert(NN_OFFSETOF(WaterSurfaceParam, ownVelocityDamping) == 0x6c);
static_assert(NN_OFFSETOF(WaterSurfaceParam, ownNormalOffset) == 0x74);

struct WaterSurfaceParamHolder {
    u8 reserved00[0x150] = {};
    const WaterSurfaceParam* pParam = nullptr;   // +0x150
};
static_assert(NN_OFFSETOF(WaterSurfaceParamHolder, pParam) == 0x150);

/// The simulation's uniform block
struct WaterSurfaceBlock {
    nn::util::Float2 delta{};          // +0x00: how far the grid moved, in cells
    nn::util::Float2 origin{};         // +0x08: the grid's origin, in cells
    f32 velocityDamping = 0.0f;        // +0x10
    f32 heightDamping = 0.0f;          // +0x14
    f32 step = 0.0f;                   // +0x18: the substep
    s32 normalOffset = 0;              // +0x1c
    f32 time = 0.0f;                   // +0x20
    f32 velocityDiff = 0.0f;           // +0x24
    f32 heightDiff = 0.0f;             // +0x28
    f32 unk2c = 0.0f;                  // +0x2c: 1
    f32 normalHeight = 0.0f;           // +0x30: times 8
    u32 unk34 = 0;                     // +0x34
    f32 waterDepth = 0.0f;             // +0x38
    f32 scale = 0.0f;                  // +0x3c
    nn::util::Float4 unk40{};          // +0x40
    nn::util::Float4 heightMap[2] = {};  // +0x50
    nn::util::Float3 centre{};         // +0x70
    u32 unk7c = 0;                     // +0x7c: not written by the engine
};
static_assert(NN_OFFSETOF(WaterSurfaceBlock, step) == 0x18);
static_assert(NN_OFFSETOF(WaterSurfaceBlock, heightMap) == 0x50);
static_assert(sizeof(WaterSurfaceBlock) == 0x80);

/// A view's record of the simulation
struct WaterSurfaceRecord {
    u8 reserved000[0x718] = {};
    SlotTextureView output;             // +0x718
    u8 reserved720[0xf0] = {};
    agl::UniformBlock block;            // +0x810: a WaterSurfaceBlock
    s32 cellX = 0, cellZ = 0;           // +0x898: the grid centre's cell
    s32 originX = 0, originZ = 0;       // +0x8a0: the grid's corner
    nn::util::Float3 centre{};          // +0x8a8: 8 units in front of the camera, at the water's height
    u8 hasHeight = 0;                   // +0x8b4: the water's height is the source's, not its default
    u8 pad8b5[3] = {};
};
static_assert(NN_OFFSETOF(WaterSurfaceRecord, output) == 0x718);
static_assert(NN_OFFSETOF(WaterSurfaceRecord, block) == 0x810);
static_assert(NN_OFFSETOF(WaterSurfaceRecord, cellX) == 0x898);
static_assert(NN_OFFSETOF(WaterSurfaceRecord, centre) == 0x8a8);
static_assert(sizeof(WaterSurfaceRecord) == 0x8b8);

/// Where the water's height comes from (*[g_84c9e870])
struct WaterHeightSource {
    static constexpr u32 Flag_Unk9 = 1u << 9;
    static constexpr u32 NoHeight = 0x7fc00000;   // the height's bits when there is none

    u8 reserved000[0x2fc] = {};
    u32 flags = 0;                 // +0x2fc
    u8 reserved300[0xac] = {};
    f32 defaultHeight = 0.0f;      // +0x3ac
    u8 reserved3b0[0xb8] = {};
    u32 heightBits = NoHeight;     // +0x468
};
static_assert(NN_OFFSETOF(WaterHeightSource, defaultHeight) == 0x3ac);
static_assert(NN_OFFSETOF(WaterHeightSource, heightBits) == 0x468);

/// The engine globals the update reads
struct WaterSurfaceGlobals {
    const WaterHeightSource* pHeightSource = nullptr;   // *[g_84c9e870]
    const WaterObject878* pObject878 = nullptr;         // *[g_84c9e878]
    const EnvPlayer* pPlayer = nullptr;                 // *[g_84c9e740]
    const CameraManager* pCameraManager = nullptr;      // *[g_84c9e888]
    const StageParamOwner* pStageOwner = nullptr;       // *[g_84c9e8a0]
    const EnvEvent* pEvent = nullptr;                   // *[g_84c9e090]
    ResourceReleaseQueue* pReleaseQueue = nullptr;      // *[g_84ca0448]
};

/// Moves the simulation's grid with the main camera and writes the view's uniform block
void UpdateWaterSurface(EnvWaterSurface& surface, const RmModelScene& modelScene, const EnvView& view,
                        const WaterSurfaceGlobals& globals);

}  // namespace gsys
