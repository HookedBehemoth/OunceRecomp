// The depth grid's uniform block (AglDepthBufferExView)

#include "agl/agl_DepthBufferDraw.h"
#include "nn/util/util_Math.h"
#include "nn/util/util_MinMax.h"

namespace agl {

namespace {

/// A size, and one over it
struct TexelSize {
    f32 width = 0.0f;
    f32 height = 0.0f;
    f32 invWidth = 0.0f;
    f32 invHeight = 0.0f;
};

struct DepthGridConstants {
    DepthGridView camera;                                          // +0x000
    nn::util::MatrixRowMajor4x3f frameView = {};                   // +0x240
    nn::util::MatrixRowMajor4x4f frameProjection = {};             // +0x270
    nn::util::MatrixRowMajor4x3f toFrameView = {};                 // +0x2b0: from the last camera's view
    TexelSize fullSize;                                            // +0x2e0
    TexelSize halfSize;                                            // +0x2f0
    u32 grid[2] = {};                                              // +0x300
    f32 invGrid[2] = {};                                           // +0x308
    s32 cellSize[2] = {};                                          // +0x310: in pixels of the range's size
    f32 invPixels[2] = {};                                         // +0x318
    u32 analyzeDivideNum[2] = {};                                  // +0x320: the work size (mAnalyzeDivideNumInv's)
    f32 invAnalyzeDivideNum[2] = {};                               // +0x328: mAnalyzeDivideNumInv
    f32 scaleHalf = 0.0f;                                          // +0x330
    f32 scaleQuarter = 0.0f;                                       // +0x334
    u32 frame = 0;                                                 // +0x338
    f32 range = 0.0f;                                              // +0x33c
    f32 nearZ = 0.0f;                                              // +0x340
    u32 rangeCount = 0;                                            // +0x344
    u32 unk348[2] = {};                                            // +0x348
    nn::util::Float4 ranges[DepthBufferEx::MaxRanges] = {};        // +0x350
};
static_assert(NN_OFFSETOF(DepthGridConstants, toFrameView) == 0x2b0);
static_assert(NN_OFFSETOF(DepthGridConstants, grid) == 0x300);
static_assert(NN_OFFSETOF(DepthGridConstants, scaleHalf) == 0x330);
static_assert(NN_OFFSETOF(DepthGridConstants, ranges) == 0x350);
static_assert(sizeof(DepthGridConstants) == 0x390);

TexelSize MakeTexelSize(const DepthLevel& level) {
    const f32 width = static_cast<f32>(static_cast<s32>(level.width));
    const f32 height = static_cast<f32>(static_cast<s32>(level.height));
    return {width, height, 1.0f / width, 1.0f / height};
}

s32 Half(u32 size) { return nn::util::Max(static_cast<s32>(size) / 2, 1); }

s32 GetCellSize(s32 pixels, u32 cells) { return cells == 0 ? 1 : nn::util::Max(pixels / static_cast<s32>(cells), 1); }

f32 Invert(u32 value) { return 1.0f / static_cast<f32>(static_cast<s32>(value)); }

/// (each row fused and in the engine's order)
void Multiply(nn::util::MatrixRowMajor4x3f& out, const nn::util::MatrixRowMajor4x3f& a, const nn::util::MatrixRowMajor4x3f& b) {
    for (s32 row = 0; row < 3; ++row) {
        const f32* pRow = a.m[row];
        for (s32 i = 0; i < 4; ++i) {
            const f32 sum = nn::util::math::fma(b.m[2][i], pRow[2], nn::util::math::fma(b.m[1][i], pRow[1], b.m[0][i] * pRow[0]));
            out.m[row][i] = (i == 3 ? pRow[3] : 0.0f) + sum;
        }
    }
}

}  // namespace

void DepthBufferDraw::WriteConstants() {
    auto& buffer = reinterpret_cast<DepthBufferEx&>(*this);
    const DepthGridView& camera = buffer.cameraView;
    DepthGridConstants constants;
    constants.camera = camera;
    constants.frameView = buffer.frameView;
    constants.frameProjection = buffer.frameProjection;
    Multiply(constants.toFrameView, buffer.frameView, buffer.lastInverseViews[buffer.previousSlot]);

    constants.fullSize = MakeTexelSize(levels[0]);
    constants.halfSize = MakeTexelSize(levels[1]);
    constants.grid[0] = gridX;
    constants.grid[1] = gridY;
    constants.invGrid[0] = Invert(gridX);
    constants.invGrid[1] = Invert(gridY);
    const s32 level = rangeLevel == RangeLevel_Full ? 0 : rangeLevel == RangeLevel_Half ? 1 : 2;
    const s32 pixelsX = Half(levels[level].width);
    const s32 pixelsY = Half(levels[level].height);
    constants.cellSize[0] = GetCellSize(pixelsX, gridX);
    constants.cellSize[1] = GetCellSize(pixelsY, gridY);
    constants.invPixels[0] = 1.0f / static_cast<f32>(pixelsX);
    constants.invPixels[1] = 1.0f / static_cast<f32>(pixelsY);
    for (s32 i = 0; i < 2; ++i) {
        constants.analyzeDivideNum[i] = buffer.workSize[i];
        constants.invAnalyzeDivideNum[i] = Invert(buffer.workSize[i]);
    }

    const f32 invTan = 1.0f / camera.tanHalfFovy;
    const f32 depthScale = (flags & nn::util::ToUnderlying(DepthBufferExFlag::FarOverNear)) != 0 ? camera.rangeDivNear : 1.0f;
    constants.scaleHalf = levels[1].scale * invTan * depthScale;
    constants.scaleQuarter = invTan * levels[2].scale * depthScale;
    constants.frame = buffer.frame;
    constants.range = (flags & nn::util::ToUnderlying(DepthBufferExFlag::OwnRange)) != 0 ? buffer.ownRange : camera.range;
    constants.nearZ = (flags & nn::util::ToUnderlying(DepthBufferExFlag::OwnNear)) != 0 ? buffer.ownNear : camera.nearZ;
    constants.rangeCount = buffer.rangeCount;
    for (u32 i = 0; i < buffer.rangeCount; ++i) {
        const DepthGridRange& range = buffer.ranges[i];
        constants.ranges[i] = nn::util::Float4{range.position[0], range.position[1], static_cast<f32>(range.unk08), 0.0f};
    }

    nn::util::CopyMemory(buffer.viewBlock.GetMemberData(0), &constants, sizeof(constants));
    buffer.viewBlock.FlushCurrentCopy();
    buffer.frame += 1;
}

}  // namespace agl
