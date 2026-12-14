#pragma once

#include "engine/engine_Boundary.h"
#include "agl/agl_GPUMemBlock.h"
#include "agl/agl_DrawContext.h"
#include "gsys/gsys_NamedCamera.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_HeightMap.h"
#include "gsys/gsys_ModelViews.h"
#include "gsys/gsys_SceneActors.h"
#include "nn/os/os_Mutex.h"
#include "nn/types.h"
#include "agl/agl_Parameter.h"
#include "sead/sead_BoundBox.h"
#include "sead/sead_Camera.h"
#include "sead/sead_Frustum.h"

namespace agl {
struct DrawHolder;
struct ShaderProgramVariations;
}  // namespace agl

namespace agl::env {
struct CubeManager;
}

namespace gsys {

struct ActorInfoRecord;         // gsys_ModelUnit.h
struct RenderPassConfig;        // gsys_RenderPipeline.h
struct RmViewRecord;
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
    /// The world matrix of a model of libs' own (the tests')
    virtual void GetWorldMatrix(nn::util::MatrixRowMajor4x3f* pOut, const nn::util::MatrixRowMajor4x3f* pPost) const = 0;
    /// The model's world matrix, for a model the game made too (a ModelUnit: its bone 0's)
    nn::util::MatrixRowMajor4x3f AskWorldMatrix() const;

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

/// The game's physics: what the volumes ask it (engine classes; their functions are not ported). A shape: a class of
/// each kind, its virtual functions the game's. (The shape classes of kinds 8 to 0x10, the water ones among them, are
/// not named: the lift takes the abstract shape base, whose +0x10 is the pure virtual trap, for one derived from them)
struct GUEST_CLASS(vt_phys_shape_sphere, vt_phys_shape_capsule, vt_phys_shape_k2, vt_phys_shape_box, vt_phys_shape_k4,
                   vt_phys_shape_k5, vt_phys_shape_k6) PhysicsShape {
    static constexpr s32 Kind_Sphere = 0;
    static constexpr s32 Kind_Capsule = 1;
    static constexpr s32 Kind_Box = 3;
    static constexpr s32 Kind_WaterA = 0xb;
    static constexpr s32 Kind_WaterB = 0xd;

    /// Its kind (Kind_*)
    GUEST_VIRTUAL(0x10) s32 GetKind() const;
    /// The shape's box without its body's matrix
    void CalcBox(sead::BoundBox3f* pBox) const;
};

struct PhysicsBody {
    static constexpr u64 Flag_Unk10 = 1u << 10;
    static constexpr u64 Flag_Unk15 = 1u << 15;   // clear: the Atk ripple tracker skips the body
    static constexpr u64 Flag_NoHandle = 1u << 24;
    static constexpr u64 Flag_Unk26 = 1u << 26;

    u8 reserved000[0x28] = {};
    const PhysicsShape* pShape = nullptr;        // +0x028
    u8 reserved030[8] = {};
    nn::os::MutexType mutex;                     // +0x038
    u8 reserved058[0x18] = {};
    u64 flags = 0;                               // +0x070: Flag_*
    u8 reserved078[8] = {};
    nn::util::MatrixRowMajor4x3f matrix{};       // +0x080
    u8 reserved0b0[0x30] = {};
    nn::util::Float3 velocity{};                 // +0x0e0
    u8 reserved0ec[0x74] = {};
    s32 handle = -1;                             // +0x160: -1: none yet
};
static_assert(NN_OFFSETOF(PhysicsBody, mutex) == 0x38);
static_assert(NN_OFFSETOF(PhysicsBody, flags) == 0x70);
static_assert(NN_OFFSETOF(PhysicsBody, matrix) == 0x80);
static_assert(NN_OFFSETOF(PhysicsBody, velocity) == 0xe0);
static_assert(NN_OFFSETOF(PhysicsBody, handle) == 0x160);

struct PhysicsBodySlot {
    static constexpr u8 Flag_Empty = 1u << 0;

