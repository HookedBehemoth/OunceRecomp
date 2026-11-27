// Verified against cull_grid_occluder 0x80822260..0x808226c4, cull_cpu_objects 0x808226e0..0x80823df8 and
// cull_occluder_proj_setup 0x80823e00..0x80824574 by line on 2026-11-27: 1 deviation fixed (B36: the fill's column
// test is the signed compare cx_end > cx_begin, not the wrapped difference > 0). Also tested by
// hr/port/tests/occluder_build (the engine emulated, every block reached but cull_occluder_proj_setup's B46, B47, B52,
// B54: the second normalise of an already normalised normal at infinite length, unreachable: its parts are <= ~1 or NaN)
//
// Ports:
//   cull_grid_occluder        0x80822260 (282 instructions)
//   cull_cpu_objects          0x808226e0 (1466 instructions)
//   cull_occluder_proj_setup  0x80823e00 (478 instructions)
// Translation unit: 0x80822260..0x80824570, three adjacent functions (the CPU occluder's build). Likely original unit
// (I): the occlusion system's CPU occluder, the same object cull/occluder_sphere.h tests (O+0x5c0.., +0x668..).
//
// The CPU occluder of one view, O = vd + 0x608 (vd = [L+0x138] + 0x5548 * view), built each frame from the GPU depth
// grid the engine reads back:
//   cull_grid_occluder(DBX, O): when the depth buffer's grid is valid (h[DBX+0x10] bit 1), O+0x510 = the grid's
//     W, H; a frustum (frustum class, 0x270 bytes) is built from the camera the grid was rendered with (view rows
//     DBX+0x2d20, near / far / fovy / aspect, the projection DBX+0x2d80 through frustum_from_projection) into the
//     producer frustum O+0x10; every grid sample g = f[[DBX+0x2cd8] + 8i + 4] gives |g| at [O+0x650][i] and g < 0
//     at [O+0x658][i]. Then cull_cpu_objects(O, DBX+0x2f50) (the current camera's frustum).
//   cull_cpu_objects(O, F): copies F into the current frustum O+0x280; (re)builds the pyramid level table when
//     flags bit 7; runs cull_occluder_proj_setup for both frustums; reprojects each producer cell's depth slab
//     (|g| .. |g| + thickness, the far plane for g >= 1) through the producer's per-column / per-row planes into the
//     current camera, rasterises the projected rectangle into O's W x H cells (sub x sub sub-samples, a 16-bit
//     coverage mask per cell, the largest covering slab far depth kept as the cell's); then marks the cells, keeps O's depth
//     range and the half-resolution pyramid levels.
//   cull_occluder_proj_setup(P, F, a): per-column and per-row edge planes of a frustum's NX x NY grid, and the
//     pixel scale / offset / log-depth constants the sphere test reads.
//
// Game state stays an input (GridDepthBuffer: the read-back grid is report_reader_a 0x80365f00's hand-over) and the
// engine functions that are not ported are hooks (below).
//
// Exactness notes: every fmadd / fmsub / fnmadd / fnmsub is a std::fma; fcsel gt / mi / lt / le / hi on NaN as the A64
// flags give them; scvtf, fcvtzs (a64.h fcvtzs_w), sdiv (by 0 gives 0), register shifts mod 32. The engine's ldadd
// (atomic) adds at B171 are plain adds here: exact while one thread runs the build (hr: the frame's single call).
#pragma once

#include <cstddef>
#include <cstdint>

