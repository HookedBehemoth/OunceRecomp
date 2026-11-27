// cull_cpu_shapes' submesh run builder (header: hr/port/ccs_submesh_runs.h).
#include "port/ccs_submesh_runs.h"

#include <cmath>

#include "port/a64.h"
#include "port/cull_occluder_rect_points.h"

namespace hr::port {

namespace {

int32_t sub_w(int32_t a, int32_t b) { return (int32_t)((uint32_t)a - (uint32_t)b); }
int32_t max0_w(int32_t a) { return a < 0 ? 0 : a; }   // bic w, w, w, asr #31

/// fcmp v, #0; fneg; fcsel lt: −v when v < 0 or unordered
float sel_abs(float v) { return !(v >= 0.0f) ? -v : v; }

/// The pyramid and the depth cells over rect (0x800a0d00.. / 0x800a12f4..; the same blocks as
/// cull_occluder_sphere_test B2..B23, hr/port/cull_occluder.cpp, with the box's nearest depth)
uint32_t occluder_cells(const Occluder& o, const OccluderRect& rect, float nearest) {
    const uint32_t res = 1u & ~(o.w000 >> 1);
    int32_t level = (int8_t)o.b6da;
    if (level >= 0) {
        const int32_t x0 = rect.x0, y0 = rect.y0, x1 = rect.x1, y1 = rect.y1;
        for (;;) {
            const uint32_t sh = (uint32_t)(level + 1) & 31;
            int32_t cy = y0 >> sh;
            const int32_t cy1 = y1 >> sh;
            if (cy > cy1) return res;
            const int32_t cx = x0 >> sh, cx1 = x1 >> sh;
            const uint32_t li = (uint32_t)level < o.w6c0 ? (uint32_t)level : 0;
            if (cx > cx1) return res;
            const OccluderLevel& L = o.q6c8[li];
            const uint32_t stride = L.h00;
            uint32_t start = (uint32_t)cy * stride + (uint32_t)cx + L.h04;
            const int32_t width = cx1 - cx + 1;
            bool descend = false;
            for (;;) {
                int32_t k = width;
                uint32_t c = start;
                for (;;) {
                    const uint32_t ci = c < o.w6b0 ? c : 0;
                    const OccluderPyramidCell& cell = o.q6b8[(int32_t)ci];
                    if (nearest < cell.f00) return 0;
                    if (cell.b08 & 3) {
                        descend = true;
                        break;
                    }
                    if (!(cell.f04 < nearest)) {                          // b.pl: >= or unordered
                        descend = true;
                        break;
                    }
                    c = c + 1;
                    k = k - 1;
                    if (k == 0) break;
                }
                if (descend) break;
                start = start + stride;
                const bool last = cy == cy1;
                cy = cy + 1;
                if (last) return res;
            }
            const bool more = level > 0;
            level = level - 1;
            if (!more) break;
        }
    }
    const int32_t x0 = rect.x0, y0 = rect.y0, x1 = rect.x1, y1 = rect.y1;
    if (y0 > y1) return res;
    if (x0 > x1) return res;
    const int64_t stride = o.w5c0;
    const OccluderDepthCell* row = o.q668 + stride * (int64_t)y0 + (int64_t)x0;
    const int32_t width = x1 - x0 + 1;
    uint32_t bits = 0;
    int64_t y = y0;
    for (;;) {
        const OccluderDepthCell* c = row;
        int32_t k = width;
        do {
            if (nearest < c->f00) return 0;
            bits = c->b07 | bits;
            k = k - 1;
            c++;
        } while (k != 0);
        const int32_t end = y1 + 1;
        y = y + 1;
        row += stride;
        if (end == (int32_t)y) break;
    }
    return res | (bits & 3) << 1;                                         // 0x800a1c14 / 0x800a2784 (0x800a34a8: bits 0)
}

/// The direct draw of submeshes [s, e) (0x800a1708..0x800a1774 / 0x800a1ae0..0x800a1b64)
void draw_run(const CcsMesh& mesh, int32_t s, int32_t e) {
    const CcsSubmesh* T = mesh.q00;
    const uint64_t first = T[s].w00;                                       // ldr w20, [x8, x9]
    const CcsSubmesh& last = T[(int64_t)e - 1];                            // ldp w8, w28, [x10, #-8]
    const uint64_t span = (uint64_t)last.w00 - first;                      // sub x8, x8, x20
    const int64_t shifted = (int64_t)span >> (mesh.w28 & 63);              // asr x26, x8, x9
    uint64_t out[2] = {0, 0};                                              // str xzr ×2
    hook_ccs_buffer_address(mesh.q10, out);
    out[0] = out[0] + first;
    const uint32_t count = (uint32_t)last.w04 + (uint32_t)shifted;         // add w4, w28, w26
    hook_ccs_draw_elements_instanced(8, mesh.w24, mesh.w28, out, count, mesh.w30, 1, 1);
}

}  // namespace

bool ccs_submesh_occluded(const CcsOccluder& o, const CullBox& b) {
    const float t10 = 0.5f * (b.min[0] + b.max[0]);                        // the centre
    const float t11 = (b.min[1] + b.max[1]) * 0.5f;
    const float t13 = (b.min[2] + b.max[2]) * 0.5f;
    const float t14 = 0.5f * (b.max[0] - b.min[0]);                        // the half extent
    const float t16 = (b.max[1] - b.min[1]) * 0.5f;
    const float t18 = (b.max[2] - b.min[2]) * 0.5f;
    const float (*R)[4] = o.f328;                                          // O+0x328, +0x338, +0x348
    // The view depth and the depth extent (row 2)
    const float zc = R[2][3] + std::fma(R[2][2], t13, std::fma(R[2][0], t10, R[2][1] * t11));
    const float ext = sel_abs(t18 * R[2][2]) + (sel_abs(R[2][0] * t14) + sel_abs(R[2][1] * t16));
    const float nearest = -zc - ext;                                       // t35
    if (nearest < o.f6a0) return false;                                    // b.mi: visible (0x800a0a2c / 0x800a0b28)
    // The view x and y of the centre (rows 0, 1)
    const float X = R[0][3] + std::fma(R[0][2], t13, std::fma(R[0][0], t10, t11 * R[0][1]));
    const float Y = R[1][3] + std::fma(R[1][2], t13, std::fma(R[1][0], t10, t11 * R[1][1]));
    OccluderRect rect;
    if (o.b6df == 1) {
        // The 8 corners: index bit 2 = x, bit 1 = y, bit 0 = z (0: −, 1: +); sp+0x8c0 + 12·k
        const float centre[3] = {X, Y, zc};
        float pts[8][3];
        for (int k = 0; k < 8; k++) {
            const bool px = (k & 4) != 0, py = (k & 2) != 0, pz = (k & 1) != 0;
            for (int r = 0; r < 3; r++) {
                const float yy = t16 * R[r][1];
                const float inner = py ? yy : -yy;                         // fneg of the product
                const float a = std::fma(px ? R[r][0] : -R[r][0], t14, inner);   // fmadd / fmsub
                const float c = std::fma(pz ? R[r][2] : -R[r][2], t18, a);
                pts[k][r] = c + centre[r];
            }
        }
        cull_occluder_rect_points(o, rect, pts, 8);                        // bl 0x800a7f00
    } else {
        const float hx = (sel_abs(t14 * R[0][0]) + sel_abs(t16 * R[0][1])) + sel_abs(t18 * R[0][2]);
        const float hy = (sel_abs(t14 * R[1][0]) + sel_abs(t16 * R[1][1])) + sel_abs(t18 * R[1][2]);
        const float floor = o.f5c8 > nearest ? o.f5c8 : nearest;           // fcsel gt
        const float far = ext - zc;
        const float xm = X - hx, ym = Y - hy, xp = X + hx, yp = Y + hy;
        const float e0 = frecpe_f32(far), e1 = frecpe_f32(floor);
        const float xmin = fmin_a64(e0 * xm, e1 * xm);
        const float ymin = fmin_a64(e0 * ym, e1 * ym);
        const float xmax = fmax_a64(e0 * xp, e1 * xp);
        const float ymax = fmax_a64(e0 * yp, e1 * yp);
        const int32_t Xmin = fcvtzs_w(std::fma(xmin, o.f5d4[0], o.f5dc[0]));
        const int32_t Ymin = fcvtzs_w(std::fma(ymin, o.f5d4[1], o.f5dc[1]));
        const int32_t Xmax = fcvtzs_w(std::fma(xmax, o.f5d4[0], o.f5dc[0]));
        const int32_t Ymax = fcvtzs_w(std::fma(ymax, o.f5d4[1], o.f5dc[1]));
        const int32_t H = o.h5d2, W = o.h5d0;
        rect.x0 = max0_w(Xmin);
        rect.y0 = max0_w(sub_w(H, Ymax));
        rect.x1 = Xmax < W ? Xmax : W;
        const int32_t y1 = sub_w(H, Ymin);
        rect.y1 = y1 < H ? y1 : H;
    }
    return occluder_cells(o, rect, nearest) == 1;                          // cmp w8, #1 (0x800a10e8 / 0x800a16e8)
}

bool ccs_submesh_runs(CcsSubmeshList& lr, const CcsShapeEntry& entry, int32_t lod, uint32_t w54, const CcsOccluder* o,
                      const CullVolume& cv) {
    CcsRun* list = lr.q00;                                                 // x27 = [Lr+0] (0x800a08ac)
    const CcsMesh* meshes = entry.q00->q18;
    const CcsMesh& mesh = meshes[lod];                                     // smaddl (0x800a08cc): [sp+0x170]
    if ((w54 & 0x80) && o) {                                               // 0x800a08d4 / 0x800a08dc
        CcsRun* out = list;                                                // [sp+0xd0]
        const CullBox* boxes = entry.q40;                                  // 0x800a08e4..0x800a0910
        if (lod >= 1)
            for (int32_t l = 0; l < lod; l++) boxes = boxes + meshes[l].h34;
        const int32_t n = mesh.h34;                                        // w22 (0x800a091c)
        if (n != 0) {
            int32_t i = 0;                                                 // w26
            do {
                int32_t e;                                                 // w23: the run's end
                const CcsSubmesh* T = mesh.q00;
                bool start = cull_frustum_aabb(cv, boxes[i]);              // 0x800a0964
                if (start && !(T[i].w04 < 0)) start = !ccs_submesh_occluded(*o, boxes[i]);   // tbnz w8, #31
                if (!start) {
                    e = i;                                                 // 0x800a16f0 (no run)
                } else {
                    int32_t j = i + 1;                                     // 0x800a0a30..
                    if (j >= n) {
                        e = j;
                    } else {
                        for (;;) {
                            if (!cull_frustum_aabb(cv, boxes[j])) break;   // 0x800a0a60
                            if (!(T[j].w04 < 0) && ccs_submesh_occluded(*o, boxes[j])) break;
                            j = j + 1;                                     // 0x800a0a40
                            if (j == n) break;                             // 0x800a1470
                        }
                        e = j;
                    }
                    if (out) {                                             // 0x800a10fc
                        out->h00 = (uint16_t)i;
                        out->h02 = (uint16_t)(e - i);
                        out->h04 = (uint16_t)lod;
                        out = out + 1;
                    } else {
                        draw_run(mesh, i, e);                              // 0x800a1708
                        out = nullptr;
                    }
                }
                i = e + 1;                                                 // 0x800a16f8: submesh e is not tested
            } while (i < n);
        }
        list = out;                                                        // 0x800a1a7c
        if (list) {
            list->h04 = 0;                                                 // 0x800a1a84: the end entry
            list->h00 = 0;
            list->h02 = 0;
        }
    } else {
        CullSubmeshCursor c;                                               // 0x800a1ab8: {0, −1, 0, 0, 0}
        c.w00 = 0;
        c.w04 = -1;
        if (list) {                                                        // 0x800a2bac
            while (cull_submesh_next_visible(entry, c, cv, lod)) {
                list->h00 = (uint16_t)c.w08;
                list->h04 = (uint16_t)lod;
                list->h02 = (uint16_t)c.w0c;
                list = list + 1;
            }
            list->h04 = 0;                                                 // 0x800a1a84
            list->h00 = 0;
            list->h02 = 0;
        } else {
            while (cull_submesh_next_visible(entry, c, cv, lod))           // 0x800a1ad8
                draw_run(mesh, c.w08, c.w08 + c.w0c);
        }
    }
    lr.b10 = (uint8_t)lod;                                                 // 0x800a1a90
    // ldr x8, [x22]; ldrh w8, [x8, #2]. With [Lr+0] null the engine reads address 2 here (faults); the port returns
    // false instead of dereferencing null.
    if (!lr.q00) return false;
    return lr.q00[0].h02 != 0;
}

}  // namespace hr::port
