#pragma once

#include "engine/engine_Boundary.h"
#include "gsys/gsys_EnvObject.h"
#include "gsys/gsys_DrawList.h"
#include "gsys/gsys_JobRecord.h"
#include "gsys/gsys_PassKeyDraw.h"
#include "gsys/gsys_SunShadow.h"
#include "nn/os/os_Mutex.h"
#include "nn/types.h"
#include "nn/util/util_MathTypes.h"
#include "sead/sead_BoundBox.h"
#include "sead/sead_Projection.h"

// The local (point / spot) depth shadows: the manager object that owns the lights and the casters' lists (the
// pass_local_shadow object, also the model unit's "local depth shadow"), and one light of it. Every offset in a
// comment is the engine's; unknown spans are reservedXXXX arrays.
//
// Replaces (the deleted whole-function ports):
//   shadow/local_shadow_types.h        Vec4, LocalLightFlag, LightCamera, LightProjection, LocalShadowLight,
//                                      LightPassListEntry, LightListEntry, ProgramOption, ResolveProgramSet,
//                                      LocalManagerFlag, LocalShadowManager
//   shadow/local_shadow_frame_types.h  LocalShadowLightWords (merged into LocalShadowLight), LocalShadowSourceFrame,
//                                      CasterModelBounds, LocalShadowTargetWords, LocalShadowFrameRect
//   shadow/local_shadow_entry.h        LocalLightSourceFlag, LocalShadowEntryInputs
//   shadow/local_shadow_sources.h      (no types: the words are in LocalShadowLight / LocalShadowManager)
//   shadow/local_shadow_pass.h         LocalShadowPassConstants (LocalShadowPassKeyWords), LocalShadowMainCamera, ResolveTargetSize,
//                                      ResolveBlendState, LocalShadowBlock
//   shadow/light_camera.h              LightCameraConstants (the guest comparisons become virtual calls)
//   model/unit_draw.h                  model::LocalDepthShadow, LdsLightSlot, LdsLightList
//   model/scene_b08_shapes.h           model::LocalLight, LocalLightFlag, LdsCamera, kDepthShadowEnabled
//   env/types.h, env/rendering_mode.h  env::LocalDepthShadow (the scene's [+0xba8] / [+0xcc0] words)

namespace agl {
struct DrawHolder;
struct DynamicTexture;
struct TextureSamplerData;
}  // namespace agl

namespace gsys {

// The pass queues are the shadow module's; the view elements are RmViewRecord (gsys_PassKeyDraw.h).
struct PassQueue;
// The casters' side of the model unit (model/unit_draw.h's ShadowModel, RecordPool) and the culling occluder
// (the cull's occluder).
struct CasterModel;
struct RecordPool;
struct Occluder;
// The cull's view of a model's shapes (gsys_ShapeCull.h): the casters' lists take the shapes through its getter.
struct ModelUnit;
struct ModelShadowParams;
// The light-shadow config of the scene env ([[manager+0xc18]+0x150]); its words are read through getters.
struct LightShadowConfig;
class RenderPipeline;

struct LocalShadowLight;
struct LocalShadowMap;
struct LocalShadowManager;
struct LocalShadowEntryInputs;
struct LocalShadowTargets;
struct LocalShadowSourceFrame;
struct LocalShadowCameraRecord;
struct CasterModelBounds;

// ---- light and manager state words -------------------------------------------------------------------------------

/// LocalShadowLight::type (+0x7e8)
namespace LocalLightType {
constexpr s32 kAoFadeA = 2;      // with kAoFadeAboveCamera: the AO fade above the camera
constexpr s32 kAoFadeB = 4;      // the same
constexpr s32 kSkipDepth = 8;    // with manager mode kSkipDepth and kDepthSkip21: the depth draw may be skipped
constexpr s32 kPlainAoLast = 1;  // 0 and 1: the AO of type 2 while the intensity blend is low
constexpr s32 kNoAo = 9;         // no AO in the plain mode
constexpr s32 kNoJitter = 0xb;   // no ENABLE_ROTATE_JITTERING; takes the box from its own path
constexpr s32 kCameraFrustum = 0xc;   // the box is the main camera's frustum to 30.0 (as 0xb)
}  // namespace LocalLightType

/// LocalShadowLight::flags (+0x5f8, a 32-bit word changed with ldset / ldclr)
namespace LocalLightFlag {
constexpr u32 kEnabled = 1u << 0;            // clear: the box and the camera are not updated
constexpr u32 kBoxUpdated = 1u << 1;         // set by the box update; the casters' lists take only lights with it set
constexpr u32 kDrawDepth = 1u << 2;          // a caster went into the light's list: the pass draws its depth map
constexpr u32 kDrawn = 1u << 3;              // set by the pass after the light
constexpr u32 kNoBox4 = 1u << 4;             // set: the box is not updated (meaning U)
constexpr u32 kPositiveSign = 1u << 5;       // ModelShadowParams::sign_value > 0 (written by the casters' lists)
constexpr u32 kNegativeSign = 1u << 6;       // ModelShadowParams::sign_value < 0
constexpr u32 kDirBelow = 1u << 7;           // IsDirBelow: Length 100, the min depth and the fade words take other values
constexpr u32 kRangeExtend = kDirBelow;      // the resolve's name for the same bit
constexpr u32 kOwnBias = 1u << 8;            // the casters' bias pair is the light's ownBias
constexpr u32 kNoBox9 = 1u << 9;             // set: the box is not updated (meaning U)
constexpr u32 kSharpInDungeon = 1u << 10;    // IsDirBelow && IsSharpInDungeon (not read by the box)
constexpr u32 kDirLocalY = 1u << 11;         // IsDirLocalYInDungeon && !IsDirBelow: D = -(the actor's local y)
constexpr u32 kDirSet = 1u << 12;            // D = directionSet
constexpr u32 kLengthInDungeon = 1u << 13;   // IsSetLengthInDungeon: with manager mode 1 the min depth is lengthInDungeon
constexpr u32 kBox14 = 1u << 14;             // bit 15 is cleared and set again after the box (meaning U)
constexpr u32 kBox15 = 1u << 15;
constexpr u32 kConfig16 = 1u << 16;          // needed in the manager's modes 1 and 2
constexpr u32 kWindBias = 1u << 17;          // with the manager's wind state: the casters' bias pair is the wind bias
constexpr u32 kConfig18 = 1u << 18;           // written by the config (meanings U)
constexpr u32 kConfig19 = 1u << 19;
constexpr u32 kConfig20 = 1u << 20;
constexpr u32 kDepthSkip21 = 1u << 21;       // with kSkipDepth mode and type: the depth draw may be skipped
constexpr u32 kPixelDistFadeout = 1u << 23;  // the resolve program's ENABLE_PIXEL_DIST_FADEOUT
constexpr u32 kAoFadeAboveCamera = 1u << 24; // EnabeAoFadeAboveCamera (types 2 and 4 only)
constexpr u32 kForceDistanceFade = 1u << 30; // IsForceEnableDistanceFade: the fade range is distanceFadeStart / End
}  // namespace LocalLightFlag

/// LocalShadowLight::state (+0x5f0)
namespace LocalLightState {
constexpr u8 kHandleKept = 1u << 0;    // the element's texture handle is not written again
constexpr u8 kDepthPending = 1u << 1;  // cleared after the depth draw
}  // namespace LocalLightState

/// LocalShadowManager::flags (+0xc0c, a 32-bit word)
namespace LocalManagerFlag {
constexpr u32 kEnabled = 1u << 0;     // the shadow takes casters
constexpr u32 kResolve = 1u << 2;     // the resolve draw follows each light's depth draw
constexpr u32 kNoVisibility = 1u << 1;   // the lights' visibility is not read back
constexpr u32 kKeepCasterQueue = 1u << 18;   // the frame's start leaves the casters' queue
constexpr u32 kUnkB7c = 1u << 5;      // unkB7c in place of the scene's bias
constexpr u32 kJitter = 1u << 14;     // ENABLE_ROTATE_JITTERING (with a light type other than kNoJitter)
constexpr u32 kStoredMapOption = 1u << 10;   // an option of the stored map's program
constexpr u32 kPostPass = 1u << 15;   // with the call's bit 0: the post pass after the lights
constexpr u32 kOwnCasterBox = 1u << 13;   // the casters' camera is set on their own box
constexpr u32 kCasterCameraSet = 1u << 16;   // the casters' camera was set
constexpr u32 kOff = 1u << 17;        // the pass returns
constexpr u32 kBanc19 = 1u << 19;     // written with 14, 20 and 21 by the rendering-mode setup (meanings U)
constexpr u32 kBanc20 = 1u << 20;
constexpr u32 kBanc21 = 1u << 21;
}  // namespace LocalManagerFlag

/// LocalShadowManager::mode (+0xc08)
namespace LocalManagerMode {
constexpr s32 kOutside = 0;
constexpr s32 kDungeon = 1;      // the min depth is lengthInDungeon (with kLengthInDungeon)
constexpr s32 kSkipDepth = 2;    // with light type kSkipDepth and kDepthSkip21: the depth draw may be skipped
}  // namespace LocalManagerMode

/// LocalShadowManager::windMode (+0xbc8)
namespace LocalWindMode {
constexpr u8 kOn = 1;            // enables the wind and override words (windOn, dirOverrideEnabled, ...)
}  // namespace LocalWindMode

// ---- the light camera and projection ----------------------------------------------------------------------------

/// The light camera (a sead LookAtCamera at L+0x108): the view matrix is computed from eye, at and up by its virtual
/// update; the engine keeps the eye and the target a second time as doubles.
struct LightCamera {
    const void* pVtable = nullptr;           // +0x00: the camera class (the matrix update is its slot +0x20)
    nn::util::MatrixRowMajor4x3f view = {};  // +0x08: the view matrix
    nn::util::Float3 eye = {};               // +0x38
    nn::util::Float3 at = {};                // +0x44
    nn::util::Float3 up = {};                // +0x50
    u8 reserved5c[4] = {};                   // +0x5c
    nn::util::Double3 eyeD = {};             // +0x60: the eye as doubles
    nn::util::Double3 atD = {};              // +0x78: the target as doubles

