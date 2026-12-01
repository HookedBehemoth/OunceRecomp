#pragma once

#include "gsys/gsys_Occluder.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_State.h"
#include "nn/types.h"
#include "nn/vfx/vfx_Renderer.h"
#include "nn/vfx/vfx_System.h"
#include "sead/sead_Frustum.h"

namespace gsys {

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
    u8 reserved00[0x930] = {};    // +0x000
    f32 viewRows[3][4] = {};      // +0x930
};
static_assert(NN_OFFSETOF(VfxCullView, viewRows) == 0x930);

struct VfxGroupSet {
    const VfxCullScene* pCullScene = nullptr;  // +0x00
    const VfxCullView* pCullView = nullptr;    // +0x08
    u8 reserved10[0x68] = {};                  // +0x10
    s32 groups[32] = {};                       // +0x78
    s32 count = 0;                             // +0xf8
    u8 padFc[4] = {};                          // +0xfc
};
static_assert(NN_OFFSETOF(VfxGroupSet, pCullView) == 0x08);
static_assert(NN_OFFSETOF(VfxGroupSet, groups) == 0x78);
static_assert(NN_OFFSETOF(VfxGroupSet, count) == 0xf8);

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
    u8 reserved000[0x300] = {};
    u8 cullFlags = 0;                        // +0x300
    u8 reserved301[0x0b] = {};
    u32 dofRecordIndex = 0;                  // +0x30c
    u8 reserved310[0xe0] = {};
    f32 cameraEye[3] = {};                   // +0x3f0
    f32 cameraLook[3] = {};                  // +0x3fc
    u8 reserved408[0xf2d0 - 0x408] = {};
    VfxDofSwitchRecord dofRecords[2] = {};   // +0xf2d0
};
static_assert(NN_OFFSETOF(VfxGsysState, cullFlags) == 0x300);
static_assert(NN_OFFSETOF(VfxGsysState, dofRecordIndex) == 0x30c);
static_assert(NN_OFFSETOF(VfxGsysState, cameraEye) == 0x3f0);
static_assert(NN_OFFSETOF(VfxGsysState, cameraLook) == 0x3fc);
static_assert(NN_OFFSETOF(VfxGsysState, dofRecords) == 0xf2d0);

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

void SwitchVfxRendererPass(const nn::vfx::Renderer* pRenderer,
                           nn::vfx::RenderInfo& info,
                           const VfxGsysGlobals& globals,
                           f32 afterDofAutoSwitchDist = 3.0f);

}  // namespace gsys
