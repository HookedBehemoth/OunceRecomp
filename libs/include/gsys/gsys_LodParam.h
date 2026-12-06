#pragma once

#include "agl/agl_Parameter.h"

namespace gsys {

/// The level of detail's parameters (RmScene::pLodParamResource's)
struct LodParam : agl::utl::ParameterObjHeader {
    u8 reserved28[0x10] = {};
    f32 otherOffset = 0.0f;      // +0x38
    f32 offset = 0.0f;           // +0x3c
    f32 fovyScale = 0.0f;        // +0x40
    f32 demoFovyScale = 0.0f;    // +0x44: while a demo ends
    f32 dockedUnk = 0.0f;        // +0x48
    f32 handheldUnk = 0.0f;      // +0x4c
    f32 maxLevelDistScale = 0.0f;  // +0x50
    f32 staticOffset = 0.0f;       // +0x54
    u8 ownOtherOffset = 0;       // +0x58
    u8 ownOffset = 0;            // +0x59
    u8 ownStaticOffset = 0;      // +0x5a
    u8 ownFovyScale = 0;         // +0x5b
    u8 ownDemoFovyScale = 0;     // +0x5c
    u8 ownMaxLevelDistScale = 0; // +0x5d
    u8 ownHandheldUnk = 0;       // +0x5e
    u8 ownDockedUnk = 0;         // +0x5f
};
static_assert(NN_OFFSETOF(LodParam, fovyScale) == 0x40);
static_assert(NN_OFFSETOF(LodParam, maxLevelDistScale) == 0x50);
static_assert(NN_OFFSETOF(LodParam, staticOffset) == 0x54);
static_assert(NN_OFFSETOF(LodParam, ownOtherOffset) == 0x58);
static_assert(NN_OFFSETOF(LodParam, ownStaticOffset) == 0x5a);
static_assert(NN_OFFSETOF(LodParam, ownMaxLevelDistScale) == 0x5d);
static_assert(NN_OFFSETOF(LodParam, ownDockedUnk) == 0x5f);

}  // namespace gsys