    /// The view from the eye and the target (as doubles) and the up vector (the light's LookAt class; kept when the
    /// eye is the target).
    void UpdateMatrix();
};
static_assert(sizeof(LightCamera) == 0x90);
static_assert(NN_OFFSETOF(LightCamera, view) == 0x08);
static_assert(NN_OFFSETOF(LightCamera, eye) == 0x38);
static_assert(NN_OFFSETOF(LightCamera, at) == 0x44);
static_assert(NN_OFFSETOF(LightCamera, up) == 0x50);
static_assert(NN_OFFSETOF(LightCamera, eyeD) == 0x60);
static_assert(NN_OFFSETOF(LightCamera, atD) == 0x78);

/// The light projection (at L+0x198): near / far are the view-space min / max z of the box, top / bottom / left / right
/// its y / x bounds (sead::OrthoProjection's +0x98..+0xac).
using LightProjection = sead::OrthoProjection;

// ---- casters' views ----------------------------------------------------------------------------------------------

/// The depth target object a light embeds (L+0x2b0): a vtable whose slot +0x28 is the target's pop (inline when it is
/// the default)
struct LocalShadowDepthTarget {
    const void* pVtable = nullptr;  // +0x00
    u8 reserved08[0x168] = {};      // +0x08
    void* pTexture = nullptr;       // +0x170: a dynamic texture: the depth map
    u8 reserved178[0xc0] = {};
};
static_assert(sizeof(LocalShadowDepthTarget) == 0x238);

// ---- the light ---------------------------------------------------------------------------------------------------

/// A local depth shadow light (L). The size is a lower bound: the last member ends at +0x864.
struct GUEST_CLASS(vt_local_shadow_light) LocalShadowLight {
    u8 reserved000[0x100] = {};
    u8 reserved100[8] = {};                      // +0x100: pass_local_shadow_depth takes &this[+0x100] (the map target)
    LightCamera camera = {};                     // +0x108
    LightProjection projection;                  // +0x198
    nn::util::MatrixRowMajor4x4f shadowMatrix = {};   // +0x248: bias x P x V (world to the map), the block's cShadowMatrix
    sead::BoundBox3f cameraBox = {};             // +0x288: the box as the camera was set on it (copied from box)
    f32 minDepth = 0.0f;                         // +0x2a0: far - near is at least this (length on the default path)
    nn::util::Float3 direction = {};             // +0x2a4: D, the light's travel direction
    LocalShadowDepthTarget depthTarget = {};     // +0x2b0
    u8 mapTextureInfo[0x68] = {};                // +0x4e8: the depth map with its compare sampler (texture info)
    u32 mapTextureId = 0;                        // +0x550: the depth map's texture id
    u8 reserved554[0x5d4 - 0x554] = {};
    u32 handleBusy = 0;                          // +0x5d4: != 0: the texture handle is published by another path (U)
    u8 reserved5d8[2] = {};
    s16 mapSamplerId = 0;                        // +0x5da: the depth map's sampler id
    u8 reserved5dc[4] = {};
    u64* pTextureHandle = nullptr;               // +0x5e0: where the depth map's texture handle is published (or null)
    s32 mapSize = 0;                             // +0x5e8
    u8 reserved5ec[4] = {};
    u8 state = 0;                                // +0x5f0: LocalLightState
    u8 reserved5f1[7] = {};
    u32 flags = 0;                               // +0x5f8: LocalLightFlag
    nn::util::Float3 actorRotation[3] = {};      // +0x5fc: the actor's 3x3 rotation, row-major (actor+0x328..); column 1
                                                 // is the local y, column 2 the local z (copied each frame)
    nn::util::MatrixRowMajor4x3f boxMatrix = {}; // +0x620: the map's box (the unit cube) to world
    sead::BoundBox3f casterBounds = {};          // +0x650: the casters' bounds (the box's source; reset to +-FLT_MAX)
    sead::BoundBox3f box = {};                   // +0x668: the box (the bounds padded)
    sead::BoundBox3f boxWorld = {};              // +0x680: the box matrix's unit cube, world bounds
    nn::util::Float3 directionSet = {};          // +0x698: D with kDirSet (normalised when set)
    nn::util::Float3 spherePosition = {};        // +0x6a4: the block's cSphereAoDampParam xyz (the actor's position)
    u8 reserved6b0[4] = {};
    u32 aoUpperDamp[2] = {};                     // +0x6b4: the block's +0x148, +0x14c (copied as bits)
    f32 unk6bc = 0.0f;                           // +0x6bc: (config)
    f32 unk6c0 = 0.0f;                           // +0x6c0: (config)
    nn::util::Float3 boxPad = {};                // +0x6c4: AabbSizeOffset, added to the bounds' extent
    u8* pDrawMarks = nullptr;                    // +0x6d0: a byte array; byte [drawMarkCount - 1] cleared by the pass
    s32 drawMarkCount = 0;                       // +0x6d8
    u8 reserved6dc[0x720 - 0x6dc] = {};
    u8 visibilityBlock[0x90] = {};               // +0x720: an agl::ShaderStorageBlock (GetVisibilityBlock)
    nn::util::Float2 ownBias = {};               // +0x7b0: the casters' bias pair with kOwnBias
    f32 length = 0.0f;                           // +0x7b8: Length (100.0 with kDirBelow): the default min depth
    f32 lengthInDungeon = 0.0f;                  // +0x7bc: LengthInDungeon
    f32 intensity = 0.0f;                        // +0x7c0: must be != 0 for the casters' lists
    f32 unk7c4 = 0.0f;                           // +0x7c4: (config)
    f32 distanceFade = 0.0f;                     // +0x7c8: written by the sources (1.0, then the distance and AO fades)
    f32 heightDampEnd = 0.0f;                    // +0x7cc: the block's +0x134
    f32 heightDampStart = 0.0f;                  // +0x7d0: the block's +0x130
    f32 unk7d4 = 0.0f;                           // +0x7d4: (config)
    s32 configPcfType = 0;                       // +0x7d8: (config) pcfType
    f32 configPcfOffset = 0.0f;                  // +0x7dc: (config) in texels
    u8 reserved7e0[8] = {};
    s32 type = 0;                                // +0x7e8: LocalLightType
    f32 visibility = 0.0f;                       // +0x7ec: the part of the light that is seen (with kBox14)
    u32 visibilityCells = 0;                     // +0x7f0: the sum in the block is out of 12 for each
    f32 unk7f4 = 0.0f;                           // +0x7f4: for the visibility program
    f32 blendIntensity = 0.0f;                   // +0x7f8: written by the sources (sun / wind / blend intensity, U)
    f32 unk7fc = 0.0f;                           // +0x7fc: (config; 1 without it)
    u8 reserved800[4] = {};
    f32 unk804 = 0.0f;                           // +0x804: (config)
    f32 unk808 = 0.0f;                           // +0x808: (config)
    f32 fadeOutStart = 0.0f;                     // +0x80c: the block's +0x150
    f32 fadeOutEnd = 0.0f;                       // +0x810: the block's +0x154
    u8 reserved814[0x14] = {};
    f32 aoStrength = 0.0f;                       // +0x828: 0: no AO
    f32 distanceFadeStart = 0.0f;                // +0x82c: DistanceFadeStart
    f32 distanceFadeEnd = 0.0f;                  // +0x830: DistanceFadeEnd
    u8 reserved834[4] = {};
    nn::util::Float3 cullCameraPosition = {};    // +0x838
    s32 pcfType = 0;                             // +0x844: PCF_TYPE
    f32 unk848 = 0.0f;                           // +0x848: the manager's unkC28
    f32 shadowPcfOffset = 0.0f;                  // +0x84c: stored in the block's +0x120 and +0x124
    f32 aoPcfOffset = 0.0f;                      // +0x850: stored in the block's +0x128 and +0x12c
    f32 shadowAlpha = 0.0f;                      // +0x854: > 0: ENABLE_OUTPUT_SHADOW, the G write; the block's +0x138
    f32 aoScale = 0.0f;                          // +0x858: the block's +0x158; the blend state's s0
    f32 glass = 0.0f;                            // +0x85c: != 0: GLASS_TRUTH_DISCARD; the block's +0x13c
    s32 aoType = 0;                              // +0x860: OUTPUT_AO_TYPE; != 0: the B write
    u8 reserved864[0x870 - 0x864] = {};

    LocalShadowMap& GetMap();
    agl::ShaderStorageBlock& GetVisibilityBlock() {
        return *reinterpret_cast<agl::ShaderStorageBlock*>(visibilityBlock);
    }
    /// The light as the environment object it is (they share their start)
    EnvObject& AsEnvObject() { return *reinterpret_cast<EnvObject*>(this); }
    /// The words its resolve is drawn with: how much shadow and AO it writes (f_8034bb40); false: neither
    bool UpdateResolve(const LocalShadowManager& manager);
    /// The depth map's texture handle to pTextureHandle (engine function, not ported: f_831e6360)
    void WriteTextureHandle();
    /// The light's data for the storage blocks (not ported)
    GUEST_VIRTUAL(0x98) s32 GetBlockData(EnvObjectBlockData& data);
    /// Takes the visibility the GPU summed up and clears the sum
    void ReadVisibility();