    u8 reserved00[8] = {};
    nn::os::MutexType mutex;      // +0x08
    u8 flags = 0;                 // +0x28: Flag_*
    u8 reserved29[0x27] = {};
    s32 handle = 0;               // +0x50
    u8 pad54[4] = {};
    PhysicsBody* pBody = nullptr; // +0x58
    u8 reserved60[0x68] = {};
};
static_assert(NN_OFFSETOF(PhysicsBodySlot, handle) == 0x50);
static_assert(sizeof(PhysicsBodySlot) == 0xc8);

struct PhysicsBodyPool {
    static constexpr s32 NoHandle = -1;

    u8 reserved00[0x38] = {};
    u32 slotCount = 0;                    // +0x38
    u8 pad3c[4] = {};
    PhysicsBodySlot* pSlots = nullptr;    // +0x40

    /// Null when the handle's body is gone
    PhysicsBody* Find(s32 handle);
    /// A handle for the body (f_8097c160; not ported)
    s32 MakeHandle(PhysicsBody& body);
};
static_assert(NN_OFFSETOF(PhysicsBodyPool, pSlots) == 0x40);

struct PhysicsConfig {
    u8 reserved00[0x228] = {};
    f32 boxTolerance = 0.0f;       // +0x228
    f32 minSphereRadius = 0.0f;    // +0x22c
};
static_assert(NN_OFFSETOF(PhysicsConfig, boxTolerance) == 0x228);
static_assert(NN_OFFSETOF(PhysicsConfig, minSphereRadius) == 0x22c);

// DEVIATION(physics-world-own-fields)
/// A view of the engine's physics system, *[g_84c9df00] (engine::pPhysicsSystem): its fields are not the engine's
struct PhysicsWorld {
    /// The layers a volume's ray hits
    enum class WaterRay {
        Placed,   // a placed actor's volume
        Made,     // an actor's that was made at run time
    };

    PhysicsBodyPool* pBodies = nullptr;   // the system's [+0xc0]+0x108

    /// The view of the engine's system, read as the game's volume step reads it each frame (f_80357ec0)
    static PhysicsWorld Of(const void* pSystem);

    /// The first body between the two points; null: none (the game's ray query)
    PhysicsBody* CastWaterRay(const nn::util::Float3& from, const nn::util::Float3& to, WaterRay ray);
};

/// A registered volume
struct WaterVolumeItem {
    static constexpr u16 Flag_Unk2 = 1u << 2;               // from the actor's resource row (meaning unknown)
    static constexpr u16 Flag_ModelVolume = 0xbu;           // Flag_FromModel and bits 0, 1 (meanings unknown)
    static constexpr u16 Flag_FromModel = 1u << 3;          // matrix and sphere are the model's (or its instance's)
    static constexpr u16 Flag_Found = 1u << 0;              // its body was found
    static constexpr u16 Flag_HasBody = 1u << 1;            // handle is its body's
    static constexpr u16 Flag_Falling = 1u << 4;            // the surface went down in the last frame that ran
    static constexpr u16 Flag_FallBox = 1u << 5;            // the box it fell from casts its shadow
    static constexpr u16 Flag_MainVolume = 1u << 6;
    static constexpr u16 Flag_FollowMainHeight = 1u << 7;
    static constexpr s32 ModelIndexBase = 0x40;             // the first index of the volumes with a model unit

    const void* pVtable = nullptr;              // +0x00
    s32 slot = 0;                               // +0x08
    u32 reserved0c = 0;
    const SceneActor* pSource = nullptr;        // +0x10: an actor's volume: its actor
    const void* pModelUnit = nullptr;           // +0x18: null: an actor's volume
    nn::util::MatrixRowMajor4x3f world{};       // +0x20
    nn::util::Float4 sphere{};                  // +0x50: in world space
    u32 frame = 0;                              // +0x60: when its actor was last seen
    u8 reserved64[4] = {};
    u64 unk68 = 0;                              // +0x68: from the actor's resource: an actor's volume: its id
    s32 shapeKind = 0;                          // +0x70: PhysicsShape's
    s32 fogType = 0;                            // +0x74
    f32 causticsRatio = 1.0f;                   // +0x78
    s32 handle = 0;                             // +0x7c: its body's, with Flag_HasBody
    f32 height = 0.0f;                          // +0x80: the last frame's (-10000 without one)
    nn::util::MatrixRowMajor4x3f fallWorld{};   // +0x84: where it fell from
    u8 reservedB4[4] = {};
    const WaterVolumeModel* pModel = nullptr;   // +0xb8
    const ModelInstance* pInstance = nullptr;   // +0xc0
    const ShapeListItem* pVolumeShape = nullptr;    // +0xc8: the shape of its model whose material has the option
    const ShapeListItem* pSurfaceShape = nullptr;   // +0xd0
    u16 flags = 0;                              // +0xd8: Flag_*

