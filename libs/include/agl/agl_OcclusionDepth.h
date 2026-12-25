#pragma once

#include "engine/engine_Boundary.h"
#include "agl/agl_Draw.h"
#include "agl/agl_DrawContext.h"
#include "agl/agl_RenderTarget.h"
#include "agl/agl_TextureFormat.h"
#include "agl/agl_TextureSampling.h"
#include "nn/types.h"
#include "nn/util/util_EnumFlags.h"
#include "nn/util/util_MathTypes.h"
#include "sead/sead_Frustum.h"

namespace gsys {
struct DepthGridStaging;
}  // namespace gsys

namespace agl {

struct DrawHolder;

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
    sead::DeviceRotation mode = sead::DeviceRotation::kNone;
    f32 depthNear = 0.0f;
    f32 depthFar = 1.0f;
};

ViewportBounds CalcViewportBounds(f32 width, f32 height, sead::DeviceRotation viewportMode);

// agl's viewport object. Its vtable word is the engine class's, which the caller gives.
struct Viewport {
    u64 vtable = 0;            // +0x00
    ViewportBounds bounds{};   // +0x08 (x0, y0, x1, y1, mode, depth near / far)
};
static_assert(NN_OFFSETOF(Viewport, bounds) == 0x08);
static_assert(sizeof(Viewport) == 0x28);

// agl's dynamic texture allocator (dta): the frame's temporary textures
struct DynamicTextureAllocator;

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
/// The engine's default clear values
__attribute__((weak)) extern const RenderBufferClearValues s_DefaultClearValues;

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
__attribute__((weak)) extern const sead::DeviceRotation s_ViewportMode;
// The engine's global (g_84ca5858): the clip space depths, 0: -1 to 1, 1: 0 to 1
__attribute__((weak)) extern u32 s_GraphicsDepthMode;

inline sead::DepthMode GetGraphicsDepthMode() {
    return static_cast<sead::DepthMode>(s_GraphicsDepthMode);
}

struct OcclusionDepthView;
struct OcclusionQueryContext;

// The camera a depth grid was made with (the first 0x240 bytes of the AglDepthBufferExView block, whose
// shader names its members: mOneMinusNearDivFar, mRangeDivFar, mInvOneMinusNearDivFar, ...)
struct DepthGridView {
    f32 nearZ = 0.0f;                                   // +0x000
    f32 farZ = 0.0f;                                    // +0x004
    f32 aspect = 0.0f;                                  // +0x008
    f32 oneMinusNearDivFar = 0.0f;                      // +0x00c: 1 - near / far
    nn::util::Float2 offset = {};                       // +0x010: the projection's
    f32 range = 0.0f;                                   // +0x018: far - near
    f32 nearDivRange = 0.0f;                            // +0x01c: near / range (mNearDivRange)
    f32 rangeDivFar = 0.0f;                             // +0x020: 1 - near / far
    f32 rangeDivNear = 0.0f;                            // +0x024: far / near - 1
    f32 invRange = 0.0f;                                // +0x028
    f32 invOneMinusNearDivFar = 0.0f;                   // +0x02c: 1 / (1 - near / far)
    f32 tanHalfFovx = 0.0f;                             // +0x030
    f32 tanHalfFovy = 0.0f;                             // +0x034
    f32 fovy = 0.0f;                                    // +0x038
    f32 defaultFovy = 0.0f;                             // +0x03c: 1 (Set leaves it)
    nn::util::MatrixRowMajor4x3f view = {};             // +0x040
    nn::util::MatrixRowMajor4x3f inverseView = {};      // +0x070
    nn::util::MatrixRowMajor4x4f projection = {};       // +0x0a0
    nn::util::MatrixRowMajor4x4f inverseProjection = {};  // +0x0e0
    nn::util::Float4 nearCorners[4] = {};               // +0x120: in the view's space, w 0
    nn::util::Float4 farCorners[4] = {};                // +0x160
    nn::util::Float4 sidePlanes[4] = {};                // +0x1a0
    nn::util::Float2 screenToViewScale = {};            // +0x1e0: from a screen position (0..1) to the view's at depth 1
    nn::util::Float2 screenToViewOffset = {};           // +0x1e8
    f32 invAspect = 0.0f;                               // +0x1f0: 9 / 16 (Set leaves it)
    f32 invTanHalfFovx = 0.0f;                          // +0x1f4
    f32 invTanHalfFovy = 0.0f;                          // +0x1f8
    f32 depthSign = 0.0f;                               // +0x1fc: 1, or -1 when the near plane has the larger depth
    f32 viewZCoeffX = 0.0f;                             // +0x200: the far distance (the near one when depthSign is -1)
    f32 viewZCoeffY = 0.0f;                             // +0x204: -range (range)
    f32 depthNearDistance = 0.0f;                       // +0x208: the near distance (the far one); a distance's depth is
    f32 depthScale = 0.0f;                              // +0x20c: far / range (-near / range) * (1 - this near / distance)
    f32 ndcNearValue = 0.0f;                            // +0x210: the near plane's depth
    f32 ndcFarValue = 0.0f;                             // +0x214: the far plane's
    f32 reserved218[2] = {};                            // +0x218 (the shaders' mVfdReserved1, 2)
    f32 nearTimesFar = 0.0f;                            // +0x220
    f32 reserved224[7] = {};                            // +0x224 (their mVfdReserved4 to 10)