    /// The casters' bounds emptied (min +FLT_MAX, max -FLT_MAX) before the casters are added.
    void ResetCasterBounds();
    /// One caster model into the casters' bounds: per axis its AABB, or its sphere's centre +- radius when the AABB
    /// is wider than the sphere; a flat result (y extent under 1e-5) gets 0.1 on its y max.
    void AddCasterBounds(const CasterModelBounds& model);
    /// The models of one caster list in order.
    void AddCasterListBounds(const CasterModelBounds* pModels, s32 count);
    /// Light types kNoJitter and kCameraFrustum: the casters' bounds are the main camera's frustum to 30.0.
    void SetCameraFrustumBounds(const LocalShadowCameraRecord& camera);
    /// After the box: the distance fade (the focus position's xz distance to the bounds' centre), the direction D
    /// (the sun's, the dungeon's from the actor's local z, -local y, the intensity blend's or the wind's, the
    /// manager's override, directionSet or straight down), the blend intensity, the AO fade above the camera and the
    /// min depth.
    void UpdateSources(const LocalShadowManager& manager, const LocalShadowSourceFrame& frame);
    /// The box from the casters' bounds: the bounds padded by boxPad. Returns false (nothing written) when an axis of
    /// the bounds is inverted or empty, or the light is not kEnabled or has kNoBox4 / kNoBox9. Sets kBoxUpdated
    /// (and kBox15 with kBox14).
    bool UpdateBox();
    /// The light camera on the box: the eye at the box's centre looking along the direction, the orthographic
    /// projection on the box's view-space bounds (far - near at least minDepth), the shadow matrix (the depth mode's
    /// texture bias x P x V), and the box matrix (V's inverse on the projection's volume) with its world bounds.
    /// `fallbackInverse` stands for V's inverse when V is singular (the engine keeps the box matrix of the light
    /// that last ran the camera in the same update).
    void UpdateCamera(sead::DepthMode globalDepthMode, const nn::util::MatrixRowMajor4x3f& fallbackInverse);
};

// ---- the manager's lists -----------------------------------------------------------------------------------------

/// What a light is made from (0x20 bytes)
struct LocalShadowLightArg {
    const void* unk00 = nullptr;
    u32 unk08 = 0;
    s32 type = 0;                        // +0x0c
    const void* unk10 = nullptr;
    LocalShadowManager* pManager = nullptr;   // +0x18
};
static_assert(sizeof(LocalShadowLightArg) == 0x20);

/// A light slot (0x20 bytes): the slot array's entries and the light lists' pointees
struct LocalShadowLightSlot {
    static constexpr u8 Flag_Failed = 1u << 0;   // the set-up made no light

    u8 reserved00[8] = {};
    s32 lightIndex = 0;                  // +0x08: the light's index
    u8 reserved0c[4] = {};
    LocalShadowLight* pLight = nullptr;  // +0x10
    u8 flags = 0;                        // +0x18: Flag_*
    u8 reserved19[7] = {};

    /// Makes the slot's light (the engine's virtual function, not ported)
    void Setup(const LocalShadowLightArg& arg);
};
static_assert(NN_OFFSETOF(LocalShadowLightSlot, flags) == 0x18);
static_assert(sizeof(LocalShadowLightSlot) == 0x20);
static_assert(NN_OFFSETOF(LocalShadowLightSlot, lightIndex) == 0x08);
static_assert(NN_OFFSETOF(LocalShadowLightSlot, pLight) == 0x10);

/// A pass list entry (manager +0xb18 + 0x10 i): one casters' view and its pass queue. The pass writes the bias pair
/// into the view (+0x4d0 its second word, +0x4d4 its first).
struct LightPassListEntry {
    RmViewRecord* pView = nullptr;  // +0x00: the casters' view element
    RenderQueue* pQueue = nullptr;   // +0x08: the casters' pass queue (the record list the casters' lists append to)
};
static_assert(sizeof(LightPassListEntry) == 0x10);
static_assert(NN_OFFSETOF(LightPassListEntry, pQueue) == 0x08);

/// The local depth shadow's culling camera ([manager+0xb00]; game logic): the planes a light's box is tested against
struct LocalShadowCullCamera {
    u8 reserved000[0xd8] = {};
    nn::util::MatrixRowMajor4x3f inverseView = {};   // +0x0d8
    u8 reserved108[0xe8] = {};
    nn::util::Float4 sidePlanes[4] = {};   // +0x1f0: (nx, ny, nz, d); a box is out when n.p + d > 0 for its nearest corner
    nn::util::Float4 extraPlanes[2] = {};  // +0x230: two more planes
    sead::BoundBox3f box = {};             // +0x250: the camera's AABB
};
static_assert(sizeof(LocalShadowCullCamera) == 0x268);
static_assert(NN_OFFSETOF(LocalShadowCullCamera, sidePlanes) == 0x1f0);
static_assert(NN_OFFSETOF(LocalShadowCullCamera, extraPlanes) == 0x230);
static_assert(NN_OFFSETOF(LocalShadowCullCamera, box) == 0x250);

/// The scene env object ([manager+0xc18]; game::gfx::ModelSceneEnvParam): its light-shadow config
struct LocalShadowSceneEnv {
    u8 reserved000[0x150] = {};
    const LightShadowConfig* pLightShadow = nullptr;  // +0x150
};
static_assert(NN_OFFSETOF(LocalShadowSceneEnv, pLightShadow) == 0x150);

// ---- the resolve program set -------------------------------------------------------------------------------------

/// A resolve program (one variation, 0x170 bytes; +0xc0 is what the bind reads)
struct LocalShadowResolveProgram {
    u8 reserved000[0x170] = {};
};
static_assert(sizeof(LocalShadowResolveProgram) == 0x170);

/// A program variation option (0x28 bytes each)
struct LocalShadowProgramOption {
    u8 reserved00[0x20] = {};
    u16 stride = 0;               // +0x20: the option value's weight in the variation index
    u8 reserved22[6] = {};
};
static_assert(sizeof(LocalShadowProgramOption) == 0x28);
static_assert(NN_OFFSETOF(LocalShadowProgramOption, stride) == 0x20);

/// The resolve program set: variation 0 and the others, with the options the variation index is built from. The
/// options are PCF_TYPE, GLASS_TRUTH_DISCARD, ENABLE_ROTATE_JITTERING, ENABLE_OUTPUT_SHADOW, OUTPUT_AO_TYPE and
/// ENABLE_PIXEL_DIST_FADEOUT in order.
struct LocalShadowResolveProgramSet {
    u8 reserved00[0x10] = {};
    const LocalShadowResolveProgram* pProgram0 = nullptr;   // +0x10: variation 0
    u32 variationCount = 0;                                 // +0x18: the variations from 1 (past it reads variation 1)
    u8 reserved1c[4] = {};
    const LocalShadowResolveProgram* pVariations = nullptr; // +0x20: variation v at [v - 1]
    u32 optionCount = 0;                                    // +0x28 (an index at or past it reads option 0)
    u8 reserved2c[4] = {};
    const LocalShadowProgramOption* pOptions = nullptr;     // +0x30
};
static_assert(NN_OFFSETOF(LocalShadowResolveProgramSet, pProgram0) == 0x10);
static_assert(NN_OFFSETOF(LocalShadowResolveProgramSet, variationCount) == 0x18);
static_assert(NN_OFFSETOF(LocalShadowResolveProgramSet, pVariations) == 0x20);
static_assert(NN_OFFSETOF(LocalShadowResolveProgramSet, optionCount) == 0x28);
static_assert(NN_OFFSETOF(LocalShadowResolveProgramSet, pOptions) == 0x30);

/// The object at manager +0xa50 that holds the set
struct LocalShadowResolveProgramHolder {
    u8 reserved00[8] = {};
    const LocalShadowResolveProgramSet* pSet = nullptr;  // +0x08
};
static_assert(NN_OFFSETOF(LocalShadowResolveProgramHolder, pSet) == 0x08);

// ---- the manager -------------------------------------------------------------------------------------------------

/// A node of a tree, or of the list of free nodes (by pLeft)
struct LocalShadowTreeNode {
    LocalShadowTreeNode* pLeft = nullptr;    // +0x00
    LocalShadowTreeNode* pRight = nullptr;   // +0x08
};

struct LocalShadowTree {
    LocalShadowTreeNode* pRoot = nullptr;    // +0x00
    LocalShadowTreeNode* pFree = nullptr;    // +0x08
    u8 reserved10[8] = {};
    s32 count = 0;                           // +0x18

    /// Frees every node
    void Clear();

private:
    void Free(LocalShadowTreeNode* pNode);
};
static_assert(NN_OFFSETOF(LocalShadowTree, count) == 0x18);

/// GPU memory the textures of one kind lie in
struct LocalShadowMemory {
    u8 reserved00[0x20] = {};
    u32 used = 0;                            // +0x20
    u8 reserved24[4] = {};
};
static_assert(sizeof(LocalShadowMemory) == 0x28);

/// A depth map and the camera it is drawn from (a light has the same from its +0x100 on)
struct LocalShadowMap {
    u8 reserved000[8] = {};
    LightCamera camera;                              // +0x008
    LightProjection projection;                      // +0x098
    nn::util::MatrixRowMajor4x4f shadowMatrix = {};  // +0x148
    sead::BoundBox3f cameraBox = {};                 // +0x188: the box the camera is set on
    f32 minDepth = 0.0f;                             // +0x1a0
    nn::util::Float3 direction = {};                 // +0x1a4: the light's travel direction
    u8 bufferData[0x68] = {};                        // +0x1b0: agl::RenderBuffer
    u8 targetData[0x108] = {};                       // +0x218: agl::RenderTargetDepth
    agl::DynamicTexture* pDynamicTexture = nullptr;  // +0x320: with State_Dynamic
    u8 ownTexture[0xc0] = {};                        // +0x328: agl::TextureData
    agl::TextureSamplerData sampler;                 // +0x3e8
    u64* pTextureHandle = nullptr;                   // +0x4e0: gets the sampler's handle
    s32 size = 0;                                    // +0x4e8
    u32 format = 0;                                  // +0x4ec
    u8 state = 0;                                    // +0x4f0
    u8 unk4f1[7] = {};
    static constexpr u8 State_Dynamic = 1u << 0;     // the texture is made anew for each draw
    static constexpr u8 State_Pending = 1u << 1;     // cleared by the draw

