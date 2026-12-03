#pragma once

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
struct EnvUpdateGlobals;
struct EnvView;
struct RmViewShadowWords;
struct VfxViewBlock;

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

struct VfxCullView {
    u8 reserved000[0x608] = {};
    GridOccluder occluder;        // +0x608
};
static_assert(NN_OFFSETOF(VfxCullView, occluder) == 0x608);

struct VfxGroupSet {
    const VfxCullScene* pCullScene = nullptr;  // +0x00
    const VfxCullView* pCullView = nullptr;    // +0x08
    u8 reserved10[0x68] = {};                  // +0x10
    s32 groups[32] = {};                       // +0x78
    s32 count = 0;                             // +0xf8
    u8 padFc[4] = {};                          // +0xfc
    const u32* pViewNumber = nullptr;          // +0x100: which of the view's cameras a pass takes
};
static_assert(NN_OFFSETOF(VfxGroupSet, pCullView) == 0x08);
static_assert(NN_OFFSETOF(VfxGroupSet, groups) == 0x78);
static_assert(NN_OFFSETOF(VfxGroupSet, count) == 0xf8);
static_assert(NN_OFFSETOF(VfxGroupSet, pViewNumber) == 0x100);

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

struct VfxGsysState {
    static constexpr u32 Flag_Rebase = 1u << 9;   // flags: the fluid's grid moves with the camera
    static constexpr u32 NoFocus = 0x7fc00000;    // focusBits when there is none

    u8 reserved000[0x2fc] = {};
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
    f32 unk46c = 0.0f;                       // +0x46c
    f32 unk470 = 0.0f;                       // +0x470
    u8 reserved474[4] = {};
    nn::util::Float3 unk478{};               // +0x478
    u8 reserved484[0x60] = {};
    f32 unk4e4 = 0.0f;                       // +0x4e4
    u8 reserved4e8[0xeea0 - 0x4e8] = {};
    u32 unkEea0 = 0;                         // +0xeea0: 1: method 14 writes the third channel
    nn::util::MatrixRowMajor4x4f unkEea4{};  // +0xeea4
    u8 reservedEee4[0xeef8 - 0xeee4] = {};
    nn::gfx::DepthStencilState opaqueDepthState{};       // +0xeef8
    u8 reservedEf14[4] = {};
    nn::gfx::BlendState fogBlendStates[3]{};             // +0xef18
    u8 reservedEf90[0xf2c0 - 0xef90] = {};
    u32 viewBlockCount = 0;                  // +0xf2c0
    u8 reservedF2c4[4] = {};
    agl::UniformBlock* pViewBlocks = nullptr;            // +0xf2c8: VfxViewBlock, one for each view
    VfxDofSwitchRecord dofRecords[2] = {};   // +0xf2d0
    PointerRing<const nn::util::Float4> points;          // +0xf2e8: the points posted since the last update

    /// f_8048fee0: fills a view's block
    void UpdateViewBlock(u32 viewIndex, const RmViewShadowWords* pLightSet, const EnvView& view,
                         const EnvUpdateGlobals& globals);

private:
    void UpdateMatrixHistory(VfxViewBlock& block, const EnvCameraRecord& camera, f32 frameStep);
};
static_assert(NN_OFFSETOF(VfxGsysState, cullFlags) == 0x300);
static_assert(NN_OFFSETOF(VfxGsysState, dofRecordIndex) == 0x30c);
static_assert(NN_OFFSETOF(VfxGsysState, cameraEye) == 0x3f0);
static_assert(NN_OFFSETOF(VfxGsysState, cameraLook) == 0x3fc);
static_assert(NN_OFFSETOF(VfxGsysState, translatedViewProjection) == 0x35c);
static_assert(NN_OFFSETOF(VfxGsysState, velocity) == 0x3d8);
static_assert(NN_OFFSETOF(VfxGsysState, unk478) == 0x478);
static_assert(NN_OFFSETOF(VfxGsysState, unkEea4) == 0xeea4);
static_assert(NN_OFFSETOF(VfxGsysState, opaqueDepthState) == 0xeef8);
static_assert(NN_OFFSETOF(VfxGsysState, fogBlendStates) == 0xef18);
static_assert(NN_OFFSETOF(VfxGsysState, pViewBlocks) == 0xf2c8);
static_assert(NN_OFFSETOF(VfxGsysState, dofRecords) == 0xf2d0);
static_assert(NN_OFFSETOF(VfxGsysState, points) == 0xf2e8);

struct VfxGsysDefaults {
    u8 reserved000[0x13c] = {};
    f32 defaultCullRadius = 0.0f;            // +0x13c
};
static_assert(NN_OFFSETOF(VfxGsysDefaults, defaultCullRadius) == 0x13c);

struct VfxGsysGlobals {
    const VfxGsysState* pGsys = nullptr;
    const VfxGsysDefaults* pDefaults = nullptr;
};

void ApplyVfxBlendOverride(nn::vfx::Renderer* pRenderer,
                           u64 passBit,
                           const nn::vfx::CallbackDrawArgs& args,
                           nn::gfx::CommandBuffer* pCmd,
                           const nn::gfx::BlendState* const blendStates[5]);

bool CullVfxEmitterSet(const nn::vfx::EmitterSet* pEmitterSet,
                       const nn::vfx::EmitterSetInfo* pInfo,
                       const VfxGsysGlobals& globals,
                       const GridOccluder* pOccluder = nullptr);

bool CheckVfxRendererDraw(const nn::vfx::Renderer* pRenderer,
                          const nn::vfx::RenderInfo& info);
bool CheckVfxRendererDraw(const nn::vfx::Renderer* pRenderer, const nn::vfx::RenderInfo& info, u32 resourceType);

void SwitchVfxRendererPass(const nn::vfx::Renderer* pRenderer,
                           nn::vfx::RenderInfo& info,
                           const VfxGsysGlobals& globals,
                           f32 afterDofAutoSwitchDist = 3.0f);

/// What the game's one callback object does in a draw (gsys_VfxCallbackEngine.cpp): the objects are the engine's
bool CheckVfxEmitterSet(const nn::vfx::EmitterSet& emitterSet, const nn::vfx::EmitterSetInfo& info);
void PrepareVfxRenderer(nn::vfx::Renderer& renderer, nn::vfx::RenderInfo& info);
bool CheckVfxRenderer(const nn::vfx::Renderer& renderer, const nn::vfx::RenderInfo& info);
/// After the renderer's own binds
void BindVfxRenderer(const nn::vfx::Renderer& renderer, nn::vfx::RenderInfo& info, const nn::gfx::CommandBuffer& command);
void BindVfxPass(nn::vfx::Renderer& renderer, u64 passBit, const nn::vfx::CallbackDrawArgs& args);

}  // namespace gsys
