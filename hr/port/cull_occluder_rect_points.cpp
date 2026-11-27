// The occluder's cell rectangle of n view-space points (header: hr/port/cull_occluder_rect_points.h).
#include "port/cull_occluder_rect_points.h"

#include "port/a64.h"

namespace hr::port {

void cull_occluder_rect_points(const Occluder& o, OccluderRect& rect, const float (*points)[3], int32_t n) {
    const float fmax = f32_from_bits(0x7f7fffffu), fmin = f32_from_bits(0xff7fffffu);
    float minx = fmax, miny = fmax, maxx = fmin, maxy = fmin;              // s2, s1, s0, s3
    if (n >= 1) {                                                          // 0x800a7f08..0x800a7f78
        const float floor = o.f5c8;                                        // s4 = [P+0x28]
        for (int32_t k = 0; k < n; k++) {
            const float y = points[k][1], z = points[k][2], x = points[k][0];
            const float nz = -z;
            const float w = floor > nz ? floor : nz;                       // fcsel s6, s4, s6, gt
            const float inv = 1.0f / w;                                    // fdiv s6, s5, s6
            const float px = x * inv, py = y * inv;
            minx = minx < px ? minx : px;                                  // fcsel mi
            miny = miny < py ? miny : py;
            maxx = maxx > px ? maxx : px;                                  // fcsel gt
            maxy = maxy > py ? maxy : py;
        }
    }
    // 0x800a7f98..0x800a7ff0
    const float ymax_f = std::fma(o.f5d4[1], maxy, o.f5dc[1]);            // fmadd s3, s5, s3, s7
    const float xmin_f = std::fma(o.f5d4[0], minx, o.f5dc[0]);            // fmadd s2, s4, s2, s6
    const float xmax_f = std::fma(o.f5d4[0], maxx, o.f5dc[0]);            // fmadd s0, s4, s0, s6
    const float ymin_f = std::fma(o.f5d4[1], miny, o.f5dc[1]);            // fmadd s1, s5, s1, s7
    const int32_t Ymax = fcvtzs_w(ymax_f), Xmin = fcvtzs_w(xmin_f), Xmax = fcvtzs_w(xmax_f), Ymin = fcvtzs_w(ymin_f);
    const int32_t H = o.h5d2, W = o.h5d0;
    const int32_t y0 = (int32_t)((uint32_t)H - (uint32_t)Ymax);
    rect.x0 = Xmin < 0 ? 0 : Xmin;                                         // bic w8, w8, w8, asr #31
    rect.y0 = y0 < 0 ? 0 : y0;
    rect.x1 = Xmax < W ? Xmax : W;                                         // csel lt
    const int32_t y1 = (int32_t)((uint32_t)H - (uint32_t)Ymin);
    rect.y1 = y1 < H ? y1 : H;
}

}  // namespace hr::port
