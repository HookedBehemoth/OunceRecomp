#pragma once

#include "agl/agl_DrawHolder.h"
#include "gsys/gsys_Env.h"

namespace gsys {

/// The stars of the night sky (the first part)
struct Stars {
    u8 reserved000[8] = {};
    u8 single[0x220 - 0x8] = {};          // +0x008: the object that draws the single stars
    u8 singleData[0x50] = {};             // +0x220
    u8 hasSingle = 0;                     // +0x270: 1
    u8 reserved271[0x3d8 - 0x271] = {};
    u8 fieldData[0x50] = {};              // +0x3d8
    u8 hasField = 0;                      // +0x428: 1
    u8 reserved429[0x700 - 0x429] = {};
    u8 isOn = 0;                          // +0x700: 1
    u8 flags = 0;                         // +0x701: bit 0: no texture
    u8 reserved702[0x730 - 0x702] = {};
    u8 hasTexture = 0;                    // +0x730: 1
    u8 reserved731[7] = {};
    u8 texture[0x7c8 - 0x738] = {};       // +0x738
    u32 textureValue = 0;                 // +0x7c8
    u8 reserved7cc[0x10] = {};
    f32 angle = 0.0f;                     // +0x7dc: in degrees

    /// (pass_stars)
    void Draw(agl::DrawHolder& holder, RmViewRecord& view);
};
static_assert(NN_OFFSETOF(Stars, single) == 0x8);
static_assert(NN_OFFSETOF(Stars, singleData) == 0x220);
static_assert(NN_OFFSETOF(Stars, hasSingle) == 0x270);
static_assert(NN_OFFSETOF(Stars, fieldData) == 0x3d8);
static_assert(NN_OFFSETOF(Stars, hasField) == 0x428);
static_assert(NN_OFFSETOF(Stars, isOn) == 0x700);
static_assert(NN_OFFSETOF(Stars, hasTexture) == 0x730);
static_assert(NN_OFFSETOF(Stars, texture) == 0x738);
static_assert(NN_OFFSETOF(Stars, textureValue) == 0x7c8);
static_assert(NN_OFFSETOF(Stars, angle) == 0x7dc);

}  // namespace gsys