    /// The map is drawn to (pass_local_shadow_depth), and no longer (f_802b7db0)
    GUEST_REPLACE(pass_local_shadow_depth) void Begin(agl::DrawHolder& holder, bool isCleared);
    void End(agl::DrawHolder& holder);
    /// The camera and projection from the box and the direction (engine function, not ported: f_8122c190)
    void UpdateCamera();
};
static_assert(NN_OFFSETOF(LocalShadowMap, cameraBox) == 0x188);
inline LocalShadowMap& LocalShadowLight::GetMap() { return *reinterpret_cast<LocalShadowMap*>(reserved100); }
static_assert(NN_OFFSETOF(LocalShadowMap, targetData) == 0x218);
static_assert(NN_OFFSETOF(LocalShadowMap, sampler) == 0x3e8);
static_assert(NN_OFFSETOF(LocalShadowMap, state) == 0x4f0);
static_assert(sizeof(LocalShadowMap) == 0x4f8);

/// What the lights' visibility is found from
struct LocalShadowVisibilityInput {
    agl::TextureSamplerData* pShadow = nullptr;
    agl::TextureSamplerData* pLight = nullptr;
    agl::TextureSamplerData* pProjection = nullptr;   // null: the program's other variation
    const agl::UniformBlock* pViewBlock = nullptr;
    const agl::UniformBlock* pEnvBlock = nullptr;
};

/// A view's camera and projection
struct LocalShadowViewCamera {
    const LightCamera* pCamera = nullptr;
    void* pProjection = nullptr;   // a sead::Projection of the game's
};

/// The manager M (pass_local_shadow's object; the model unit's LocalDepthShadow at scene +0xba8 and, for the second
/// shadow, +0xcc0). The size is a lower bound: the last member ends at +0xc64.
struct LocalShadowManager {
    static constexpr s32 NoLight = -1;


    u8 reserved000[8] = {};
    LocalShadowMap depthMap;                          // +0x008: the casters'
    LocalShadowMap smallDepthMap;                     // +0x500
    LocalShadowMemory depthMemory;                    // +0x9f8
    LocalShadowMemory smallDepthMemory;               // +0xa20
    const agl::ShaderProgram* pStoredMapProgram = nullptr;    // +0xa48
    const LocalShadowResolveProgramHolder* pResolvePrograms = nullptr;  // +0xa50
    const agl::ShaderProgram* pVisibilityProgram = nullptr;   // +0xa58
    const EnvObjectSet* pEnvObjects = nullptr;        // +0xa60
    nn::os::MutexType mutex;                          // +0xa68: the pass's mutex
    u32 slotCount = 0;                                // +0xa88 (compared unsigned)
    u8 reserved0a8c[4] = {};
    LocalShadowLightSlot* pSlots = nullptr;           // +0xa90: the light slots, 0x20 bytes each
    s32 freeLightCount = 0;                           // +0xa98
    u8 reserved0a9c[4] = {};
    LocalShadowLightSlot* const* ppFreeLights = nullptr;   // +0xaa0: the free slots, taken from the end
    s32 activeLightCount = 0;                         // +0xaa8
    s32 activeLightCapacity = 0;                      // +0xaac
    LocalShadowLightSlot** ppActiveLights = nullptr;  // +0xab0: the pass's light list, in draw order
    s32 unkAb8 = 0;                                   // +0xab8: the world's override settings' values
    f32 unkAbc = 0.0f;                                // +0xabc
    f32 unkAc0 = 0.0f;                                // +0xac0
    u8 dirOverrideEnabled = 0;                        // +0xac4: bit 0 (with windMode kOn and kWindBias): D = overrideDirection
    u8 reserved0ac5[3] = {};
    nn::util::Float3 overrideDirection = {};          // +0xac8: an override D
    u8 windOn = 0;                                    // +0xad4: bit 0, with windMode kOn: the wind bias
    u8 reserved0ad5[3] = {};
    nn::util::Float2 windBias = {};                   // +0xad8
    u8 windIntensityPath = 0;                         // +0xae0: bit 0 (with windMode kOn and kWindBias): the wind intensity path
    u8 downwardLight = 0;                             // +0xae1: == 1: intensity 1, D (-0, -1, -0)
    u8 reserved0ae2[2] = {};
    f32 directionBlendUp = 0.0f;                      // +0xae4: the blend of D toward +y
    u8 fadeRangeOverride = 0;                         // +0xae8: bit 0 (with windMode bit 0): the fade range is the next two
    u8 reserved0ae9[3] = {};
    f32 overrideFadeStart = 0.0f;                     // +0xaec
    f32 overrideFadeEnd = 0.0f;                       // +0xaf0
    u8 reserved0af4[0xb00 - 0xaf4] = {};
    const LocalShadowCullCamera* pCullCamera = nullptr;  // +0xb00
    const Occluder* pOccluder = nullptr;              // +0xb08: the occluder a light's box is tested against
    u32 passListCount = 0;                            // +0xb10 (an index at or past it reads entry 0; compared unsigned)
    u8 reserved0b14[4] = {};
    LightPassListEntry* pPassList = nullptr;          // +0xb18
    RmViewRecord* pCasterView = nullptr;              // +0xb20: the casters' list's view
    RenderQueue* pCasterQueue = nullptr;             // +0xb28: the casters' list (the queue the casters' records go to)
    s32 casterModelCount = 0;                         // +0xb30
    s32 casterModelCapacity = 0;                      // +0xb34
    const CasterModel** ppCasterModels = nullptr;     // +0xb38: the models that went into the casters' list
    RecordPool* pRecordPool = nullptr;                // +0xb40: the pool of all the lists above
    s32 recordsTaken = 0;                             // +0xb48: at most kMaxRecords (compared signed)
    nn::util::Float2 defaultBias = {};                // +0xb4c: the casters' default bias pair
    nn::util::Float2 otherBias = {};                  // +0xb54: with ModelShadowParams::Material::Flag_OtherBias
    f32 sceneBiasX = 0.0f;                            // +0xb5c: the scene's, by the mode
    f32 sceneBiasY = 0.0f;                            // +0xb60
    u8 reserved0b64[0xb7c - 0xb64] = {};
    f32 unkB7c = 0.0f;                                // +0xb7c: the world's palette value
    u8 reserved0b80[4] = {};
    s32 storedMapKind = 0;                            // +0xb84: an option of the stored map's program
    f32 unkB88 = 0.0f;                                // +0xb88: ctor: 1.5
    f32 filterSizes[2] = {};                          // +0xb8c: the stored map's, blended by unkC2c
    nn::util::Float4 staticBias = {};                 // +0xb94: the stored maps' bias pair, and kOtherStaticBias' pair
    f32 unkBa4 = 0.0f;                                // +0xba4: ctor: 0
    f32 unkBa8 = 0.0f;                                // +0xba8: ctor: 0.5
    nn::util::Float4 unkBac = {};                     // +0xbac: in staticBias' place (kBanc21: the first pair, kBanc20: the second)
    u8 reserved0bbc[0xbc4 - 0xbbc] = {};
    s32 blockCopy = 0;                                // +0xbc4: the copy of the casters' views' blocks, 0 or 1
    u8 windMode = 0;                                  // +0xbc8: LocalWindMode
    u8 reserved0bc9[3] = {};
    sead::BoundBox3f casterBox = {};                  // +0xbcc: the casters' boxes together
    sead::BoundBox3f fixedCasterBox = {};             // +0xbe4: in its place without kOwnCasterBox
    u8 modeA = 0;                                     // +0xbfc: bit 0 of either of A, B gates the casters' list A
    u8 modeB = 0;                                     // +0xbfd
    u8 modeC = 0;                                     // +0xbfe: == 1 and modeD bit 0 clear gate the casters' list B
    u8 modeD = 0;                                     // +0xbff
    u8 unkC00 = 0;                                    // +0xc00: 1: the depth memory is made again (the rendering mode)
    u8 reserved0c01[3] = {};
    u32 unkC04 = 0;                                   // +0xc04: 1 for mode 1, 2 for mode 6, else 0 (rendering-mode setup)
    s32 mode = 0;                                     // +0xc08: LocalManagerMode
    u32 flags = 0;                                    // +0xc0c: LocalManagerFlag
    u8 reserved0c10[8] = {};
    const LocalShadowSceneEnv* pSceneEnv = nullptr;   // +0xc18
    f32 staticShadowEnd = 0.0f;                       // +0xc20: written by the update
    f32 unkC24 = 0.0f;                                // +0xc24: ctor: 5
    f32 unkC28 = 0.0f;                                // +0xc28
    u32 unkC2c = 0;                                   // +0xc2c
    u8 reserved0c30[4] = {};
    f32 intensityBlend = 0.0f;                        // +0xc34: a 0..1 blend (> 0: the intensity path; meaning U)
    f32 unkC38 = 0.0f;                                // +0xc38: the world's palette value
    u8 isSunOn = 0;                                   // +0xc3c
    u8 reserved0c3d[3] = {};
    s32 casterLightCount = 0;                         // +0xc40: the casters' light list
    s32 casterLightCapacity = 0;                      // +0xc44
    LocalShadowLightSlot** ppCasterLights = nullptr;  // +0xc48
    const EnvLightState* pSunState = nullptr;   // +0xc50
    u8 reserved0c58[8] = {};
    s32 lightsPerListIndex = 0;                       // +0xc60: index into the lights-per-list table
    u8 reserved0c64[4] = {};
    LocalShadowTree tree;                             // +0xc68

    static constexpr s32 kMaxRecords = 0x2000;

    /// The frame's start: the other copy of the casters' views' blocks, empty queues (listed in the pipeline), the
    /// lights without casters, the mode and the scene's bias for it. The sun decides the mode outside (with kBanc19).
    GUEST_REPLACE(ubo_view_copy_flip) void BeginFrame(RenderPipeline& pipeline, const EnvLightState* pSun);
    /// The view of every light from `first` on, `step` apart: its camera and its block (none while modeA or modeB is on)
    void UpdateLightViews(s32 first, s32 step);
    /// The casters' view. The first call after modeA or modeB went on sets its camera on the casters' box.
    void UpdateCasterView(RmViewRecord& mainView, bool isFirstView, const nn::util::Float3& sunDirection);
    /// light_local_shadow_update (the engine's here)
    void Update(EnvView* pView, u32 viewIndex, const ViewCamera* pCamera, const GridOccluder* pOccluder,
                const nn::util::Float3& lightPosition, f32 halfDeltaTime, f32 unkEf4);
    /// A compute job per light sums up its visibility (light_visibility_pass)
    void CountLightVisibility(agl::DrawHolder& holder, const LocalShadowVisibilityInput& input);
    /// The casters that do not move into the two stored maps, once (local_shadow_view_draw)
    void DrawStaticMaps(agl::DrawHolder& holder, u32 viewSlot);
    /// The casters that can change added to the two stored maps (pass_local_shadow_updatable)
    void DrawUpdatableMaps(agl::DrawHolder& holder, u32 viewSlot);
    /// Every light's visibility read back
    GUEST_REPLACE(render_light_visibility_readback) void ReadLightVisibility();

