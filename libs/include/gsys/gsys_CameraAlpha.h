#pragma once

#include "agl/agl_Draw.h"
#include "agl/agl_DrawContext.h"
#include "agl/agl_OcclusionDepth.h"
#include "agl/agl_RenderTarget.h"
#include "sead/sead_Buffer.h"
#include "sead/sead_OffsetList.h"
#include "sead/sead_PtrArray.h"
#include "nn/types.h"
#include "nvn/nvn_Enum.h"

namespace gsys {

enum class CameraAlphaShape : u32 {
    kCylinder = 0,
    kShape1 = 1,
    kShape2 = 2,
    kBox = 3,
};

namespace CameraAlphaFlag {
constexpr u32 kDrawBit = 1u << 1;
}  // namespace CameraAlphaFlag

struct CameraAlphaInput {
    u32 flags = 0u;
    u32 depthCount = 0u;
    u32 colourCount = 0u;
    u32 width = 0u;
    u32 height = 0u;
    s32 viewportMode = 0;
    u32 barrierFlags = 0u;
};

struct CameraAlphaDrawState {
    bool depthTest = true;
    bool depthWrite = true;
    u8 cullMode = static_cast<u8>(nvn::Face::Back);   // the faces culled (nvn::Face)
    u32 colorWriteMask = nvn::ChannelMask_Rgba;
};

struct CameraAlphaPlan {
    u32 computeGroupsX = 1u;
    bool runDraws = false;
    u32 targetWidth = 1u;
    u32 targetHeight = 1u;
    agl::ViewportBounds viewport{};
    f32 clearColor[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    f32 clearDepth = 1.0f;
    u32 barrierBits = nvn::BarrierBits_OrderFragments | nvn::BarrierBits_InvalidateTexture;
    CameraAlphaDrawState depthPassState{};
    CameraAlphaDrawState colourPassState{};
};

CameraAlphaPlan BuildCameraAlphaPlan(const CameraAlphaInput& in);

// The active camera alpha renderer's objects (the renderer is the context's, "active_camera_alpha_renderer")

// A view element (0xa0 bytes)
struct CameraAlphaView {
    u8 unk00[0x10] = {};
    agl::UniformBlock block;            // +0x10: uniform "View"
    u32 width = 0;                      // +0x98: the targets' size
    u32 height = 0;                     // +0x9c
};
static_assert(sizeof(CameraAlphaView) == 0xa0);

// An item: a shape drawn with its block (0xb0 bytes)
struct CameraAlphaItem {
    u8 unk00[8] = {};
    u32 mode = 0;                       // +0x08: 0 for a colour item (with a3: the lines after the triangles)
    u32 shape = 0;                      // +0x0c: CameraAlphaShape
    agl::UniformBlock block;            // +0x10: the item's matrix rows, +0x30 its alpha
    u16 listIndex[2] = {};              // +0x98
    u8 unk9c[4] = {};
    sead::ListNode node{};              // +0xa0: the renderer's entry list

    // f_8043f950: the shape's vertex array and block, then its triangles (with lines set: by mode, the lines too)
    void Draw(agl::JobHolder& holder, u32 location, bool lines) const;
};
static_assert(sizeof(CameraAlphaItem) == 0xb0);

// The renderer (0x128 bytes)
struct CameraAlphaRenderer {
    static constexpr u32 Flag_Draw = 1u << 1;

    u8 unk00[0x28] = {};
    u32 flags = 0;                                         // +0x28
    u32 unk2c = 0;
    sead::Buffer<CameraAlphaView> views{};                 // +0x30
    sead::OffsetList<CameraAlphaItem> entries{};           // +0x40: this frame's, sorted into the lists below
    sead::PtrArray<CameraAlphaItem> depthItems{};          // +0x58
    sead::PtrArray<CameraAlphaItem> colorItems{};          // +0x68
    u8 unk78[8] = {};
    const agl::ShaderProgram* pDrawProgram = nullptr;      // +0x80: its variations hold the programs
    const agl::ShaderProgram* pComputeProgram = nullptr;   // +0x88
    agl::ShaderStorageBlock results;                       // +0x90: the alphas read back
    u8 unk120[8] = {};

    // f_80291fc0: the compute, then (with items) the depth items and the colour items into dynamic targets
    void Draw(agl::JobHolder& holder, u32 viewIndex);
    // f_80292ef0: the depth items (second: the draw program's second variation, the lines)
    void DrawDepthItems(agl::JobHolder& holder, u32 viewIndex, bool second) const;
    // f_8043f6a0: the colour items, with the texture when there is one
    void DrawColorItems(agl::JobHolder& holder, u32 viewIndex, const agl::TextureSampler* pTexture, bool second) const;
};

// The engine's: the graphics flags word (bit 1: the barrier also invalidates the L2 cache)
u32 GetGraphicsBarrierFlags();

#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Winvalid-offsetof"
#endif
static_assert(NN_OFFSETOF(CameraAlphaView, block) == 0x10);
static_assert(NN_OFFSETOF(CameraAlphaView, width) == 0x98);
static_assert(NN_OFFSETOF(CameraAlphaItem, block) == 0x10);
static_assert(NN_OFFSETOF(CameraAlphaItem, node) == 0xa0);
static_assert(NN_OFFSETOF(CameraAlphaRenderer, views) == 0x30);
static_assert(NN_OFFSETOF(CameraAlphaRenderer, entries) == 0x40);
static_assert(NN_OFFSETOF(CameraAlphaRenderer, depthItems) == 0x58);
static_assert(NN_OFFSETOF(CameraAlphaRenderer, colorItems) == 0x68);
static_assert(NN_OFFSETOF(CameraAlphaRenderer, pDrawProgram) == 0x80);
static_assert(NN_OFFSETOF(CameraAlphaRenderer, results) == 0x90);
static_assert(sizeof(CameraAlphaRenderer) == 0x128);
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif

}  // namespace gsys
