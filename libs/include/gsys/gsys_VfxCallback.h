#pragma once

#include "engine/engine_Boundary.h"
#include "nn/util/util_EnumFlags.h"
#include "game/game_ProcLink.h"
#include "gsys/gsys_VfxBlurPrimitive.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_Occluder.h"
#include "gsys/gsys_PointerRing.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_State.h"
#include "nn/types.h"
#include "nn/util/util_MathTypes.h"
#include "nn/vfx/vfx_Renderer.h"
#include "nn/vfx/vfx_System.h"
#include "sead/sead_Frustum.h"

namespace agl {
class UniformBlock;
}

namespace gsys {

struct EnvCameraRecord;
struct EnvView;
struct RmViewShadowWords;
struct VfxManager;
struct VfxViewBlock;

__attribute__((weak)) extern const VfxManager* const s_pVfxManager;

inline constexpr u64 VfxBlendStateOffsets[5] = {0xef18u, 0xef40u, 0u, 0u, 0xef68u};
inline constexpr u64 VfxBlendPassMask = 0x80c00108ull;
inline constexpr u64 VfxBlendPassGrouped = 1ull << 5;

struct VfxCullPlanes {
    u8 reserved00[0x490] = {};    // +0x000
    s32 count = 0;                // +0x490
    f32 planes[24][4] = {};       // +0x494
    u8 reserved614[0x628 - 0x614] = {};
};
static_assert(NN_OFFSETOF(VfxCullPlanes, count) == 0x490);
static_assert(NN_OFFSETOF(VfxCullPlanes, planes) == 0x494);
static_assert(sizeof(VfxCullPlanes) == 0x628);

struct VfxCullRecord {
    u8 reserved00[0x388] = {};    // +0x000
    u32 subCount = 0;             // +0x388
    u8 pad38c[4] = {};            // +0x38c
    const VfxCullPlanes* pSubs = nullptr;  // +0x390
    u8 reserved398[0x15d0 - 0x398] = {};
};
static_assert(NN_OFFSETOF(VfxCullRecord, subCount) == 0x388);
static_assert(NN_OFFSETOF(VfxCullRecord, pSubs) == 0x390);
static_assert(sizeof(VfxCullRecord) == 0x15d0);

struct VfxCullScene {
    u8 reserved00[0xd58] = {};    // +0x000
    u32 recordCount = 0;          // +0xd58
    u8 padD5c[4] = {};            // +0xd5c
    const VfxCullRecord* pRecords = nullptr;  // +0xd60
};
static_assert(NN_OFFSETOF(VfxCullScene, recordCount) == 0xd58);
static_assert(NN_OFFSETOF(VfxCullScene, pRecords) == 0xd60);

struct VfxCullCamera {
    u8 reserved00[0x08] = {};        // +0x000
    f32 planes[4][4] = {};           // +0x008
    u8 reserved48[0x108 - 0x48] = {};// +0x048
    f32 view[4][4] = {};             // +0x108
    u8 reserved148[0x1c8 - 0x148] = {};  // +0x148
    f32 nearZ = 0.0f;                // +0x1c8
    f32 farZ = 0.0f;                 // +0x1cc
    f32 value90 = 0.0f;              // +0x1d0 (nn::vfx::CameraBlock::value90)
    f32 value8c = 0.0f;              // +0x1d4 (CameraBlock::value8c)
    u8 reserved1d8[4] = {};          // +0x1d8
    f32 value94 = 0.0f;              // +0x1dc (CameraBlock::value94)
    u8 reserved1e0[8] = {};          // +0x1e0
    f32 value98 = 0.0f;              // +0x1e8 (CameraBlock::value98)
    f32 value9c = 0.0f;              // +0x1ec (CameraBlock::value9c)
};
static_assert(NN_OFFSETOF(VfxCullCamera, planes) == 0x008);
static_assert(NN_OFFSETOF(VfxCullCamera, view) == 0x108);
static_assert(NN_OFFSETOF(VfxCullCamera, nearZ) == 0x1c8);
static_assert(NN_OFFSETOF(VfxCullCamera, farZ) == 0x1cc);
static_assert(NN_OFFSETOF(VfxCullCamera, value94) == 0x1dc);
static_assert(NN_OFFSETOF(VfxCullCamera, value9c) == 0x1ec);

using VfxCullView = RmViewRecord;

using VfxGroupSet = RmViewShadowHolder;

struct VfxEmitterTranslation {
    u8 reserved00[0x558] = {};   // +0x000
    const f32* pBase = nullptr;  // +0x558
    const f32* pDir = nullptr;   // +0x560
    f32 scale[3] = {};           // +0x568
    u8 pad574[4] = {};           // +0x574
};
static_assert(NN_OFFSETOF(VfxEmitterTranslation, pBase) == 0x558);
static_assert(NN_OFFSETOF(VfxEmitterTranslation, pDir) == 0x560);
static_assert(NN_OFFSETOF(VfxEmitterTranslation, scale) == 0x568);

struct VfxDofSwitchRecord {
    u8 enabled = 0;
    u8 reserved01[3] = {};
    u32 reserved04 = 0;
    f32 nearDistance = 0.0f;
};
static_assert(sizeof(VfxDofSwitchRecord) == 12);

/// A name pair the game lists (0x138)
struct VfxNameFilterRecord {
    u8 isUsed = 0;
    u8 reserved01[7] = {};
    char* pName = nullptr;          // +0x08
    u32 nameSize = 0;               // +0x10: with its 0
    u8 reserved14[0x58 - 0x14] = {};
    char* pSecondName = nullptr;    // +0x58
    u32 secondNameSize = 0;         // +0x60
    u8 reserved64[0x138 - 0x64] = {};
};
static_assert(NN_OFFSETOF(VfxNameFilterRecord, pSecondName) == 0x58);
static_assert(sizeof(VfxNameFilterRecord) == 0x138);

/// The actors whose sets are hidden, by their two names (VfxGsysState +0xdaa0)
struct VfxNameFilter {
    s32 nameCount = 0;              // +0x00: > 0: there are names
    s32 unk04 = 0;                  // +0x04
    nn::os::MutexType mutex{};      // +0x08
    u8 reserved28[0x20] = {};
    u32 recordCount = 0;            // +0x48
    u8 reserved4c[4] = {};
    VfxNameFilterRecord* pRecords = nullptr;   // +0x50