    /// The shapes of its model that are the volume and its surface (f_80358820)
    void FindShapes(const SceneModelManager& models);
    /// The box, the sphere and the kind of the body; false: not a water shape (f_80f29b20)
    bool SetFromBody(PhysicsBody& body);
    /// Below a point: the body under it, or the point alone (f_831fb3b0)
    void FindBody(const nn::util::Float3& position, f32 startHeight, PhysicsWorld& world, PhysicsWorld::WaterRay ray);
    void FollowBody(PhysicsWorld& world);
    bool HasFoundBody() const { return (flags & (Flag_Found | Flag_HasBody)) == (Flag_Found | Flag_HasBody); }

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
    static constexpr u32 Flag_Drawn = 1u << 4;   // this frame

    struct Program {
        u8 reserved00[8] = {};
        const agl::ShaderProgramVariations* pVariations = nullptr;   // +0x08
    };
    static_assert(NN_OFFSETOF(Program, pVariations) == 0x08);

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
    nn::os::MutexType actorMutex;                // +0x068: the actors' items' (a recursive one)
    u8 reserved088[0x10] = {};
    sead::PtrArray<WaterVolumeItem> freeActorItems{};   // +0x098: the next one last
    sead::PtrArray<WaterVolumeItem> actorItems{};       // +0x0a8
    s32 itemCount = 0;                           // +0x0b8: the frame's items, of both kinds
    s32 itemCapacity = 0;                        // +0x0bc
    WaterVolumeItem** ppItems = nullptr;         // +0x0c0
    const Program* pProgram = nullptr;           // +0x0c8
    void* pTexture = nullptr;                    // +0x0d0: the frame's picture, a dynamic texture
    agl::TextureData noTexture;        // +0x0d8: the texture data that is shown without one
    agl::TextureSamplerData texture;             // +0x198: a texture sampler: the picture
    u32 flags = 0;                               // +0x290: Flag_*
    u8 reserved294[4] = {};
    f32 rayStart = 0.0f;                         // +0x298: above a volume's actor
    f32 unk29c = 0.0f;                           // +0x29c (env 0x4f0): the main volume's surface

    WaterVolumeViewList& GetViewList(u32 view) const { return pViewLists[view < viewCount ? view : 0u]; }
    /// The volumes, drawn into a picture of a quarter of the size (pass_closest_surface)
    void Draw(agl::DrawHolder& holder, u32 viewSlot, RmViewRecord& view, RenderPassConfig& config);

