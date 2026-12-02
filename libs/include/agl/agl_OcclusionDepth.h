#pragma once

#include "agl/agl_Draw.h"
#include "agl/agl_DrawContext.h"
#include "agl/agl_RenderTarget.h"
#include "nn/types.h"
#include "nn/util/util_MathTypes.h"
#include "sead/sead_Frustum.h"

namespace agl {

struct DecodedShaderLocation {
    bool valid = false;
    s32 vertexSlot = -1;
    s32 fragmentSlot = -1;
    s32 geometrySlot = -1;
    s32 computeSlot = -1;
};

DecodedShaderLocation DecodeShaderLocation(u32 locationWord);

u64 CalcUniformBlockMemberAddress(u64 baseAddress,
                                  u32 size,
                                  u16 elementCount,
                                  u8 copiesByte,
                                  u32 alignment,
                                  s32 element);

struct TargetSize {
    u32 width = 1u;
    u32 height = 1u;
};

TargetSize CalcTargetDimensions(u16 width, u16 height, u16 targetType, u8 level);

struct ViewportBounds {
    f32 x0 = 0.0f;
    f32 y0 = 0.0f;
    f32 x1 = 0.0f;
    f32 y1 = 0.0f;
    s32 mode = 0;
    f32 depthNear = 0.0f;
    f32 depthFar = 1.0f;
};

ViewportBounds CalcViewportBounds(f32 width, f32 height, s32 viewportMode);

// agl's viewport object. Its vtable word is the engine class's, which the caller gives.
struct Viewport {
    u64 vtable = 0;            // +0x00
    ViewportBounds bounds{};   // +0x08 (x0, y0, x1, y1, mode, depth near / far)
};
static_assert(NN_OFFSETOF(Viewport, bounds) == 0x08);
static_assert(sizeof(Viewport) == 0x28);

// agl's dynamic texture allocator (dta): the frame's temporary textures
struct DynamicTextureAllocator;

// A dynamic texture's description (0x38 bytes)
struct DynamicTextureDesc {
    const char* pName = nullptr;    // +0x00
    u32 format = 0;                 // +0x08: an agl texture format
    u32 type = 1;                   // +0x0c
    u32 width = 0;                  // +0x10
    u32 height = 0;                 // +0x14
    u32 depth = 1;                  // +0x18
    u32 mipLevels = 1;              // +0x1c
    u32 unk20[4] = {};              // +0x20
    u32 unk30 = 0;                  // +0x30
    u32 unk34 = 0;                  // +0x34
};
static_assert(sizeof(DynamicTextureDesc) == 0x38);

// The engine's (dta_alloc / dta_free)
TextureData* AllocDynamicTexture(DynamicTextureAllocator* pAllocator, JobHolder& holder, const DynamicTextureDesc& desc,
                                 u32 count);
void FreeDynamicTexture(DynamicTextureAllocator* pAllocator, TextureData* pData);

// A render buffer's clear values: eight colors, the depth, the stencil (0x88 bytes)
struct RenderBufferClearValues {
    f32 colors[8][4] = {};
    f32 depth = 0.0f;
    u32 stencil = 0;
};
static_assert(sizeof(RenderBufferClearValues) == 0x88);

namespace RenderBufferClearFlag {
constexpr u32 kColor0 = 1u << 0;
constexpr u32 kDepth = 1u << 8;
}  // namespace RenderBufferClearFlag

// The engine's (draw_viewport_scissor): the viewport and scissor of the render buffer
void ApplyViewportScissor(const Viewport& viewport, JobHolder& holder, const RenderBuffer& renderBuffer);
// The engine's (pass_rt_setup): binds the render buffer's targets and clears them by the flags
void SetupRenderBuffer(const RenderBuffer& renderBuffer, JobHolder& holder, const Viewport& viewport, u32 arg3,
                       u32 clearFlags, const RenderBufferClearValues& clearValues);
// The engine's: the frame's dynamic texture allocator and the viewport mode (sead's device rotation)
DynamicTextureAllocator* GetDynamicTextureAllocator();
s32 GetViewportMode();

struct DepthBufferEx;

// What the occlusion depth's callback receives
struct OcclusionDepthCallbackArg {
    JobHolder* pHolder = nullptr;               // +0x00
    DepthBufferEx* pDepthBuffer = nullptr;      // +0x08
    void* pViewElement = nullptr;               // +0x10
    bool hasColorTarget = false;                // +0x18
};
static_assert(sizeof(OcclusionDepthCallbackArg) == 0x20);

// The occlusion depth's callback object (the view set's: its queries)
struct OcclusionDepthCallback {
    // The engine's (the object's virtual slot 0)
    void Invoke(const OcclusionDepthCallbackArg& arg);
};

// The camera a depth grid was made with (the first 0x240 bytes of the AglDepthBufferExView block)
struct DepthGridView {
    f32 nearZ = 0.0f;                                   // +0x000
    f32 farZ = 0.0f;                                    // +0x004
    f32 aspect = 0.0f;                                  // +0x008
    f32 unk00c = 0.0f;                                  // +0x00c: 1 - near / far
    nn::util::Float2 offset = {};                       // +0x010: the projection's
    f32 range = 0.0f;                                   // +0x018: far - near
    f32 unk01c = 0.0f;                                  // +0x01c: near / range
    f32 unk020 = 0.0f;                                  // +0x020: 1 - near / far
    f32 unk024 = 0.0f;                                  // +0x024: far / near - 1
    f32 invRange = 0.0f;                                // +0x028
    f32 unk02c = 0.0f;                                  // +0x02c: 1 / (1 - near / far)
    f32 tanHalfFovx = 0.0f;                             // +0x030
    f32 tanHalfFovy = 0.0f;                             // +0x034
    f32 fovy = 0.0f;                                    // +0x038
    f32 unk03c = 0.0f;                                  // +0x03c
    nn::util::MatrixRowMajor4x3f view = {};             // +0x040
    nn::util::MatrixRowMajor4x3f inverseView = {};      // +0x070
    nn::util::MatrixRowMajor4x4f projection = {};       // +0x0a0
    nn::util::MatrixRowMajor4x4f inverseProjection = {};  // +0x0e0
    u8 unk120[0x120] = {};                              // +0x120
};
static_assert(NN_OFFSETOF(DepthGridView, fovy) == 0x38);
static_assert(NN_OFFSETOF(DepthGridView, projection) == 0xa0);
static_assert(sizeof(DepthGridView) == 0x240);

// A cell of the depth grid: its depth as a fraction of the camera's range (negative: flagged)
struct DepthGridSample {
    f32 unk00 = 0.0f;
    f32 depth = 0.0f;
};
static_assert(sizeof(DepthGridSample) == 8);

// What the GPU wrote for one frame (storage AglOcclusionDepthData)
struct OcclusionDepthData {
    DepthGridView view;                     // +0x0000
    DepthGridSample samples[0x260] = {};    // +0x0240
    u32 frame = 0;                          // +0x1540: the frame that wrote it
    u8 unk1544[0xc] = {};
    u8 occluderGrid[0x2420] = {};           // +0x1550: gsys::DepthGridStaging
};
static_assert(NN_OFFSETOF(OcclusionDepthData, samples) == 0x240);
static_assert(NN_OFFSETOF(OcclusionDepthData, frame) == 0x1540);
static_assert(NN_OFFSETOF(OcclusionDepthData, occluderGrid) == 0x1550);
static_assert(sizeof(OcclusionDepthData) == 0x3970);

// The occlusion depth buffer (DepthBufferEx): the occluders' depth grid and the occlusion data the views read
struct DepthBufferEx {
    static constexpr u8 Flag08_ReadDepthGrid = 1u << 3;
    static constexpr u8 Flag0d_ColorTarget = 1u << 6;
    static constexpr u16 Flag10_GridCurrent = 1u << 0;   // the depth grid read is the last frame's
    static constexpr u16 Flag10_GridValid = 1u << 1;     // a depth grid was read: the occluders are built and drawn