    /// f_82bed6d0: a used record of both names (its names' last bytes are made 0 first)
    bool Contains(const char* pName, const char* pSecondName);
};
static_assert(NN_OFFSETOF(VfxNameFilter, recordCount) == 0x48);
static_assert(sizeof(VfxNameFilter) == 0x58);

/// A scene effect model's flags
enum class VfxSceneModelFlag : u16 {
    Moved = 1u << 0,     // a particle moved it this frame
    Written = 1u << 1,   // its matrix was written straight into it (not queued)
};
NN_UTIL_ENUM_FLAGS(VfxSceneModelFlag)

/// One of the scene's effect models (the scene's model pool hands them out, f_836d4de0): what gsys' model renderer moves
struct VfxSceneModel {
    u8 reserved00[0x48] = {};
    f32 matrix[3][4] = {};          // +0x48: rows, the translation in the last column
    nn::util::Float3 scale{};       // +0x78
    u8 reserved84[0x1a] = {};
    VfxSceneModelFlag flags = {};   // +0x9e
};
static_assert(NN_OFFSETOF(VfxSceneModel, matrix) == 0x48);
static_assert(NN_OFFSETOF(VfxSceneModel, scale) == 0x78);
static_assert(NN_OFFSETOF(VfxSceneModel, flags) == 0x9e);

/// The effect models' matrices of the frame (VfxGsysState +0xdb98): up to 64, each with its model
struct VfxModelMatrixQueue {
    static constexpr u32 Capacity = 64;

    struct Entry {
        VfxSceneModel* pModel = nullptr;   // +0x00
        f32 matrix[3][4] = {};             // +0x08
        nn::util::Float3 scale{};          // +0x38
    };
    static_assert(sizeof(Entry) == 0x48);

    u8 reserved00[8] = {};
    Entry entries[Capacity];   // +0x08
    u32 count = 0;             // +0x1208: counts on past the capacity, then kept at it

