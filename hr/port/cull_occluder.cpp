// Verified against 0x834bca90 .. 0x834bcd60 by line on 2026-11-27: 0 deviations fixed
// The occluder sphere test (header: hr/port/cull_occluder.h). Blocks as `re fn 0x834bca90` prints them.
#include "port/cull_occluder.h"

#include <cmath>

#include "port/a64.h"

namespace hr::port {

namespace {

int32_t sub_w(int32_t a, int32_t b) { return (int32_t)((uint32_t)a - (uint32_t)b); }
int32_t max0_w(int32_t a) { return a < 0 ? 0 : a; }   // bic w, w, w, asr #31

}  // namespace

uint32_t cull_occluder_sphere_test(const Occluder& o, const float v[3], float r, float nearest,
                                   const OccluderRect& stale) {
    OccluderRect rect = stale;
    const uint8_t mode = o.b6de;
    if (mode == 0) {                                                      // B1 0x834bcab8..0x834bcb70
        const float z = v[2];
        const float nz = -z;
        const float far = r - z;
        const float nr = nz - r;
        const float floor = o.f5c8 > nr ? o.f5c8 : nr;                    // fcsel gt
        const float e0 = frecpe_f32(far), e1 = frecpe_f32(floor);         // frecpe v2.2s
        const float x = v[0], y = v[1];
        const float xm = x - r, ym = y - r;
        const float xp = r + x, yp = r + y;
        const float xmax = fmax_a64(e0 * xp, e1 * xp);                    // fmaxp
        const float ymax = fmax_a64(e0 * yp, e1 * yp);
        const float xmin = fmin_a64(e0 * xm, e1 * xm);                    // fminp
        const float ymin = fmin_a64(e0 * ym, e1 * ym);
        const int32_t Xmax = fcvtzs_w(std::fma(xmax, o.f5d4[0], o.f5dc[0]));   // fmla v7.2s; fcvtzs
        const int32_t Ymax = fcvtzs_w(std::fma(ymax, o.f5d4[1], o.f5dc[1]));
        const int32_t Xmin = fcvtzs_w(std::fma(xmin, o.f5d4[0], o.f5dc[0]));   // fmla v6.2s; fcvtzs
        const int32_t Ymin = fcvtzs_w(std::fma(ymin, o.f5d4[1], o.f5dc[1]));
        const int32_t H = o.h5d2, W = o.h5d0;
        rect.x0 = max0_w(Xmin);
        rect.y0 = max0_w(sub_w(H, Ymax));
        rect.x1 = Xmax < W ? Xmax : W;
        const int32_t y1 = sub_w(H, Ymin);
        rect.y1 = y1 < H ? y1 : H;
    } else if (mode == 1) {                                               // B29
        hook_occluder_rect_mode1(o.p5a0, rect, v);
    } else if (mode == 2) {                                               // B32
        const float rxyz[3] = {r, r, r};
        hook_occluder_rect_mode2(o.p5a0, rect, v, rxyz);
    }

    // B2: the pyramid, from the top level down
    const uint32_t res = 1u & ~(o.w000 >> 1);
    int32_t level = (int8_t)o.b6da;
    if (level >= 0) {
        const int32_t x0 = rect.x0, y0 = rect.y0, x1 = rect.x1, y1 = rect.y1;   // B3
        for (;;) {                                                        // B4
            const uint32_t sh = (uint32_t)(level + 1) & 31;
            int32_t cy = y0 >> sh;
            const int32_t cy1 = y1 >> sh;
            if (cy > cy1) return res;
            const int32_t cx = x0 >> sh, cx1 = x1 >> sh;                  // B5
            const uint32_t li = (uint32_t)level < o.w6c0 ? (uint32_t)level : 0;
            if (cx > cx1) return res;
            const OccluderLevel& L = o.q6c8[li];                          // B6
            const uint32_t stride = L.h00;
            uint32_t start = (uint32_t)cy * stride + (uint32_t)cx + L.h04;
            const int32_t width = cx1 - cx + 1;
            bool descend = false;
            for (;;) {                                                    // B7: a row
                int32_t k = width;
                uint32_t c = start;
                for (;;) {                                                // B8
                    const uint32_t ci = c < o.w6b0 ? c : 0;
                    const OccluderPyramidCell& cell = o.q6b8[(int32_t)ci];
                    if (nearest < cell.f00) return 0;                     // B24
                    if (cell.b08 & 3) {                                   // B9
                        descend = true;
                        break;
                    }
                    if (!(cell.f04 < nearest)) {                          // B10 (b.pl: >= or unordered)
                        descend = true;
                        break;
                    }
                    c = c + 1;                                            // B11
                    k = k - 1;
                    if (k == 0) break;
                }
                if (descend) break;
                start = start + stride;                                   // B12
                const bool last = cy == cy1;
                cy = cy + 1;
                if (last) return res;                                     // B13
            }
            const bool more = level > 0;                                  // B14
            level = level - 1;
            if (!more) break;
        }
    }

    // B15..B23: the depth cells over the rectangle
    const int32_t x0 = rect.x0, y0 = rect.y0, x1 = rect.x1, y1 = rect.y1;
    if (y0 > y1) return res;                                              // B26
    if (x0 > x1) return res;
    const int64_t stride = o.w5c0;                                        // B17
    const OccluderDepthCell* row = o.q668 + stride * (int64_t)y0 + (int64_t)x0;
    const int32_t width = x1 - x0 + 1;
    uint32_t bits = 0;
    int64_t y = y0;
    for (;;) {                                                            // B18
        const OccluderDepthCell* c = row;
        int32_t k = width;
        do {                                                              // B19
            if (nearest < c->f00) return 0;                               // B24
            bits = c->b07 | bits;                                         // B20
            k = k - 1;
            c++;
        } while (k != 0);
        const int32_t end = y1 + 1;                                       // B21
        y = y + 1;
        row += stride;
        if (end == (int32_t)y) break;
    }
    return res | (bits & 3) << 1;                                         // B22, B23
}

}  // namespace hr::port
