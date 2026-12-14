#pragma once

#include "agl/agl_Parameter.h"
#include "gsys/gsys_LocalShadow.h"

// The scene's parameters of the local depth shadows

namespace gsys {

extern const agl::utl::ParameterTypeId LocalShadowSceneBiasParamTypeId;
extern const agl::utl::ParameterTypeId LightShadowConfigTypeId;

/// A bias pair of the scene
struct LocalShadowSceneBiasParam : agl::utl::InheritedParameterObj<LocalShadowSceneBiasParam> {
    u8 reserved28[0x10] = {};
    f32 biasY = 0.0f;                            // +0x38
    f32 biasX = 0.0f;                            // +0x3c
    u8 reserved40[5] = {};
    u8 ownBiasX = 0;                             // +0x45
    u8 ownBiasY = 0;                             // +0x46

};
static_assert(NN_OFFSETOF(LocalShadowSceneBiasParam, biasX) == 0x3c);
static_assert(NN_OFFSETOF(LocalShadowSceneBiasParam, ownBiasY) == 0x46);
/// LocalShadowSceneBiasParam's inherited values with their own bytes (in the order of its field visitor, the own bytes' order; a
/// comment: the engine's getter of the value)
constexpr agl::utl::InheritTable<&LocalShadowSceneBiasParamTypeId,
                                 agl::utl::Inherit<&LocalShadowSceneBiasParam::biasX,
                                                   &LocalShadowSceneBiasParam::ownBiasX>,
                                 agl::utl::Inherit<&LocalShadowSceneBiasParam::biasY,
                                                   &LocalShadowSceneBiasParam::ownBiasY>>
InheritedValues(const LocalShadowSceneBiasParam*) { return {}; }

/// The scene's bias pairs: the parent's come first
struct LocalShadowSceneBiasArray {
    u8 reserved00[8] = {};
    s32 count = 0;                                              // +0x08: its own
    u8 reserved0c[4] = {};
    const LocalShadowSceneBiasParam* const* ppParams = nullptr; // +0x10
    const LocalShadowSceneBiasArray* pParent = nullptr;         // +0x18

    s32 GetTotalCount() const;
    const LocalShadowSceneBiasParam& Get(s32 index) const;
};
static_assert(sizeof(LocalShadowSceneBiasArray) == 0x20);

struct LightShadowConfig : agl::utl::InheritedParameterObj<LightShadowConfig> {
    u8 reserved28[0x38] = {};
    LocalShadowSceneBiasArray biases;            // +0x60
    u8 reserved80[0x1c] = {};
    u8 ownBiases = 0;                            // +0x9c

};
static_assert(NN_OFFSETOF(LightShadowConfig, biases) == 0x60);
static_assert(NN_OFFSETOF(LightShadowConfig, ownBiases) == 0x9c);
/// LightShadowConfig's inherited values with their own bytes (in the order of its field visitor, the own bytes' order; a
/// comment: the engine's getter of the value)
constexpr agl::utl::InheritTable<&LightShadowConfigTypeId,
                                 agl::utl::Inherit<&LightShadowConfig::biases, &LightShadowConfig::ownBiases>>
InheritedValues(const LightShadowConfig*) { return {}; }

}  // namespace gsys
