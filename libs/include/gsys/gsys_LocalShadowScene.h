#pragma once

#include "agl/agl_Parameter.h"
#include "gsys/gsys_LocalShadow.h"

// The scene's parameters of the local depth shadows

namespace gsys {

extern const agl::utl::ParameterTypeId LocalShadowSceneBiasParamTypeId;
extern const agl::utl::ParameterTypeId LightShadowConfigTypeId;

/// A bias pair of the scene
struct LocalShadowSceneBiasParam : agl::utl::ParameterObjHeader {
    u8 reserved28[0x10] = {};
    f32 biasY = 0.0f;                            // +0x38
    f32 biasX = 0.0f;                            // +0x3c
    u8 reserved40[5] = {};
    u8 ownBiasX = 0;                             // +0x45
    u8 ownBiasY = 0;                             // +0x46

    f32 GetBiasX() const {
        return agl::utl::GetInheritedValue(this, &LocalShadowSceneBiasParam::biasX,
                                           &LocalShadowSceneBiasParam::ownBiasX, LocalShadowSceneBiasParamTypeId);
    }
    f32 GetBiasY() const {
        return agl::utl::GetInheritedValue(this, &LocalShadowSceneBiasParam::biasY,
                                           &LocalShadowSceneBiasParam::ownBiasY, LocalShadowSceneBiasParamTypeId);
    }
};
static_assert(NN_OFFSETOF(LocalShadowSceneBiasParam, biasX) == 0x3c);
static_assert(NN_OFFSETOF(LocalShadowSceneBiasParam, ownBiasY) == 0x46);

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

struct LightShadowConfig : agl::utl::ParameterObjHeader {
    u8 reserved28[0x38] = {};
    LocalShadowSceneBiasArray biases;            // +0x60
    u8 reserved80[0x1c] = {};
    u8 ownBiases = 0;                            // +0x9c

    const LocalShadowSceneBiasArray& GetBiases() const {
        return agl::utl::GetInheritedValue(this, &LightShadowConfig::biases, &LightShadowConfig::ownBiases,
                                           LightShadowConfigTypeId);
    }
};
static_assert(NN_OFFSETOF(LightShadowConfig, biases) == 0x60);
static_assert(NN_OFFSETOF(LightShadowConfig, ownBiases) == 0x9c);

}  // namespace gsys