    /// All of it from a frustum, but defaultFovy, invAspect and the two reserved spans
    void Set(const sead::Frustum& frustum);
};
static_assert(NN_OFFSETOF(DepthGridView, nearCorners) == 0x120);
static_assert(NN_OFFSETOF(DepthGridView, screenToViewScale) == 0x1e0);
static_assert(NN_OFFSETOF(DepthGridView, nearTimesFar) == 0x220);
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

// What the GPU wrote of the depth's ranges (storage AglDepthBufferExWork): depths as fractions of nearDepth..farDepth
struct DepthWorkData {
    struct Cell {
        f32 depths[3];
        f32 unk0c;
    };
    u8 unk0000[0x5600] = {};
    Cell cells[0x2d] = {};                  // +0x5600
    f32 depths[3] = {};                     // +0x58d0: of the whole picture
    f32 unk58dc = 0.0f;
    u32 rangeCount = 0;                     // +0x58e0
    u32 frame = 0;                          // +0x58e4: the frame that wrote it
    u8 unk58e8[8] = {};
    f32 nearDepth = 0.0f;                   // +0x58f0
    f32 farDepth = 0.0f;                    // +0x58f4
    u8 unk58f8[0x5b30 - 0x58f8] = {};
    f32 ranges[4] = {};                     // +0x5b30
};
static_assert(NN_OFFSETOF(DepthWorkData, cells) == 0x5600);
static_assert(NN_OFFSETOF(DepthWorkData, depths) == 0x58d0);
static_assert(NN_OFFSETOF(DepthWorkData, nearDepth) == 0x58f0);
static_assert(NN_OFFSETOF(DepthWorkData, ranges) == 0x5b30);
static_assert(sizeof(DepthWorkData) == 0x5b40);

/// The depths of a cell of the analysis
struct DepthWorkCell {
    f32 depths[3];
};

struct DepthBufferEx;
/// What the analysis' listener is told
struct DepthWorkEvent {
    DepthBufferEx* pBuffer;
    u32 view;
    u32 unk0c;
    const f32* pNearDepth;                  // +0x10: the data's nearDepth and what follows
};
static_assert(NN_OFFSETOF(DepthWorkEvent, pNearDepth) == 0x10);

/// Who is told of the depth analysis (a sead delegate held in the buffer; the one that is none is the engine's default)
struct GUEST_CLASS(vt_depth_work_listener_none) DepthWorkListener {
    /// Whether it is one (+0x10: false for the none)
    GUEST_VIRTUAL(0x10) bool IsNoDummy() const;
    /// Told of the analysis (+0x0)
    GUEST_VIRTUAL(0x0) void Invoke(DepthWorkEvent* pEvent);

    const void* pVtable = nullptr;           // +0x00
    u64 unk08[(0xb0 - 0x8) / 8] = {};        // (its size is not known)
};
static_assert(sizeof(DepthWorkListener) == 0xb0);

/// A place whose depth the analysis reads (mAnalyzeFetchDepthNum of them)
struct DepthGridRange {
    f32 position[2] = {};   // +0x00: a place in the picture (0..1): the shader's mAnalyzeDepthFetchCoord
    u8 unk08 = 0;           // +0x08: given to the shader as the coordinate's third (meaning unknown)
    u8 unk09[3] = {};
};
static_assert(sizeof(DepthGridRange) == 0xc);

