#pragma once

#include "agl/agl_Parameter.h"
#include "nn/types.h"
#include "nn/util/util_MathTypes.h"

// The scene environment's cloud scroll: the cloud shadow's texture translation (the first projection shadow's) and the
// cloud layers' phases, moved on by the wind each frame. Offsets are the engine's; spans nobody reads are reserved.

namespace gsys {

/// The $parent cast of the cloud layers' parameters takes this type
extern const agl::utl::ParameterTypeId CloudLayerParamTypeId;

/// A cloud layer's parameters (engine layout over the fields read)
struct CloudLayerParam : agl::utl::InheritedParameterObj<CloudLayerParam> {
    u8 reserved28[0x1c] = {};
    f32 phaseSpeed = 0.0f;                  // +0x44
    u8 reserved48[0x4b] = {};
    u8 ownPhaseSpeed = 0;                   // +0x93

};
static_assert(NN_OFFSETOF(CloudLayerParam, phaseSpeed) == 0x44);
static_assert(NN_OFFSETOF(CloudLayerParam, ownPhaseSpeed) == 0x93);
/// CloudLayerParam's inherited values with their own bytes (in the order of its field visitor, the own bytes' order; a
/// comment: the engine's getter of the value)
constexpr agl::utl::InheritTable<&CloudLayerParamTypeId,
                                 agl::utl::Inherit<&CloudLayerParam::phaseSpeed, &CloudLayerParam::ownPhaseSpeed>>
InheritedValues(const CloudLayerParam*) { return {}; }

/// What owns a layer's parameters (engine layout over the field read)
struct CloudLayerOwner {
    u8 reserved000[0x150] = {};
    const CloudLayerParam* pParam = nullptr;   // +0x150
};
static_assert(NN_OFFSETOF(CloudLayerOwner, pParam) == 0x150);

/// The frame's wind
struct CloudWind {
    f32 frames = 0.0f;                      // +0x00
    nn::util::Float2 direction = {};        // +0x04
    f32 speed = 0.0f;                       // +0x0c
    u8 isTranslationSet = 0;                // +0x10: 1: the translation is given, not scrolled
    u8 reserved11[3] = {};
    nn::util::Float2 translation = {};      // +0x14
};
static_assert(sizeof(CloudWind) == 0x1c);

struct CloudLayer {
    const CloudLayerOwner* pOwner = nullptr;   // +0x00
    u8 reserved08[0x24] = {};
    f32 frames = 0.0f;                      // +0x2c
    nn::util::Float2 direction = {};        // +0x30
    f32 scrollSpeed = 0.0f;                 // +0x38
    f32 phaseSpeed = 0.0f;                  // +0x3c
    nn::util::Float2 offsets[3] = {};       // +0x40
    f32 phase = 0.0f;                       // +0x58: 0 .. 2 pi
    u8 reserved5C[4] = {};
};
static_assert(sizeof(CloudLayer) == 0x60);
static_assert(NN_OFFSETOF(CloudLayer, frames) == 0x2c);
static_assert(NN_OFFSETOF(CloudLayer, scrollSpeed) == 0x38);
static_assert(NN_OFFSETOF(CloudLayer, phase) == 0x58);

struct CloudScroll {
    static constexpr s32 LayerCount = 3;

    CloudWind wind;                         // +0x00: the frame's
    f32 scrollSpeed = 0.0f;                 // +0x1c
    f32 phaseSpeed = 0.0f;                  // +0x20
    nn::util::Float2 translation = {};      // +0x24: the cloud texture's, 0 .. 1
    u8 reserved2C[4] = {};
    CloudLayer layers[LayerCount];          // +0x30
    u8 isRestarted = 0;                     // +0x150

    /// Moves the clouds on by a frame's wind.
    void Update(const CloudWind& frameWind);
    /// Other clouds: the layers' phases and offsets at random (the offsets from a position)
    void Restart(u32 seed, const nn::util::Float2& position);
};
static_assert(NN_OFFSETOF(CloudScroll, translation) == 0x24);
static_assert(NN_OFFSETOF(CloudScroll, layers) == 0x30);
static_assert(NN_OFFSETOF(CloudScroll, isRestarted) == 0x150);

}  // namespace gsys
