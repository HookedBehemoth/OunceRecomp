#pragma once

#include "engine/engine_Boundary.h"
#include "nn/gfx/gfx_GpuAddress.h"
#include "nn/types.h"

namespace ui2d {

struct ConstantRing;

/// The camera of a canvas or a capture
struct View {
    struct Block {
        f32 viewProjection[4][4] = {};        // columns
        f32 viewProjectionYDown[4][4] = {};   // +0x40: the same, its y row negated
        u8 reserved80[0x10] = {};
    };

    void* pVtable = nullptr;
    Block block;                   // +0x08: what the shaders read
    nn::gfx::GpuAddress address;   // +0x98: where it is in the frame's buffer
    u16 blockAlignment = 0;        // +0xa8
    u8 reservedaa = 0;
    u8 reservedab[5] = {};

    GUEST_REPLACE() void WriteConstants(ConstantRing& ring);
    /// The projection times the camera, both by columns (the camera's last row counts as 0, 0, 0, 1), as a screen's canvas is made
    GUEST_REPLACE() void SetMatrices(const f32 (&camera)[4][4], const f32 (&projection)[4][4]);
};
/// The virtual tables of the screens that show the whole picture, whatever the frame's shape (ounce::Hud)
extern const unsigned char pWholePictureScreenVirtuals0[], pWholePictureScreenVirtuals1[], pWholePictureScreenVirtuals2[], pWholePictureScreenVirtuals3[];
static_assert(sizeof(View::Block) == 0x90);
static_assert(NN_OFFSETOF(View, address) == 0x98);
static_assert(sizeof(View) == 0xb0);

}  // namespace ui2d
