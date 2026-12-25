#pragma once

#include "agl/agl_Draw.h"
#include "agl/agl_OcclusionDepth.h"
#include "agl/agl_DrawHolder.h"
#include "agl/agl_RenderTarget.h"
#include "agl/agl_TextureSampling.h"
#include "nn/util/util_EnumFlags.h"

namespace gsys {

/// DecalAoItem::flags
enum class DecalAoItemFlag : u32 {
    None = 0,
    Draw = 1u << 1,   // to be drawn at the next chance
};
NN_UTIL_ENUM_FLAGS(DecalAoItemFlag)

/// An object whose shape becomes a layer of the decals' texture; its first part (its class is not known, no vtable of the
/// image is named, so nothing checks the slots)
struct GUEST_CLASS() DecalAoItem {
    static constexpr DecalAoItemFlag Flags_Pending = static_cast<DecalAoItemFlag>(3);

    const void* pVirtuals = nullptr;
    DecalAoItemFlag flags = DecalAoItemFlag::None;  // +0x08
    u8 reserved0c[0x4c] = {};
    u32 layer = 0;                   // +0x58
    u8 reserved5c[4] = {};
    s32 blurCount = 0;               // +0x60: one less than the blurs
    u8 reserved64[0x14] = {};
    agl::UniformBlock block;         // +0x78

    /// Told its draw begins (+0x18)
    GUEST_VIRTUAL(0x18) void BeginDraw();
    /// Its shape drawn into the buffer's depth, with the viewport (+0x20)
    GUEST_VIRTUAL(0x20) void Draw(agl::DrawHolder& holder, agl::RenderBuffer& buffer, const agl::Viewport& viewport);
};
static_assert(NN_OFFSETOF(DecalAoItem, layer) == 0x58);
static_assert(NN_OFFSETOF(DecalAoItem, blurCount) == 0x60);
static_assert(NN_OFFSETOF(DecalAoItem, block) == 0x78);

struct DecalAo {
    u8 reserved0000[0x1c0] = {};
    u8 flags = 0;                        // +0x01c0: bit 0: on
    u8 reserved01c1[3] = {};
    s32 drawCount = 0;                   // +0x01c4: of the frame; only the first draws
    u8 reserved01c8[0xaa0] = {};
    agl::TextureData texture;  // +0x0c68: a layer an item
    u8 reserved0d28[0x100] = {};
    u8 variation = 0;                    // +0x0e28: of the program that draws the result
    u8 reserved0e29[7] = {};
    agl::RenderBuffer buffer;            // +0x0e30
    agl::TargetData depthTarget;         // +0x0e98
    agl::TextureSamplerData depth;       // +0x0fa0
    s32 itemCount = 0;                   // +0x1098
    u8 reserved109c[4] = {};
    DecalAoItem** ppItems = nullptr;     // +0x10a0

    /// The layers of the items that wait for it (pass_decal_ao)
    void Draw(agl::DrawHolder& holder);

private:
    void* DrawDepth(agl::DrawHolder& holder, DecalAoItem& item);
    void DrawLayer(agl::DrawHolder& holder, DecalAoItem& item, void* pDepth);   // f_8361f5e0
};
static_assert(NN_OFFSETOF(DecalAo, texture) == 0xc68);
static_assert(NN_OFFSETOF(DecalAo, variation) == 0xe28);
static_assert(NN_OFFSETOF(DecalAo, buffer) == 0xe30);
static_assert(NN_OFFSETOF(DecalAo, depthTarget) == 0xe98);
static_assert(NN_OFFSETOF(DecalAo, depth) == 0xfa0);
static_assert(NN_OFFSETOF(DecalAo, ppItems) == 0x10a0);

}  // namespace gsys
