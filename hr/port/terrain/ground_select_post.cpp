// Verified against 0x807f8ad0 .. 0x807f9944, 0x807f9a54 .. 0x807fad70, 0x807fae40 .. 0x807faff4 by line on 2026-11-27: 2 deviations fixed; work parts edit checked on 2026-11-27: 0 deviations
//   tera_ground_link_neighbours_grid: the csel round copies (width, cell ix, coarser ix) and the cell fill's second
//   unrolled copy (iz) give t - 1 on a NaN frac, not the truncation (round_half_away_nan_low)
//   tera_ground_link_neighbours_grid: the cell indices' 32-bit madd wraps (madd32) instead of signed-overflow UB
// The Ground stage's selection after the walk: the externs of terrain/ground_select.h inside tera_ground_select
// (0x807f75e0..0x807fad78) and the seam list sort f_807fae40 (0x807fae40..0x807faff8) after it. Unit: the Ground
// stage class of TeraTerrain (I), the same as ground_select.cpp. Defines:
//   tera_ground_link_neighbours_grid  0x807f8ad0..0x807f9944 (+ its out-of-line blocks 0x807f9024, 0x807f9028..
//                                     0x807f9078, 0x807f907c..0x807f9120, 0x807f9b24..0x807f9bf0, 0x807f9bf4..
//                                     0x807f9c24, 0x807f9c68, 0x807fa040..0x807fa07c): replaced the declared
//                                     tera_ground_link_neighbours, whose signature cannot hand the grid on
//   tera_ground_stitch_heights        0x807f9c74..0x807f9f9c (the declared extern)
//   tera_ground_leaf_textures_grid    0x807f9a54..0x807fa4c8 without the decrement's blocks (+ 0x807fad84..
//                                     0x807fadf8): replaced the declared tera_ground_leaf_textures, which cannot
//                                     carry the heap grid it frees
//   tera_ground_seams_and_rows        0x807fa4cc..0x807fad70 (+ 0x807fadfc..0x807fae0c; the declared extern)
//   tera_seam_list_sort               0x807fae40 (f_807fae40)
// tera_ground_work_create / _destroy (0x807f8614..0x807f88c4 with 0x807f9124..0x807f9438, 0x807fa080..0x807fa094;
// 0x807f898c..0x807f8ac4) are in work_heap.cpp.
//
// What the phases decide (C unless marked):
// - link_neighbours: every leaf record goes into a per-level grid of cells of its own size (16 levels, 40 x 40
//   cells at most), the grid spanning the level's leaf centres. Same-level cells next to each other link both ways
//   (TeraRecord::neighbours: -z, -x, +x, +z). Then, per level from the deepest, each leaf still missing a link looks
//   it up in coarser levels: only the next coarser one, or with view mode_3d bit 0 all of them down to level 0. A
//   coarser neighbour is taken only where the leaf touches the coarser cell's edge (its index bits below the level
//   difference all 0 for -x / -z, all 1 for +x / +z). The search stops once all four links are set.
// - stitch_heights (view mode_3d bit 0): a leaf's corner heights along each edge become the neighbour's edge heights
//   interpolated at the leaf's corners; same-size neighbours first, then the others (so the coarser edge wins).
// - leaf_textures: each leaf's uv (record +0x30..+0x38) is re-anchored to its first ancestor whose second residency
//   bit is set and stored back as halves; then from there the first ancestor whose resource for the stage's
//   descriptor is resident and ready gives the texture placement at +0x20..+0x28 (TeraRecordTexture).
// - seams_and_rows: a seam is recorded for a leaf and a neighbour when their texture nodes differ and the textures
//   do not line up (seam_needed); the z sides go to the list at +0xb0, the x sides to +0xc0, each sorted. Then the
//   LOD rows (+0x230), the view class scale / bias (+0x338), the tile and resolution constants (+0x360..+0x3f8) and
//   the frame's uniform buffer copies (+0x138, +0x1c0) are written.
// U: the meaning of the second residency bit, of the seam pool's +0x18, of the stage's +0x118 / +0x11c, and what the
// buffers' vfunc +0x28 returns.
//
// Inputs hr must supply (I): the records and their neighbour links come from the walk; the stage's seam lists and
// pool capacities, the residency bitsets, the LOD ranges, the uniform buffer objects are captured state.
// Exactness: std::fma exactly at fmadd / fmsub, the A64 NaN rule at every compare, the engine's half conversions
// (copied from ground_select.cpp, with the engine's own subnormal decode), stores in the engine's order.
#include "port/terrain/ground_select_post.h"

#include <bit>
#include <cmath>
#include <cstring>

#include "port/a64.h"

