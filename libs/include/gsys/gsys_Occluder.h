#pragma once

#include <cfloat>

#include "engine/engine_Boundary.h"
#include "nn/types.h"
#include "nn/util/util_MathTypes.h"
#include "sead/sead_Frustum.h"

namespace agl {
struct DepthBufferEx;
struct DrawHolder;
class RenderBuffer;
struct Viewport;
class UniformBlock;
}
namespace sead {
class Heap;
}

namespace gsys {

struct GridProjEntry {
    f32 t[4];            // +0x00 (not initialised)
    f32 planeA[4] = {1.0f, 0.0f, 0.0f, 0.0f};  // +0x10
    f32 planeB[4] = {1.0f, 0.0f, 0.0f, 0.0f};  // +0x20
};
static_assert(sizeof(GridProjEntry) == 0x30);

struct GridProjSetup {
    u32 columnCount = 0;            // +0x00
    u32 pad04 = 0;                  // +0x04
    GridProjEntry* pColumns = nullptr;  // +0x08
    u32 rowCount = 0;               // +0x10
    u32 pad14 = 0;                  // +0x14
    GridProjEntry* pRows = nullptr; // +0x18
    s32 nx = 0;                     // +0x20
    s32 ny = 0;                     // +0x24
    f32 nearZ = 0.0f;               // +0x28
    f32 farZ = 0.0f;                // +0x2c
    u16 nxMinus1 = 0;               // +0x30
    u16 nyMinus1 = 0;               // +0x32
    f32 scaleX = 0.0f;              // +0x34
    f32 scaleY = 0.0f;              // +0x38
    f32 offsetX = 0.0f;             // +0x3c
    f32 offsetY = 0.0f;             // +0x40
    nn::util::MatrixRowMajor4x4f projection = {};  // +0x44
    u8 reserved84[0x18] = {};       // +0x84
    f32 negInvNear = 0.0f;          // +0x9c
    f32 invLogBase = 0.0f;          // +0xa0
    f32 logBase = 0.0f;             // +0xa4
    f32 step = 0.0f;                // +0xa8
    u32 padAc = 0;                  // +0xac

