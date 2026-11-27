// The occluder sphere test (cull_occluder_sphere_test 0x834bca90); the overview is in cull/occluder_sphere.h. The
// B<n> names in the section comments are the basic blocks as `tools/re/re --game games/oot fn 0x834bca90` prints
// them. Exactness: frecpe, fmaxp / fminp and fcvtzs are the A64 operations (port/a64.h); the compares keep the
// NaN rules noted.
#include "port/cull/occluder_sphere.h"

#include <cmath>

#include "port/a64.h"

namespace hr::port::cull {

namespace {

int32_t sub_wrap(int32_t a, int32_t b) { return (int32_t)((uint32_t)a - (uint32_t)b); }
int32_t max_zero(int32_t a) { return a < 0 ? 0 : a; }   // bic w, w, w, asr #31

}  // namespace

/// Phases: project the sphere to a cell rectangle (inline perspective, or one of the two mode hooks); walk the depth
/// pyramid from the top level down, where a cell farther than the sphere proves it visible and a level whose cells
/// are all decided ends the test; when no level decides, scan the full-resolution depth cells over the rectangle and
/// OR their bits into the result.
uint32_t cull_occluder_sphere_test(const Occluder& o, const float v[3], float r, float nearest,
                                   const OccluderRect& stale) {
    OccluderRect rect = stale;
    const OccluderProjection mode = o.projection_mode;
    if (mode == OccluderProjection::kPerspective) {                       // B1 0x834bcab8..0x834bcb70
        const float z = v[2];
        const float nz = -z;
        const float far = r - z;
        const float nr = nz - r;
        const float floor = o.depth_floor > nr ? o.depth_floor : nr;      // fcsel gt
        const float e0 = frecpe_f32(far), e1 = frecpe_f32(floor);         // frecpe v2.2s
        const float x = v[0], y = v[1];
        const float xm = x - r, ym = y - r;
        const float xp = r + x, yp = r + y;
        const float xmax = fmax_a64(e0 * xp, e1 * xp);                    // fmaxp
        const float ymax = fmax_a64(e0 * yp, e1 * yp);
        const float xmin = fmin_a64(e0 * xm, e1 * xm);                    // fminp
        const float ymin = fmin_a64(e0 * ym, e1 * ym);
        const int32_t Xmax = fcvtzs_w(std::fma(xmax, o.projection_scale[0], o.projection_offset[0]));   // fmla; fcvtzs
        const int32_t Ymax = fcvtzs_w(std::fma(ymax, o.projection_scale[1], o.projection_offset[1]));
        const int32_t Xmin = fcvtzs_w(std::fma(xmin, o.projection_scale[0], o.projection_offset[0]));
        const int32_t Ymin = fcvtzs_w(std::fma(ymin, o.projection_scale[1], o.projection_offset[1]));
        const int32_t H = o.grid_ny_minus_1, W = o.grid_nx_minus_1;
        rect.x0 = max_zero(Xmin);
        rect.y0 = max_zero(sub_wrap(H, Ymax));
        rect.x1 = Xmax < W ? Xmax : W;
        const int32_t y1 = sub_wrap(H, Ymin);
        rect.y1 = y1 < H ? y1 : H;
    } else if (mode == OccluderProjection::kMode1) {                      // B29
        cull_occluder_rect_mode1(o.projection, rect, v);
    } else if (mode == OccluderProjection::kMode2) {                      // B32
        const float rxyz[3] = {r, r, r};
        cull_occluder_rect_mode2(o.projection, rect, v, rxyz);
    }

    // B2..B14: the pyramid, from the top level down
    const uint32_t res = 1u & ~(o.flags >> OccluderFlag::kNoUndecidedBit);
    int32_t level = (int8_t)o.top_level;
    if (level >= 0) {
        const int32_t x0 = rect.x0, y0 = rect.y0, x1 = rect.x1, y1 = rect.y1;
        for (;;) {                                                        // B4: one level
            const uint32_t sh = (uint32_t)(level + 1) & 31;
            int32_t cy = y0 >> sh;
            const int32_t cy1 = y1 >> sh;
            if (cy > cy1) return res;
            const int32_t cx = x0 >> sh, cx1 = x1 >> sh;
            const uint32_t li = (uint32_t)level < o.level_count ? (uint32_t)level : 0;
            if (cx > cx1) return res;
            const OccluderLevel& L = o.levels[li];
            const uint32_t stride = L.row_stride;
            uint32_t start = (uint32_t)cy * stride + (uint32_t)cx + L.first_cell;
            const int32_t width = cx1 - cx + 1;
            bool descend = false;
            for (;;) {                                                    // B7: a row
                int32_t k = width;
                uint32_t c = start;
                for (;;) {                                                // B8: a cell
                    const uint32_t ci = c < o.pyramid_cell_count ? c : 0;
                    const OccluderPyramidCell& cell = o.pyramid_cells[(int32_t)ci];
                    if (nearest < cell.far_depth) return 0;               // B24: proven visible
                    if (cell.undecided & 3) {
                        descend = true;
                        break;
                    }
                    if (!(cell.near_depth < nearest)) {                   // b.pl: >= or unordered
                        descend = true;
                        break;
                    }
                    c = c + 1;
                    k = k - 1;
                    if (k == 0) break;
                }
                if (descend) break;
                start = start + stride;                                   // B12
                const bool last = cy == cy1;
                cy = cy + 1;
                if (last) return res;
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
    const int64_t stride = o.depth_row_stride;
    const OccluderDepthCell* row = o.depth_cells + stride * (int64_t)y0 + (int64_t)x0;
    const int32_t width = x1 - x0 + 1;
    uint32_t bits = 0;
    int64_t y = y0;
    for (;;) {                                                            // B18: a row
        const OccluderDepthCell* c = row;
        int32_t k = width;
        do {
            if (nearest < c->far_depth) return 0;                         // B24: proven visible
            bits = c->bits | bits;
            k = k - 1;
            c++;
        } while (k != 0);
        const int32_t end = y1 + 1;
        y = y + 1;
        row += stride;
        if (end == (int32_t)y) break;
    }
    return res | (bits & 3) << 1;                                         // B22, B23
}

}  // namespace hr::port::cull
