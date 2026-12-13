// An actor's volume fog area.
#pragma once

#include "agl/agl_Parameter.h"
#include "gsys/gsys_Env.h"
#include "nn/util/util_MathTypes.h"

namespace gsys {

extern const agl::utl::ParameterTypeId VolumeFogAreaParamTypeId;

/// A fog area's parameters. A colour's w is its density exponent a. The names are the field visitor's
/// (volume_fog_common_param_visit).
struct VolumeFogAreaParam : agl::utl::ParameterObjHeader {
    u8 reserved28[0x10] = {};
    nn::util::Float4 absorptionRate{};        // +0x38
    nn::util::Float4 emissionRate{};          // +0x48
    f32 farDensity = 0.0f;                    // +0x58
    f32 farFadeEnd = 0.0f;                    // +0x5c
    f32 farFadeStart = 0.0f;                  // +0x60
    f32 heightFalloff = 0.0f;                 // +0x64
    f32 heightYOffset = 0.0f;                 // +0x68: from the area's own, or fixed
    f32 mieScatterAnisotropy = 0.0f;          // +0x6c
    nn::util::Float4 mieScatterRate{};        // +0x70
    f32 nearDensity = 0.0f;                   // +0x80
    f32 nearFadeEnd = 0.0f;                   // +0x84
    f32 nearFadeStart = 0.0f;                 // +0x88
    f32 noiseStrength = 0.0f;                 // +0x8c
    f32 rayleighScatterRate = 0.0f;           // +0x90
    u8 enableHeightDecreasingDensity = 0;     // +0x94
    u8 useHeightMap = 0;                      // +0x95
    u8 ownEnableHeightDecreasingDensity = 0;  // +0x96
    u8 ownHeightFalloff = 0;                  // +0x97
    u8 ownHeightYOffset = 0;                  // +0x98
    u8 ownUseHeightMap = 0;                   // +0x99
    u8 ownNoiseStrength = 0;                  // +0x9a
    u8 ownNearDensity = 0;                    // +0x9b
    u8 ownNearFadeStart = 0;                  // +0x9c
    u8 ownNearFadeEnd = 0;                    // +0x9d
    u8 ownFarDensity = 0;                     // +0x9e
    u8 ownFarFadeStart = 0;                   // +0x9f
    u8 ownFarFadeEnd = 0;                     // +0xa0
    u8 ownMieScatterRate = 0;                 // +0xa1
    u8 ownMieScatterAnisotropy = 0;           // +0xa2
    u8 ownRayleighScatterRate = 0;            // +0xa3
    u8 ownAbsorptionRate = 0;                 // +0xa4
    u8 ownEmissionRate = 0;                   // +0xa5
};
static_assert(NN_OFFSETOF(VolumeFogAreaParam, mieScatterRate) == 0x70);
static_assert(NN_OFFSETOF(VolumeFogAreaParam, enableHeightDecreasingDensity) == 0x94);
static_assert(NN_OFFSETOF(VolumeFogAreaParam, ownEmissionRate) == 0xa5);

/// The component of an actor that has a fog area
struct VolumeFogArea {
    u8 reserved00[0x4c] = {};
    f32 height = 0.0f;               // +0x4c

    /// volume_fog_area_set_fill: the fog record of the area's parameters
    void FillRecord(EnvFogRecord& record, const VolumeFogAreaParam& param) const;
};
static_assert(NN_OFFSETOF(VolumeFogArea, height) == 0x4c);

}  // namespace gsys
