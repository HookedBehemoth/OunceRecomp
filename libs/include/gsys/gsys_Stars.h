#pragma once

#include "agl/agl_Draw.h"
#include "agl/agl_DrawHolder.h"
#include "agl/agl_Parameter.h"
#include "gsys/gsys_Env.h"
#include "nn/util/util_EnumFlags.h"

namespace gsys {

/// How the single stars look. The names are from the program's block, where it gives any
struct SingleStarSettings {
    u8 reserved000[0x50] = {};
    u8 isOn = 0;                 // +0x050: 1
    u8 reserved051[0x70 - 0x51] = {};
    f32 starParam0 = 0.0f;       // +0x070
    u8 reserved074[0x90 - 0x74] = {};
    f32 starParam1 = 0.0f;       // +0x090
    u8 reserved094[0xb0 - 0x94] = {};
    f32 area = 0.0f;             // +0x0b0: what a star covers
    u8 reserved0b4[0xd0 - 0xb4] = {};
    f32 randomParam1 = 0.0f;     // +0x0d0
    u8 reserved0d4[0xf0 - 0xd4] = {};
    f32 randomParam2 = 0.0f;     // +0x0f0
    u8 reserved0f4[0x110 - 0xf4] = {};
    f32 randomParam3 = 0.0f;     // +0x110
    u8 reserved114[0x130 - 0x114] = {};
    f32 randomParam0 = 0.0f;     // +0x130
    u8 reserved134[0x150 - 0x134] = {};
    f32 twinkle0 = 0.0f;         // +0x150
    u8 reserved154[0x170 - 0x154] = {};
    f32 twinkle1 = 0.0f;         // +0x170
    u8 reserved174[0x190 - 0x174] = {};
    f32 twinkle2 = 0.0f;         // +0x190
    u8 reserved194[0x1b0 - 0x194] = {};
    s32 count = 0;               // +0x1b0
    u8 reserved1b4[4] = {};
};
static_assert(NN_OFFSETOF(SingleStarSettings, isOn) == 0x50);
static_assert(NN_OFFSETOF(SingleStarSettings, starParam0) == 0x70);
static_assert(NN_OFFSETOF(SingleStarSettings, starParam1) == 0x90);
static_assert(NN_OFFSETOF(SingleStarSettings, area) == 0xb0);
static_assert(NN_OFFSETOF(SingleStarSettings, randomParam1) == 0xd0);
static_assert(NN_OFFSETOF(SingleStarSettings, randomParam2) == 0xf0);
static_assert(NN_OFFSETOF(SingleStarSettings, randomParam3) == 0x110);
static_assert(NN_OFFSETOF(SingleStarSettings, randomParam0) == 0x130);
static_assert(NN_OFFSETOF(SingleStarSettings, twinkle0) == 0x150);
static_assert(NN_OFFSETOF(SingleStarSettings, twinkle1) == 0x170);
static_assert(NN_OFFSETOF(SingleStarSettings, twinkle2) == 0x190);
static_assert(NN_OFFSETOF(SingleStarSettings, count) == 0x1b0);
static_assert(sizeof(SingleStarSettings) == 0x1b8);

/// How the star field looks. The values are named by their places: what they mean is not known
struct StarFieldSettings {
    u8 reserved000[0x50] = {};
    u8 isOn = 0;                 // +0x050: 1
    u8 reserved051[0x70 - 0x51] = {};
    f32 vector70[3] = {};        // +0x070
    u8 reserved07c[0x98 - 0x7c] = {};
    f32 value98 = 0.0f;          // +0x098
    u8 reserved09c[0xb8 - 0x9c] = {};
    f32 valueB8 = 0.0f;          // +0x0b8
    u8 reserved0bc[0xd8 - 0xbc] = {};
    f32 valueD8 = 0.0f;          // +0x0d8
    u8 reserved0dc[0xf8 - 0xdc] = {};
    f32 valueF8 = 0.0f;          // +0x0f8
    u8 reserved0fc[0x118 - 0xfc] = {};
    f32 vector118[3] = {};       // +0x118
    u8 reserved124[0x140 - 0x124] = {};
    f32 value140 = 0.0f;         // +0x140
    u8 reserved144[0x160 - 0x144] = {};
    s32 option = 0;              // +0x160: not 0: the program's second option is on
    u8 reserved164[4] = {};
};
static_assert(NN_OFFSETOF(StarFieldSettings, isOn) == 0x50);
static_assert(NN_OFFSETOF(StarFieldSettings, vector70) == 0x70);
static_assert(NN_OFFSETOF(StarFieldSettings, value98) == 0x98);
static_assert(NN_OFFSETOF(StarFieldSettings, valueB8) == 0xb8);
static_assert(NN_OFFSETOF(StarFieldSettings, valueD8) == 0xd8);
static_assert(NN_OFFSETOF(StarFieldSettings, valueF8) == 0xf8);
static_assert(NN_OFFSETOF(StarFieldSettings, vector118) == 0x118);
static_assert(NN_OFFSETOF(StarFieldSettings, value140) == 0x140);
static_assert(NN_OFFSETOF(StarFieldSettings, option) == 0x160);
static_assert(sizeof(StarFieldSettings) == 0x168);

struct StarContext;   // what both draws need of the view (gsys_Stars.cpp)

/// Stars::flags
enum class StarsFlag : u8 {
    None = 0,
    NoStarData = 1u << 0,
};
NN_UTIL_ENUM_FLAGS(StarsFlag)

/// The stars of the night sky (the first part)
struct Stars {
    u8 reserved000[0x220] = {};
    SingleStarSettings single{};          // +0x220
    StarFieldSettings field{};            // +0x3d8
    f32 time = 0.0f;                      // +0x540: for the twinkling
    u8 reserved544[0x700 - 0x544] = {};
    u8 isOn = 0;                          // +0x700: 1
    StarsFlag flags = StarsFlag::None;    // +0x701: bit 0: no star data
    u8 reserved702[0x730 - 0x702] = {};
    u8 hasStarData = 0;                   // +0x730: 1
    u8 reserved731[7] = {};
    agl::UniformBlock starData;           // +0x738: where the single stars are
    u8 reserved7c0[8] = {};
    s32 starDataCount = 0;                // +0x7c8
    u8 reserved7cc[0x10] = {};
    agl::utl::Degree angle{};             // +0x7dc

    /// (pass_stars)
    void Draw(agl::DrawHolder& holder, RmViewRecord& view);

private:
    void DrawField(agl::DrawHolder& holder, const StarContext& context) const;
    void DrawSingle(agl::DrawHolder& holder, const StarContext& context) const;
};
static_assert(NN_OFFSETOF(Stars, single) == 0x220);
static_assert(NN_OFFSETOF(Stars, field) == 0x3d8);
static_assert(NN_OFFSETOF(Stars, time) == 0x540);
static_assert(NN_OFFSETOF(Stars, isOn) == 0x700);
static_assert(NN_OFFSETOF(Stars, hasStarData) == 0x730);
static_assert(NN_OFFSETOF(Stars, starData) == 0x738);
static_assert(NN_OFFSETOF(Stars, starDataCount) == 0x7c8);
static_assert(NN_OFFSETOF(Stars, angle) == 0x7dc);

}  // namespace gsys
