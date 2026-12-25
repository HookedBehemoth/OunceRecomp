#pragma once

#include "engine/engine_Boundary.h"
#include "nn/gfx/gfx_GpuAddress.h"
#include "nn/types.h"

namespace ui2d {

struct ConstantRing;

/// The camera of a canvas or a capture
struct View {
    struct Block {
        f32 viewProjection[4][4] = {};   // columns
        u8 reserved40[0x50] = {};
    };

    void* pVtable = nullptr;
    Block block;                   // +0x08: what the shaders read
    nn::gfx::GpuAddress address;   // +0x98: where it is in the frame's buffer
    u16 blockAlignment = 0;        // +0xa8
    u8 reservedaa = 0;
    u8 reservedab[5] = {};

    GUEST_REPLACE(ui_view_constants) void WriteConstants(ConstantRing& ring);
};
static_assert(sizeof(View::Block) == 0x90);
static_assert(NN_OFFSETOF(View, address) == 0x98);
static_assert(sizeof(View) == 0xb0);

}  // namespace ui2d