    /// f_82beda40: false when full (the caller then writes the model itself)
    bool Push(VfxSceneModel* pModel, const f32 (&matrix)[3][4], const nn::util::Float3& scale) {
        const u32 index = count++;
        if (index >= Capacity) {
            count = Capacity;
            return false;
        }
        Entry& entry = entries[index];
        entry.pModel = pModel;
        for (s32 i = 0; i < 3; ++i) {
            for (s32 j = 0; j < 4; ++j) entry.matrix[i][j] = matrix[i][j];
        }
        entry.scale = scale;
        return true;
    }
};
static_assert(NN_OFFSETOF(VfxModelMatrixQueue, count) == 0x1208);
static_assert(sizeof(VfxModelMatrixQueue) == 0x1210);

struct VfxGsysState {
    /// flags: an event plays (the event manager's +0x68 is set; the vfx step writes it each frame). The effects that
    /// stop or cull with the state do then, the name filter hides, and the fluid's grid may move with the camera
    static constexpr u32 EventPlaysBit = 9;
    static constexpr u32 Flag_EventPlays = 1u << EventPlaysBit;
    static constexpr u32 NoFocus = 0x7fc00000;    // focusBits when there is none

    u8 reserved000[0x2f8] = {};
    u8 areLightsOn = 0;                      // +0x2f8: 1: the effects' lights are updated and released (f_82bea690)
    u8 reserved2f9[3] = {};
    u32 flags = 0;                           // +0x2fc
    u8 cullFlags = 0;                        // +0x300
    u8 reserved301[0x0b] = {};
    u32 dofRecordIndex = 0;                  // +0x30c
    nn::util::Float3 previousCameraPosition{};                // +0x310
    nn::util::MatrixRowMajor4x4f previousViewProjection{};    // +0x31c
    nn::util::MatrixRowMajor4x4f translatedViewProjection{};  // +0x35c
    u8 reserved39c[0xc] = {};
    nn::util::Float3 centre{};               // +0x3a8
    u8 reserved3b4[0x24] = {};
    nn::util::Float3 velocity{};             // +0x3d8
    nn::util::Float3 unk3e4{};               // +0x3e4
    f32 cameraEye[3] = {};                   // +0x3f0
    f32 cameraLook[3] = {};                  // +0x3fc
    u8 reserved408[0x48] = {};
    u32 focusBits = NoFocus;                 // +0x450: the focus's x
    f32 focusY = 0.0f;                       // +0x454
    u8 reserved458[0x14] = {};
    f32 windSpeed = 0.0f;                    // +0x46c
    f32 unk470 = 0.0f;                       // +0x470
    u8 reserved474[4] = {};
    nn::util::Float3 windDirection{};        // +0x478: the wind (the fog and the fluids move along it)
    u8 reserved484[0x60] = {};
    f32 unk4e4 = 0.0f;                       // +0x4e4
    u8 reserved4e8[0x868 - 0x4e8] = {};
    VfxBlurPrimitivePool blurPrimitives;     // +0x868: the blur trails' meshes
    VfxNameFilter nameFilter;                // +0xdaa0: the names of the actors whose sets are hidden
    u8 reservedDaf8[0xdb98 - 0xdaf8] = {};
    VfxModelMatrixQueue modelMatrices;       // +0xdb98: gsys' model renderer's (f_82be9d40)
    u8 reservedEda8[0xeea0 - 0xeda8] = {};
    u32 isDungeonMode = 0;                   // +0xeea0: 1: the rendering mode is Dungeon or 6 (method 14 writes the third channel)
    nn::util::MatrixRowMajor4x4f unkEea4{};  // +0xeea4
    u8 isBlurDisabled = 0;                   // +0xeee4: 1: the blur modules turn themselves off
    u8 reservedEee5[0xeef0 - 0xeee5] = {};
    u32 noSetCull = 0;                       // +0xeef0: 1: no set is culled
    u8 reservedEef4[4] = {};
    nn::gfx::DepthStencilState opaqueDepthState{};       // +0xeef8
    u8 reservedEf14[4] = {};
    nn::gfx::BlendState fogBlendStates[3]{};             // +0xef18
    u8 reservedEf90[0xf018 - 0xef90] = {};
    nn::util::Float4 cullPlanes[4]{};        // +0xf018: {normal, distance}, in view space
    u8 reservedF058[0xf118 - 0xf058] = {};
    nn::util::Float4 cullView[4]{};          // +0xf118: the view matrix's columns
    u8 reservedF158[0xf1d8 - 0xf158] = {};
    f32 cullNear = 0.0f;                     // +0xf1d8
    f32 cullFar = 0.0f;                      // +0xf1dc
    u8 reservedF1e0[0xf2c0 - 0xf1e0] = {};
    u32 viewBlockCount = 0;                  // +0xf2c0
    u8 reservedF2c4[4] = {};
    agl::UniformBlock* pViewBlocks = nullptr;            // +0xf2c8: VfxViewBlock, one for each view
    VfxDofSwitchRecord dofRecords[2] = {};   // +0xf2d0
    PointerRing<const nn::util::Float4> points;          // +0xf2e8: the points posted since the last update

