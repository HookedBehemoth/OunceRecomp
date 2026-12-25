#pragma once

#include "agl/agl_Draw.h"
#include "agl/agl_DrawContext.h"
#include "agl/agl_DrawHolder.h"
#include "agl/agl_OcclusionDepth.h"
#include "agl/agl_RenderTarget.h"
#include "engine/engine_Boundary.h"
#include "sead/sead_Buffer.h"
#include "sead/sead_OffsetList.h"
#include "sead/sead_PtrArray.h"
#include "nn/types.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/util/util_EnumFlags.h"

namespace agl::record {
struct LocalBuffer;
}

namespace gsys {

enum class CameraAlphaShape : u32 {
    kCylinder = 0,
    kShape1 = 1,
    kShape2 = 2,
    kBox = 3,
};

// The active camera alpha renderer's objects (the renderer is the context's, "active_camera_alpha_renderer")

// A view element (0xa0 bytes)
struct CameraAlphaView {
    u8 reserved00[0x10] = {};
    agl::UniformBlock block;            // +0x10: uniform "View"
    u32 width = 0;                      // +0x98: the targets' size
    u32 height = 0;                     // +0x9c
};
static_assert(sizeof(CameraAlphaView) == 0xa0);

// An item: a shape drawn with its block (0xb0 bytes)
struct CameraAlphaItem {
    u8 reserved00[8] = {};
    u32 mode = 0;                       // +0x08: 0 for a colour item (with a3: the lines after the triangles)
    CameraAlphaShape shape = CameraAlphaShape::kCylinder;  // +0x0c
    agl::UniformBlock block;            // +0x10: the item's matrix rows, +0x30 its alpha
    s16 listIndex[2] = {};              // +0x98: by the results' copy, its result's index in that copy (-1: none)
    f32 coverage = 0.0f;                // +0x9c: how much of the screen it covers, 0 to 1, from the results read back
    sead::ListNode node{};              // +0xa0: the renderer's entry list

    // f_8043f950: the shape's vertex array and block, then its triangles (with lines set: by mode, the lines too)
    void Draw(agl::DrawHolder& holder, u32 location, bool lines) const;

    static constexpr u8 Option_Fill = 1u << 0;   // its coverage is also taken from the pixels it fills
    /// The byte after the class's 0xb0 bytes: the colour items are of a larger class, which holds it
    u8 GetOptions() const { return reinterpret_cast<const u8*>(this)[sizeof(CameraAlphaItem)]; }
};
static_assert(sizeof(CameraAlphaItem) == 0xb0);

/// CameraAlphaRenderer::flags
enum class CameraAlphaFlag : u32 {
    None = 0,
    Draw = 1u << 1,
};
NN_UTIL_ENUM_FLAGS(CameraAlphaFlag)

// The renderer (0x128 bytes)
struct CameraAlphaRenderer {
    u8 reserved00[0x28] = {};
    CameraAlphaFlag flags = CameraAlphaFlag::None;         // +0x28
    u32 reserved2c = 0;
    sead::Buffer<CameraAlphaView> views{};                 // +0x30
    sead::OffsetList<CameraAlphaItem> entries{};           // +0x40: this frame's, sorted into the lists below
    sead::PtrArray<CameraAlphaItem> depthItems{};          // +0x58
    sead::PtrArray<CameraAlphaItem> colorItems{};          // +0x68
    u8 reserved78[8] = {};
    const agl::ShaderProgram* pDrawProgram = nullptr;      // +0x80: its variations hold the programs
    const agl::ShaderProgram* pComputeProgram = nullptr;   // +0x88
    agl::ShaderStorageBlock results;                       // +0x90: the pixels counted, read back
    u8 reserved120[2] = {};
    u8 resultCopy = 0;                                     // +0x122: the copy of the results read, the other one written
    u8 reserved123[5] = {};

    /// The results of two frames back: each colour item's coverage (dynres_gpu_timing_read, a misnamed label)
    GUEST_REPLACE(dynres_gpu_timing_read) void ReadResults();

    // f_80291fc0: the compute, then (with items) the depth items and the colour items into dynamic targets
    void Draw(agl::DrawHolder& holder, u32 viewIndex);
    // f_80292ef0: the depth items (second: the draw program's second variation, the lines)
    void DrawDepthItems(agl::DrawHolder& holder, u32 viewIndex, bool second) const;
    // f_8043f6a0: the colour items, with the texture when there is one
    void DrawColorItems(agl::DrawHolder& holder, u32 viewIndex, agl::TextureSampler* pTexture, bool second) const;

private:
    /// ... then the buffer is bound again for the colour items
    void DrawDepthItemsInto(agl::DrawHolder& holder, u32 viewIndex, agl::record::LocalBuffer& buffer) const;
};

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
static_assert(NN_OFFSETOF(CameraAlphaRenderer, resultCopy) == 0x122);
static_assert(NN_OFFSETOF(CameraAlphaItem, coverage) == 0x9c);
static_assert(sizeof(CameraAlphaRenderer) == 0x128);

}  // namespace gsys