/// The occlusion depth buffer's flags (its +0x08)
enum class DepthBufferExFlag : u32 {
    None = 0,
    Orthographic = 1u << 0,
    FarOverNear = 1u << 1,     // the levels' scales are told times far / near - 1
    ReadDepthGrid = 1u << 3,
    Queue0Bit1 = 1u << 4,      // the view's queue set's queue 0 flag bit 1 (gsys' view phases)
    OwnNear = 1u << 5,
    OwnRange = 1u << 6,
    ReadWork = 1u << 7,
    Cut = 1u << 8,             // the camera jumped
};
NN_UTIL_ENUM_FLAGS(DepthBufferExFlag)

/// Its settings of the camera changes and the grid (its +0x0c)
enum class DepthBufferExSetting : u8 {
    None = 0,
    AlwaysCut = 1u << 2,
    NeverCut = 1u << 3,        // no camera change counts
    NoDepthGrid = 1u << 5,     // the depth grid is off
};
NN_UTIL_ENUM_FLAGS(DepthBufferExSetting)

/// Its targets' flags (its +0x0d)
enum class DepthBufferExTargetFlag : u8 {
    None = 0,
    WorkNotCurrent = 1u << 5,
    ColorTarget = 1u << 6,
};
NN_UTIL_ENUM_FLAGS(DepthBufferExTargetFlag)

/// What it read back (its +0x10)
enum class DepthBufferExReadFlag : u16 {
    None = 0,
    GridCurrent = 1u << 0,     // the depth grid read is the last frame's
    GridValid = 1u << 1,       // a depth grid was read: the occluders are built and drawn
    WorkCurrent = 1u << 2,     // the depth analysis read is the frame's before the last
    Unk345 = 7u << 3,          // cleared when the frame's camera is set
};
NN_UTIL_ENUM_FLAGS(DepthBufferExReadFlag)

/// How its camera changed since the last
enum class DepthBufferExCameraChange : u8 {
    None = 0,
    Fovy = 1u << 0,
    Moved = 1u << 1,
    Turned = 1u << 2,
    Cut = 1u << 3,
};
NN_UTIL_ENUM_FLAGS(DepthBufferExCameraChange)

// The occlusion depth buffer (DepthBufferEx): the occluders' depth grid and the occlusion data the views read
struct DepthBufferEx {
    using Flag = DepthBufferExFlag;
    using Setting = DepthBufferExSetting;
    using TargetFlag = DepthBufferExTargetFlag;
    using ReadFlag = DepthBufferExReadFlag;
    using CameraChange = DepthBufferExCameraChange;
    static constexpr s32 MaxRanges = 4;