    /// f_8048fee0: fills a view's block
    GUEST_REPLACE(blocks_effects_view) void UpdateViewBlock(u32 viewIndex, const RmViewShadowWords* pLightSet, const EnvView& view);

private:
    void UpdateMatrixHistory(VfxViewBlock& block, const EnvCameraRecord& camera, f32 frameStep);
};
static_assert(NN_OFFSETOF(VfxGsysState, cullFlags) == 0x300);
static_assert(NN_OFFSETOF(VfxGsysState, dofRecordIndex) == 0x30c);
static_assert(NN_OFFSETOF(VfxGsysState, cameraEye) == 0x3f0);
static_assert(NN_OFFSETOF(VfxGsysState, cameraLook) == 0x3fc);
static_assert(NN_OFFSETOF(VfxGsysState, translatedViewProjection) == 0x35c);
static_assert(NN_OFFSETOF(VfxGsysState, velocity) == 0x3d8);
static_assert(NN_OFFSETOF(VfxGsysState, windDirection) == 0x478);
static_assert(NN_OFFSETOF(VfxGsysState, unkEea4) == 0xeea4);
static_assert(NN_OFFSETOF(VfxGsysState, isBlurDisabled) == 0xeee4);
static_assert(NN_OFFSETOF(VfxGsysState, nameFilter) == 0xdaa0);
static_assert(NN_OFFSETOF(VfxGsysState, noSetCull) == 0xeef0);
static_assert(NN_OFFSETOF(VfxGsysState, modelMatrices) == 0xdb98);
static_assert(NN_OFFSETOF(VfxGsysState, cullPlanes) == 0xf018);
static_assert(NN_OFFSETOF(VfxGsysState, cullView) == 0xf118);
static_assert(NN_OFFSETOF(VfxGsysState, cullNear) == 0xf1d8);
static_assert(NN_OFFSETOF(VfxGsysState, blurPrimitives) == 0x868);
static_assert(NN_OFFSETOF(VfxGsysState, blurPrimitives) + NN_OFFSETOF(VfxBlurPrimitivePool, counts) == 0xda68);
static_assert(NN_OFFSETOF(VfxGsysState, opaqueDepthState) == 0xeef8);
static_assert(NN_OFFSETOF(VfxGsysState, fogBlendStates) == 0xef18);
static_assert(NN_OFFSETOF(VfxGsysState, pViewBlocks) == 0xf2c8);
static_assert(NN_OFFSETOF(VfxGsysState, dofRecords) == 0xf2d0);
static_assert(NN_OFFSETOF(VfxGsysState, points) == 0xf2e8);

struct VfxGsysDefaults {
    u8 reserved000[0x120] = {};
    sead::Heap* pBlurHeap = nullptr;         // +0x120: the heap of the blur modules' meshes (an ExpHeap, "NnVfxDataHeap")
    u8 reserved128[0x13c - 0x128] = {};
    f32 defaultCullRadius = 0.0f;            // +0x13c
    void* pEffectModelResources = nullptr;   // +0x140: the effect models' resources (gsys' model renderer asks for its)
};
static_assert(NN_OFFSETOF(VfxGsysDefaults, pBlurHeap) == 0x120);
static_assert(NN_OFFSETOF(VfxGsysDefaults, defaultCullRadius) == 0x13c);
static_assert(NN_OFFSETOF(VfxGsysDefaults, pEffectModelResources) == 0x140);

__attribute__((weak)) extern const VfxGsysDefaults* const s_pVfxGsysDefaults;

void ApplyVfxBlendOverride(nn::vfx::Renderer* pRenderer,
                           u64 passBit,
                           const nn::vfx::CallbackDrawArgs& args,
                           nn::gfx::CommandBuffer* pCmd,
                           const nn::gfx::BlendState* const blendStates[5]);

bool CullVfxEmitterSet(const nn::vfx::EmitterSet* pEmitterSet,
                       const nn::vfx::EmitterSetInfo* pInfo,
                       const GridOccluder* pOccluder = nullptr);

bool CheckVfxRendererDraw(const nn::vfx::Renderer* pRenderer, const nn::vfx::RenderInfo& info, u32 resourceType);

void SwitchVfxRendererPass(const nn::vfx::Renderer* pRenderer,
                           nn::vfx::RenderInfo& info,
                           f32 afterDofAutoSwitchDist = 3.0f);

/// What the game's one callback object does in a draw
bool CheckVfxEmitterSet(const nn::vfx::EmitterSet& emitterSet, const nn::vfx::EmitterSetInfo& info);
void PrepareVfxRenderer(nn::vfx::Renderer& renderer, nn::vfx::RenderInfo& info);
bool CheckVfxRenderer(const nn::vfx::Renderer& renderer, const nn::vfx::RenderInfo& info);
/// After the renderer's own binds
void BindVfxRenderer(const nn::vfx::Renderer& renderer, nn::vfx::RenderInfo& info, const nn::gfx::CommandBuffer& command);
void BindVfxPass(nn::vfx::Renderer& renderer, u64 passBit, const nn::vfx::CallbackDrawArgs& args);

/// What gsys keeps for an effect set (EmitterSet +0x380): its owner, shared by the owner's sets
/// The game's effect description (VfxSetUserDataOwner::pInfo +0x28 -> +0xd0)
struct VfxOwnerEffect {
    u8 reserved00[0x18] = {};
    f32 unk18 = 0.0f;   // +0x18
    f32 unk1c = 0.0f;   // +0x1c
    u32 flags = 0;      // +0x20
};
static_assert(NN_OFFSETOF(VfxOwnerEffect, flags) == 0x20);

struct VfxOwnerNameSource {
    u8 reserved00[0x10] = {};
    const char* pName = nullptr;   // +0x10
};

struct VfxOwnerResource {
    u8 reserved00[0x1b] = {};
    u8 flags1b = 0;                                    // +0x1b
    u8 reserved1c[0x58 - 0x1c] = {};
    const VfxOwnerNameSource* pNameSource = nullptr;   // +0x58
    u8 reserved60[0xd0 - 0x60] = {};
    const VfxOwnerEffect* pEffect = nullptr;           // +0xd0
};
static_assert(NN_OFFSETOF(VfxOwnerResource, pNameSource) == 0x58);
static_assert(NN_OFFSETOF(VfxOwnerResource, pEffect) == 0xd0);

/// What the game says of the sets of an owner (VfxSetUserDataOwner +0x38)
struct VfxOwnerInfo {
    u8 reserved00[0x08] = {};
    u32 flags = 0;                               // +0x08
    u8 reserved0c[0x14] = {};
    u32 unk20 = 0;                               // +0x20
    u8 reserved24[4] = {};
    const VfxOwnerResource* pResource = nullptr;    // +0x28
    const char* const* ppName = nullptr;            // +0x30
};
static_assert(NN_OFFSETOF(VfxOwnerInfo, pResource) == 0x28);

struct VfxSetUserDataOwner {
    u8 reserved00[0x08] = {};
    game::ProcLink link;      // +0x08: the actor the sets are for
    u8 reserved20[0x08] = {};
    f32 scale = 1.0f;         // +0x28
    s32 animationId = 0;      // +0x2c: whose animation tracks the blur follows
    u8 reserved30[0x08] = {};
    const VfxOwnerInfo* pInfo = nullptr;   // +0x38
    u8 reserved40[0x0c] = {};
    s32 referenceCount = 0;   // +0x4c: of the sets that keep it
    u8 flags50 = 0;           // +0x50
};
static_assert(NN_OFFSETOF(VfxSetUserDataOwner, link) == 0x08);
static_assert(NN_OFFSETOF(VfxSetUserDataOwner, scale) == 0x28);
static_assert(NN_OFFSETOF(VfxSetUserDataOwner, pInfo) == 0x38);
static_assert(NN_OFFSETOF(VfxSetUserDataOwner, referenceCount) == 0x4c);
static_assert(NN_OFFSETOF(VfxSetUserDataOwner, flags50) == 0x50);

/// VfxSetUserData's flags: what the game asks of the set, and why the set's state callback (f_80040cd0) hid it this frame
enum class VfxSetUserDataFlag : u32 {
    FinishWithState = 1u << 0,       // finished while the state's flags have bit 11
    StopWithState = 1u << 1,         // stopped while the state's flags have bit 9
    HideWithFilter = 1u << 2,        // hidden while the name filter's unk04 is at least 1
    FaceDirection = 1u << 4,         // at time 0 the set faces direction (FaceDirection)
    CullWithState = 1u << 5,         // culled while the state's flags have bit 9
    KeepFromEffectHide = 1u << 6,    // the effect's own hiding does not apply
    HiddenByName = 1u << 8,          // this frame: the name filter lists the set
    HiddenByFilter = 1u << 9,        // this frame: HideWithFilter applied
    HiddenByEffect = 1u << 10,       // this frame: by the owner's info or its effect
    HiddenByEffectFlag = 1u << 11,   // by the effect's bit 5 (not cleared each frame)
    HiddenByResource = 1u << 12,     // this frame: by the resource's flags1b bit 0
    Culled = 1u << 13,               // this frame: outside the view and not moved
    NoOccluderCull = 1u << 14,       // the view cull's sphere test is skipped
    LightAlpha = 1u << 23,           // lightAlpha replaces the set's alpha (f_82bea690)
    NoStopWithoutOwner = 1u << 25,   // without an owner's info: neither stop nor finish
    CopiedEffectBit8 = 1u << 26,     // set at time 0 when the effect's flags have bit 8
    FinishWithoutOwner = 1u << 28,   // without an owner's info: finish rather than stop
};
NN_UTIL_ENUM_FLAGS(VfxSetUserDataFlag)

/// The game's data of a set (EmitterSet::GetUserData)
struct VfxSetUserData {

