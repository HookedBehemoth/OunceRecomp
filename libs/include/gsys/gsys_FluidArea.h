// The areas of the fluid simulation.
#pragma once

#include "nn/types.h"
#include "nn/util/util_MathTypes.h"

namespace gsys {

/// A texture an area scrolls over the fluid
struct FluidAreaTexture {
    void* pTexture = nullptr;       // +0x00
    u8 reserved08[4] = {};
    f32 intensity = 0.0f;           // +0x0c
    nn::util::Float2 scrollAdd{};   // +0x10: per second
    nn::util::Float2 scrollInit{};  // +0x18
    nn::util::Float2 scale{};       // +0x20
    f32 period = 0.0f;              // +0x28: in seconds
    f32 phaseDiff = 0.0f;           // +0x2c
    f32 phaseA = 0.0f;              // +0x30: a new random one when the period starts
    f32 phaseB = 0.0f;              // +0x34: and in its middle
    f32 standard = 0.0f;            // +0x38
    u8 reserved3c[4] = {};
};
static_assert(sizeof(FluidAreaTexture) == 0x40);

struct FluidArea {
    static constexpr s32 TextureCount = 6;   // the update scrolls and writes all six
    static constexpr usize UsedSize = 0x219;   // (what the game copies of one)

    f32 mainLightIntensity = 0.0f;       // +0x000
    f32 viewCorrectionFactor = 0.0f;     // +0x004
    f32 invDensityCorrection = 0.0f;     // +0x008
    f32 maxAlpha = 0.0f;                 // +0x00c
    f32 sigmaE = 0.0f;                   // +0x010
    f32 scatterAnisotropy = 0.0f;        // +0x014
    f32 fluidHeight = 0.0f;              // +0x018
    f32 probeIntensity = 0.0f;           // +0x01c
    f32 probeLuminanceMin = 0.0f;        // +0x020
    f32 dynamicLightIntensity = 0.0f;    // +0x024
    f32 edgeDecrease = 0.0f;             // +0x028
    f32 densityBoostRatio = 0.0f;        // +0x02c
    f32 volumeLevelAdd = 0.0f;           // +0x030
    u8 reserved034[0x20] = {};           // +0x034: the forces
    f32 atkForceIntensity = 0.0f;        // +0x054
    f32 atkForceFrames = 0.0f;           // +0x058
    nn::util::Float3 baseColor{};        // +0x05c
    nn::util::Float3 emission{};         // +0x068
    u8 reserved074[4] = {};
    FluidAreaTexture textures[TextureCount];   // +0x078
    s32 priority = 0;                    // +0x1f8: the area's index too
    u8 highQuality = 0;                  // +0x1fc
    u8 drawModeThin = 0;                 // +0x1fd
    u8 enableVolumeRender = 0;           // +0x1fe
    u8 isRegistered = 0;                 // +0x1ff
    u8 enableForceY = 0;                 // +0x200
    u8 flowMapIndoorAttenuation = 0;     // +0x201
    u8 innerRoomFix = 0;                 // +0x202
    u8 preCalc = 0;                      // +0x203
    f32 forcedY = 0.0f;                  // +0x204
    f32 worldWindMultiplier = 0.0f;      // +0x208
    f32 forceCalc = 0.0f;                // +0x20c: ForceCalc (a float in the file)
    u8 overwriteCameraRadius = 0;        // +0x210
    u8 reserved211[3] = {};
    f32 cameraRadius = 0.0f;             // +0x214
    u8 enableResetOnSwitch = 0;          // +0x218
    u8 reserved219[7] = {};
};
static_assert(NN_OFFSETOF(FluidArea, baseColor) == 0x5c);
static_assert(NN_OFFSETOF(FluidArea, textures) == 0x78);
static_assert(NN_OFFSETOF(FluidArea, priority) == 0x1f8);
static_assert(NN_OFFSETOF(FluidArea, forcedY) == 0x204);
static_assert(NN_OFFSETOF(FluidArea, cameraRadius) == 0x214);
static_assert(sizeof(FluidArea) == 0x220);

}  // namespace gsys