    u8 unk0000[8] = {};
    Flag flags08 = Flag::None;                   // +0x0008
    Setting flags0c = Setting::None;             // +0x000c
    TargetFlag flags0d = TargetFlag::None;       // +0x000d
    u8 unk000e[2] = {};
    ReadFlag flags10 = ReadFlag::None;           // +0x0010
    CameraChange cameraChange = CameraChange::None;   // +0x0012
    u8 currentSlot = 0;                          // +0x0013: the occlusion data written this frame
    u8 previousSlot = 0;                         // +0x0014: the one the occluders read
    u8 unk0015[3] = {};
    u32 frame = 0;                               // +0x0018
    u8 unk001c[0x120 - 0x1c] = {};
    TextureSamplerData linearDepth;              // +0x0120: a texture sampler; linearDepth, textureB, textureC: whole size
    u8 reserved0218[0x408 - 0x120 - sizeof(TextureSamplerData)] = {};
    const TextureData* pDepth = nullptr;   // +0x0408: the depth it is made from
    const TextureData* pSavedDepth = nullptr;   // +0x0410: the one to go back to
    u8 unk0418[0x420 - 0x418] = {};
    TextureSamplerData textureB[2];              // +0x0420: a texture sampler (meaning U)
    u8 reserved0610[0x920 - 0x420 - 2 * sizeof(TextureSamplerData)] = {};
    RenderTargetDepth textureC;                  // +0x0920
    u8 reserved0a28[0xb38 - 0x920 - sizeof(RenderTargetDepth)] = {};
    TextureSamplerData reducedLinearDepth;       // +0x0b38: the same three of the reduced depth
    u8 reserved0c30[0xe38 - 0xb38 - sizeof(TextureSamplerData)] = {};
    TextureSamplerData reducedTextureB[2];       // +0x0e38
    u8 reserved1028[0x1218 - 0xe38 - 2 * sizeof(TextureSamplerData)] = {};
    const void* pReducedLevelPool = nullptr;     // +0x1218: null: there is no such level (meaning U)
    u8 reserved1220[0x1338 - 0x1220] = {};
    RenderTargetDepth reducedTextureC;           // +0x1338
    u8 reserved1440[0x1550 - 0x1338 - sizeof(RenderTargetDepth)] = {};
    TextureSamplerData quarterLinearDepth;       // +0x1550: a texture sampler (the name is a guess)
    u8 reserved1648[0x1850 - 0x1550 - sizeof(TextureSamplerData)] = {};
    TextureSamplerData unk1850[2];               // +0x1850: [1]: what the SSAO reads at a quarter of the depth's size
    u8 reserved1a40[0x1f68 - 0x1850 - 2 * sizeof(TextureSamplerData)] = {};
    TextureSamplerData unk1f68;                  // +0x1f68: a texture sampler the occlusion's blur reads (meaning U)
    u8 reserved2060[0x2a98 - 0x1f68 - sizeof(TextureSamplerData)] = {};
    UniformBlock viewBlock;                      // +0x2a98: uniform AglDepthBufferExView
    ShaderStorageBlock workBlock;                // +0x2b20: storage AglDepthBufferExWork
    ShaderStorageBlock occlusionData[2];         // +0x2bb0: storage AglOcclusionDepthData
    u32 gridSampleCount = 0;                     // +0x2cd0
    u32 unk2cd4 = 0;
    DepthGridSample* pGridSamples = nullptr;     // +0x2cd8: the depth grid read back
    DepthGridView gridView;                      // +0x2ce0: its camera
    u32 workCellCount = 0;                       // +0x2f20
    u32 unk2f24 = 0;
    DepthWorkCell* pWorkCells = nullptr;         // +0x2f28: the depth analysis read back
    f32 workDepths[3] = {};                      // +0x2f30
    f32 workRanges[4] = {};                      // +0x2f3c
    u32 workFrame = 0;                           // +0x2f4c
    sead::Frustum camera;                        // +0x2f50: the view's current frustum
    DepthGridView cameraView;                    // +0x31c0: of the camera
    nn::util::MatrixRowMajor4x3f lastInverseViews[2] = {};   // +0x3400: by slot
    f32 moveLimit = 0.0f;                        // +0x3460: a larger camera change counts
    f32 turnLimit = 0.0f;                        // +0x3464
    f32 fovyLimit = 0.0f;                        // +0x3468
    f32 moved = 0.0f;                            // +0x346c: the camera's last change: the distance, the angle, the fovy
    f32 turned = 0.0f;                           // +0x3470
    f32 fovyChanged = 0.0f;                      // +0x3474
    f32 limitScale = 0.0f;                       // +0x3478
    u8 unk347c[0x3480 - 0x347c] = {};
    DepthWorkListener workListener;              // +0x3480
    DepthGridRange ranges[MaxRanges] = {};       // +0x3530
    u8 rangeCount = 0;                           // +0x3560
    u8 unk3561[0x37b4 - 0x3561] = {};
    f32 ownRange = 0.0f;                         // +0x37b4: with Flag08_OwnRange
    f32 ownNear = 0.0f;                          // +0x37b8: with Flag08_OwnNear
    u32 gridX = 0;                               // +0x37bc
    u32 gridY = 0;                               // +0x37c0
    u32 workSize[2] = {};                        // +0x37c4: the cells of the analysis, its inverse is told too
    nn::util::MatrixRowMajor4x3f frameView = {};         // +0x37cc: the frame's camera
    nn::util::MatrixRowMajor4x4f frameProjection = {};   // +0x37fc