    VfxSetUserDataOwner* pOwner = nullptr;   // +0x00
    VfxSetUserDataFlag flags{};              // +0x08
    f32 facingHeight = 0.0f;                 // +0x0c: the translation's y of the matrix that faces direction
    nn::util::Float3 direction{};            // +0x10: where that matrix's Y axis points
    nn::util::Float4 eLinkParams[2]{};       // +0x1c: the actor's ELink parameters (f_82be7160)
    u8 reserved3c[0x40 - 0x3c] = {};
    f32 lightAlpha = 0.0f;                   // +0x40: with VfxSetUserDataFlag::LightAlpha, the lights' alpha instead of the set's
    u8 reserved44[0x50 - 0x44] = {};
    nn::util::Float3 velocity{};             // +0x50
    f32 exponent = 0.0f;                     // +0x5c: of the time in the motion; 0: none
    f32 startTime = 0.0f;                    // +0x60
    nn::util::Float3 basePosition{};         // +0x64
    u8 reserved70[0x7c - 0x70] = {};
    nn::util::Float3 lastCulledPosition{};   // +0x7c
};
static_assert(NN_OFFSETOF(VfxSetUserData, direction) == 0x10);
static_assert(NN_OFFSETOF(VfxSetUserData, eLinkParams) == 0x1c);
static_assert(NN_OFFSETOF(VfxSetUserData, velocity) == 0x50);
static_assert(NN_OFFSETOF(VfxSetUserData, basePosition) == 0x64);
static_assert(NN_OFFSETOF(VfxSetUserData, lastCulledPosition) == 0x7c);

/// gsys' callback object (vtable g_84b3ffb8, 0x3a8 bytes, at the effect manager's +0x353f0). The game makes it, with
/// its two buffers, and registers it (f_8087a760); the host takes it over there, keeping what the game made
class VfxSystemCallback final : public nn::vfx::CallbackObject {
public:
    VfxSystemCallback() {}   // leaves the game's buffers as they are

