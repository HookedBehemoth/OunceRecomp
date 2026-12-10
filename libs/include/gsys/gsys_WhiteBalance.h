#pragma once

#include "engine/engine_Boundary.h"
#include "agl/agl_DrawContext.h"
#include "nn/types.h"
#include "nn/util/util_MathTypes.h"

namespace gsys {

/// The scene's white balance: a color temperature and a tint, as a matrix for linear colors
struct EnvWhiteBalance {
    static constexpr s32 Member_Settings = 0;   // temperature, tint, 0, 0
    static constexpr s32 Member_Rows = 1;       // three members, one for each row

    /// The matrix of the temperature and the tint
    void CalcRows();
    /// Makes the matrix again and writes the next copy of the block
    GUEST_REPLACE(scene_white_balance_update) void Update();

    u8 reserved00[0x10] = {};
    agl::UniformBlock block;                    // +0x10
    nn::util::Float3 rows[3] = {};              // +0x98
    u8 reservedBc[4] = {};
    f32 temperature = 0.0f;                     // +0xc0: in kelvin
    f32 tint = 0.0f;                            // +0xc4
};
static_assert(NN_OFFSETOF(EnvWhiteBalance, block) == 0x10);
static_assert(NN_OFFSETOF(EnvWhiteBalance, rows) == 0x98);
static_assert(NN_OFFSETOF(EnvWhiteBalance, temperature) == 0xc0);

}  // namespace gsys