namespace hr::port::cull::grid {

// ---- the objects --------------------------------------------------------------------------------------------------

/// The frustum class (0x270 bytes, vtable [g_84ca49f8] + 0x10 = 0x84b4a8f8): cull_grid_occluder's stack object and
/// the occluder's two copies (O+0x10, O+0x280); DBX+0x2f50 is one too (I: the current camera's). Layout exact.
/// Owner: frustum_from_projection 0x80360a60 writes the derived members.
struct Frustum {
    uint64_t vtable = 0;                    // +0x000 (a guest address; never copied by the occluder)
    float side_planes[4][4] = {};           // +0x008: four planes (n.xyz, d)
    float near_corners[4][3] = {};          // +0x048
    float far_corners[4][3] = {};           // +0x078
    float view[3][4] = {};                  // +0x0a8: the view matrix (rows)
    float inverse_view[3][4] = {};          // +0x0d8
    float view44[4][4] = {};                // +0x108: the view as 4x4, transposed (columns as rows), last row (0,0,0,1)
    float projection[4][4] = {};            // +0x148: rows of 4
    float inverse_projection[4][4] = {};    // +0x188
    float near_z = 0;                       // +0x1c8
    float far_z = 0;                        // +0x1cc
    float fovy = 0;                         // +0x1d0
    float aspect = 0;                       // +0x1d4
    float unk_1d8 = 0;                      // +0x1d8: 1.0 as built (meaning unknown)
    float tan_half_fovy = 0;                // +0x1dc
    float inv_tan_half_fovy = 0;            // +0x1e0
    float inv_depth_range = 0;              // +0x1e4: I: 1 / (far - near)
    float offset[2] = {};                   // +0x1e8
    float world_planes[6][4] = {};          // +0x1f0
    float aabb_min[3] = {};                 // +0x250
    float aabb_max[3] = {};                 // +0x25c
    uint16_t unk_268 = 0;                   // +0x268
    uint8_t pad_26a[6] = {};                // +0x26a: never written or copied
};
static_assert(offsetof(Frustum, side_planes) == 0x8);
static_assert(offsetof(Frustum, view) == 0xa8);
static_assert(offsetof(Frustum, inverse_view) == 0xd8);
static_assert(offsetof(Frustum, view44) == 0x108);
static_assert(offsetof(Frustum, projection) == 0x148);
static_assert(offsetof(Frustum, near_z) == 0x1c8);
static_assert(offsetof(Frustum, offset) == 0x1e8);
static_assert(offsetof(Frustum, world_planes) == 0x1f0);
static_assert(offsetof(Frustum, unk_268) == 0x268);
static_assert(sizeof(Frustum) == 0x270);

/// The bytes of a frustum the occluder copies: [+8, +0x26a) (four copies: 0x40 at +8, 0x60 at +0x48, 0x120 at
/// +0xa8 by 16-byte moves, 0xa2 at +0x1c8)
inline constexpr size_t kFrustumCopyBegin = 0x8;
inline constexpr size_t kFrustumCopyEnd = 0x26a;

/// A column or row entry of ProjSetup (0x30 bytes)
struct ProjEntry {
    float t[4] = {};          // +0x00: the two edge points' (a, b) pairs (column: x at t = u, row: y; see the port)
    float plane_a[4] = {};    // +0x10: the first edge plane (n.xyz, d)
    float plane_b[4] = {};    // +0x20: the second edge plane
};
static_assert(sizeof(ProjEntry) == 0x30);

/// The projection setup of one frustum (0xb0 bytes; O+0x4f0 for the producer, O+0x5a0 for the current)
struct ProjSetup {
    uint32_t column_count = 0;          // +0x00: the column array's bound (index >= it reads entry 0)
    uint32_t pad_04 = 0;
    ProjEntry* columns = nullptr;       // +0x08
    uint32_t row_count = 0;             // +0x10
    uint32_t pad_14 = 0;
    ProjEntry* rows = nullptr;          // +0x18
    int32_t nx = 0;                     // +0x20: the grid width (cells)
    int32_t ny = 0;                     // +0x24: the grid height
    float near_z = 0;                   // +0x28
    float far_z = 0;                    // +0x2c
    uint16_t nx_minus_1 = 0;            // +0x30
    uint16_t ny_minus_1 = 0;            // +0x32
    float scale_x = 0;                  // +0x34: projection[0][0] * nx / 2
    float scale_y = 0;                  // +0x38: ny / 2 * projection[1][1]
    float offset_x = 0;                 // +0x3c: nx / 2 * (1 - projection[0][2])
    float offset_y = 0;                 // +0x40: ny / 2 * (1 - projection[1][2])
    float projection[16] = {};          // +0x44: the frustum's +0x148 (64 bytes)
    uint8_t unk_84[0x18] = {};          // +0x84: not written here
    float neg_inv_near = 0;             // +0x9c: -1 / near
    float inv_log_base = 0;             // +0xa0: 1 / logf(log_base)
    float log_base = 0;                 // +0xa4: step + 1
    float step = 0;                     // +0xa8: 2 * tan_half_fovy / ny
    uint32_t pad_ac = 0;
};
static_assert(offsetof(ProjSetup, nx) == 0x20);
static_assert(offsetof(ProjSetup, projection) == 0x44);
static_assert(offsetof(ProjSetup, neg_inv_near) == 0x9c);
static_assert(sizeof(ProjSetup) == 0xb0);

/// A cell of the occluder's W x H grid (8 bytes; [O+0x668])
struct Cell {
    float depth = 0;      // +0: the nearest covering slab's far depth (memset 0 each frame, then min'd)
    uint16_t mask = 0;    // +4: the covered sub-samples (bit = x mod sub + (y mod sub) * sub)
    uint8_t marks = 0;    // +6: bit 0 full and depth >= far * 0.999, bit 1 not fully covered (depth = far)
    uint8_t flags = 0;    // +7: bits 0..1 / 2 from the occluder flags (see the port), OR'd per covering slab
};
static_assert(sizeof(Cell) == 8);

/// A cell of the depth pyramid (12 bytes; [O+0x6b8]); (-1, -1) is empty
struct PyramidCell {
    float min_depth = 0;   // +0
    float max_depth = 0;   // +4
    uint8_t flags = 0;     // +8
    uint8_t pad[3] = {};
};
static_assert(sizeof(PyramidCell) == 12);

/// A level of the depth pyramid (6 bytes; [O+0x6c8])
struct Level {
    uint16_t width = 0;    // +0
    uint16_t height = 0;   // +2
    uint16_t first = 0;    // +4: the level's first cell
};
static_assert(sizeof(Level) == 6);

/// A debug rectangle (0x20 bytes; [O+0x6f0], one per producer cell when flags bit 9)
struct DebugRect {
    float min[3] = {};     // +0x00: x, y, z
    float max[3] = {};     // +0x0c
    uint32_t zero[2] = {}; // +0x18: written 0 by the reset
};
static_assert(sizeof(DebugRect) == 0x20);

/// Bits of GridOccluder::flags (w[O+0])
namespace GridFlag {
inline constexpr uint32_t kGridValid = 1u << 0;        // set by cull_grid_occluder from h[DBX+0x10] bit 1
inline constexpr uint32_t kDisabled = 1u << 5;         // with bit 0: (flags & 0x21) == 1 builds
inline constexpr uint32_t kRebuildLevels = 1u << 7;    // the pyramid level table is rebuilt (and the bit cleared)
inline constexpr int kStatsBit = 8;                    // the per-frame stats and the timing
inline constexpr uint32_t kDebugRects = 1u << 9;       // a DebugRect per producer cell
inline constexpr int kFillBit = 11;                    // with sub > 1: whole cells inside a rectangle are filled
inline constexpr int kMarkShift = 12;                  // bits 12, 13: the cell flags the slabs OR in (see the port)
inline constexpr uint32_t kDepthFloor = 1u << 14;      // the slab far depth's floor O+0x670 applies
inline constexpr uint32_t kDebugRectsB = 1u << 19;     // also resets the debug rectangles (h[O+1] & 0x802)
}  // namespace GridFlag

/// The view's CPU occluder O = vd + 0x608 (0x738 bytes). Layout exact. Owner: the engine (the occlusion system's
/// setup allocates the arrays; cull_grid_occluder / cull_cpu_objects write the rest each frame).
struct GridOccluder {
    uint32_t flags = 0;                  // +0x000: see GridFlag
    int32_t pyramid_width = 0;           // +0x004: the next power of two of W (level table build)
    int32_t pyramid_height = 0;          // +0x008: of H
    uint32_t pad_0c = 0;
    Frustum producer;                    // +0x010: the camera the depth grid was rendered with (A)
    Frustum current;                     // +0x280: the camera the occluder is tested against (B)
    ProjSetup producer_proj;             // +0x4f0: nx, ny = the grid's GW, GH (O+0x510)
    ProjSetup current_proj;              // +0x5a0: nx, ny = W, H (O+0x5c0)
    float* grid_abs = nullptr;           // +0x650: |g| per producer cell
    uint8_t* grid_negative = nullptr;    // +0x658: g < 0 per producer cell
    uint64_t unk_660 = 0;
    Cell* cells = nullptr;               // +0x668: W x H
    float depth_floor = 0;               // +0x670: with GridFlag::kDepthFloor and >= 0: the slab far depth's floor
    float mark_near = 0;                 // +0x674: a slab nearer than it (<=) takes the bit 13 mark (< 0: near)
    float cull_near = 0;                 // +0x678: a slab whose near depth is below it is dropped (< 0: near)
    float margin = 0;                    // +0x67c: the rectangle's pixel margin
    float thickness = 0;                 // +0x680: the slab thickness in producer depth units (< 0: 1.0)
    uint8_t unk_684[0xc] = {};
    float stats[4] = {};                 // +0x690: the cell counts / (W * H) (full-and-far, partial, 0, flags clear)
    float min_depth = 0;                 // +0x6a0
    float max_depth = 0;                 // +0x6a4
    uint8_t cell_flags = 0;              // +0x6a8: the OR of every cell's flags
    uint8_t pad_6a9[7] = {};
    uint32_t pyramid_count = 0;          // +0x6b0: the pyramid array's bound
    uint32_t pad_6b4 = 0;
    PyramidCell* pyramid = nullptr;      // +0x6b8
    uint32_t level_capacity = 0;         // +0x6c0: the level array's bound
    uint32_t pad_6c4 = 0;
    Level* levels = nullptr;             // +0x6c8
    uint64_t unk_6d0 = 0;
    uint8_t level_count = 0;             // +0x6d8
    uint8_t max_levels = 0;              // +0x6d9
    uint8_t top_level = 0;               // +0x6da: min(level_count, max_levels) - 1
    uint8_t unk_6db = 0, unk_6dc = 0;
    uint8_t sub = 0;                     // +0x6dd: sub-samples per cell side
    uint8_t unk_6de = 0, unk_6df = 0;    // +0x6de: the sphere test's projection mode (cull/occluder_sphere.h)
    uint64_t start_tick = 0;             // +0x6e0
    uint32_t rect_count = 0;             // +0x6e8: the debug rectangle array's bound
    uint32_t pad_6ec = 0;
    DebugRect* rects = nullptr;          // +0x6f0
    uint32_t time_us = 0;                // +0x6f8: the build's microseconds (flags bit 8)
    uint32_t unk_6fc = 0;
    uint32_t stat_pairs[6][2] = {};      // +0x700: [k][0] = last frame's [k][1]; [0][1] gets the sub-sample count
    uint64_t grid_size = 0;              // +0x730: W | H << 32 at the last level table build
};
static_assert(offsetof(GridOccluder, producer) == 0x10);
static_assert(offsetof(GridOccluder, current) == 0x280);
static_assert(offsetof(GridOccluder, producer_proj) == 0x4f0);
static_assert(offsetof(GridOccluder, current_proj) == 0x5a0);
static_assert(offsetof(GridOccluder, grid_abs) == 0x650);
static_assert(offsetof(GridOccluder, cells) == 0x668);
static_assert(offsetof(GridOccluder, depth_floor) == 0x670);
static_assert(offsetof(GridOccluder, stats) == 0x690);
static_assert(offsetof(GridOccluder, cell_flags) == 0x6a8);
static_assert(offsetof(GridOccluder, pyramid_count) == 0x6b0);
static_assert(offsetof(GridOccluder, levels) == 0x6c8);
static_assert(offsetof(GridOccluder, level_count) == 0x6d8);
static_assert(offsetof(GridOccluder, sub) == 0x6dd);
static_assert(offsetof(GridOccluder, start_tick) == 0x6e0);
static_assert(offsetof(GridOccluder, rects) == 0x6f0);
static_assert(offsetof(GridOccluder, time_us) == 0x6f8);
static_assert(offsetof(GridOccluder, stat_pairs) == 0x700);
static_assert(offsetof(GridOccluder, grid_size) == 0x730);
static_assert(sizeof(GridOccluder) == 0x738);

/// A sample of the read-back depth grid ([DBX+0x2cd8], 8 bytes; report_reader_a 0x80365f00 fills it)
struct GridSample {
    uint32_t unk0 = 0;   // +0: not read here
    float depth = 0;     // +4: g (the sign and |g| are kept apart)
};

/// The inputs cull_grid_occluder reads from agl::utl::DepthBufferEx DBX ([[L+0x1b70]+0x10] + 0x53d8 * view + 0x1c0).
/// Not the engine layout (DBX is far larger); each field names its offset. Owner: report_reader_a 0x80365f00 (the
/// grid, its camera and +0x10 bits 0, 1) and the depth grid's frame setup.
struct GridDepthBuffer {
    uint16_t state = 0;                       // +0x10: bit 1 the grid is valid
    const GridSample* grid = nullptr;         // +0x2cd8: GW x GH samples
    float near_z = 0;                         // +0x2ce0
    float far_z = 0;                          // +0x2ce4
    float aspect = 0;                         // +0x2ce8
    const void* offset_arg = nullptr;         // &DBX+0x2cf0: frustum_from_projection's offset argument (passed on)
    float fovy = 0;                           // +0x2d18
    float view[3][4] = {};                    // +0x2d20: the grid camera's view rows
    const void* projection_arg = nullptr;     // &DBX+0x2d80: frustum_from_projection's projection argument
    const Frustum* camera = nullptr;          // &DBX+0x2f50: the current camera's frustum (cull_cpu_objects' a1)
    int32_t grid_width = 0;                   // +0x37bc: GW
    int32_t grid_height = 0;                  // +0x37c0: GH
};

/// Bit of GridDepthBuffer::state
inline constexpr uint16_t kGridStateValid = 1u << 1;

// ---- the integration (hooks) ----------------------------------------------------------------------------------------

/// mtx34_inverse 0x8035d5a0 (out, in): the 3x4 inverse by cofactors; false (out unwritten, I) when singular
bool mtx34_inverse(float out[3][4], const float in[3][4]);
/// frustum_from_projection 0x80360a60 (s0 near, s1 far, s2 fovy, s3 aspect, x0 frustum, x1 projection, x2 offset)
void frustum_from_projection(float near_z, float far_z, float fovy, float aspect, Frustum& f, const void* projection,
                             const void* offset);
/// nn::os::GetSystemTick
uint64_t os_get_system_tick();
/// f_83335b80 (&ticks): the ticks as microseconds, F = nn::os::GetSystemTickFrequency() (static-cached), all int64
/// with sdiv (toward zero): |t| <= 9223372036854 (INT64_MAX / 10^6): t * 1000000 / F; else |t| <= 9223372036854775
/// (INT64_MAX / 1000): t * 1000 / F * 1000; else t / F * 1000000 (the bounds by the unsigned compares at 0x83335bb4 and
/// 0x83335c20). Only the stats (GridFlag::kStatsBit) read its result (O+0x6f8)
int64_t os_ticks_to_microseconds(int64_t ticks);

// ---- the functions --------------------------------------------------------------------------------------------------

/// cull_occluder_proj_setup 0x80823e00: P's column / row entries and constants from f; `a` (s0) is 0 at both calls
void cull_occluder_proj_setup(ProjSetup& p, const Frustum& f, float a);
/// cull_cpu_objects 0x808226e0: the occluder build against the current camera's frustum
void cull_cpu_objects(GridOccluder& o, const Frustum& camera);
/// cull_grid_occluder 0x80822260
void cull_grid_occluder(const GridDepthBuffer& dbx, GridOccluder& o);

}  // namespace hr::port::cull::grid