namespace hr::port::terrain {

namespace {

constexpr uint8_t bit(NodeBits b) { return (uint8_t)b; }
constexpr uint8_t bit(RecordFlag f) { return (uint8_t)f; }
constexpr uint8_t bit(StageFlag f) { return (uint8_t)f; }
constexpr uint32_t bit(ResourceFlag f) { return (uint32_t)f; }

/// g_84cd9038: a child's corner in its parent's uv (by child index; the same table as ground_select.cpp's)
constexpr float kChildUv[8][2] = {{0.0f, 0.0f},   {1.0f, 0.0f},  {0.0f, 1.0f},  {1.0f, 1.0f},    // 0x83f8c8d8: indexed by
                                   {-0.5f, -0.5f}, {0.5f, -0.5f}, {-0.5f, 0.5f}, {0.5f, 0.5f}};   // bits >> 4 & 7 (4..7: I, unreached)
/// The grid's place in the work state (0x807f9c68: add x24, [stage +0xf0], #0x48)
constexpr uint64_t kWorkGridOffset = 0x48;
/// The grid's level count and the levels' allocation (0x807f8c78, 0x807f8b64)
constexpr uint32_t kGridLevels = 16;
constexpr uint64_t kGridLevelsBytes = 0x32200;
/// The clear's cell cap (0x807f8e5c)
constexpr uint32_t kGridMaxCells = 0x640;
/// The extent's initial pairs (0x807f8b80..0x807f8b8c: FLT_MAX twice, -FLT_MAX twice)
constexpr uint64_t kExtentMinInit = 0x7f7fffff7f7fffffull;
constexpr uint64_t kExtentMaxInit = 0xff7fffffff7fffffull;
/// The TLS heap state's current heap (0x807f8b24: add x9, x0, #0x88)
constexpr uint64_t kTlsCurrentHeap = 0x88;
/// view mode_3d bit 0: the coarser-level search goes down to level 0 (0x807f98bc)
constexpr uint8_t kSearchAllLevels = 0x01;

void store_u64(void* p, uint64_t v) { std::memcpy(p, &v, 8); }
uint64_t load_u64(const void* p) {
    uint64_t v;
    std::memcpy(&v, p, 8);
    return v;
}
float low_float(uint64_t v) { return f32_from_bits((uint32_t)v); }
float high_float(uint64_t v) { return f32_from_bits((uint32_t)(v >> 32)); }

TeraGroundStagePost* post(TeraGroundStage* s) { return reinterpret_cast<TeraGroundStagePost*>(s); }

TeraNode* texture_node(const TeraRecord* r) {
    TeraNode* n;
    std::memcpy(&n, (const uint8_t*)r + __builtin_offsetof(TeraRecord, unk_20) + 8, 8);
    return n;
}
float texture_scale(const TeraRecord* r) {
    float f;
    std::memcpy(&f, (const uint8_t*)r + __builtin_offsetof(TeraRecord, unk_20) + 4, 4);
    return f;
}
/// The texture placement's four stores (0x807fa0a0..0x807fa0ac: strh, strh, str s, str x)
void set_texture(TeraRecord* r, uint16_t u, uint16_t v, float scale, TeraNode* node) {
    uint8_t* p = (uint8_t*)r + __builtin_offsetof(TeraRecord, unk_20);
    std::memcpy(p + 0, &u, 2);
    std::memcpy(p + 2, &v, 2);
    std::memcpy(p + 4, &scale, 4);
    std::memcpy(p + 8, &node, 8);
}

TeraRecord*& neighbour(TeraRecord* r, NeighbourSide s) { return r->neighbours[(uint32_t)s]; }

/// The custom round of ground_select.cpp, here in the b.ls branch copies (0x807f8e28, 0x807f8f50, 0x807f90f4,
/// 0x807f9678): half away from zero, saturating; a NaN frac keeps the truncation
int32_t round_half_away(float x) {
    const int32_t t = fcvtzs_w(x);
    const float frac = x - (float)t;
    if (frac >= 0.5f) return x >= 2147483648.0f ? INT32_MAX : (int32_t)((uint32_t)t + 1u);    // b.ge / csinc ge
    if (frac <= -0.5f) return x <= -2147483648.0f ? INT32_MIN : (int32_t)((uint32_t)t - 1u);  // b.ls / csel ls
    return t;
}
/// The same round in the csel copies (0x807f8dd0, 0x807f8f18, 0x807f8fc0, 0x807f90bc, 0x807f966c) and the branch
/// copy 0x807f9000 (b.hi): a NaN frac takes the t - 1 arm (frac > -0.5 and x <= -2^31 both false on NaN)
int32_t round_half_away_nan_low(float x) {
    const int32_t t = fcvtzs_w(x);
    const float frac = x - (float)t;
    if (frac >= 0.5f) return x >= 2147483648.0f ? INT32_MAX : (int32_t)((uint32_t)t + 1u);   // csinc ge / b.ge
    if (frac > -0.5f) return t;                                                               // csel hi / b.hi
    return x <= -2147483648.0f ? INT32_MIN : (int32_t)((uint32_t)t - 1u);                     // csel ls / b.ls
}
int32_t plus1(int32_t v) { return (int32_t)((uint32_t)v + 1u); }
int32_t mul32(int32_t a, int32_t b) { return (int32_t)((uint32_t)a * (uint32_t)b); }
/// a * b + c (+ d) in 32 bits (madd / add w)
int32_t madd32(int32_t a, int32_t b, int32_t c, int32_t d = 0) {
    return (int32_t)((uint32_t)a * (uint32_t)b + (uint32_t)c + (uint32_t)d);
}

/// ground_select.cpp's float-to-half (here 0x807fa1b4..0x807fa254 and its copies): round to nearest even, overflow
/// and NaN to sign | 0x7fff
uint16_t half_from_float(float f) {
    const uint32_t u = f32_bits(f);
    const uint32_t a = u & 0x7fffffffu;
    uint32_t h = u >> 16;
    if (a > 0x47ffefffu) return (uint16_t)(h | 0x7fffu);
    h &= 0x8000u;
    uint32_t m;
    if ((a >> 23) > 0x70u) {
        m = a + 0x48000000u;
    } else {
        uint32_t sh = 0x71u - (a >> 23);
        sh = sh < 0x17u ? sh : 0x17u;
        m = (0x800000u | (u & 0x7fffffu)) >> sh;
    }
    m = m + ((m >> 13) & 1u);
    m = m + 0xfffu;
    return (uint16_t)(((m >> 13) & 0x7fffu) | h);
}

/// The engine's half-to-float (0x807fa0d8..0x807fa12c, 0x807fa42c..0x807fa48c, 0x807fa258..0x807fa2ac with
/// 0x807fada4..0x807fadf0). No inf / NaN case (exponent 31 decodes as 2^16 range), and a subnormal's exponent is
/// 0x38000009 - clz, not shifted into the exponent field (the engine's own result, kept)
float half_to_float(uint16_t h) {
    const uint32_t w = (uint32_t)h << 13;
    uint32_t exponent = w & 0x0f800000u;
    uint32_t mantissa = w & 0x007fe000u;
    if (exponent == 0) {
        if (mantissa == 0) {
            exponent = 0;
        } else {
            const uint32_t lz = (uint32_t)std::countl_zero(mantissa);
            const uint32_t top = lz ^ 31u;
            exponent = 0x38000009u - lz;
            mantissa = (w << ((23u - top) & 31u)) & 0x7fc000u;
        }
    } else {
        exponent = exponent + 0x38000000u;
    }
    const uint32_t sign = (uint32_t)(h >> 15) << 31;
    return f32_from_bits(mantissa | sign | exponent);
}

/// The current residency bitset (the stage's +0x418, its +0x448 bit 1)
const uint64_t* current_bitset(const TeraGroundStage* s) {
    const TeraResidency* r = s->residency;
    return r->bitsets[(r->flags >> 1) & 1u];
}
/// The node's first residency word (0x807fa2c4..0x807fa2d8: (id >> 2) & 0x3ff0)
bool resident_first(const uint64_t* bits, const TeraNode* n) {
    const uint32_t id = n->id;
    return (bits[(id >> 6) * 2] >> (id & 63u)) & 1u;
}
/// The node's second residency word (0x807fa13c..0x807fa154: ((id >> 2) | 8) & 0x3ff8; U: its meaning)
bool resident_second(const uint64_t* bits, const TeraNode* n) {
    const uint32_t id = n->id;
    return (bits[(id >> 6) * 2 + 1] >> (id & 63u)) & 1u;
}

/// The node's resource for the descriptor resident and ready (0x807fa2c4..0x807fa4c8)
bool texture_usable(const uint64_t* bits, const TeraDescriptor* d, const TeraNode* n) {
    if (!resident_first(bits, n)) return false;
    const uint32_t slot = d->slot & 31u;                                            // lsr w (mod 32)
    const uint32_t mask = n->resource_mask;
    if (!((mask >> slot) & 1u)) return false;
    const uint32_t below = mask & ~(0xffffffffu << slot);
    const TeraResource* r = n->resources[(uint32_t)std::popcount(below)];
    if (r == nullptr) return false;
    if (r->flags & bit(ResourceFlag::kReady)) return true;
    if (r->data == nullptr) return false;
    if (r->state == 0) return false;
    return (r->state >> 30) == 0;
}

// ---- the heap (0x807f8aec..0x807f8c84, 0x807f9028..0x807f9078) ----

/// The thread's current heap, else the manager's root heap (0x807f8b0c..0x807f8b30)
TeraHeap* thread_heap(TeraHeapManager* mgr) {
    const uint64_t tls = os_get_tls_value(tera_heap_tls_slot());
    TeraHeap* const* slot = tls == 0 ? &mgr->root_heap : reinterpret_cast<TeraHeap* const*>(tls + kTlsCurrentHeap);
    return *slot;
}

/// The kHeapWork grid: the header, then its 16 levels with the extents reset (a levels allocation that fails, or a
/// missing heap on the second allocation, leaves the grid empty)
TeraNeighbourGrid* grid_create() {
    TeraHeap* heap = tera_heap_override();                                          // x21
    TeraHeapManager* mgr = tera_heap_manager();                                     // x20
    void* mem;
    if (mgr == nullptr) {
        mem = heap_aligned_alloc(8, sizeof(TeraNeighbourGrid));
    } else {
        TeraHeap* h = heap != nullptr ? heap : thread_heap(mgr);                    // (no null check: the engine's)
        mem = tera_heap_alloc(h, sizeof(TeraNeighbourGrid), 8);
    }
    TeraNeighbourGrid* grid = (TeraNeighbourGrid*)mem;
    grid->level_count = 0;
    grid->levels = nullptr;
    mgr = tera_heap_manager();
    void* lv;
    if (mgr == nullptr) {
        lv = heap_aligned_alloc(8, kGridLevelsBytes);
    } else {
        if (heap == nullptr) {
            heap = thread_heap(mgr);
            if (heap == nullptr) return grid;                                       // 0x807f9078
        }
        lv = tera_heap_alloc(heap, kGridLevelsBytes, 8);
    }
    if (lv != nullptr) {
        TeraNeighbourLevel* levels = (TeraNeighbourLevel*)lv;
        store_u64(&levels[0].max_x, kExtentMaxInit);                               // 0x807f8b94
        store_u64(&levels[1].max_x, kExtentMaxInit);
        store_u64(&levels[0].min_x, kExtentMinInit);
        store_u64(&levels[1].min_x, kExtentMinInit);
        for (uint32_t k = 2; k < kGridLevels; k++) {
            store_u64(&levels[k].min_x, kExtentMinInit);
            store_u64(&levels[k].max_x, kExtentMaxInit);
        }
        grid->levels = levels;
        grid->level_count = kGridLevels;
    }
    return grid;
}

// ---- the coarser-level search (0x807f9620..0x807f98ec) ----

/// One coarser level m for a leaf of level `lv` (shift = lv - m). Fills the leaf's missing links from M's cells
/// where the leaf touches the coarser cell's edge; true when all four links are then set (the search stops).
bool link_from_coarser(TeraRecord* rec, TeraNeighbourGrid* grid, const TeraNeighbourLevel* L, int64_t m,
                       uint32_t shift, float lo_x, float lo_z) {
    TeraNeighbourLevel* levels = grid->levels;
    const uint32_t count = grid->level_count;
    TeraNeighbourLevel* M = levels + m;                                              // x8
    TeraNeighbourLevel* Mc = count > (uint32_t)m ? M : nullptr;                     // x20 (b.ls: null)
    const float mhalf = M->cell_size * 0.5f;
    const float ox = M->min_x - mhalf;
    const float oz = M->min_z - mhalf;
    const float inv = 1.0f / L->cell_size;
    const float fx = (lo_x - ox) * inv;                                              // the leaf's corner in L cells
    const float fz = (lo_z - oz) * inv;
    const int32_t ix = round_half_away_nan_low(fx);                                  // w28 (csel form)
    const int32_t iz = round_half_away(fz);                                          // w21 (branch form)
    const int32_t mx = ix >> (shift & 31u);                                          // w22
    if (mx < -1) return false;                                                       // cmn #1; b.lt
    const int32_t mw = Mc->width;                                                    // w30
    const int32_t mz = iz >> (shift & 31u);                                          // w23
    bool inside = mz > -2;
    if (mx > mw) inside = false;
    if (!inside) return false;
    const int32_t mh = Mc->height;
    if (mz > mh) return false;
    const int32_t high = (int32_t)(0xffffffffu << (shift & 31u));                   // w26
    const int32_t low = ~high;                                                       // w9

    // -x: the leaf on the coarser cell's low x edge (0x807f96f4..0x807f9818)
    TeraRecord* minus_x = neighbour(rec, NeighbourSide::kMinusX);                    // x25
    if (mx >= 1 && minus_x == nullptr && mz >= 0 && mz < mh && (ix & low) == 0) {
        minus_x = M->cells[madd32(mw, mz, mx, -1)];                                  // sxtw
        neighbour(rec, NeighbourSide::kMinusX) = minus_x;
    }
    // +x: the high x edge (0x807f9824..0x807f9874); plus_x_missing is w30
    bool plus_x_missing;
    if (neighbour(rec, NeighbourSide::kPlusX) != nullptr) {
        plus_x_missing = false;
    } else {
        const int32_t w2 = Mc->width;
        plus_x_missing = true;
        if (mx < w2 - 1 && mz >= 0) {
            const int32_t h2 = Mc->height;
            bool edge = (ix | high) == -1;
            if (mz >= h2) edge = false;
            if (edge) {
                TeraRecord* f = M->cells[madd32(w2, mz, mx, 1)];                     // sxtw
                neighbour(rec, NeighbourSide::kPlusX) = f;
                plus_x_missing = f == nullptr;
            }
        }
    }
    // -z: the low z edge (0x807f972c..0x807f9738, 0x807f97c0..0x807f9804, 0x807f9888)
    TeraRecord* minus_z = neighbour(rec, NeighbourSide::kMinusZ);                    // x28
    if (mx != -1 && minus_z == nullptr) {
        const int32_t w3 = Mc->width;
        bool ok = mz > 0;
        if (mx >= w3) ok = false;
        if (ok) {
            const int32_t h3 = Mc->height;
            ok = (iz & low) == 0;
            if (mz > h3) ok = false;
        }
        if (!ok) {
            minus_z = nullptr;
        } else {
            minus_z = M->cells[(uint32_t)madd32(w3, mz - 1, mx)];                   // uxtw
            neighbour(rec, NeighbourSide::kMinusZ) = minus_z;
        }
    }
    // +z: the high z edge (0x807f973c..0x807f9748, 0x807f9780..0x807f97bc); a failed test goes to the next level
    // without the stop test
    TeraRecord* plus_z = neighbour(rec, NeighbourSide::kPlusZ);                      // x8
    if (mx != -1 && plus_z == nullptr) {
        const int32_t w4 = Mc->width;
        if (mx >= w4) return false;
        if (mz >= Mc->height - 1) return false;
        if ((iz | high) != -1) return false;
        plus_z = M->cells[(uint32_t)madd32(w4, mz, w4, mx)];                        // uxtw
        neighbour(rec, NeighbourSide::kPlusZ) = plus_z;
    }
    // the stop test (0x807f974c..0x807f9760)
    if (minus_x == nullptr || plus_x_missing) return false;
    if (minus_z == nullptr) return false;
    return plus_z != nullptr;
}

// ---- the stitch's edge (0x807f9ca8..0x807f9d00 and its seven copies) ----

/// The leaf's two corners on one edge set from the neighbour's matching edge, interpolated at the leaf's corner
/// coordinates along the edge (axis 0: x, 1: z). r_a / r_b are the leaf's corner slots, n_a / n_b the neighbour's
void stitch_edge(TeraRecord* r, const TeraRecord* n, int axis, int r_a, int r_b, int n_a, int n_b) {
    const float rs = r->size, ns = n->size;
    const float n_lo = std::fma(-ns, 0.5f, n->centre[axis]);                        // fmsub
    const float rc = r->centre[axis];
    const float r_lo = std::fma(-rs, 0.5f, rc);                                     // fmsub
    const float r_hi = std::fma(rs, 0.5f, rc);                                      // fmadd
    const float t0 = (r_lo - n_lo) / ns;
    const float t1 = (r_hi - n_lo) / ns;
    {
        const float a = n->corner_heights[n_a], b = n->corner_heights[n_b];
        r->corner_heights[r_a] = std::fma(b - a, t0, a);                            // fmadd
    }
    {
        const float a = n->corner_heights[n_a], b = n->corner_heights[n_b];          // reloaded after the store
        r->corner_heights[r_b] = std::fma(b - a, t1, a);
    }
}

// ---- the seams (0x807fa58c..0x807fa9fc: one copy per side) ----

/// Whether the leaf r and its neighbour n need a seam: their texture nodes differ, and not both the levels and the
/// texture nodes' levels match; at equal drawn levels the farther record emits; then a coarse neighbour texture, a
/// deeper neighbour texture node, or a texture depth difference other than one decides; at a difference of one, a
/// level change or a far corner beyond the level's range start.
bool seam_needed(const TeraRecord* r, const TeraRecord* n, uint32_t r_tex_level, float min_scale,
                 const TeraLodRanges* ranges) {
    const TeraNode* n_tex = texture_node(n);
    if (texture_node(r) == n_tex) return false;
    const uint32_t n_level = n->level, r_level = r->level;
    if (n_level == r_level && (uint32_t)(n_tex->bits & bit(NodeBits::kLevelMask)) == r_tex_level) return false;
    const uint32_t n_drawn = ((n->flags >> 2) & 1u) + n_level;                      // ubfx #2 (kHalf)
    const uint32_t r_drawn = ((r->flags >> 2) & 1u) + r_level;
    if (n_drawn == r_drawn && n->distance < r->distance) return false;              // b.mi (not on NaN)
    if (!(texture_scale(n) >= min_scale)) return true;                               // b.lt (taken on NaN)
    const uint32_t n_tex_level = n_tex->bits & bit(NodeBits::kLevelMask);
    if (n_tex_level > r_tex_level) return true;                                      // b.hi
    int32_t d = (int32_t)((n_level + r_tex_level) - (n_tex_level + r_level));
    if (d < 0) d = (int32_t)(0u - (uint32_t)d);                                      // cneg mi
    if (d != 1) return d != 0;
    if (n_level != r_level) return true;
    // the far corner against the float at LOD table + 8 level: levels[level - 1].start (level >= 1 here)
    return !(r->far_distance < ranges->levels[r_level - 1].start);                  // b.mi skips
}

/// One seam into the pool and its list (0x807fa74c..0x807fa7a4)
void seam_emit(TeraGroundStage* stage, NeighbourSide side, TeraRecord* r, TeraRecord* n, uint32_t record_base,
               TeraSeamList* list) {
    TeraGroundStagePost* p = post(stage);
    const int32_t index = p->seams_x.count + p->seams_z.count;                       // w1 = [+0xc0] + [+0xb0]
    const int32_t slot = (int32_t)((uint32_t)index + record_base);
    TeraSeam* seam = p->seam_pool.seams + slot;
    TeraSeam* checked = (uint32_t)slot < p->seam_pool.capacity ? seam : nullptr;    // csel lo
    seam->side = side;
    seam->record = r;
    seam->neighbour = n;
    seam->index = (uint16_t)index;
    checked->unk_18 = 0;
    const int32_t c = list->count;
    if (!(c < list->capacity)) return;
    list->items[c] = checked;
    list->count = list->count + 1;
}

/// One frame slot of a ring buffer object (0x807fac2c..0x807facbc, 0x807facc0..0x807fad30)
void buffer_select(TeraUniformBuffer* b, uint32_t slot_bits, uint32_t slot) {
    const uint32_t copies = b->copies;
    const uint32_t size = b->size;
    b->slot_bits = (uint8_t)((b->slot_bits & 0xfu) | slot_bits);
    const uint32_t round_up = tera_uniform_buffer_alignment(b);
    const uint32_t align = tera_uniform_buffer_alignment(b);
    const uint64_t base = b->base;
    uint64_t addr = 0;
    if (b->memory != nullptr && b->memory->block != nullptr) addr = b->memory->block->address;
    const uint32_t aligned = (size + round_up - 1u) & (0u - align);
    const uint64_t at = base + (uint64_t)aligned * (uint64_t)(slot * copies) + addr;   // umaddl
    b->current = addr == 0 ? 0 : at;
}

}  // namespace

// ============================================================================================================
// tera_ground_link_neighbours 0x807f8ad0..0x807f9944
// ============================================================================================================

/// The neighbour links of the leaf records. The leaves of each level are put on a grid of their size (records come
/// deepest level first, so a level's leaves are one run); same-level grid neighbours link both ways, then missing
/// links are looked up in coarser levels. Returns the grid (the work state's, or a heap one with kHeapWork that
/// tera_ground_leaf_textures_grid frees).
TeraNeighbourGrid* tera_ground_link_neighbours_grid(TeraGroundStage* stage, TeraViewContext* ctx) {
    const TeraViewParams* view = ctx->view;                                          // sp+0x90
    const uint32_t max_level = stage->records[0]->level;                             // w27
    TeraNeighbourGrid* grid = (stage->flags & bit(StageFlag::kHeapWork))
                                  ? grid_create()
                                  : reinterpret_cast<TeraNeighbourGrid*>((uint8_t*)stage->work + kWorkGridOffset);

    // ---- the levels' extents and cells (0x807f8c88..0x807f8ebc, 0x807f8ec0..0x807f9024, 0x807f907c..) ----
    uint32_t present = 0;                                                            // w21: levels with leaves
    if (stage->record_count >= 1) {
        int32_t i = 0;                                                               // w22
        do {
            TeraRecord** recs = stage->records;
            int32_t first = i;                                                       // w20
            TeraRecord* r = recs[i];
            while (!(r->flags & bit(RecordFlag::kLeaf))) r = recs[++first];          // 0x807f9bdc (no bound)
            const uint32_t lvl = r->level;
            TeraNeighbourLevel* L = grid->levels + lvl;                              // x25
            TeraNeighbourLevel* Lc = grid->level_count > lvl ? L : nullptr;         // x26 (csel hi)
            const uint64_t c0 = load_u64(r->centre);
            store_u64(&Lc->min_x, c0);
            float min_x = low_float(c0);
            const uint64_t c1 = load_u64(r->centre);
            store_u64(&Lc->max_x, c1);
            float max_x = low_float(c1);
            const float size = r->size;
            Lc->cell_size = size;
            const uint32_t run_level = r->level;
            L->level = run_level;
            int64_t j = i;
            if (i < stage->record_count) {
                float max_z = high_float(c1);                                        // s4
                float min_z = high_float(c0);                                        // s3
                for (; j < (int64_t)stage->record_count; j++) {
                    const TeraRecord* o = stage->records[j];
                    if (!(o->flags & bit(RecordFlag::kLeaf))) continue;
                    if (run_level != o->level) break;
                    if (min_x > o->centre[0]) {                                      // b.gt
                        min_x = o->centre[0];
                        Lc->min_x = min_x;
                    }
                    if (min_z > o->centre[1]) {
                        min_z = o->centre[1];
                        L->min_z = min_z;
                    }
                    if (max_x < o->centre[0]) {                                      // b.mi
                        max_x = o->centre[0];
                        Lc->max_x = max_x;
                    }
                    if (max_z < o->centre[1]) {                                      // b.pl skips (taken on NaN)
                        max_z = o->centre[1];
                        L->max_z = max_z;
                    }
                }
            }
            const int32_t end = (int32_t)j;                                          // w22
            // the grid's size: round(extent / cell) + 1 (0x807f8dd0..0x807f8e74)
            L->width = plus1(round_half_away_nan_low((max_x - min_x) / size));          // csel form
            const int32_t height = plus1(round_half_away((L->max_z - L->min_z) / Lc->cell_size));
            L->height = height;
            const uint32_t cells = (uint32_t)Lc->width * (uint32_t)height;
            if (cells != 0)
                std::memset(L, 0, (uint32_t)((cells < kGridMaxCells ? cells : kGridMaxCells) << 3));
            // the run's leaves into their cells (0x807f8e78..0x807f9120), unrolled by two: an odd run's first leaf
            // (0x807f9098), then pairs (0x807f8ef4, 0x807f8f9c). ix is the csel form everywhere; iz is the b.ls form
            // except in the pair's second copy (b.hi at 0x807f9010): the leaves k > first with end - 1 - k even
            for (int64_t k = first; (int32_t)k < end; k++) {
                TeraRecord* o = (uint32_t)stage->record_count > (uint32_t)k ? stage->records[k] : nullptr;
                if (!(o->flags & bit(RecordFlag::kLeaf))) continue;
                const float dx = o->centre[0] - L->min_x;
                const float dz = o->centre[1] - L->min_z;
                const float inv = 1.0f / L->cell_size;
                const int32_t ix = round_half_away_nan_low(dx * inv);
                const bool second_copy = k != first && (((uint32_t)end - 1u - (uint32_t)k) & 1u) == 0;
                const int32_t iz = second_copy ? round_half_away_nan_low(dz * inv) : round_half_away(dz * inv);
                L->cells[(uint32_t)madd32(Lc->width, iz, ix)] = o;                   // madd; uxtw
            }
            present |= 1u << (lvl & 31u);
            i = end;
        } while (i < stage->record_count);
    }
    // the levels without leaves: width and height 0 in one 8-byte store (0x807f9440..0x807f9470)
    for (uint64_t k = 0; k != (uint64_t)max_level + 1; k++)
        if (!((present >> (k & 31u)) & 1u)) store_u64(&grid->levels[k].width, 0);

    // ---- per level, deepest first: same-level links, then the coarser search (0x807f9474..0x807f9940) ----
    for (uint64_t lv = max_level;; lv--) {
        TeraNeighbourLevel* levels = grid->levels;
        TeraNeighbourLevel* L = levels + lv;                                         // x16
        TeraNeighbourLevel* Lc = grid->level_count > (uint32_t)lv ? L : nullptr;    // x17
        int32_t height = Lc->height;                                                 // w9
        int32_t width = 0;
        if (height >= 1) {
            width = Lc->width;                                                       // w2
            if (width >= 1) {
                // the same-level links (0x807f94e0..0x807f95e0)
                for (int32_t row = 0, up = -1; row < height; row++, up++) {
                    if (width >= 1) {
                        if (row == 0) {
                            if (width >= 2) {
                                for (int64_t c = 1; c < (int64_t)width; c++) {
                                    TeraRecord* cur = L->cells[c];
                                    if (cur == nullptr) continue;
                                    TeraRecord* left = L->cells[c - 1];
                                    if (left == nullptr) continue;
                                    neighbour(left, NeighbourSide::kPlusX) = cur;
                                    neighbour(cur, NeighbourSide::kMinusX) = left;
                                    width = Lc->width;
                                }
                            }
                        } else {
                            TeraRecord* cur0 = L->cells[(uint32_t)mul32(row, width)];
                            if (cur0 != nullptr) {
                                TeraRecord* above = L->cells[mul32(row - 1, width)];        // sxtw
                                if (above != nullptr) {
                                    neighbour(above, NeighbourSide::kPlusZ) = cur0;
                                    neighbour(cur0, NeighbourSide::kMinusZ) = above;
                                    width = Lc->width;
                                }
                            }
                            if (width >= 2) {
                                int64_t c = 0;
                                do {
                                    TeraRecord* right = L->cells[c + mul32(row, width) + 1];
                                    if (right != nullptr) {
                                        TeraRecord* left = L->cells[madd32(row, width, (int32_t)c)];
                                        if (left != nullptr) {
                                            neighbour(left, NeighbourSide::kPlusX) = right;
                                            neighbour(right, NeighbourSide::kMinusX) = left;
                                            width = Lc->width;
                                        }
                                        TeraRecord* above = L->cells[c + mul32(up, width) + 1];
                                        if (above != nullptr) {
                                            neighbour(above, NeighbourSide::kPlusZ) = right;
                                            neighbour(right, NeighbourSide::kMinusZ) = above;
                                            width = Lc->width;
                                        }
                                    }
                                    c++;
                                } while ((int32_t)((uint32_t)c + 1u) < width);
                            }
                        }
                    }
                    height = Lc->height;
                }
            }
        }
        if (lv == 0) break;                                                          // 0x807f95e4

        // the coarser search for the leaves still missing a link (0x807f95e8..0x807f991c)
        if (height < 1) continue;
        width = Lc->width;
        if (width < 1) continue;
        const int32_t next_coarser = (int32_t)(lv + 1) - 2;
        const int32_t lowest = next_coarser & ~(next_coarser >> 31);                 // bic w0, w8, w8, asr #31
        for (int32_t row = 0; row < height; row++) {
            if (width < 1) continue;
            for (int32_t col = 0; col < width; col++) {
                TeraRecord* rec = L->cells[madd32(width, row, col)];             // madd; sxtw (prfm the next)
                if (rec != nullptr) {
                    const int64_t stop = (view->mode_3d & kSearchAllLevels) ? 0 : lowest;     // x3
                    if ((int64_t)lv > stop) {
                        const float rz = rec->centre[1], rs = rec->size, rx = rec->centre[0];
                        const float half = rs * 0.5f;
                        const float lo_x = rx - half;
                        const float lo_z = rz - half;
                        uint32_t shift = 1;
                        int64_t m = (int64_t)lv;
                        for (;;) {
                            m--;
                            if (link_from_coarser(rec, grid, L, m, shift, lo_x, lo_z)) break;
                            shift++;
                            if (!(m > stop)) break;                                  // cmp x6, x3; b.gt
                        }
                    }
                }
                width = Lc->width;                                                   // 0x807f9900
            }
            height = Lc->height;
        }
    }
    return grid;
}

// ============================================================================================================
// tera_ground_stitch_heights 0x807f9c74..0x807f9f9c
// ============================================================================================================

/// The corner heights along each leaf's edges from its neighbours' edges (view mode_3d bit 0), last record first.
/// Same-size neighbours are taken first, then the differently sized ones (b.ne / b.eq: a NaN size takes only the
/// second pass).
void tera_ground_stitch_heights(TeraGroundStage* stage) {
    const int32_t count = stage->record_count;
    TeraRecord** recs = stage->records;                                              // loaded once
    for (int64_t k = count; k != 0; k--) {
        TeraRecord* r = recs[k - 1];
        if (!(r->flags & bit(RecordFlag::kLeaf))) continue;
        TeraRecord* mz = neighbour(r, NeighbourSide::kMinusZ);                       // x11
        if (mz != nullptr && r->size == mz->size) stitch_edge(r, mz, 0, 0, 1, 2, 3);
        TeraRecord* mx = neighbour(r, NeighbourSide::kMinusX);                       // x12
        if (mx != nullptr && r->size == mx->size) stitch_edge(r, mx, 1, 0, 2, 1, 3);
        TeraRecord* px = neighbour(r, NeighbourSide::kPlusX);                        // x13
        if (px != nullptr && r->size == px->size) stitch_edge(r, px, 1, 1, 3, 0, 2);
        TeraRecord* pz = neighbour(r, NeighbourSide::kPlusZ);                        // x14
        if (pz != nullptr && r->size == pz->size) stitch_edge(r, pz, 0, 2, 3, 0, 1);
        if (mz != nullptr && !(r->size == mz->size)) stitch_edge(r, mz, 0, 0, 1, 2, 3);
        if (mx != nullptr && !(r->size == mx->size)) stitch_edge(r, mx, 1, 0, 2, 1, 3);
        if (px != nullptr && !(r->size == px->size)) stitch_edge(r, px, 1, 1, 3, 0, 2);
        if (pz != nullptr && !(r->size == pz->size)) stitch_edge(r, pz, 0, 2, 3, 0, 1);
    }
}

// ============================================================================================================
// tera_ground_leaf_textures 0x807f9a54..0x807fa4c8
// ============================================================================================================

/// The heap grid freed (kHeapWork), then each leaf's texture placement: its uv re-anchored to the first ancestor
/// with the second residency bit (stored back at +0x30..+0x38 as halves), and from that the first ancestor whose
/// descriptor resource is usable (TeraRecordTexture at +0x20).
void tera_ground_leaf_textures_grid(TeraGroundStage* stage, TeraNeighbourGrid* grid) {
    // ---- the heap grid's free (0x807f9a54..0x807f9a94) ----
    if (stage->flags & bit(StageFlag::kHeapWork)) {
        TeraNeighbourLevel* levels = grid->levels;
        TeraHeap* heap = tera_heap_override();                                       // (no thread fallback here)
        if (levels != nullptr) {
            heap_free_in(levels, heap);
            grid->levels = nullptr;
            grid->level_count = 0;
        }
        tera_heap_free_object(heap, grid);
    }

    // ---- the leaves (0x807f9a98..0x807fa4c8, 0x807fad84..0x807fadf8) ----
    const int32_t count = stage->record_count;                                       // w8, loaded once
    if (count == 0) return;
    int32_t i = 0;
    do {
        TeraRecord* r = stage->records[i];
        if (r->flags & bit(RecordFlag::kLeaf)) {
            // the re-anchor: up to the first node with the second residency bit (0x807fa0d8..0x807fa270)
            float u = half_to_float(r->u_half);
            float v = half_to_float(r->v_half);
            TeraNode* node = r->node;
            float scale = r->uv_scale;
            const uint64_t* bits1 = current_bitset(stage);                           // x1, loaded once (0x807fa138)
            if (!resident_second(bits1, node)) {
                do {
                    TeraNode* p = node->parent;
                    const uint32_t ci = p == nullptr ? 0u : (node->bits >> 4) & 7u;
                    u = u * 0.5f;
                    v = v * 0.5f;
                    scale = scale * 0.5f;
                    u = std::fma(kChildUv[ci][0], 0.5f, u);                          // 0x807fa194
                    v = std::fma(kChildUv[ci][1], 0.5f, v);                          // 0x807fa198
                    node = p;
                } while (!resident_second(bits1, node));
            }
            const uint16_t hu = half_from_float(u);
            const uint16_t hv = half_from_float(v);
            r->u_half = hu;
            r->v_half = hv;
            r->uv_scale = scale;
            r->node = node;
            // the texture node: up to the first usable ancestor, from the stored halves (0x807fa274..0x807fa0ac)
            float tu = half_to_float(hu);
            float tv = half_to_float(hv);
            const uint64_t* bits2 = current_bitset(stage);
            const TeraDescriptor* desc = stage->descriptor;
            TeraNode* a = node;
            while (!texture_usable(bits2, desc, a)) {
                TeraNode* p = a->parent;
                const uint32_t ci = p == nullptr ? 0u : (a->bits >> 4) & 7u;
                tu = tu * 0.5f;
                tv = tv * 0.5f;
                scale = scale * 0.5f;
                tu = std::fma(kChildUv[ci][0], 0.5f, tu);                            // 0x807fa368
                tv = std::fma(kChildUv[ci][1], 0.5f, tv);                            // 0x807fa36c
                a = p;
            }
            const uint16_t ttu = half_from_float(tu);
            const uint16_t ttv = half_from_float(tv);
            set_texture(r, ttu, ttv, scale, a);
        }
        i++;
    } while (i != count);
}

// ============================================================================================================
// tera_ground_seams_and_rows 0x807fa4cc..0x807fad70
// ============================================================================================================

/// The seams between leaves whose textures do not line up (two sorted lists), then the stage's per-view constants:
/// the LOD rows, the view's class scale and bias, the tile and resolution constants, the descriptors' tile
/// fractions and the frame's ring buffer copies.
void tera_ground_seams_and_rows(TeraGroundStage* stage, TeraScene* scene, TeraViewContext* ctx, uint32_t stage_index,
                                uint32_t frame_parity) {
    TeraGroundStagePost* p = post(stage);
    const TeraLodRanges* ranges = tera_ground_lod_ranges(stage);                     // 0x807fa4d8

    // ---- the descriptor (0x807fa4dc..0x807fa4fc, 0x807fadfc..0x807fae0c) ----
    const TeraDescriptor* desc = nullptr;
    for (int32_t k = 0; k < scene->descriptor_count; k++) {
        if (scene->descriptors[k]->id == stage->descriptor_id) {
            desc = scene->descriptors[k];
            break;
        }
    }
    if (desc == nullptr) desc = tera_default_descriptor();

    // ---- the seams (0x807fa500..0x807faa20) ----
    const int32_t count = stage->record_count;                                       // w8, loaded once
    if (count != 0) {
        const uint32_t record_base = ctx->record_base;                               // w10
        const float min_scale = (float)ctx->resolution / (float)(uint32_t)desc->texels;   // ucvtf; fdiv
        for (int32_t i = 0; i != count; i++) {
            TeraRecord* r = stage->records[i];
            if (r->level == 0) break;                                                // 0x807fa560: the rest is level 0
            if (!(r->flags & bit(RecordFlag::kLeaf))) continue;
            const uint32_t r_tex_level = texture_node(r)->bits & bit(NodeBits::kLevelMask);   // w16
            TeraRecord* n = neighbour(r, NeighbourSide::kMinusZ);
            if (n != nullptr && seam_needed(r, n, r_tex_level, min_scale, ranges))
                seam_emit(stage, NeighbourSide::kMinusZ, r, n, record_base, &p->seams_z);
            n = neighbour(r, NeighbourSide::kMinusX);
            if (n != nullptr && seam_needed(r, n, r_tex_level, min_scale, ranges))
                seam_emit(stage, NeighbourSide::kMinusX, r, n, record_base, &p->seams_x);
            n = neighbour(r, NeighbourSide::kPlusX);
            if (n != nullptr && seam_needed(r, n, r_tex_level, min_scale, ranges))
                seam_emit(stage, NeighbourSide::kPlusX, r, n, record_base, &p->seams_x);
            n = neighbour(r, NeighbourSide::kPlusZ);
            if (n != nullptr && seam_needed(r, n, r_tex_level, min_scale, ranges))
                seam_emit(stage, NeighbourSide::kPlusZ, r, n, record_base, &p->seams_z);
        }
    }
    tera_seam_list_sort(p->seams_z.count, p->seams_z.items);                         // 0x807faa14
    tera_seam_list_sort(p->seams_x.count, p->seams_x.items);                         // 0x807faa20

    // ---- the LOD rows (0x807faa24..0x807faaa8) ----
    const TeraViewParams* view = ctx->view;                                          // x20
    const TeraLodRanges* rows = tera_ground_lod_ranges(stage);                       // 0x807faa34
    const uint32_t resolution = ctx->resolution;                                     // w8
    const float root_size = scene->root_size, world_scale = scene->world_scale;
    {
        const float e = rows->levels[0].end;                                         // ldr s4, [x0, #0xc]!
        p->lod_rows[0].start = e;
        const float e4 = e * 4.0f;
        const float span = e4 - e;
        p->lod_rows[0].end = e4;
        const float s = std::fma(span, 0.0f, e);                                     // fmadd s16, s6, 0, s4
        p->lod_rows[0].inv_span = 1.0f / span;
        p->lod_rows[0].start_over_span = s / span;
    }
    for (int k = 1; k < 16; k++) {
        const float start = rows->levels[k - 1].start, end = rows->levels[k - 1].end;
        const float span = end - start;
        p->lod_rows[k].start = start;
        p->lod_rows[k].end = end;
        const float s = std::fma(span, 0.0f, start);
        p->lod_rows[k].inv_span = 1.0f / span;
        p->lod_rows[k].start_over_span = s / span;
    }

    // ---- the class ranges and the tile / resolution constants (0x807faaac..0x807fabcc) ----
    p->unk_330 = 0;
    const TeraDescriptor* own = stage->descriptor;                                   // x9
    const float world_size = root_size * world_scale;
    {
        const float inv = 1.0f / (view->class_ranges[0].end - view->class_ranges[0].start);
        p->class0_scale = inv;
        const float start = view->class_ranges[0].start;
        p->unk_340 = 0;
        p->class0_bias = -(start * inv);                                             // fnmul
    }
    {
        const float inv = 1.0f / (view->class_ranges[1].end - view->class_ranges[1].start);
        p->class1_scale = inv;
        const float start = view->class_ranges[1].start;
        p->unk_350 = 0;
        p->class1_bias = -(start * inv);
    }
    {
        const float inv = 1.0f / (view->class_ranges[2].end - view->class_ranges[2].start);
        p->class2_scale = inv;
        const float start = view->class_ranges[2].start;
        p->class2_bias = -(start * inv);
    }
    const uint32_t tile = (uint32_t)own->texels + ((uint32_t)own->border << 1);
    p->world_size = world_size;
    const float res_f = (float)resolution;
    p->resolution = res_f;
    const int32_t extra_count = stage->extra_descriptor_count;                       // w11
    const float tile_f = (float)tile;
    const float inv_tile = 1.0f / tile_f;
    const float half_texel = 0.5f / tile_f;
    p->tile_size = tile_f;
    const float res_half = (float)resolution * 0.5f;                                 // ucvtf #1 (exact scaling)
    const uint32_t half_res = resolution >> 1;
    p->stage_index = stage_index;
    p->resolution_half = res_half;
    const float inv_res = 1.0f / res_f;
    const float one_minus = 1.0f - inv_tile;
    p->inv_tile_size = inv_tile;
    const float half_res_half = (float)half_res * 0.5f;                              // ucvtf #1
    p->half_texel = half_texel;
    p->one_minus_inv_tile_size = one_minus;
    p->inv_resolution = inv_res;
    p->half_resolution_half = half_res_half;
    p->two_over_resolution = 2.0f / res_f;
    const float half_res_f = (float)half_res;
    p->half_resolution = half_res_f;
    const float inv_half = 1.0f / half_res_f;
    const float two_half = 2.0f / half_res_f;
    p->inv_half_resolution = inv_half;
    p->two_over_half_resolution = two_half;
    {
        const uint32_t texels = own->texels, border = own->border;
        const uint32_t t = texels + (border << 1);
        const float tf = (float)t;
        const float inner = (float)texels / tf;
        const float bord = (float)border / tf;
        p->tile_fractions[0].inner[1] = inner;
        p->tile_fractions[0].inner[0] = inner;
        p->tile_fractions[0].border[1] = bord;
        p->tile_fractions[0].border[0] = bord;
    }
    int32_t extras = extra_count;
    if (extra_count >= 1) {
        int64_t k = 0;
        do {
            const TeraDescriptor* d = stage->extra_descriptors[k];
            k++;
            const uint32_t texels = d->texels, border = d->border;
            const uint32_t t = texels + (border << 1);
            const float tf = (float)t;
            const float inner = (float)texels / tf;
            const float bord = (float)border / tf;
            p->tile_fractions[k].inner[0] = inner;
            p->tile_fractions[k].inner[1] = inner;
            p->tile_fractions[k].border[0] = bord;
            p->tile_fractions[k].border[1] = bord;
            extras = stage->extra_descriptor_count;
        } while (k < (int64_t)extras);
    }

    // ---- the frame's ring buffer copies (0x807fac2c..0x807fad40) ----
    p->extra_count = (uint32_t)extras;
    const uint32_t slot_bits = frame_parity << 4;
    const uint32_t slot = frame_parity & 0xfu;
    buffer_select(&p->buffers[0], slot_bits, slot);
    buffer_select(&p->buffers[1], slot_bits, slot);
    (void)__atomic_exchange_n(&p->unk_118, 0u, __ATOMIC_RELAXED);                    // swp wzr
    (void)__atomic_exchange_n(&p->unk_11c, 0u, __ATOMIC_RELAXED);
}

// ============================================================================================================
// tera_seam_list_sort 0x807fae40..0x807faff8 (f_807fae40)
// ============================================================================================================

namespace {

/// (record, neighbour) compared as unsigned addresses (b.hi; b.hs to the neighbour test)
bool seam_greater(const TeraSeam* a, const TeraSeam* b) {
    const uint64_t ar = (uint64_t)a->record, br = (uint64_t)b->record;
    if (ar > br) return true;
    if (ar < br) return false;
    return (uint64_t)a->neighbour > (uint64_t)b->neighbour;
}

}  // namespace

/// A heap sort over a min-heap (the smaller child is followed), so the list ends descending by record, then
/// neighbour. 1-based positions: position k is items[k - 1].
void tera_seam_list_sort(int32_t count, TeraSeam** items) {
    if (count < 2) return;
    // ---- the heap (0x807fae48..0x807faedc) ----
    for (uint64_t i = (uint32_t)count >> 1;;) {
        TeraSeam* v = items[i - 1];
        int32_t child = (int32_t)((uint32_t)i << 1);
        int32_t pos = (int32_t)i;
        if (!(child > count)) {
            int32_t hole = (int32_t)i;
            for (;;) {
                int32_t c = child;
                if (child < count)
                    c = child | (seam_greater(items[(uint32_t)child - 1], items[(uint32_t)child]) ? 1 : 0);
                TeraSeam* x = items[(int64_t)c - 1];
                if (!seam_greater(v, x)) {
                    pos = hole;
                    break;
                }
                items[(int64_t)hole - 1] = x;
                child = (int32_t)((uint32_t)c << 1);
                hole = c;
                if (!(child <= count)) {
                    pos = hole;
                    break;
                }
            }
        }
        items[(int64_t)pos - 1] = v;
        i--;
        if (!((int64_t)i > 0)) break;
    }
    // ---- the extraction (0x807faee0..0x807faf98) ----
    TeraSeam* v = items[(uint32_t)count - 1];
    items[(uint32_t)count - 1] = items[0];
    if (count != 2) {
        uint64_t m = (uint32_t)count;
        do {
            const uint64_t size = m;                                                 // x11
            m = m - 1;
            int32_t hole = 1, child = 2;
            for (;;) {
                int32_t c = child;
                if (!((int64_t)m <= (int64_t)child))
                    c = child | (seam_greater(items[(int64_t)child - 1], items[child]) ? 1 : 0);
                TeraSeam* x = items[(int64_t)c - 1];
                if (!seam_greater(v, x)) break;
                items[(int64_t)hole - 1] = x;
                child = (int32_t)((uint32_t)c << 1);
                hole = c;
                if (!((int64_t)size > (int64_t)child)) break;
            }
            items[(int64_t)hole - 1] = v;
            v = items[m - 1];
            items[m - 1] = items[0];
        } while (m > 2);
    }
    items[0] = v;
}

}  // namespace hr::port::terrain