    // pass_occlusion_depth: the occluders' depth into a dynamic depth target of the grid's size (8 pixels a cell),
    // then the queries into it
    void DrawOcclusionDepth(DrawHolder& holder, OcclusionQueryContext& queries, const OcclusionDepthView& view);
    // depth_grid_current_frustum_set: the view's camera, and how far it went since the last (limitScale: of the limits)
    void SetCamera(f32 newLimitScale, const sead::Frustum& frustum);
    // depth_grid_frame_begin: the frame's camera, the other copy of the view block, the next slot
    void BeginFrame(const nn::util::MatrixRowMajor4x3f& view, const nn::util::MatrixRowMajor4x4f& projection);
    // report_reader_a: the last frame's depth grid from the GPU, else the one before it; the grid's camera and cells
    GUEST_REPLACE(report_reader_a) void ReadDepthGrid();
    // depth_grid_result_read: the depth analysis (the cells', the whole picture's and the ranges' depths); the listener
    // is told
    GUEST_REPLACE(depth_grid_result_read) void ReadDepthWork(u32 view);
    // The frame's depth grid (the cells and the grid's camera, staged from the view's occluder) into the occlusion data
    // of the current slot
    GUEST_REPLACE(depth_grid_camera_write) void WriteDepthGrid(const gsys::DepthGridStaging& staging);
    // depth_grid_pass_bind: the view, the work and (unless slot is -1) the occlusion data of the slot
    void BindDepthGrid(DrawHolder& holder, const ShaderProgram& program, u32 slot) const;
    // The occluders' boxes, one instance a cell, depth tested and not written, with the occlusion program's variation
    // of its first option's stride, when a grid was read and +0xc bit 5 is set
    GUEST_REPLACE(depth_grid_occluder_boxes_draw) void DrawOccluderBoxes(DrawHolder& holder) const;

private:
    void DrawOccluders(DrawHolder& holder) const;
    CameraChange CalcCameraChange(f32 newLimitScale, const sead::Frustum& frustum);
    void ReadDepthGridSlot(const ShaderStorageBlock& block, u32 writtenFrame, ReadFlag readFlags);
};
static_assert(NN_OFFSETOF(DepthBufferEx, currentSlot) == 0x13);
static_assert(NN_OFFSETOF(DepthBufferEx, pDepth) == 0x408);
static_assert(NN_OFFSETOF(DepthBufferEx, linearDepth) == 0x120);
static_assert(NN_OFFSETOF(DepthBufferEx, textureB) == 0x420);
static_assert(NN_OFFSETOF(DepthBufferEx, textureC) == 0x920);
static_assert(NN_OFFSETOF(DepthBufferEx, reducedLinearDepth) == 0xb38);
static_assert(NN_OFFSETOF(DepthBufferEx, reducedTextureB) == 0xe38);
static_assert(NN_OFFSETOF(DepthBufferEx, reducedTextureC) == 0x1338);
static_assert(NN_OFFSETOF(DepthBufferEx, unk1f68) == 0x1f68);
static_assert(NN_OFFSETOF(DepthBufferEx, viewBlock) == 0x2a98);
static_assert(NN_OFFSETOF(DepthBufferEx, workBlock) == 0x2b20);
static_assert(NN_OFFSETOF(DepthBufferEx, occlusionData) == 0x2bb0);
static_assert(NN_OFFSETOF(DepthBufferEx, frame) == 0x18);
static_assert(NN_OFFSETOF(DepthBufferEx, gridSampleCount) == 0x2cd0);
static_assert(NN_OFFSETOF(DepthBufferEx, gridView) == 0x2ce0);
static_assert(NN_OFFSETOF(DepthBufferEx, pWorkCells) == 0x2f28);
static_assert(NN_OFFSETOF(DepthBufferEx, workFrame) == 0x2f4c);
static_assert(NN_OFFSETOF(DepthBufferEx, workListener) == 0x3480);
static_assert(NN_OFFSETOF(DepthBufferEx, workSize) == 0x37c4);
static_assert(NN_OFFSETOF(DepthBufferEx, camera) == 0x2f50);
static_assert(NN_OFFSETOF(DepthBufferEx, flags0d) == 0x0d);
static_assert(NN_OFFSETOF(DepthBufferEx, lastInverseViews) == 0x3400);
static_assert(NN_OFFSETOF(DepthBufferEx, moveLimit) == 0x3460);
static_assert(NN_OFFSETOF(DepthBufferEx, ranges) == 0x3530);
static_assert(NN_OFFSETOF(DepthBufferEx, ownRange) == 0x37b4);
static_assert(NN_OFFSETOF(DepthBufferEx, gridX) == 0x37bc);
static_assert(NN_OFFSETOF(DepthBufferEx, frameView) == 0x37cc);

}  // namespace agl