    u8 unk0000[8] = {};
    u8 flags08 = 0;                              // +0x0008 (Flag08_ReadDepthGrid)
    u8 unk0009[4] = {};
    u8 flags0d = 0;                              // +0x000d (Flag0d_ColorTarget)
    u8 unk000e[2] = {};
    u16 flags10 = 0;                             // +0x0010 (Flag10_*)
    u8 unk0012 = 0;
    u8 currentSlot = 0;                          // +0x0013: the occlusion data written this frame
    u8 previousSlot = 0;                         // +0x0014: the one the occluders read
    u8 unk0015[3] = {};
    u32 frame = 0;                               // +0x0018
    u8 unk001c[0x2a98 - 0x1c] = {};
    UniformBlock viewBlock;                      // +0x2a98: uniform AglDepthBufferExView
    ShaderStorageBlock workBlock;                // +0x2b20: storage AglDepthBufferExWork
    ShaderStorageBlock occlusionData[2];         // +0x2bb0: storage AglOcclusionDepthData
    u32 gridSampleCount = 0;                     // +0x2cd0
    u32 unk2cd4 = 0;
    DepthGridSample* pGridSamples = nullptr;     // +0x2cd8: the depth grid read back
    DepthGridView gridView;                      // +0x2ce0: its camera
    u8 unk2f20[0x2f50 - 0x2f20] = {};
    sead::Frustum camera;                        // +0x2f50: the view's current frustum
    u8 unk31c0[0x37bc - 0x31c0] = {};
    u32 gridX = 0;                               // +0x37bc
    u32 gridY = 0;                               // +0x37c0

    // pass_occlusion_depth: the occluders' depth into a dynamic depth target of the grid's size (8 pixels a cell),
    // then the callback (the queries) into it
    void DrawOcclusionDepth(JobHolder& holder, OcclusionDepthCallback& callback, void* pViewElement);
    // report_reader_a: the last frame's depth grid from the GPU, else the one before it; the grid's camera and cells
    void ReadDepthGrid();
    // depth_grid_pass_bind: the view, the work and (unless slot is -1) the occlusion data of the slot
    void BindDepthGrid(JobHolder& holder, const ShaderProgram& program, u32 slot) const;

private:
    void ReadDepthGridSlot(const ShaderStorageBlock& block, u32 writtenFrame, u16 readFlags);
};
static_assert(NN_OFFSETOF(DepthBufferEx, currentSlot) == 0x13);
static_assert(NN_OFFSETOF(DepthBufferEx, viewBlock) == 0x2a98);
static_assert(NN_OFFSETOF(DepthBufferEx, workBlock) == 0x2b20);
static_assert(NN_OFFSETOF(DepthBufferEx, occlusionData) == 0x2bb0);
static_assert(NN_OFFSETOF(DepthBufferEx, frame) == 0x18);
static_assert(NN_OFFSETOF(DepthBufferEx, gridSampleCount) == 0x2cd0);
static_assert(NN_OFFSETOF(DepthBufferEx, gridView) == 0x2ce0);
static_assert(NN_OFFSETOF(DepthBufferEx, camera) == 0x2f50);
static_assert(NN_OFFSETOF(DepthBufferEx, gridX) == 0x37bc);

}  // namespace agl
