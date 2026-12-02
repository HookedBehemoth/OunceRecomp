// An actor's volume fog area.
#pragma once

#include "agl/agl_Parameter.h"
#include "gsys/gsys_Env.h"
#include "nn/util/util_MathTypes.h"

namespace gsys {

extern const agl::utl::ParameterTypeId VolumeFogAreaParamTypeId;

/// A fog area's parameters. A colour's w is its density exponent a.
struct VolumeFogAreaParam : agl::utl::ParameterObjHeader {
    u8 reserved28[0x10] = {};
    nn::util::Float4 mulColor{};     // +0x38
    nn::util::Float4 unk48{};        // +0x48
    f32 unk58 = 0.0f;                // +0x58
    f32 unk5c = 0.0f;                // +0x5c
    f32 unk60 = 0.0f;                // +0x60
    f32 unk64 = 0.0f;                // +0x64
    f32 height = 0.0f;               // +0x68: from the area's own, or fixed
    f32 unk6c = 0.0f;                // +0x6c
    nn::util::Float4 color{};        // +0x70
    f32 unk80 = 0.0f;                // +0x80
    f32 unk84 = 0.0f;                // +0x84
    f32 unk88 = 0.0f;                // +0x88
    f32 unk8c = 0.0f;                // +0x8c
    f32 unk90 = 0.0f;                // +0x90
    u8 usesHeight = 0;               // +0x94
    u8 isHeightFixed = 0;            // +0x95
    u8 ownUsesHeight = 0;            // +0x96
    u8 ownUnk64 = 0;                 // +0x97
    u8 ownHeight = 0;                // +0x98
    u8 ownIsHeightFixed = 0;         // +0x99
    u8 ownUnk8c = 0;                 // +0x9a
    u8 ownUnk80 = 0;                 // +0x9b
    u8 ownUnk88 = 0;                 // +0x9c
    u8 ownUnk84 = 0;                 // +0x9d
    u8 ownUnk58 = 0;                 // +0x9e
    u8 ownUnk60 = 0;                 // +0x9f
    u8 ownUnk5c = 0;                 // +0xa0
    u8 ownColor = 0;                 // +0xa1
    u8 ownUnk6c = 0;                 // +0xa2
    u8 ownUnk90 = 0;                 // +0xa3
    u8 ownMulColor = 0;              // +0xa4
    u8 ownUnk48 = 0;                 // +0xa5
};
static_assert(NN_OFFSETOF(VolumeFogAreaParam, color) == 0x70);
static_assert(NN_OFFSETOF(VolumeFogAreaParam, usesHeight) == 0x94);
static_assert(NN_OFFSETOF(VolumeFogAreaParam, ownUnk48) == 0xa5);

/// The component of an actor that has a fog area
struct VolumeFogArea {
    u8 reserved00[0x4c] = {};
    f32 height = 0.0f;               // +0x4c

    /// volume_fog_area_set_fill: the fog record of the area's parameters
    void FillRecord(EnvFogRecord& record, const VolumeFogAreaParam& param) const;
};
static_assert(NN_OFFSETOF(VolumeFogArea, height) == 0x4c);

}  // namespace gsys
