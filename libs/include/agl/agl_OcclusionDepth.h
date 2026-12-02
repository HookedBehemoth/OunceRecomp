#pragma once

#include "agl/agl_DrawContext.h"
#include "nn/types.h"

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

struct OcclusionDepthInput {
    bool enableColourTarget = false;
    bool enableOccluderDraw = false;
    u8 resultSlot = 0u;
    u32 gridX = 0u;
    u32 gridY = 0u;
    s32 viewportMode = 0;
    u32 quadIndexCount = 0u;
};

struct OcclusionDepthPlan {
    u32 targetWidth = 1u;
    u32 targetHeight = 1u;
    bool hasColourTarget = false;
    ViewportBounds viewport{};
    u32 clearMask = 0x100u;
    f32 clearDepth = 1.0f;
    bool drawOccluder = false;
    u32 occluderInstanceCount = 0u;
    u8 occluderSlot = 0u;
};

OcclusionDepthPlan BuildOcclusionDepthPlan(const OcclusionDepthInput& in);

struct OcclusionQueryEntry {
    bool isDefaultTest = true;
    bool isDefaultProgram = true;
    bool isDefaultBind = true;
    bool isDefaultDraw = true;
    u16 reportC = 0u;
    u8 reportF = 0u;
    u8 kind = 0u;
    u16 viewMask = 0u;
    u32 markCount = 0u;
    u64 reportAddress = 0u;
};

struct OcclusionQueryInput {
    bool hasQuerySet = false;
    u32 queryFlags = 0u;
    u32 queryCount = 0u;
    const OcclusionQueryEntry* pEntries = nullptr;
    const u32* pUnitMeshCounts = nullptr;  // 3 entries (kinds 0..2)
    u8 view = 0u;
    bool colourTarget = false;
};

struct OcclusionQueryDraw {
    u32 objectIndex = 0u;
    u32 meshKind = 0u;
    bool drawMesh = false;
    u32 markIndex = 0u;
    u64 reportAddress = 0u;
};

struct OcclusionQueryPlan {
    bool run = false;
    bool depthTest = true;
    bool depthWrite = false;
    bool depthClamp = true;
    u32 colorWriteMask = 0u;
    u32 drawCount = 0u;
    u32 nonDefaultCount = 0u;
    u8 queryStatusFlags = 2u;
};

OcclusionQueryPlan BuildOcclusionQueryPlan(const OcclusionQueryInput& in,
                                           OcclusionQueryDraw* pOutDraws,
                                           u32 maxDraws);

// The occlusion depth buffer (DepthBufferEx): the occluders' depth grid and the occlusion data the views read
struct DepthBufferEx {
    u8 unk0000[0x0d] = {};
    u8 flags0d = 0;                              // +0x000d (bit 6: a colour target)
    u8 unk000e[2] = {};
    u16 flags10 = 0;                             // +0x0010 (bit 1: the occluder draw)
    u8 unk0012 = 0;
    u8 currentSlot = 0;                          // +0x0013: the occlusion data written this frame
    u8 previousSlot = 0;                         // +0x0014: the one the occluders read
    u8 unk0015[0x2a98 - 0x15] = {};
    UniformBlock viewBlock;                      // +0x2a98: uniform AglDepthBufferExView
    ShaderStorageBlock workBlock;                // +0x2b20: storage AglDepthBufferExWork
    ShaderStorageBlock occlusionData[2];         // +0x2bb0: storage AglOcclusionDepthData
    u8 unk2cd0[0x37bc - 0x2cd0] = {};
    u32 gridX = 0;                               // +0x37bc
    u32 gridY = 0;                               // +0x37c0
};
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Winvalid-offsetof"
#endif
static_assert(NN_OFFSETOF(DepthBufferEx, currentSlot) == 0x13);
static_assert(NN_OFFSETOF(DepthBufferEx, viewBlock) == 0x2a98);
static_assert(NN_OFFSETOF(DepthBufferEx, workBlock) == 0x2b20);
static_assert(NN_OFFSETOF(DepthBufferEx, occlusionData) == 0x2bb0);
static_assert(NN_OFFSETOF(DepthBufferEx, gridX) == 0x37bc);
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif

}  // namespace agl
