// What the scene takes from its palette: blended colors and vectors, a fog set, the character lights.
#pragma once

#include "agl/agl_Parameter.h"
#include "gsys/gsys_EnvValues.h"
#include "gsys/gsys_FogRecord.h"
#include "nn/types.h"
#include "nn/util/util_MathTypes.h"

namespace gsys {

struct EnvLightState;
struct EnvPlayer;

/// The color between two settings' (0: the previous, 1: the next; outside, the parts stop at the ends)
nn::util::Float4 BlendEnvColors(EnvBlendType type, const nn::util::Float4& previous, const nn::util::Float4& next,
                                f32 blend);
nn::util::Float3 BlendEnvVectors(EnvBlendType type, const nn::util::Float3& previous, const nn::util::Float3& next,
                                 f32 blend);

/// The color of a black body at a temperature (1000 to 15000 K). tint: to magenta (below 0) or green.
nn::util::Float4 CalcColorTemperature(f32 kelvin, f32 tint);

/// Fills a fog set with the palette's values. (The bytes +0 and +1 stay.)
void FillVolumeFogSet(EnvFogRecord* pSet, EnvWorldParams& world, u32 kind);

/// A curve's value (not ported)
f32 CalcParameterCurve(const agl::utl::ParameterCurve& curve, f32 x);

/// Gives one of the scene's character lights its color, direction and intensity from the palette
struct CharaLightUpdater {
    static constexpr u32 LightCount = 3;

    /// The light's own state, kept while the override runs
    nn::util::Float4 color{};                    // +0x00
    nn::util::Float3 direction{};                // +0x10
    f32 intensity = 0.0f;                        // +0x1c
    SceneEnvValues* pValues = nullptr;           // +0x20
    const EnvOverrideValues* pOverrides = nullptr;  // +0x28
    u8 reserved30[8] = {};
    u32 lightIndex = 0;                          // +0x38
    u8 isOverridden = 0;                         // +0x3c
    u8 reserved3d[3] = {};
    /// What the light got last
    nn::util::Float4 appliedColor{};             // +0x40
    nn::util::Float3 appliedDirection{};         // +0x50
    f32 appliedIntensity = 0.0f;                 // +0x5c
    u8 appliesIntensity = 0;                     // +0x60
    u8 appliesColor = 0;                         // +0x61
    u8 reserved62[6] = {};

    /// The palette's intensity; after an override also the kept color and direction
    void Apply(const EnvPlayer& player);
    /// The override settings' values
    void ApplyOverride(const EnvPlayer& player);

private:
    void KeepApplied(const EnvLightState& light);
};
static_assert(NN_OFFSETOF(CharaLightUpdater, pValues) == 0x20);
static_assert(NN_OFFSETOF(CharaLightUpdater, lightIndex) == 0x38);
static_assert(NN_OFFSETOF(CharaLightUpdater, appliedColor) == 0x40);
static_assert(NN_OFFSETOF(CharaLightUpdater, appliesColor) == 0x61);
static_assert(sizeof(CharaLightUpdater) == 0x68);

}  // namespace gsys