    /// The grid's size, its columns and rows allocated
    void Create(s32 width, s32 height, sead::Heap* pHeap);
    void SetSize(s32 width, s32 height) {
        nx = width;
        ny = height;
    }
};
static_assert(NN_OFFSETOF(GridProjSetup, nx) == 0x20);
static_assert(NN_OFFSETOF(GridProjSetup, projection) == 0x44);
static_assert(NN_OFFSETOF(GridProjSetup, negInvNear) == 0x9c);
static_assert(sizeof(GridProjSetup) == 0xb0);

struct GridCell {
    f32 depth = 0.0f;  // +0x00
    u16 mask = 0;      // +0x04
    u8 marks = 0;      // +0x06
    u8 flags = 0;      // +0x07
};
static_assert(sizeof(GridCell) == 8);

struct GridPyramidCell {
    f32 minDepth = 0.0f;  // +0x00
    f32 maxDepth = 0.0f;  // +0x04
    u8 flags = 0;         // +0x08
    u8 pad[3];            // +0x09 (not initialised)
};
static_assert(sizeof(GridPyramidCell) == 12);

struct GridPyramidLevel {
    u16 width = 0;   // +0x00
    u16 height = 0;  // +0x02
    u16 first = 0;   // +0x04
};
static_assert(sizeof(GridPyramidLevel) == 6);

struct GridDebugRect {
    f32 min[3] = {FLT_MAX, FLT_MAX, FLT_MAX};      // +0x00
    f32 max[3] = {-FLT_MAX, -FLT_MAX, -FLT_MAX};   // +0x0c
    u32 zero[2] = {};   // +0x18
};
static_assert(sizeof(GridDebugRect) == 0x20);

namespace GridOccluderFlag {
constexpr u32 kGridValid = 1u << 0;
constexpr s32 kNoUndecidedBit = 1;
constexpr u32 kDisabled = 1u << 5;
constexpr u32 kRebuildLevels = 1u << 7;
constexpr s32 kStatsBit = 8;
constexpr u32 kDebugRects = 1u << 9;
constexpr s32 kFillBit = 11;
constexpr s32 kMarkShift = 12;
constexpr u32 kDepthFloor = 1u << 14;
constexpr u32 kDebugDraw = 1u << 15;   // the cells are shown
constexpr u32 kDebugRectsB = 1u << 19;
}  // namespace GridOccluderFlag

namespace OccluderResult {
constexpr u32 kNotProvenVisible = 1u << 0;
constexpr u32 kCellBitsMask = 3u << 1;
}  // namespace OccluderResult

struct OccluderRect {
    s32 x0 = 0;
    s32 y0 = 0;
    s32 x1 = 0;
    s32 y1 = 0;
};
static_assert(sizeof(OccluderRect) == 0x10);

enum class OccluderProjectionMode : u8 {
    kPerspective = 0,
    kMode1 = 1,
    kMode2 = 2,
};

struct GridOccluder {
    u32 flags = 0;                         // +0x000
    s32 pyramidWidth = 0;                  // +0x004
    s32 pyramidHeight = 0;                 // +0x008
    u32 pad0c = 0;                         // +0x00c
    sead::Frustum producer{};              // +0x010
    sead::Frustum current{};               // +0x280
    GridProjSetup producerProj{};          // +0x4f0
    GridProjSetup currentProj{};           // +0x5a0
    f32* pGridAbs = nullptr;               // +0x650
    u8* pGridNegative = nullptr;           // +0x658
    u32 cellCount = 0;                     // +0x660
    u32 pad664 = 0;
    GridCell* pCells = nullptr;            // +0x668
    f32 depthFloor = 0.0f;                 // +0x670
    f32 markNear = 0.0f;                   // +0x674
    f32 cullNear = 0.0f;                   // +0x678
    f32 margin = 0.0f;                     // +0x67c
    f32 thickness = 0.0f;                  // +0x680
    f32 shownNear = 0.0f;                  // +0x684: the cells shown (kDebugDraw): those deeper than it (-1: the camera's near)
    f32 shownFar = 0.0f;                   // +0x688: and nearer than it (-1: the camera's far)
    f32 shownDepthOffset = 0.0f;           // +0x68c: added to a shown cell's depth
    f32 stats[4] = {};                     // +0x690
    f32 minDepth = 0.0f;                   // +0x6a0
    f32 maxDepth = 0.0f;                   // +0x6a4
    u8 cellFlags = 0;                      // +0x6a8
    u8 pad6a9[7] = {};                     // +0x6a9
    u32 pyramidCount = 0;                  // +0x6b0
    u32 pad6b4 = 0;                        // +0x6b4
    GridPyramidCell* pPyramid = nullptr;   // +0x6b8
    u32 levelCapacity = 0;                 // +0x6c0
    u32 pad6c4 = 0;                        // +0x6c4
    GridPyramidLevel* pLevels = nullptr;   // +0x6c8
    u64 reserved6d0 = 0;                   // +0x6d0
    u8 levelCount = 0;                     // +0x6d8
    u8 maxLevels = 0;                      // +0x6d9
    u8 topLevel = 0;                       // +0x6da
    u8 reserved6db = 0;                    // +0x6db
    u8 reserved6dc = 0;                    // +0x6dc
    u8 sub = 0;                            // +0x6dd
    OccluderProjectionMode projectionMode = OccluderProjectionMode::kPerspective;  // +0x6de
    u8 cornerPoints = 0;                   // +0x6df
    u64 startTick = 0;                     // +0x6e0
    u32 rectCount = 0;                     // +0x6e8
    u32 pad6ec = 0;                        // +0x6ec
    GridDebugRect* pRects = nullptr;       // +0x6f0
    u32 timeUs = 0;                        // +0x6f8
    u32 reserved6fc = 0;                   // +0x6fc
    u32 statPairs[6][2] = {};              // +0x700
    u64 gridSize = 0;                      // +0x730