    /// The lights' depth maps, and their shadows in the view's mask (pass_local_shadow)
    void Draw(agl::DrawHolder& holder, RmViewRecord& view, RenderPipeline& pipeline, const LocalShadowViewCamera& camera,
              bool hasPostPass);
    /// The light's depth map from its casters, unless it is still good
    void DrawLightMap(agl::DrawHolder& holder, const LocalShadowLightSlot& slot);

    /// The local depth shadows' pass (LocalDepthShadow::drawDepth), on hr's own steps: with a renderer in state 1 and not kOff, the
    /// casters' views take the pass view's word and their system texture tables, then under the mutex the targets
    /// and the frame buffer are set up, each light of the list draws (DrawLight), and the pass ends: the scissor,
    /// viewport and depth range, the render targets, the vfx draw when pending, the frame buffer pop, the post pass
    /// (call flag bit 0 and kPostPass), a barrier and the targets' release.
    void DrawShadows(agl::JobHolder* pHolder, const LocalShadowEntryInputs& in);
    /// One light of the pass's list: its depth map from its casters and its resolve onto the mask (engine function,
    /// not ported yet).
    /// The casters' per-shape depth bias (the casters key's draw delegate: draw_bias_per_shape)
    void DrawBiasPerShape(const PassShapeDraw& draw);
    /// The same of the stored maps (f_806ae3a0)
    GUEST_REPLACE(static_shadow_bias) void DrawStaticBiasPerShape(const PassShapeDraw& draw);
    void DrawLight(const LocalShadowLightSlot& slot, agl::JobHolder* pHolder, const LocalShadowEntryInputs& in,
                   LocalShadowTargets* pTargets);

    /// The model's light caster shapes into its light's pass list (SubmitModelShadowLists' light part): the model's
    /// light (its slot by params.lightIndex, its pass list by the index over kLocalShadowLightsPerList) when the light
    /// has kBoxUpdated and neither kNoBox4 nor kNoBox9, its world box meets the cull camera's box, is inside the
    /// camera's planes and passes the occluder, and has an intensity and a distance fade; then each shape with
    /// ShadowListPassFlag::kLightCaster takes a record (at most kMaxRecords), the light's sign bits follow the
    /// model's sign value, and a light that took a shape gets kDrawDepth and, the first time, a place in the casters'
    /// light list. Returns 1 when a shape went in and the sign value is not 0 or NaN (with kSignToLight).
    u32 AddLightCasters(const CasterModel& model, ModelShadowParams& params);
    /// The casters' list body (model_lds_casters_add_a / _b after their gates): each shape of the model whose
    /// material has pass flag bit `passFlagBit` takes a record (at most kMaxRecords, counted even when refused) and goes
    /// into the casters' list; when one went, the model goes into the casters' models (when there is room). Returns
    /// 1 when a shape went in.
    u32 AddCasterShapes(const CasterModel& model, s32 passFlagBit);
    /// model_lds_casters_add_a: AddCasterShapes when modeA or modeB has bit 0 set, else 0
    u32 AddCastersByModeA(const CasterModel& model, s32 passFlagBit);
    /// model_lds_casters_add_b: AddCasterShapes when modeC is 1 and modeD's bit 0 is clear, else 0
    u32 AddCastersByModeC(const CasterModel& model, s32 passFlagBit);

