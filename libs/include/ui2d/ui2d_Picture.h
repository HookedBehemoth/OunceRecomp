#pragma once

#include "engine/engine_Boundary.h"
#include "nn/gfx/gfx_GpuAddress.h"
#include "nn/types.h"

namespace ui2d {

struct ConstantRing;

/// A shape that cuts a picture
struct Mask {
    static constexpr u32 Flag_Used = 1u << 3;
    static constexpr u32 Flag_OwnDraw = 1u << 6;   // the picture is drawn twice, with another mask block the first time
    static constexpr s32 BlendShift = 17;
    static constexpr u32 BlendMask = 3;

    u8 reserved00[0xd0] = {};
    u32 flags = 0;   // +0xd0

    bool HasOwnDraw() const { return (flags & Flag_OwnDraw) != 0; }
    bool IsUsed() const { return (flags & (Flag_Used | Flag_OwnDraw)) != 0; }
    /// The blending of the first draw, of the resources'
    s32 GetBlend() const {
        constexpr u8 kBlends[] = {0, 4, 2, 3};
        return kBlends[flags >> BlendShift & BlendMask];
    }
};
static_assert(NN_OFFSETOF(Mask, flags) == 0xd0);

struct MaskOwner {
    void* unk00 = nullptr;
    const Mask* pMask = nullptr;   // +0x08
};

/// What the shaders read of a mask
struct MaskBlock {
    u8 values[0x40] = {};
    nn::gfx::GpuAddress address;   // +0x40: where it was written
    u16 alignment = 0;
    u8 isUsed = 0;                 // +0x52
    u8 reserved53[5] = {};
};
static_assert(sizeof(MaskBlock) == 0x58);
static_assert(NN_OFFSETOF(MaskBlock, isUsed) == 0x52);

struct Picture {
    u8 reserved00[0x08] = {};
    const MaskOwner* pMaskOwner = nullptr;         // +0x08
    u8 reserved10[8] = {};
    MaskBlock mask;                                // +0x18
    MaskBlock ownDrawMask;                         // +0x70

    GUEST_REPLACE(ui_picture_masks) void WriteMasks(ConstantRing& ring);
    const Mask* GetMask() const { return pMaskOwner != nullptr ? pMaskOwner->pMask : nullptr; }
};
static_assert(NN_OFFSETOF(Picture, mask.address) == 0x58);
static_assert(NN_OFFSETOF(Picture, ownDrawMask.address) == 0xb0);

}  // namespace ui2d
