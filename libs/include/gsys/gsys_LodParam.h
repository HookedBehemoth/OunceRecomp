#pragma once

#include "agl/agl_Parameter.h"

namespace gsys {

extern const agl::utl::ParameterTypeId EnvParamTypeId;   // (gsys_Env.h)

/// The level of detail's parameters (RmScene::pLodParamResource's)
struct LodParam : agl::utl::InheritedParameterObj<LodParam> {
    u8 reserved28[0x10] = {};
    f32 otherOffset = 0.0f;      // +0x38
    f32 offset = 0.0f;           // +0x3c
    f32 fovyScale = 0.0f;        // +0x40
    f32 demoFovyScale = 0.0f;    // +0x44: while a demo ends
    f32 lodStartDistCoefForConsole = 0.0f;        // +0x48
    f32 lodStartDistCoefForHandheld = 0.0f;      // +0x4c
    f32 maxLevelDistScale = 0.0f;  // +0x50
    f32 staticOffset = 0.0f;       // +0x54
    u8 ownOtherOffset = 0;       // +0x58
    u8 ownOffset = 0;            // +0x59
    u8 ownStaticOffset = 0;      // +0x5a
    u8 ownFovyScale = 0;         // +0x5b
    u8 ownDemoFovyScale = 0;     // +0x5c
    u8 ownMaxLevelDistScale = 0; // +0x5d
    u8 ownLodStartDistCoefForHandheld = 0;       // +0x5e
    u8 ownLodStartDistCoefForConsole = 0;         // +0x5f
};
static_assert(NN_OFFSETOF(LodParam, fovyScale) == 0x40);
static_assert(NN_OFFSETOF(LodParam, maxLevelDistScale) == 0x50);
static_assert(NN_OFFSETOF(LodParam, staticOffset) == 0x54);
static_assert(NN_OFFSETOF(LodParam, ownOtherOffset) == 0x58);
static_assert(NN_OFFSETOF(LodParam, ownStaticOffset) == 0x5a);
static_assert(NN_OFFSETOF(LodParam, ownMaxLevelDistScale) == 0x5d);
static_assert(NN_OFFSETOF(LodParam, ownLodStartDistCoefForConsole) == 0x5f);
/// LodParam's inherited values with their own bytes (in the order of its field visitor, the own bytes' order; a
/// comment: the engine's getter of the value)
constexpr agl::utl::InheritTable<&EnvParamTypeId,
                                 agl::utl::Inherit<&LodParam::otherOffset, &LodParam::ownOtherOffset>,
                                 agl::utl::Inherit<&LodParam::offset, &LodParam::ownOffset>,
                                 agl::utl::Inherit<&LodParam::staticOffset, &LodParam::ownStaticOffset>,
                                 agl::utl::Inherit<&LodParam::fovyScale, &LodParam::ownFovyScale>,
                                 agl::utl::Inherit<&LodParam::demoFovyScale, &LodParam::ownDemoFovyScale>,
                                 agl::utl::Inherit<&LodParam::maxLevelDistScale, &LodParam::ownMaxLevelDistScale>,
                                 agl::utl::Inherit<&LodParam::lodStartDistCoefForHandheld, &LodParam::ownLodStartDistCoefForHandheld>,
                                 agl::utl::Inherit<&LodParam::lodStartDistCoefForConsole, &LodParam::ownLodStartDistCoefForConsole>>
InheritedValues(const LodParam*) { return {}; }

}  // namespace gsys