    /// A light of the type from a free slot, its environment object enabled: its index, NoLight when there is none
    s32 CreateLight(const void* arg, u32 arg2, s32 type, const void* arg4);

private:
    /// Makes the memory again when it was made before (the engine's f_80c4f3f0)
    void RemakeMemory(LocalShadowMap& map, LocalShadowMemory& memory, u32 size);
    /// The boxes of the casters together (engine function, not ported: f_81215b00)
    void CollectCasterBox(RmViewRecord& mainView);
    void ChooseBias();
    /// The casters' queue into the map (pass_local_shadow_static's body)
    void DrawCasters(agl::DrawHolder& holder, LocalShadowMap& map, const char* pName, bool isCleared);
    bool KeepsMap(const LocalShadowLight& light) const;
    const nn::util::Float2& GetCasterBias(const LocalShadowLight& light) const;
    void MarkCastersDrawn(u32 viewSlot, bool onlyUpdatable);
    LocalShadowLightSlot* TakeSlot(const LocalShadowLightArg& arg);
};

// ---- per-frame inputs and the resolve's blocks -------------------------------------------------------------------

/// The mask target words the pass entry takes the viewport size from
struct LocalShadowTargetWords {
    u16 width = 0;       // +0x40 of the target info
    u16 height = 0;      // +0x42
    u16 kind = 0;        // +0x4a: 3 takes the height unshifted
    u8 mipShift = 0;     // 0 after the object's init
};

/// The frame buffer object's rectangle
struct LocalShadowFrameRect {
    f32 virtualWidth = 0.0f;
    f32 virtualHeight = 0.0f;
    nn::util::Float4 viewport = {};   // min x, min y, max x, max y
};

/// The main camera's values the resolve block reads
struct LocalShadowMainCamera {
    nn::util::MatrixRowMajor4x3f invView = {};  // the camera's world matrix
    nn::util::MatrixRowMajor4x3f view = {};     // the camera's view matrix
    nn::util::MatrixRowMajor4x4f projection = {};   // the camera's projection matrix (updated by the caller)
    f32 nearZ = 0.0f;
    f32 farZ = 0.0f;
    f32 fovy = 0.0f;
    f32 aspect = 0.0f;
};

/// The engine's words the casters' pass key carries (addresses of engine objects, compared by the job records)
struct LocalShadowPassKeyWords {
    u64 viewportVtable = 0;           // agl::Viewport's (the key's viewport)
};

/// The pass's inputs besides the manager and the holder
struct LocalShadowEntryInputs {
    bool rendererPresent = false;     // the pass runs only with a renderer
    u8 rendererState = 0;             // the pass runs only when 1
    s32 rendererVariant = 0;          // 1 selects the second mask and record (meaning U)
    RmViewRecord* pView = nullptr;     // the pass's view element (+8 the view index); its passWord goes to the casters'
                                      // views
    u32 callFlags = 0;                // bit 0 allows the post pass
    const LocalShadowMainCamera* pCamera = nullptr;   // the main camera (the resolve block)
    LocalShadowPassKeyWords passKey = {};
};

/// The pass's frame objects (the engine's stack objects: the mask and depth target views, the mask texture and the
/// frame buffer over them), set up, used and released by the engine functions below.
struct LocalShadowTargets {
    u8 storage[0x400] = {};
};

/// The scissor / viewport rectangle the pass ends with (x, y, width, height in pixels)
struct LocalShadowEndRect {
    s32 x = 0, y = 0;
    u32 width = 0, height = 0;
};

/// The frame buffer's virtual size and viewport from the mask target: the target's size at its mip (at least 1; a
/// kind 3 target keeps its full height).
LocalShadowFrameRect CalcLocalShadowFrameRect(const LocalShadowTargetWords& target);
/// The pass's closing scissor / viewport: the frame buffer's viewport by the device rotation (x and y swapped for
/// rotations 1 and 2, mirrored for the others), in pixels.
LocalShadowEndRect CalcLocalShadowEndRect(const LocalShadowFrameRect& rect, sead::DeviceRotation rotation);

/// The engine functions the pass calls (not ported; the view's system texture table is gsys_Env.h's): the targets'
/// set up (their size words out) and release, the frame buffer's set up, push, render targets and pop, the vfx gate
/// and draw, the post pass, and the NVN scissor, viewport and depth range.
LocalShadowTargetWords SetupLocalShadowTargets(LocalShadowTargets* pTargets, const LocalShadowEntryInputs& in);
void SetupLocalShadowFrameBuffer(LocalShadowTargets* pTargets, const LocalShadowEntryInputs& in,
                                 const LocalShadowFrameRect& rect);
void PushLocalShadowFrameBuffer(LocalShadowTargets* pTargets, agl::JobHolder* pHolder);
void SetLocalShadowRenderTargets(LocalShadowTargets* pTargets, agl::JobHolder* pHolder);
bool IsLocalShadowVfxPending();
void DrawLocalShadowVfx(LocalShadowTargets* pTargets, agl::JobHolder* pHolder, const LocalShadowEntryInputs& in,
                        const LocalShadowFrameRect& rect);
void PopLocalShadowFrameBuffer(LocalShadowTargets* pTargets, agl::JobHolder* pHolder);
void DrawLocalShadowPostPass(LocalShadowManager& manager, agl::JobHolder* pHolder, LocalShadowTargets* pTargets,
                             const LocalShadowEntryInputs& in);
void ReleaseLocalShadowTargets(LocalShadowTargets* pTargets);
void ShadowCommandBufferSetScissor(nn::gfx::CommandBuffer& commandBuffer, s32 x, s32 y, u32 width, u32 height);
void ShadowCommandBufferSetViewport(nn::gfx::CommandBuffer& commandBuffer, s32 x, s32 y, u32 width, u32 height);
void ShadowCommandBufferSetDepthRange(nn::gfx::CommandBuffer& commandBuffer, f32 nearZ, f32 farZ);

/// The mask target's size words the block reads
struct ResolveTargetSize {
    u16 width = 0;
    u16 height = 0;
    u16 kind = 0;                     // 3: the height is taken unclamped (a 0 height divides by 0)
};

/// One render target's blend in ResolveBlendState (colour and alpha each)
struct ResolveTargetBlend {
    u8 srcFactor[2] = {};
    u8 dstFactor[2] = {};
    u8 equation[2] = {};
};
static_assert(sizeof(ResolveTargetBlend) == 6);

/// The resolve's blend / depth state (0x74 bytes) handed to the blend state setup. The capture shows cull front, depth
/// test function 6, no depth write, blend MIN (target 0: factors 2 / 2, equation 4; the others 5 / 6, equation 1).
/// The meanings of the unkXX words are U; byte +0x6f is the one byte the code does not write.
struct ResolveBlendState {
    u16 unk00 = 0;                    // +0x00
    u16 unk02 = 0;                    // +0x02
    u32 unk04 = 0;                    // +0x04
    f32 blendConstant[4] = {};        // +0x08
    u32 unk18 = 0;                    // +0x18
    u32 writeMask = 0;                // +0x1c: 0xfffffff0 | 2 (G, with shadowAlpha > 0) | 4 (B, with aoType)
    u32 unk20 = 0;                    // +0x20
    u32 unk24 = 0;                    // +0x24
    ResolveTargetBlend targets[8] = {};   // +0x28
    u32 unk58[2] = {};                // +0x58
    u32 unk60 = 0;                    // +0x60
    u8 unk64[0xb] = {};               // +0x64
    u8 unk6f = 0;                     // +0x6f: not written
    u32 unk70 = 0;                    // +0x70
};
static_assert(sizeof(ResolveBlendState) == 0x74);
static_assert(NN_OFFSETOF(ResolveBlendState, writeMask) == 0x1c);
static_assert(NN_OFFSETOF(ResolveBlendState, targets) == 0x28);
static_assert(NN_OFFSETOF(ResolveBlendState, unk58) == 0x58);
static_assert(NN_OFFSETOF(ResolveBlendState, unk64) == 0x64);
static_assert(NN_OFFSETOF(ResolveBlendState, unk70) == 0x70);

/// The resolve's constant block (0x200 bytes, a ring copy); the words the fill does not write are left as they were
struct LocalShadowBlock {
    nn::util::MatrixRowMajor4x3f cameraWorld = {};       // +0x00: the main camera's world matrix
    f32 cameraNear = 0.0f;                               // +0x30
    f32 cameraRange = 0.0f;                              // +0x34: far - near
    f32 tanAspect = 0.0f;                                // +0x38: tan(fovy / 2) * aspect
    f32 negTan = 0.0f;                                   // +0x3c
    f32 tanAspectZero = 0.0f;                            // +0x40: (tan * aspect) * 0
    f32 tanNegZero = 0.0f;                               // +0x44: tan * -0
    u8 reserved48[8] = {};                               // +0x48: not written
    nn::util::MatrixRowMajor4x4f boxClip = {};           // +0x50: the box's clip matrix P x R
    nn::util::MatrixRowMajor4x4f boxInverse = {};        // +0x90: R's inverse
    nn::util::MatrixRowMajor4x4f shadowMatrix = {};      // +0xd0
    nn::util::Float3 spherePosition = {};                // +0x110: the light's spherePosition
    f32 sphereRadius = 0.0f;                             // +0x11c: a constant
    f32 shadowPcfOffset[2] = {};                         // +0x120 (both the light's word)
    f32 aoPcfOffset[2] = {};                             // +0x128
    f32 heightDampStart = 0.0f;                          // +0x130
    f32 heightDampEnd = 0.0f;                            // +0x134
    f32 shadowAlpha = 0.0f;                              // +0x138
    f32 glass = 0.0f;                                    // +0x13c
    f32 boxMinY = 0.0f;                                  // +0x140
    f32 boxMaxY = 0.0f;                                  // +0x144
    u32 aoUpperDamp[2] = {};                             // +0x148
    f32 fadeOutStart = 0.0f;                             // +0x150
    f32 fadeOutEnd = 0.0f;                               // +0x154
    f32 aoScale = 0.0f;                                  // +0x158
    u8 reserved15c[4] = {};                              // +0x15c: not written
    nn::util::Float3 directionView = {};                 // +0x160: D in view space
    u8 reserved16c[4] = {};                              // +0x16c: not written
    nn::util::Float2 invTargetSize = {};                 // +0x170: 1 / the target size
    u8 reserved178[0x200 - 0x178] = {};                  // +0x178: not written
};
static_assert(sizeof(LocalShadowBlock) == 0x200);
static_assert(NN_OFFSETOF(LocalShadowBlock, cameraNear) == 0x30);
static_assert(NN_OFFSETOF(LocalShadowBlock, tanNegZero) == 0x44);
static_assert(NN_OFFSETOF(LocalShadowBlock, boxClip) == 0x50);
static_assert(NN_OFFSETOF(LocalShadowBlock, boxInverse) == 0x90);
static_assert(NN_OFFSETOF(LocalShadowBlock, shadowMatrix) == 0xd0);
static_assert(NN_OFFSETOF(LocalShadowBlock, spherePosition) == 0x110);
static_assert(NN_OFFSETOF(LocalShadowBlock, shadowPcfOffset) == 0x120);
static_assert(NN_OFFSETOF(LocalShadowBlock, aoPcfOffset) == 0x128);
static_assert(NN_OFFSETOF(LocalShadowBlock, heightDampStart) == 0x130);
static_assert(NN_OFFSETOF(LocalShadowBlock, boxMinY) == 0x140);
static_assert(NN_OFFSETOF(LocalShadowBlock, aoUpperDamp) == 0x148);
static_assert(NN_OFFSETOF(LocalShadowBlock, fadeOutStart) == 0x150);
static_assert(NN_OFFSETOF(LocalShadowBlock, aoScale) == 0x158);
static_assert(NN_OFFSETOF(LocalShadowBlock, directionView) == 0x160);
static_assert(NN_OFFSETOF(LocalShadowBlock, invTargetSize) == 0x170);

/// The frame words the box sources read besides the manager's (light_local_shadow_update's a3 and a5, and the scene
/// env's light-shadow config)
struct LocalShadowSourceFrame {
    s32 modeAtStart = 0;                      // the manager's mode read at the start (0 outside dungeons, U)
    f32 npcFadeStart = 0.0f;                  // NPCFadeStart
    f32 npcFadeEnd = 0.0f;                    // NPCFadeEnd
    f32 zDirEfficiencyInDungeon = 0.0f;       // ZDirEfficiencyInDungeon
    nn::util::Float3 focusPosition = {};      // x and z are read (the env's focus position)
    nn::util::MatrixRowMajor4x3f cameraView = {};   // the camera record's view matrix
};

/// The main camera's record the frustum bounds of light types kNoJitter / kCameraFrustum are taken from (the fields
/// read here; the frustum construction reads its matrices)
struct LocalShadowCameraRecord {
    u8 reserved000[0x1c8] = {};
    f32 nearZ = 0.0f;                         // +0x1c8
    u8 reserved1cc[4] = {};
    f32 fovy = 0.0f;                          // +0x1d0
    f32 aspect = 0.0f;                        // +0x1d4
};
static_assert(NN_OFFSETOF(LocalShadowCameraRecord, nearZ) == 0x1c8);
static_assert(NN_OFFSETOF(LocalShadowCameraRecord, fovy) == 0x1d0);
static_assert(NN_OFFSETOF(LocalShadowCameraRecord, aspect) == 0x1d4);

/// The world AABB of the camera's frustum with the given near, far, fovy and aspect (engine function, not ported).
void CalcCameraFrustumBounds(sead::BoundBox3f* pOut, const LocalShadowCameraRecord& camera, f32 nearZ, f32 farZ,
                             f32 fovy, f32 aspect);

/// One caster model's bounds as the box sources read them after the model's world-bounds update
struct CasterModelBounds {
    nn::util::Float3 sphereCenter = {};       // [model+0x60]+0x0
    f32 sphereRadius = 0.0f;                  // +0xc
    u16 shapeCount = 0;                       // 0: the AABB is all zero
    sead::BoundBox3f aabb = {};               // the model's AABB (+-FLT_MAX before the call)
};

/// The values the light camera compares with (the projection's global depth mode word)
struct LightCameraInput {
    sead::DepthMode globalDepthMode = sead::DepthMode::kMinusOneToOne;  // the global depth mode (0, 1, else)
};

// ---- the light's draw: the engine functions it calls (not ported) --------------------------------------------------

/// The light's map as the render target (pass_local_shadow_depth on the light's +0x100, mode 1: set and cleared)
void BeginLocalShadowMap(LocalShadowLight* pLight, agl::JobHolder* pHolder, s32 mode);
/// The map target's pop off the holder's target stack (the target's virtual function)
void PopLocalShadowMapTarget(LocalShadowDepthTarget* pTarget, agl::JobHolder* pHolder);
/// The map's texture handle into *pTextureHandle (unless another path publishes it: handleBusy)
void PublishLocalShadowMapHandle(LocalShadowLight* pLight);
/// The resolve's barrier, viewport, scissor, depth range and the mask target (the frame buffer's): returns the mask
/// target's size words
ResolveTargetSize BeginLocalShadowResolve(LocalShadowTargets* pTargets, agl::JobHolder* pHolder);
/// The blend / depth state (draw_state_blend, with the light's AO scale)
void SetLocalShadowBlendState(const ResolveBlendState& state, agl::JobHolder* pHolder, f32 aoScale);
/// The resolve program's bind, and its textures (the light's depth map with its compare sampler, the linear depth)
void BindLocalShadowResolveProgram(const LocalShadowResolveProgram* pProgram, agl::JobHolder* pHolder);
void BindLocalShadowResolveTextures(const LocalShadowResolveProgram* pProgram, LocalShadowLight* pLight,
                                    agl::JobHolder* pHolder);
/// The block's place in the constant ring (null when the ring has no buffer)
LocalShadowBlock* AllocLocalShadowBlock();
/// The block's, the camera's and the environment's uniform blocks bound and the unit cube drawn
void DrawLocalShadowResolve(const LocalShadowResolveProgram* pProgram, LocalShadowBlock* pBlock,
                            agl::JobHolder* pHolder);
/// The mask target's pop
void EndLocalShadowResolve(LocalShadowTargets* pTargets, agl::JobHolder* pHolder);

/// The resolve's blend state: false when the light writes neither output (aoType 0 and shadowAlpha <= 0)
bool MakeLocalShadowBlendState(ResolveBlendState* pState, const LocalShadowLight& light);
/// The resolve program's variation by the light's options (PCF_TYPE, GLASS_TRUTH_DISCARD, ENABLE_ROTATE_JITTERING,
/// ENABLE_OUTPUT_SHADOW, OUTPUT_AO_TYPE, ENABLE_PIXEL_DIST_FADEOUT): the sum of each option's value times its stride
/// (an option past the count takes option 0's); variation 0 for a sum <= 0, else variation sum (past the count: 1)
const LocalShadowResolveProgram* SelectLocalShadowResolveProgram(const LocalShadowManager& manager,
                                                                 const LocalShadowLight& light);
/// The block's values that are the light's own
void FillLocalShadowLightValues(LocalShadowBlock* pBlock, const LocalShadowLight& light);
/// The resolve block from the light, the main camera and the mask target's size
void FillLocalShadowBlock(LocalShadowBlock* pBlock, const LocalShadowLight& light, const LocalShadowMainCamera& camera,
                          const ResolveTargetSize& size);

// ---- the casters' lists ------------------------------------------------------------------------------------------
// model_mgr_shadow_lists_submit (cull_cpu_shapes inlines the same code as its region F): a model's shapes into its
// local shadow's light pass list and casters' list, and into the scene's shape and material lists.

/// The lights per pass list, by LocalShadowManager::lightsPerListIndex: a light's pass list is its index over this,
/// its view slot in the list the remainder
constexpr s32 kLocalShadowLightsPerList[] = {0xfa, 0x10, 0x5460, 0x11940};

/// The material pass flags the lists test (MaterialSetEntry::passFlags; CasterModel::passFlagsAny is their OR)
namespace ShadowListPassFlag {
constexpr u16 kSignUpdate = 1u << 0;          // (passFlagsAny) the model's sign value is updated first
constexpr u16 kLightCaster = 1u << 1;         // the shape casts into its light's pass list
constexpr s32 kDepthShadowCasterBit = 2;      // the shape casts into the casters' list
constexpr u16 kDepthShadowCaster = 1u << kDepthShadowCasterBit;
constexpr u16 kSceneShapeList = 1u << 3;      // (passFlagsAny) every shape goes into the scene's shape list
constexpr u16 kSceneMaterialList = 1u << 5;   // the shape goes into the scene's material list
}  // namespace ShadowListPassFlag

/// ModelShadowParams::flags (+0x88)
namespace ModelShadowFlag {
constexpr u32 kSignToLight = 1u << 16;     // the sign of signValue goes into the light's kPositiveSign / kNegativeSign
constexpr u32 kSecondShadow = 1u << 27;    // the model casts into the scene's second local shadow
constexpr u32 kOtherStaticBias = 1u << 28; // the second pair of the stored maps' bias
constexpr u32 kSkipCasters = 1u << 30;     // the model stays out of the casters' list
}  // namespace ModelShadowFlag

/// ModelShadowParams::castersB bit 0: the model goes into the casters' list of the second gate (AddCastersByModeC)
constexpr u32 kModelCastersByModeC = 1u << 0;

/// The model's shadow parameters ([[model+0x78]+0x18])
struct ModelShadowParams {
    struct Material {
        static constexpr u16 Flag_OtherBias = 1u << 7;

