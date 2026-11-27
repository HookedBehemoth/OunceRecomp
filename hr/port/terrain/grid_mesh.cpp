// Verified (see grid_mesh.h) by line on 2026-11-27.
// The grid meshes (see grid_mesh.h): f_80902060, terrain_streams_create's first loop 0x80902624..0x80902750,
// f_809014a0 (265 instructions, the divide functor only), f_80900580 (205), f_80900500 (32), f_80902210 (55).
// Exactness: all arithmetic is 32-bit unsigned as the code's w registers (compares hi / lo / ls / hs unsigned), the
// conversions ucvtf, the quotients fdiv.
#include "port/terrain/grid_mesh.h"

#include <cmath>
#include <cstring>

#include "port/a64.h"

namespace hr::port::terrain {

const int32_t kTeraGridDims[45][2] = {
    {2, 2},   {4, 4},   {8, 8},   {16, 16}, {32, 32}, {64, 64}, {3, 3},   {5, 5},  {9, 9},   {17, 17}, {33, 33},
    {65, 65}, {3, 3},   {2, 3},   {3, 2},   {2, 4},   {3, 4},   {4, 2},   {4, 3},  {2, 8},   {3, 8},   {8, 2},
    {8, 3},   {2, 16},  {3, 16},  {16, 2},  {16, 3},  {2, 32},  {3, 32},  {32, 2}, {32, 3},  {2, 64},  {3, 64},
    {64, 2},  {64, 3},  {2, 5},   {5, 2},   {2, 9},   {9, 2},   {2, 17},  {17, 2}, {2, 33},  {33, 2},  {2, 65},
    {65, 2},
};

namespace {

constexpr uint32_t kChunked = 1u;                 // flags bit 0 (tst w8, #1)
constexpr uint32_t kChunk = 7;                    // mov w14, #7
constexpr uint32_t kInitFlags = 0x20000001u;      // mov w12, #1; movk #0x2000, lsl #16
constexpr uint32_t kPlaced = 0x40000000u;         // orr w8, w8, #0x40000000
constexpr uint32_t kWritten = 0x80000000u;        // orr w8, w8, #0x80000000
constexpr uint16_t kRestart = 0xffff;             // mov w14, #0xffff
/// g_83f8f01c: {0, 1, 0, 0, 1, ...}: the pair element picked, at +0 (flag set) or +0x10 (flag clear)
constexpr uint32_t kPick[2] = {1, 0};             // [flag & 1]

void put(uint16_t* dst, uint32_t i, uint32_t v) { dst[i] = (uint16_t)v; }   // strh w, [x0, w, uxtw #1]

/// fdiv of two converted integers (never NaN): 0 / 0 is the A64 default NaN 0x7fc00000 (x86 gives 0xffc00000)
float fdiv_int(float a, float b) {
    const float r = a / b;
    return std::isnan(r) ? f32_from_bits(0x7fc00000u) : r;
}

}  // namespace

uint32_t tera_grid_index_count(uint32_t cells_x, uint32_t cells_y, uint32_t flags) {
    const uint32_t w = cells_x + 1u;                                    // add w20, w0, #1
    const uint32_t h = cells_y + 1u;                                    // add w8, w0, #1
    const uint32_t hi = w > h ? w : h;                                  // csinc hi
    const uint32_t lo = w < h ? w : h;                                  // csinc lo
    const uint32_t runs = hi - 1u;                                      // subs w9, w9, #1
    if (runs == 0) return 4;                                            // mov w10, #4
    uint32_t chunk = (flags & kChunked) ? kChunk : lo;                  // csel w14, w9, w14(7), eq
    const uint32_t last = lo - 1u;
    uint32_t start = 0, count = 0;
    do {
        uint32_t span = start + chunk;
        span = span > last ? lo - start : chunk;                        // csel hi
        const bool first = start == 0;
        const uint32_t joint = first ? 4u : 6u;                         // csel w17, w26(4), w25(6), eq
        chunk -= first ? 1u : 0u;
        uint32_t body = span > 1u ? (span << 1) - 2u : 0u;              // lsl; sub #2; csel hi
        body += joint;
        const uint32_t lead = count == 0 ? 0xfffffffeu : 0u;           // csel w17, w20(-2), wzr, eq
        start = start > 1u ? start : 1u;                                // csinc w13, w13, wzr, hi
        count = body * runs + (lead + count);                           // madd
        start = chunk + start;
    } while (start <= last);                                            // b.ls
    return count;
}

void tera_grid_mesh_init(TeraGridMeshObj* m, uint64_t vtable, uint64_t vertex_stream, uint64_t index_stream,
                         uint32_t grid, uint32_t* vertex_counter, uint32_t* index_counter) {
    std::memset(m, 0, sizeof *m);                                       // stp xzr ...
    const uint32_t w = (uint32_t)kTeraGridDims[grid][0];                // ldp w11, w10, [x10]
    const uint32_t h = (uint32_t)kTeraGridDims[grid][1];
    m->vtable = vtable;
    m->vertex_stream = vertex_stream;
    m->index_stream = index_stream;
    m->first_index = *index_counter;
    m->cells_x = w - 1u;
    m->cells_y = h - 1u;
    m->base_vertex = *vertex_counter;
    m->vertex_count = h * w;                                            // mul w10, w10, w11
    m->flags = kInitFlags;
    m->index_count = tera_grid_index_count(m->cells_x, m->cells_y, m->flags);   // 0x80902680..0x80902720
    m->flags |= kPlaced;
    *vertex_counter += m->vertex_count;                                 // 0x8090272c..0x80902738
    *index_counter += m->index_count;
}

void tera_grid_write_vertices(uint8_t* dst, uint32_t off_u, uint32_t off_v, uint32_t stride, uint32_t div_u,
                              uint32_t div_v, uint32_t x0, uint32_t x1, uint32_t y0, uint32_t y1, uint32_t chunk) {
    const float su = (float)div_u;                                      // ucvtf s8, w5
    const float sv = (float)div_v;                                      // ucvtf s9, w6
    auto store = [&](uint32_t x, uint32_t y) {
        const float u = fdiv_int((float)x, su);                         // ucvtf; fdiv s0, s0, s8
        const float v = fdiv_int((float)y, sv);
        std::memcpy(dst + off_u, &u, 4);
        std::memcpy(dst + off_v, &v, 4);
        dst += stride;
    };
    const uint32_t xs = x1 - x0;                                        // w13
    const uint32_t ys = y1 - y0;                                        // w8
    if (!(ys < xs)) {                                                   // b.lo B18 not taken
        // B1..B16: chunks along x
        if (!(x1 >= x0 && y1 >= y0)) return;                            // cmp; ccmp #0, hs; b.lo
        uint32_t c = chunk != 0 ? chunk : xs + 1u;                      // csinc w12, w12, w13, ne
        uint32_t s = x0;
        do {
            uint32_t n = s + c > x1 ? x1 + 1u - s : c;                  // csel w18, hi
            if (n != 0) {
                uint32_t y = y0;
                do {
                    for (uint32_t i = 0, x = s; i < n; ++i, ++x) store(x, y);
                    ++y;
                } while (y <= y1);                                      // b.ls
            }
            const bool first = s == x0;                                 // cset eq
            const uint32_t next = s + (first ? 1u : 0u);                // cinc
            c -= first ? 1u : 0u;
            s = next + c;
        } while (s <= x1);
    } else {
        // B18..B25: chunks along y
        if (!(y1 >= y0 && x1 >= x0)) return;
        uint32_t c = chunk != 0 ? chunk : ys + 1u;                      // csinc w10, w12, w8, ne
        uint32_t s = y0;
        do {
            const uint32_t n = c + s > y1 ? y1 + 1u - s : c;
            if (n != 0) {
                uint32_t x = x0;
                do {
                    for (uint32_t i = 0, y = s; i < n; ++i, ++y) store(x, y);
                    ++x;
                } while (x <= x1);
            }
            const bool first = s == y0;
            const uint32_t next = s + (first ? 1u : 0u);
            c -= first ? 1u : 0u;
            s = next + c;
        } while (s <= y1);
    }
}

void tera_strip_indices(uint16_t* dst, uint32_t w1, uint32_t w2, uint32_t w3, uint32_t w4, uint32_t w5, uint32_t w6,
                        uint32_t w7, uint8_t lead) {
    const uint32_t sel = kPick[w5 & 1u];                                // ldr w24, [x16, x11]
    const bool flag = (w5 & 1u) != 0;
    uint32_t w9 = w7 != 0 ? w7 : (w2 - w1) + 1u;                        // csinc w9, w7, w8, ne
    if (w2 < w1) return;                                                // b.lo
    const uint32_t w8 = w3 - w4;
    const uint32_t w10 = w2 + 1u;
    if (w3 >= w4) {                                                     // b.hs B30
        if (!(lead & 1u)) return;                                       // tbz w12, #0
        uint32_t w11 = 0, w13 = 0;
        do {                                                            // B32
            const uint32_t w12 = w1 + w9 > w2 ? w10 - w1 : w9;
            uint32_t w14 = w11 * w8 + w6 - 1u;
            const uint32_t w16 = (w11 == 0 || w14 == 0xffffffffu) ? 1u : 0u;   // ccmn w14, #1, #4, ne; cset eq
            w14 = w16 ? w6 : w14;
            put(dst, w13, w14);
            w14 = w12 - 1u;
            uint32_t w15;
            if (w14 <= w16) {                                           // b.ls B36
                w15 = w13 + 1u;
                if (w14 != w16) goto b38;                               // b.ne
            } else {                                                    // B33..B35
                uint32_t k = ~w16 + w12;
                uint32_t v = w6 + w16;
                do {
                    const uint32_t a = w13 + 1u;
                    w13 += 2u;
                    --k;
                    put(dst, a, v);
                    put(dst, w13, v);
                    ++v;
                } while (k != 0);
                w15 = w13 + 1u;
            }
            put(dst, w15, w14 + w6);                                    // B37
            w15 = w13 + 2u;
        b38:
            const bool z = w11 == 0;
            w1 = w9 + w1;
            w6 = w9 + w6;
            w13 = w15;
            w9 -= z ? 1u : 0u;
            w11 = w12;
        } while (w1 <= w2);
        return;
    }
    uint32_t w17 = 0, w20 = 0;
    do {                                                                // B3
        const uint32_t w18 = w1 + w9 > w2 ? w10 - w1 : w9;
        uint32_t w7r = w17 * w8 + w6 - 1u;
        w7r = w17 != 0 ? w7r : 0xffffffffu;                             // csinv w7, w7, wzr, ne
        uint32_t w19;
        if (lead & 1u) {                                                // B25
            const bool none = w7r == 0xffffffffu;
            put(dst, w20, none ? w6 : w7r);
            const uint32_t w22 = none ? 1u : 0u;
            w19 = w18 - 1u;
            uint32_t w21;
            if (w19 <= w22) {                                           // B40
                w21 = w20 + 1u;
                if (w19 != w22) { w20 = w21; goto b5; }                 // B41
            } else {                                                    // B26..B28
                uint32_t k = ~w22 + w18;
                uint32_t v = w6 + w22;
                do {
                    const uint32_t a = w20 + 1u;
                    w20 += 2u;
                    --k;
                    put(dst, a, v);
                    put(dst, w20, v);
                    ++v;
                } while (k != 0);
                w21 = w20 + 1u;
            }
            w20 += 2u;                                                  // B29
            put(dst, w21, w19 + w6);
        } else {
            w19 = w18 - 1u;                                             // B4
        }
    b5: {
        uint32_t w21 = w6 + 1u;
        uint32_t w23 = w3;
        uint32_t w22 = w21 + w18;
        do {                                                            // B6
            if (w17 != 0) {
                if (w20 != 0) {                                         // B8
                    put(dst, w20, kRestart);
                    put(dst, w20 + 1u, kRestart);
                    w20 += 2u;
                }
                const uint32_t w25 = w7r + w17;                         // B9
                const uint32_t w26 = w6 + w18;
                const uint32_t pa[2] = {w7r, w25};
                const uint32_t pb[2] = {w6, w26};
                put(dst, w20 + 1u, flag ? w25 : w7r);
                put(dst, w20, pa[sel]);
                put(dst, w20 + 2u, pb[sel]);
                put(dst, w20 + 3u, flag ? w26 : w6);
                w20 += 4u;
            } else {
                if (w20 != 0) {                                         // B17
                    put(dst, w20, kRestart);
                    put(dst, w20 + 1u, kRestart);
                    w20 += 2u;
                }
                const uint32_t w25 = w6 + w18;                          // B18
                const uint32_t pa[2] = {w6, w25};
                put(dst, w20 + 1u, flag ? w25 : w6);
                put(dst, w20, pa[sel]);
                w20 += 2u;
            }
            if (w19 != 0) {                                             // B10
                if (flag) {                                             // B12, B13
                    uint32_t i = 0;
                    do {
                        const uint32_t pa[2] = {w21 + i, w22 + i};
                        put(dst, w20 + 1u, w22 + i);
                        put(dst, w20, pa[sel]);
                        w20 += 2u;
                        ++i;
                    } while (w19 != i);
                } else {                                                // B19, B20
                    uint32_t a = w21, b = w22, k = w19;
                    do {
                        const uint32_t pa[2] = {a, b};
                        --k;
                        ++b;
                        put(dst, w20 + 1u, a);
                        ++a;
                        put(dst, w20, pa[sel]);
                        w20 += 2u;
                    } while (k != 0);
                }
            }
            ++w23;                                                      // B14
            w6 += w18;
            w7r += w17;
            w22 += w18;
            w21 += w18;
        } while (w23 != w4);
    }
        const bool z = w17 == 0;                                        // B22
        w1 = w9 + w1;
        w6 = w6 + w9;
        w9 -= z ? 1u : 0u;
        w17 = w18;
    } while (w1 <= w2);
}

void tera_grid_indices(const TeraGridMeshObj* m, uint16_t* dst, uint32_t x0, uint32_t x1, uint32_t y0, uint32_t y1,
                       uint32_t base) {
    const uint32_t chunk = (m->flags & 1u) ? kChunk : 0u;               // sbfx w8, #0, #1; and #7
    if (y1 - y0 < x1 - x0) tera_strip_indices(dst, y0, y1, x0, x1, 0, base, chunk, 0);   // B3
    else tera_strip_indices(dst, x0, x1, y0, y1, 1, base, chunk, 0);   // B1
}

void tera_grid_mesh_fill(TeraGridMeshObj* m, uint8_t* vertices, uint16_t* indices) {
    const uint32_t base_vertex = m->base_vertex;                        // ldr w23, [x0, #0x1c]
    const uint32_t first_index = m->first_index;                        // ldr w24, [x0, #0x24]
    m->flags |= kWritten;
    // vfunc +0x78 f_809023c0: f_809014a0(functor, dst, 0, 4, 8, w - 1, h - 1, 0, w - 1, 0, h - 1, chunk)
    const uint32_t chunk = (m->flags & 1u) ? kChunk : 0u;
    tera_grid_write_vertices(vertices + (uint64_t)base_vertex * 8u, 0, 4, 8, m->cells_x, m->cells_y, 0, m->cells_x, 0,
                             m->cells_y, chunk);
    // vfunc +0x80 f_80900500 (tail call)
    tera_grid_indices(m, indices + first_index, 0, m->cells_x, 0, m->cells_y, 0);
}

}  // namespace hr::port::terrain