    s32 GetPriority() const override { return 1000; }   // f_82bf0f30

    void OnEmitterSetDestroy(nn::vfx::EmitterSet* pSet, const nn::vfx::EmitterSetDestroyInfo& info) override;
    bool OnRendererCreate(nn::vfx::Renderer* pRenderer, nn::vfx::RendererResource* pResource,
                          nn::vfx::RendererCreateInfo& info) override;
    bool OnRendererStart(nn::vfx::Renderer* pRenderer, nn::vfx::RendererResource* pResource,
                         nn::vfx::RendererStartInfo& info) override;
    nn::vfx::EmitterState OnEmitterSetState(f32 step, nn::vfx::EmitterSet* pSet,
                                            nn::vfx::StateCallbackInfo& info) override;
    nn::vfx::EmitterState OnEmitterState(f32, nn::vfx::Emitter*, nn::vfx::StateCallbackInfo&) override {
        return nn::vfx::EmitterState(0);   // f_82bf1010
    }
    bool CheckEmitterSetDraw(nn::vfx::EmitterSet* pSet, nn::vfx::EmitterSetInfo& info) override;
    void OnRendererPrepare(nn::vfx::Renderer* pRenderer, nn::vfx::RenderInfo& info) override;
    bool CheckRendererDraw(nn::vfx::Renderer* pRenderer, nn::vfx::RenderInfo& info) override;
    void OnProgramBind(nn::gfx::CommandBuffer*, nn::vfx::Renderer*, void*, nn::vfx::RenderInfo&) override {}
    void OnProgramBindArgs(nn::gfx::CommandBuffer*, nn::vfx::Renderer*, void*, nn::vfx::CallbackDrawArgs&) override {}
    GUEST_REPLACE(vfx_gsys_renderer_bind) void OnRendererBind(nn::gfx::CommandBuffer* pCmd, nn::vfx::Renderer* pRenderer,
                                                              nn::vfx::RenderInfo& info) override;
    void OnRendererBindArgs(nn::gfx::CommandBuffer*, nn::vfx::Renderer*, s32, u64, nn::vfx::CallbackDrawArgs&) override {}
    void OnPassBind(nn::gfx::CommandBuffer* pCmd, nn::vfx::Renderer* pRenderer, s32 drawPass, u64 passBit,
                    nn::vfx::CallbackDrawArgs& args) override;
    void OnEmitterSetDrawBegin(nn::gfx::CommandBuffer*, nn::vfx::EmitterSet*, nn::vfx::EmitterSetInfo&) override {}
    void OnEmitterSetDrawEnd(nn::gfx::CommandBuffer*, nn::vfx::EmitterSet*, nn::vfx::EmitterSetInfo&) override {}
    void OnEmitterDrawBegin(nn::gfx::CommandBuffer*, nn::vfx::Emitter*, nn::vfx::EmitterInfo&) override {}   // f_82bf16b0
    void OnEmitterDrawEnd(nn::gfx::CommandBuffer*, nn::vfx::Emitter*, nn::vfx::EmitterInfo&) override {}     // f_82bf16c0

    bool UsesPassBind() const override { return true; }
    bool UsesEmitterSetDestroy() const override { return true; }
    bool UsesRendererCreate() const override { return true; }
    bool UsesRendererStart() const override { return true; }
    bool UsesEmitterSetState() const override { return true; }
    bool UsesEmitterState() const override { return true; }
    bool UsesEmitterSetDrawCheck() const override { return true; }
    bool UsesRendererPrepare() const override { return true; }
    bool UsesRendererDrawCheck() const override { return true; }
    bool UsesProgramBind() const override { return true; }
    bool UsesRendererBind() const override { return true; }
    bool UsesEmitterSetDrawBegin() const override { return true; }
    bool UsesEmitterSetDrawEnd() const override { return true; }
    bool UsesEmitterDrawBegin() const override { return true; }
    bool UsesEmitterDrawEnd() const override { return true; }

private:
    u8 m_Buffers[2][0x1d0];   // +0x08, +0x1d8: the game's (f_8087b710), finished by its destructor (f_82bf0b10)
};
static_assert(sizeof(VfxSystemCallback) == 0x3a8);

}  // namespace gsys
