// The fluid simulation's update (EnvFluid).
#pragma once

#include "agl/agl_DrawContext.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_FluidArea.h"
#include "gsys/gsys_FrameTimer.h"
#include "gsys/gsys_HeightMap.h"
#include "gsys/gsys_NamedCamera.h"
#include "gsys/gsys_SunShadow.h"
#include "gsys/gsys_VfxCallback.h"
#include "nn/util/util_MathTypes.h"
#include "sead/sead_Random.h"

namespace gsys {

/// Two textures written in turn
template <usize ReservedSize>
struct FluidTexturePair {
    ShadowViewSource textures[2];
    u8 reserved180[ReservedSize] = {};
    s32 current = 0;

    void Flip() { current = 1 - current; }
    const ShadowViewSource& GetCurrent() const { return textures[current]; }
    const ShadowViewSource& GetOther() const { return textures[1 - current]; }
};

/// A cell of the world, one unit wide (y: a multiple of 3)
struct FluidCell {
    s32 x = 0;
    s32 y = 0;
    s32 z = 0;
};

/// The fluid of one view
struct FluidView {
    u8 reserved0000[8] = {};
    FluidTexturePair<0x80> velocity;        // +0x0008
    u8 reserved0210[8] = {};
    ShadowViewSource movedVelocity;         // +0x0218: before it is projected
    u8 reserved02d8[0x48] = {};
    FluidTexturePair<0x80> pressure;        // +0x0320
    u8 reserved0528[8] = {};
    FluidTexturePair<0x80> fogState;        // +0x0530
    u8 reserved0738[8] = {};
    ShadowViewSource startFogState;         // +0x0740: after a reset
    u8 reserved0800[0x48] = {};
    FluidTexturePair<0x80> predictor;       // +0x0848
    u8 reserved0a50[8] = {};
    ShadowViewSource divergence;            // +0x0a58
    u8 reserved0b18[0x150] = {};
    FluidTexturePair<0x80> density;         // +0x0c68
    ShadowTextureSampler velocitySampler;   // +0x0e70
    ShadowTextureSampler unkF68;            // +0x0f68
    ShadowTextureSampler fogStateSampler;   // +0x1060
    ShadowTextureSampler densitySampler;    // +0x1158
    ShadowTextureSampler drawDensitySampler;   // +0x1250
    u8 reserved1348[0xf8] = {};
    u8 depthSampler[0xf8] = {};             // +0x1440: a texture sampler of pDepthTexture
    agl::UniformBlock block;                // +0x1538: FluidBlock
    void* pDepthTexture = nullptr;          // +0x15c0: the volume's depth, a dynamic texture
    FluidCell cell;                         // +0x15c8: the grid centre's
    nn::util::Float3 centre{};              // +0x15d4: the grid's
    s32 originX = 0;                        // +0x15e0: the grid's first cell
    s32 originZ = 0;                        // +0x15e4
    f32 time = 0.0f;                        // +0x15e8
    f32 sineTime = 0.0f;                    // +0x15ec
    FluidCell previousCell;                 // +0x15f0
    u8 reserved15fc[4] = {};
};
static_assert(NN_OFFSETOF(FluidView, movedVelocity) == 0x218);
static_assert(NN_OFFSETOF(FluidView, pressure) == 0x320);
static_assert(NN_OFFSETOF(FluidView, startFogState) == 0x740);
static_assert(NN_OFFSETOF(FluidView, predictor) == 0x848);
static_assert(NN_OFFSETOF(FluidView, divergence) == 0xa58);
static_assert(NN_OFFSETOF(FluidView, fogState) == 0x530);
static_assert(NN_OFFSETOF(FluidView, density) == 0xc68);
static_assert(NN_OFFSETOF(FluidView, velocitySampler) == 0xe70);
static_assert(NN_OFFSETOF(FluidView, fogStateSampler) == 0x1060);
static_assert(NN_OFFSETOF(FluidView, drawDensitySampler) == 0x1250);
static_assert(NN_OFFSETOF(FluidView, depthSampler) == 0x1440);
static_assert(NN_OFFSETOF(FluidView, block) == 0x1538);
static_assert(NN_OFFSETOF(FluidView, pDepthTexture) == 0x15c0);
static_assert(NN_OFFSETOF(FluidView, centre) == 0x15d4);
static_assert(NN_OFFSETOF(FluidView, time) == 0x15e8);
static_assert(sizeof(FluidView) == 0x1600);

/// cTextureParam
struct FluidTextureBlock {
    f32 intensity = 0.0f;           // +0x00
    f32 weight = 0.0f;              // +0x04: 0 at the period's ends, 1 in its middle
    f32 standard = 0.0f;            // +0x08
    f32 unk0c = 0.0f;
    nn::util::Float2 scroll{};      // +0x10
    nn::util::Float2 scale{};       // +0x18
    f32 phaseA = 0.0f;              // +0x20
    f32 phaseB = 0.0f;              // +0x24
    f32 unk28[2] = {};
};
static_assert(sizeof(FluidTextureBlock) == 0x30);

/// cUBO
struct FluidBlock {
    u32 resolution = 0;                         // +0x000
    f32 cellsPerUnit = 0.0f;                    // +0x004: cResByFluidSize
    u32 gridSize = 0;                           // +0x008: in units
    f32 volumeLevelAdd = 0.0f;                  // +0x00c
    f32 unk10 = 0.0f;                           // +0x010
    f32 velocityDamping = 0.0f;                 // +0x014
    f32 unk18 = 0.0f;                           // +0x018
    f32 stepRate = 0.0f;                        // +0x01c
    nn::util::Float3 mainLightColor{};          // +0x020
    f32 densityBoostRatio = 0.0f;               // +0x02c
    nn::util::Float3 mainLightDirection{};      // +0x030
    f32 unk3c = 0.0f;                           // +0x03c: EnvFluid::unk68
    nn::util::Float3 centre{};                  // +0x040
    f32 invEdgeDecrease = 0.0f;                 // +0x04c
    nn::util::Float2 move{};                    // +0x050: of the grid since the last update, in cells
    nn::util::Float2 originCells{};             // +0x058
    s32 moveUnits[2] = {};                      // +0x060
    s32 origin[2] = {};                         // +0x068
    f32 height = 0.0f;                          // +0x070
    f32 time = 0.0f;                            // +0x074
    f32 unk78 = 0.0f;                           // +0x078: EnvFluid::unk70
    f32 unk7c = 0.0f;                           // +0x07c: EnvFluid::unk6c / 2
    nn::util::Float3 cameraInGrid{};            // +0x080: x and z in cells, y in the world
    f32 cameraRadius = 0.0f;                    // +0x08c
    FluidTextureBlock textures[FluidArea::TextureCount];   // +0x090
    nn::util::MatrixRowMajor4x4f viewProjection{};   // +0x1b0
    nn::util::Float4 heightMapParam0{};         // +0x1f0
    nn::util::Float4 heightMapParam1{};         // +0x200
    nn::util::Float3 cameraPosition{};          // +0x210
    u32 highQuality = 0;                        // +0x21c
    f32 invDensityCorrection = 0.0f;            // +0x220
    f32 maxAlpha = 0.0f;                        // +0x224
    f32 sigmaE = 0.0f;                          // +0x228
    f32 scatterAnisotropy = 0.0f;               // +0x22c
    f32 fluidHeight = 0.0f;                     // +0x230
    f32 probeIntensity = 0.0f;                  // +0x234
    f32 probeLuminanceMin = 0.0f;               // +0x238
    f32 dynamicLightIntensity = 0.0f;           // +0x23c
    nn::util::Float3 baseColor{};               // +0x240
    f32 viewCorrectionFactor = 0.0f;            // +0x24c
    nn::util::Float4 worldWind{};               // +0x250: x, z, y, the multiplier
    nn::util::Float2 currentOrigin{};           // +0x260
    f32 currentHeight = 0.0f;                   // +0x268
    f32 forcedY = 0.0f;                         // +0x26c
    nn::util::Float3 emission{};                // +0x270
    f32 flowMapIndoorAttenuation = 0.0f;        // +0x27c
    u32 unk280[2] = {};                         // +0x280: not written
    f32 unk288 = 0.0f;                          // +0x288: EnvFluid::unk54
    u32 innerMaskType = 0;                      // +0x28c
    f32 unk290 = 0.0f;                          // +0x290: cells per unit times the time step
    u32 unk294 = 0;
    u32 unk298[2] = {};
    u32 unk2a0 = 0;                             // +0x2a0: EnvFluid::Flag_Unk20
    f32 unk2a4 = 0.0f;                          // +0x2a4: 1
    f32 unk2a8 = 0.0f;                          // +0x2a8: 0.04
    u32 unk2ac = 0;
    u32 unk2b0[3] = {};                         // +0x2b0: not written
    u32 unk2bc = 0;
};
static_assert(NN_OFFSETOF(FluidBlock, cameraInGrid) == 0x80);
static_assert(NN_OFFSETOF(FluidBlock, viewProjection) == 0x1b0);
static_assert(NN_OFFSETOF(FluidBlock, cameraPosition) == 0x210);
static_assert(NN_OFFSETOF(FluidBlock, worldWind) == 0x250);
static_assert(NN_OFFSETOF(FluidBlock, unk288) == 0x288);
static_assert(NN_OFFSETOF(FluidBlock, unk2a4) == 0x2a4);
static_assert(sizeof(FluidBlock) == 0x2c0);

/// The running event's names (EnvEvent::pName): which of them runs
struct EnvEventNames : EnvNameString {
    u8 reserved14[4] = {};
    u8 reserved18[0xe98] = {};
    s32 nameCount = 0;                                // +0xeb0
    u8 pad0eb4[4] = {};
    const EnvNameString* const* ppNames = nullptr;    // +0xeb8
    u8 reserved0ec0[0x58] = {};
    s32 currentName = 0;                              // +0xf18
};

/// The engine globals the update reads
struct FluidGlobals {
    const VfxGsysState* pVfxGsys = nullptr;          // *[g_84c9e870]: the focus and the wind
    const CameraManager* pCameraManager = nullptr;   // *[g_84c9e888]
    const FrameTimerGlobals* pFrameTimer = nullptr;
    const EnvEvent* pEvent = nullptr;                // *[g_84c9e090]
    HeightMapGlobals heightMap;                      // the stage's too
    const EnvPlayer* pPlayer = nullptr;              // *[g_84c9e740]: its scene
    sead::Random* pRandom = nullptr;                 // *[g_84c9df08]
};

/// fluid_update: moves the grid of a view with the main camera and writes the view's uniform block
void UpdateFluid(EnvFluid& fluid, const RmModelScene& modelScene, const EnvView& view, const FluidGlobals& globals);

}  // namespace gsys