    /// The volume of an actor that is seen; mode as RegisterWaterVolumeModel's (water_volume_register_actor)
    void RegisterActor(const SceneActor& actor, u32 frame, s32 mode);
    /// The frame's step (f_80357ec0): the volumes follow their bodies, and the frame's items are listed
    void UpdateFrame(f32 step, const EnvBe8& actors, RmShadowBoxList& boxes, const SceneModelManager& models,
                     PhysicsWorld& world);

private:
    void ListItem(WaterVolumeItem& item);
    void UpdateActorItems(const EnvBe8& actors, const SceneModelManager& models, PhysicsWorld& world, s32* pRayCount);
    void UpdateModelItems(const SceneModelManager& models, PhysicsWorld& world, s32* pRayCount);
    void UpdateFalls(f32 step, RmShadowBoxList& boxes);
    void FreeActorItem(WaterVolumeItem& item);
};
static_assert(NN_OFFSETOF(WaterVolumeObject, pProgram) == 0xc8);
static_assert(NN_OFFSETOF(WaterVolumeObject, noTexture) == 0xd8);
static_assert(NN_OFFSETOF(WaterVolumeObject, texture) == 0x198);
static_assert(NN_OFFSETOF(WaterVolumeObject, flags) == 0x290);
static_assert(NN_OFFSETOF(WaterVolumeItem, frame) == 0x60);
static_assert(NN_OFFSETOF(WaterVolumeItem, shapeKind) == 0x70);
static_assert(NN_OFFSETOF(WaterVolumeItem, handle) == 0x7c);
static_assert(NN_OFFSETOF(WaterVolumeItem, fallWorld) == 0x84);
static_assert(NN_OFFSETOF(WaterVolumeItem, pVolumeShape) == 0xc8);
static_assert(NN_OFFSETOF(WaterVolumeObject, freeActorItems) == 0x098);
static_assert(NN_OFFSETOF(WaterVolumeObject, actorItems) == 0x0a8);
static_assert(NN_OFFSETOF(WaterVolumeObject, rayStart) == 0x298);
static_assert(NN_OFFSETOF(WaterVolumeObject, pViewLists) == 0x010);
static_assert(NN_OFFSETOF(WaterVolumeObject, itemCount) == 0x0b8);
static_assert(NN_OFFSETOF(WaterVolumeObject, flags) == 0x290);
static_assert(NN_OFFSETOF(WaterVolumeObject, unk29c) == 0x29c);

/// The item's calls when it is taken and freed (its vtable's +0x10, +0x18): empty
void FreeWaterVolumeItem(WaterVolumeItem& item);
/// (+0x10)
void ResetWaterVolumeItem(WaterVolumeItem& item, s32 unk);
/// The fog, the caustics and the volume's flags: from its model's controller or its actor's parameters
void SetWaterVolumeItemParams(WaterVolumeItem& item);

/// The parameters of a model whose resource has none: empty
const ModelControllerParams& GetDefaultControllerParams();


/// An instance's matrix with its scale, times `pPost` when there is one
nn::util::MatrixRowMajor4x3f CalcScaledInstanceMatrix(const ModelInstance& instance, const nn::util::MatrixRowMajor4x3f* pPost);
/// Lists the volumes view `view` sees, and writes their blocks and table entries
GUEST_REPLACE(water_volume_view_list_build) void BuildWaterVolumeViewList(WaterVolumeObject& object, u32 view, const sead::Frustum& frustum);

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
    u8 reserved1c0[0x20] = {};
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
    u8 reserved2f8[0x8] = {};
    u8 flags = 0;                 // +0x300: bit 0: the cascades' Flag7338_Unk3
};
static_assert(NN_OFFSETOF(SlotBd8Texture, view) == 0x200);
struct SlotBd8Entry {
    u8 reserved00[0x10] = {};
    SlotBd8Texture* pTexture = nullptr;   // +0x10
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

/// The engine's (a global)
const SystemTextureSet& GetSystemTextures();

/// Sets the environment's textures in a view's system texture table (nothing is set in a view that keeps its textures).
void WriteViewSystemSlotsEnv(const SlotSource& source, const RmScene& scene, const agl::env::CubeManager* pProbes,
                             RmViewRecord& view, const EnvWaterSurface& surface, const SystemTextureSet& systemTextures);

// ---- The water surface simulation (water_surface_sim_update) ---------------------------------------------------------

extern const agl::utl::ParameterTypeId WaterSurfaceParamTypeId;

/// game::gfx::WaterSurfaceSimulationParam
struct WaterSurfaceParam : agl::utl::InheritedParameterObj<WaterSurfaceParam> {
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
    s32 weaponFrame = 1;          // +0x5c
    f32 weaponIntensity = 0.1f;   // +0x60
    f32 weaponRadius = 1.0f;      // +0x64
    f32 weaponRadiusMin = 0.5f;   // +0x68
    u8 ownVelocityDamping = 0;    // +0x6c
    u8 ownHeightDamping = 0;      // +0x6d
    u8 ownSubStep = 0;            // +0x6e
    u8 ownSimulationSpeed = 0;    // +0x6f
    u8 ownVelocityDiff = 0;       // +0x70
    u8 ownHeightDiff = 0;         // +0x71
    u8 ownWaterDepth = 0;         // +0x72
    u8 ownNormalHeight = 0;       // +0x73
    u8 ownNormalOffset = 0;       // +0x74
    u8 ownWeaponIntensity = 0;    // +0x75
    u8 ownWeaponRadius = 0;       // +0x76
    u8 ownWeaponRadiusMin = 0;    // +0x77
    u8 ownWeaponFrame = 0;        // +0x78
    u8 reserved79[3] = {};
};
static_assert(NN_OFFSETOF(WaterSurfaceParam, heightDamping) == 0x38);
static_assert(NN_OFFSETOF(WaterSurfaceParam, waterDepth) == 0x58);
static_assert(NN_OFFSETOF(WaterSurfaceParam, weaponFrame) == 0x5c);
static_assert(NN_OFFSETOF(WaterSurfaceParam, weaponRadiusMin) == 0x68);
static_assert(NN_OFFSETOF(WaterSurfaceParam, ownVelocityDamping) == 0x6c);
static_assert(NN_OFFSETOF(WaterSurfaceParam, ownNormalOffset) == 0x74);
static_assert(NN_OFFSETOF(WaterSurfaceParam, ownWeaponFrame) == 0x78);
/// WaterSurfaceParam's inherited values with their own bytes (in the order of its field visitor, the own bytes' order; a
/// comment: the engine's getter of the value)
constexpr agl::utl::InheritTable<&WaterSurfaceParamTypeId,
                                 agl::utl::Inherit<&WaterSurfaceParam::velocityDamping,
                                                   &WaterSurfaceParam::ownVelocityDamping>,
                                 agl::utl::Inherit<&WaterSurfaceParam::heightDamping,
                                                   &WaterSurfaceParam::ownHeightDamping>,
                                 agl::utl::Inherit<&WaterSurfaceParam::subStep, &WaterSurfaceParam::ownSubStep>,
                                 agl::utl::Inherit<&WaterSurfaceParam::simulationSpeed,
                                                   &WaterSurfaceParam::ownSimulationSpeed>,
                                 agl::utl::Inherit<&WaterSurfaceParam::velocityDiff,
                                                   &WaterSurfaceParam::ownVelocityDiff>,
                                 agl::utl::Inherit<&WaterSurfaceParam::heightDiff, &WaterSurfaceParam::ownHeightDiff>,
                                 agl::utl::Inherit<&WaterSurfaceParam::waterDepth, &WaterSurfaceParam::ownWaterDepth>,
                                 agl::utl::Inherit<&WaterSurfaceParam::normalHeight,
                                                   &WaterSurfaceParam::ownNormalHeight>,
                                 agl::utl::Inherit<&WaterSurfaceParam::normalOffset,
                                                   &WaterSurfaceParam::ownNormalOffset>,
                                 agl::utl::Inherit<&WaterSurfaceParam::weaponIntensity,
                                                   &WaterSurfaceParam::ownWeaponIntensity>,
                                 agl::utl::Inherit<&WaterSurfaceParam::weaponRadius,
                                                   &WaterSurfaceParam::ownWeaponRadius>,
                                 agl::utl::Inherit<&WaterSurfaceParam::weaponRadiusMin,
                                                   &WaterSurfaceParam::ownWeaponRadiusMin>,
                                 agl::utl::Inherit<&WaterSurfaceParam::weaponFrame, &WaterSurfaceParam::ownWeaponFrame>>
InheritedValues(const WaterSurfaceParam*) { return {}; }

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

__attribute__((weak)) extern WaterHeightSource* const s_pWaterHeightSource;

/// Moves the simulation's grid with the main camera and writes the view's uniform block
GUEST_REPLACE(water_surface_sim_update) void UpdateWaterSurface(EnvWaterSurface& surface, const RmModelScene& modelScene, const EnvView& view);

}  // namespace gsys