    /// The occluder of a grid of the size, its memory allocated (the debug rectangles only with a heap for them)
    void Create(s32 width, s32 height, sead::Heap* pHeap, sead::Heap* pDebugHeap);
    /// The cells shown (kDebugDraw), each a quad in its place in the viewport, at its depth from the current camera: the
    /// open cells between the shown near and far
    GUEST_REPLACE(grid_occluder_draw) void Draw(agl::DrawHolder& holder, const agl::RenderBuffer& buffer,
                                               const agl::Viewport& viewport) const;
    /// A view-space box (its centre, its half extents in the world turned by the current view) against the occluder:
    /// its eight corners' cell rectangle through TestOccluderRect at the nearest depth
    GUEST_REPLACE(cull_occluder_box_test) u32 TestViewBox(f32 nearest, const nn::util::Float3& centre,
                                                          const nn::util::Float3& half) const;
    /// A world box (min, max) against the occluder: 1 unless it is proven hidden (TestOccluderRect's 1); the box's
    /// rectangle by its corners (cornerPoints 1) or at its far and near depths
    GUEST_REPLACE(cull_occluder_aabb_test) u32 TestBox(f32 minX, f32 minY, f32 minZ, f32 maxX, f32 maxY, f32 maxZ) const;
};
static_assert(NN_OFFSETOF(GridOccluder, producer) == 0x010);
static_assert(NN_OFFSETOF(GridOccluder, current) == 0x280);
static_assert(NN_OFFSETOF(GridOccluder, producerProj) == 0x4f0);
static_assert(NN_OFFSETOF(GridOccluder, currentProj) == 0x5a0);
static_assert(NN_OFFSETOF(GridOccluder, pGridAbs) == 0x650);
static_assert(NN_OFFSETOF(GridOccluder, pCells) == 0x668);
static_assert(NN_OFFSETOF(GridOccluder, depthFloor) == 0x670);
static_assert(NN_OFFSETOF(GridOccluder, stats) == 0x690);
static_assert(NN_OFFSETOF(GridOccluder, cellFlags) == 0x6a8);
static_assert(NN_OFFSETOF(GridOccluder, pyramidCount) == 0x6b0);
static_assert(NN_OFFSETOF(GridOccluder, pLevels) == 0x6c8);
static_assert(NN_OFFSETOF(GridOccluder, levelCount) == 0x6d8);
static_assert(NN_OFFSETOF(GridOccluder, sub) == 0x6dd);
static_assert(NN_OFFSETOF(GridOccluder, startTick) == 0x6e0);
static_assert(NN_OFFSETOF(GridOccluder, pRects) == 0x6f0);
static_assert(NN_OFFSETOF(GridOccluder, timeUs) == 0x6f8);
static_assert(NN_OFFSETOF(GridOccluder, statPairs) == 0x700);
static_assert(NN_OFFSETOF(GridOccluder, gridSize) == 0x730);
static_assert(sizeof(GridOccluder) == 0x738);

struct OccluderTimer {
    u64 (*pGetSystemTick)() = nullptr;
    s64 (*pTicksToMicroseconds)(s64 ticks) = nullptr;
};

constexpr usize DepthGridMaxCells = 0x900u;

struct DepthGridStaging {
    s32 width = 0;                          // +0x00
    s32 height = 0;                         // +0x04
    f32 invWidth = 0.0f;                    // +0x08
    f32 invHeight = 0.0f;                   // +0x0c
    u8 pad10[0x10] = {};                    // +0x10
    f32 cells[DepthGridMaxCells] = {};      // +0x20
};
static_assert(NN_OFFSETOF(DepthGridStaging, cells) == 0x20);
static_assert(sizeof(DepthGridStaging) == 0x2420);

void SetupOccluderProjection(GridProjSetup& setup, const sead::Frustum& frustum, f32 marginFraction);
void BuildOccluderCpuObjects(GridOccluder& occ, const sead::Frustum& camera, const OccluderTimer* pTimer = nullptr);
void BuildGridOccluder(const agl::DepthBufferEx& depthBuffer, GridOccluder& occ, const OccluderTimer* pTimer = nullptr);
void StageDepthGrid(const GridOccluder& occ, DepthGridStaging& staging);

void CalcOccluderRectPoints(const GridProjSetup& proj, OccluderRect& rect, const nn::util::Float3* pPoints, s32 count);
/// The cell rectangle of a view-space sphere (mode 0, a radius per axis): its box projected at its near and far depths
void CalcOccluderRectPerspective(const GridProjSetup& proj, OccluderRect& rect, const nn::util::Float3& center,
                                 const nn::util::Float3& radius);
/// Mode 1: the rectangle of two corners across the line of sight to the sphere's centre
void CalcOccluderRectMode1(const GridProjSetup& proj, OccluderRect& rect, const nn::util::Float3& center, f32 radius);
/// Mode 2: mode 0's rectangle without the rows and columns whose planes the sphere does not reach
void CalcOccluderRectMode2(const GridProjSetup& proj, OccluderRect& rect, const nn::util::Float3& center,
                           const nn::util::Float3& radius);
u32 TestOccluderRect(const GridOccluder& occ, const OccluderRect& rect, f32 nearestDepth);
u32 TestOccluderSphere(const GridOccluder& occ, const sead::Sphere3f& viewSphere, f32 nearestDepth,
                       const OccluderRect& fallbackRect = {});
/// The box proven hidden (TestBox 0)
bool IsOccluderBoxOccluded(const GridOccluder& occ, const sead::CullBox& box);

}  // namespace gsys