        u8 unk0[8] = {};
        u16 flags = 0;   // +0x8
        u16 unka = 0;
    };
    static_assert(sizeof(Material) == 0xc);

    u8 reserved00[0x10] = {};
    u32 materialCount = 0;                      // +0x10
    u8 reserved14[4] = {};
    const Material* pMaterials = nullptr;       // +0x18
    u8 reserved20[8] = {};
    s32 lightIndex = -1;            // +0x28: the light's slot (-1: none)
    f32 signValue = 0.0f;           // +0x2c: written by UpdateModelShadowSign
    u32 shapeListSubIndex = 0;      // +0x30: the sub-index of the model's records in the scene's shape list
    u8 reserved34[0x88 - 0x34] = {};
    u32 flags = 0;                  // +0x88: ModelShadowFlag
    u32 castersB = 0;               // +0x8c: kModelCastersByModeC
};
static_assert(NN_OFFSETOF(ModelShadowParams, lightIndex) == 0x28);
static_assert(NN_OFFSETOF(ModelShadowParams, signValue) == 0x2c);
static_assert(NN_OFFSETOF(ModelShadowParams, shapeListSubIndex) == 0x30);
static_assert(NN_OFFSETOF(ModelShadowParams, flags) == 0x88);
static_assert(NN_OFFSETOF(ModelShadowParams, castersB) == 0x8c);
static_assert(sizeof(ModelShadowParams) == 0x90);

/// The record pool the lists take their records from
struct RecordPool {
    u8 reserved00[8] = {};
    u32 capacity = 0;                      // +0x08: an index at or past it takes record 0 (compared unsigned)
    u8 reserved0c[4] = {};
    ShapeListRecord* pRecords = nullptr;   // +0x10
};
static_assert(NN_OFFSETOF(RecordPool, capacity) == 0x08);
static_assert(NN_OFFSETOF(RecordPool, pRecords) == 0x10);

/// The scene's shape list ([scene+0xc18]): every shape of a kSceneShapeList model (meaning U)
struct SceneShapeList {
    u8 reserved00[0x4c] = {};
    u32 recordsTaken = 0;                  // +0x4c (no limit but the pool's capacity)
    RecordPool* pRecordPool = nullptr;     // +0x50
    RenderQueue* pQueue = nullptr;        // +0x58
};
static_assert(NN_OFFSETOF(SceneShapeList, recordsTaken) == 0x4c);
static_assert(NN_OFFSETOF(SceneShapeList, pRecordPool) == 0x50);
static_assert(NN_OFFSETOF(SceneShapeList, pQueue) == 0x58);

/// The scene's material list ([scene+0xb08]): the kSceneMaterialList shapes (meaning U)
struct SceneMaterialList {
    u8 reserved00[8] = {};
    u32 recordsTaken = 0;                  // +0x08 (no limit but the pool's capacity)
    u8 reserved0c[4] = {};
    RecordPool* pRecordPool = nullptr;     // +0x10
    RenderQueue* pQueue = nullptr;        // +0x18
};
static_assert(NN_OFFSETOF(SceneMaterialList, recordsTaken) == 0x08);
static_assert(NN_OFFSETOF(SceneMaterialList, pRecordPool) == 0x10);
static_assert(NN_OFFSETOF(SceneMaterialList, pQueue) == 0x18);

/// The model as the lists read it (the cull's model: the fields its region F reads)
struct CasterModel {
    const ModelUnit* pShapes = nullptr;         // the shapes: h[model+0x24], the ids [model+0x30], the getter
    const MaterialSetEntry* pMaterials = nullptr;   // [[model+0x38]+0x08]: the pass flags by a shape's material
    u16 passFlagsAny = 0;                            // h[[model+0x38]+0x2a]: the OR of the materials' pass flags
    u8 lod = 0;                                      // b[[model+0x40]+0x64]: the light records' LOD nibble
    ModelShadowParams* pShadowParams = nullptr;      // [[model+0x78]+0x18]
};

/// The scene as the lists read it (the graphics scene's +0x1e8 object)
struct ShadowListsScene {
    SceneMaterialList* pMaterialList = nullptr;          // +0xb08
    void* pSignSource = nullptr;                         // +0xb90: UpdateModelShadowSign's object
    LocalShadowManager* pLocalShadow = nullptr;          // +0xba8
    SceneShapeList* pShapeList = nullptr;                // +0xc18
    LocalShadowManager* pSecondLocalShadow = nullptr;    // +0xcc0: with ModelShadowFlag::kSecondShadow
};

/// A model's shapes into the shadow lists (model_mgr_shadow_lists_submit): the sign value's update
/// (kSignUpdate, with a sign source); with the model's local shadow enabled, its light pass list (kLightCaster, unless
/// modeA or modeB has bit 0) and its casters' list (kDepthShadowCaster, unless kSkipCasters: AddCastersByModeA when
/// modeA's bit 0 or modeB is set, else AddCastersByModeC with kModelCastersByModeC unless modeC is 1 with modeD's
/// bit 0, or modeC is not 1); then the scene's shape list (kSceneShapeList) and material list. Returns 1 when a
/// list took the model.
u32 SubmitModelShadowLists(CasterModel& model, ShadowListsScene& scene);
/// model_scene_b08_shapes_add: each kSceneMaterialList shape takes a record (state with the model's LOD nibble) into
/// the list. Returns 1 when one went in.
u32 AddSceneMaterialShapes(SceneMaterialList& list, const CasterModel& model);

/// The model's sign value from the sign source (model_scene_b90_update; engine function, not ported)
void UpdateModelShadowSign(void* pSignSource, CasterModel& model);
/// The light's world box against the local shadow's occluder (cull_occluder_aabb_test; engine function, not ported):
/// bit 0 set when the box is visible
u32 TestOccluderBox(const Occluder& occluder, const sead::BoundBox3f& box);

// ---- layout checks -----------------------------------------------------------------------------------------------

struct LocalShadowLayoutAssert {
    static_assert(NN_OFFSETOF(LocalShadowLight, camera) == 0x108);
    static_assert(NN_OFFSETOF(LocalShadowLight, projection) == 0x198);
    static_assert(NN_OFFSETOF(LocalShadowLight, shadowMatrix) == 0x248);
    static_assert(NN_OFFSETOF(LocalShadowLight, cameraBox) == 0x288);
    static_assert(NN_OFFSETOF(LocalShadowLight, minDepth) == 0x2a0);
    static_assert(NN_OFFSETOF(LocalShadowLight, direction) == 0x2a4);
    static_assert(NN_OFFSETOF(LocalShadowLight, depthTarget) == 0x2b0);
    static_assert(NN_OFFSETOF(LocalShadowLight, mapTextureInfo) == 0x4e8);
    static_assert(NN_OFFSETOF(LocalShadowLight, mapTextureId) == 0x550);
    static_assert(NN_OFFSETOF(LocalShadowLight, handleBusy) == 0x5d4);
    static_assert(NN_OFFSETOF(LocalShadowLight, mapSamplerId) == 0x5da);
    static_assert(NN_OFFSETOF(LocalShadowLight, pTextureHandle) == 0x5e0);
    static_assert(NN_OFFSETOF(LocalShadowLight, state) == 0x5f0);
    static_assert(NN_OFFSETOF(LocalShadowLight, flags) == 0x5f8);
    static_assert(NN_OFFSETOF(LocalShadowLight, actorRotation) == 0x5fc);
    static_assert(NN_OFFSETOF(LocalShadowLight, boxMatrix) == 0x620);
    static_assert(NN_OFFSETOF(LocalShadowLight, casterBounds) == 0x650);
    static_assert(NN_OFFSETOF(LocalShadowLight, box) == 0x668);
    static_assert(NN_OFFSETOF(LocalShadowLight, boxWorld) == 0x680);
    static_assert(NN_OFFSETOF(LocalShadowLight, directionSet) == 0x698);
    static_assert(NN_OFFSETOF(LocalShadowLight, spherePosition) == 0x6a4);
    static_assert(NN_OFFSETOF(LocalShadowLight, aoUpperDamp) == 0x6b4);
    static_assert(NN_OFFSETOF(LocalShadowLight, boxPad) == 0x6c4);
    static_assert(NN_OFFSETOF(LocalShadowLight, pDrawMarks) == 0x6d0);
    static_assert(NN_OFFSETOF(LocalShadowLight, drawMarkCount) == 0x6d8);
    static_assert(NN_OFFSETOF(LocalShadowLight, ownBias) == 0x7b0);
    static_assert(NN_OFFSETOF(LocalShadowLight, length) == 0x7b8);
    static_assert(NN_OFFSETOF(LocalShadowLight, lengthInDungeon) == 0x7bc);
    static_assert(NN_OFFSETOF(LocalShadowLight, intensity) == 0x7c0);
    static_assert(NN_OFFSETOF(LocalShadowLight, distanceFade) == 0x7c8);
    static_assert(NN_OFFSETOF(LocalShadowLight, heightDampEnd) == 0x7cc);
    static_assert(NN_OFFSETOF(LocalShadowLight, heightDampStart) == 0x7d0);
    static_assert(NN_OFFSETOF(LocalShadowLight, type) == 0x7e8);
    static_assert(NN_OFFSETOF(LocalShadowLight, blendIntensity) == 0x7f8);
    static_assert(NN_OFFSETOF(LocalShadowLight, fadeOutStart) == 0x80c);
    static_assert(NN_OFFSETOF(LocalShadowLight, fadeOutEnd) == 0x810);
    static_assert(NN_OFFSETOF(LocalShadowLight, distanceFadeStart) == 0x82c);
    static_assert(NN_OFFSETOF(LocalShadowLight, distanceFadeEnd) == 0x830);
    static_assert(NN_OFFSETOF(LocalShadowLight, pcfType) == 0x844);
    static_assert(NN_OFFSETOF(LocalShadowLight, shadowPcfOffset) == 0x84c);
    static_assert(NN_OFFSETOF(LocalShadowLight, aoPcfOffset) == 0x850);
    static_assert(NN_OFFSETOF(LocalShadowLight, shadowAlpha) == 0x854);
    static_assert(NN_OFFSETOF(LocalShadowLight, aoScale) == 0x858);
    static_assert(NN_OFFSETOF(LocalShadowLight, glass) == 0x85c);
    static_assert(NN_OFFSETOF(LocalShadowLight, aoType) == 0x860);
    static_assert(sizeof(LocalShadowLight) == 0x870);

    static_assert(NN_OFFSETOF(LocalShadowManager, pResolvePrograms) == 0xa50);
    static_assert(NN_OFFSETOF(LocalShadowManager, mutex) == 0xa68);
    static_assert(NN_OFFSETOF(LocalShadowManager, slotCount) == 0xa88);
    static_assert(NN_OFFSETOF(LocalShadowManager, pSlots) == 0xa90);
    static_assert(NN_OFFSETOF(LocalShadowManager, activeLightCount) == 0xaa8);
    static_assert(NN_OFFSETOF(LocalShadowManager, ppActiveLights) == 0xab0);
    static_assert(NN_OFFSETOF(LocalShadowManager, dirOverrideEnabled) == 0xac4);
    static_assert(NN_OFFSETOF(LocalShadowManager, overrideDirection) == 0xac8);
    static_assert(NN_OFFSETOF(LocalShadowManager, windOn) == 0xad4);
    static_assert(NN_OFFSETOF(LocalShadowManager, windBias) == 0xad8);
    static_assert(NN_OFFSETOF(LocalShadowManager, windIntensityPath) == 0xae0);
    static_assert(NN_OFFSETOF(LocalShadowManager, downwardLight) == 0xae1);
    static_assert(NN_OFFSETOF(LocalShadowManager, directionBlendUp) == 0xae4);
    static_assert(NN_OFFSETOF(LocalShadowManager, fadeRangeOverride) == 0xae8);
    static_assert(NN_OFFSETOF(LocalShadowManager, overrideFadeStart) == 0xaec);
    static_assert(NN_OFFSETOF(LocalShadowManager, overrideFadeEnd) == 0xaf0);
    static_assert(NN_OFFSETOF(LocalShadowManager, pCullCamera) == 0xb00);
    static_assert(NN_OFFSETOF(LocalShadowManager, pOccluder) == 0xb08);
    static_assert(NN_OFFSETOF(LocalShadowManager, passListCount) == 0xb10);
    static_assert(NN_OFFSETOF(LocalShadowManager, pPassList) == 0xb18);
    static_assert(NN_OFFSETOF(LocalShadowManager, pCasterQueue) == 0xb28);
    static_assert(NN_OFFSETOF(LocalShadowManager, casterModelCount) == 0xb30);
    static_assert(NN_OFFSETOF(LocalShadowManager, casterModelCapacity) == 0xb34);
    static_assert(NN_OFFSETOF(LocalShadowManager, ppCasterModels) == 0xb38);
    static_assert(NN_OFFSETOF(LocalShadowManager, pRecordPool) == 0xb40);
    static_assert(NN_OFFSETOF(LocalShadowManager, recordsTaken) == 0xb48);
    static_assert(NN_OFFSETOF(LocalShadowManager, defaultBias) == 0xb4c);
    static_assert(NN_OFFSETOF(LocalShadowManager, unkB88) == 0xb88);
    static_assert(NN_OFFSETOF(LocalShadowManager, unkBa4) == 0xba4);
    static_assert(NN_OFFSETOF(LocalShadowManager, unkBa8) == 0xba8);
    static_assert(NN_OFFSETOF(LocalShadowManager, unkBac) == 0xbac);
    static_assert(NN_OFFSETOF(LocalShadowManager, windMode) == 0xbc8);
    static_assert(NN_OFFSETOF(LocalShadowManager, modeA) == 0xbfc);
    static_assert(NN_OFFSETOF(LocalShadowManager, modeD) == 0xbff);
    static_assert(NN_OFFSETOF(LocalShadowManager, unkC00) == 0xc00);
    static_assert(NN_OFFSETOF(LocalShadowManager, unkC04) == 0xc04);
    static_assert(NN_OFFSETOF(LocalShadowManager, mode) == 0xc08);
    static_assert(NN_OFFSETOF(LocalShadowManager, flags) == 0xc0c);
    static_assert(NN_OFFSETOF(LocalShadowManager, pSceneEnv) == 0xc18);
    static_assert(NN_OFFSETOF(LocalShadowManager, staticShadowEnd) == 0xc20);
    static_assert(NN_OFFSETOF(LocalShadowManager, unkC24) == 0xc24);
    static_assert(NN_OFFSETOF(LocalShadowManager, unkC2c) == 0xc2c);
    static_assert(NN_OFFSETOF(LocalShadowManager, intensityBlend) == 0xc34);
    static_assert(NN_OFFSETOF(LocalShadowManager, casterLightCount) == 0xc40);
    static_assert(NN_OFFSETOF(LocalShadowManager, casterLightCapacity) == 0xc44);
    static_assert(NN_OFFSETOF(LocalShadowManager, ppCasterLights) == 0xc48);
    static_assert(NN_OFFSETOF(LocalShadowManager, pSunState) == 0xc50);
    static_assert(NN_OFFSETOF(LocalShadowManager, lightsPerListIndex) == 0xc60);
    static_assert(NN_OFFSETOF(LocalShadowLight, visibilityBlock) == 0x720);
    static_assert(NN_OFFSETOF(LocalShadowLight, visibility) == 0x7ec);
    static_assert(NN_OFFSETOF(LocalShadowManager, smallDepthMap) == 0x500);
    static_assert(NN_OFFSETOF(LocalShadowManager, depthMemory) == 0x9f8);
    static_assert(NN_OFFSETOF(LocalShadowManager, pCasterView) == 0xb20);
    static_assert(NN_OFFSETOF(LocalShadowManager, sceneBiasX) == 0xb5c);
    static_assert(NN_OFFSETOF(LocalShadowManager, blockCopy) == 0xbc4);
    static_assert(NN_OFFSETOF(LocalShadowManager, isSunOn) == 0xc3c);
    static_assert(NN_OFFSETOF(LocalShadowManager, tree) == 0xc68);
    static_assert(sizeof(LocalShadowManager) == 0xc88);
};

/// The casters key's draw delegate as the game makes it: its object at +0x08, and a call of DrawBiasPerShape built into
/// its function (shadow_bias_call)
struct ShadowBiasCall {
    const void* pVirtuals = nullptr;
    LocalShadowManager* pShadows = nullptr;   // +0x08

    GUEST_REPLACE(shadow_bias_call) void Invoke(const PassShapeDraw& draw) const;
};
static_assert(NN_OFFSETOF(ShadowBiasCall, pShadows) == 0x08);

}  // namespace gsys
