// The libs/ variant of host.cpp: gsys::FitShadowCascade (libs/src/gsys/gsys_SunShadow.cpp) on the record in the data
// region (gsys::ShadowCascadeRecord has the engine's layout: used in place), the whole region compared with the
// engine's after, word by word within libs_compare's tolerance.
// Set apart (not counted):
//  - a singular or ill-conditioned camera view (|det| under 1e-6 of its rows' norms' product): the engine then reads
//    registers and stack slots it never wrote;
//  - inputs with an infinity, NaN or a value past 1e18 (fused / plain overflow and NaN results);
//  - ill-conditioned cases: libs run again with the record's matrices, the camera view and the body's vertices moved by 4e-7 (relative,
//    alternating signs: the rounding of one operation) lands beyond the tolerance of its own first result. The
//    warp divides by the difference of two camera depths and inverts products of four matrices, so near-equal depths
//    or a near-singular warp make the rounding order decide; also set apart when the largest relative move of the
//    words beyond tolerance under the nudge is at least 1/30 of their largest relative distance to the engine's (a sensitivity the engine's own roundings,
//    many more than one nudge, reach; e.g. f = depth + n cancelling) (a singular warp matrix also makes the engine read its
//    stack residue; the warp's world matrix is also checked directly, from the engine's warp view);
//  - an ill-conditioned warp frustum: far = depth + near cancelling (|far| under |near| / 4) or near or far past 100
//    depths (read back from the warp projection), or near past 50 depths of the body's box in the warp's light space
//    (the warp view's, any depth mode) or, in a depth mode past 1, past 100 body diameters: the frustum's terms scale
//    the rounding of near by near / depth;
//  - type 0: two body vertices whose camera depths differ by the same-point epsilon within 1e-4 (relative): the
//    nearest point averages one in or not by the rounding;
//  - type 2 snapped: the box offset in half texels within 1e-3 of an integer (the floor goes either way);
// Build and run: LIBS=1 hr/port/tests/run.sh sun_shadow_lispsm_fit [seed]
#include <sys/mman.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "gsys/gsys_SunShadow.h"
#include "port/tests/libs_compare.h"

namespace {
constexpr uintptr_t kData = 0x10000000;
constexpr size_t kRegion = 0x4000;
FILE* f;
void rd(void* p, size_t n) {
    if (std::fread(p, n, 1, f) != 1) { std::puts("short read"); std::exit(2); }
}
u32 g_depth = 0;
double det44_rel(const nn::util::MatrixRowMajor4x4f& p);
bool huge(double x) { return !std::isfinite(x) || std::fabs(x) > 1e18; }
/// The warp's world matrix (the engine's warp view, y / z swapped, the light projection, the light view) is singular
/// or ill-conditioned: the engine's inverse then fails (its stack residue is read) or decides by its rounding
bool warp_singular(const gsys::ShadowCascadeRecord& engine, const gsys::ShadowCascadeRecord& input) {
    double a[4][4] = {}, b[4][4], c[4][4];
    for (int i = 0; i < 3; i++) for (int j = 0; j < 4; j++) a[i][j] = engine.warpView.m[i][j];
    a[3][3] = 1;
    static const int swap[4] = {0, 2, 1, 3};
    for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) {   // a · swapYZ · lightProj
        b[i][j] = 0;
        for (int k = 0; k < 4; k++) b[i][j] += a[i][swap[k]] * input.lightProj.m[k][j];
    }
    double lv[4][4] = {};
    for (int i = 0; i < 3; i++) for (int j = 0; j < 4; j++) lv[i][j] = input.lightView.m[i][j];
    lv[3][3] = 1;
    for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) {
        c[i][j] = 0;
        for (int k = 0; k < 4; k++) c[i][j] += b[i][k] * lv[k][j];
    }
    nn::util::MatrixRowMajor4x4f m;
    for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) m.m[i][j] = float(c[i][j]);
    return det44_rel(m) < 1e-6;
}
double det44_rel(const nn::util::MatrixRowMajor4x4f& p) {
    double m[4][4], det = 1, norms = 1;
    for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) m[i][j] = p.m[i][j];
    for (int i = 0; i < 4; i++) norms *= std::sqrt(m[i][0] * m[i][0] + m[i][1] * m[i][1] + m[i][2] * m[i][2] + m[i][3] * m[i][3]);
    for (int c = 0; c < 4; c++) {
        int piv = c;
        for (int r = c + 1; r < 4; r++) if (std::fabs(m[r][c]) > std::fabs(m[piv][c])) piv = r;
        if (m[piv][c] == 0) return 0;
        if (piv != c) for (int j = 0; j < 4; j++) std::swap(m[c][j], m[piv][j]);
        det *= m[c][c];
        for (int r = c + 1; r < 4; r++) { const double k = m[r][c] / m[c][c]; for (int j = c; j < 4; j++) m[r][j] -= k * m[c][j]; }
    }
    return norms > 0 ? std::fabs(det) / norms : 0;
}
double det34_rel(const nn::util::MatrixRowMajor4x3f& v) {
    const auto& m = v.m;
    const double det = double(m[0][0]) * (double(m[1][1]) * m[2][2] - double(m[1][2]) * m[2][1]) -
                       double(m[0][1]) * (double(m[1][0]) * m[2][2] - double(m[1][2]) * m[2][0]) +
                       double(m[0][2]) * (double(m[1][0]) * m[2][1] - double(m[1][1]) * m[2][0]);
    double norms = 1;
    for (int r = 0; r < 3; r++) norms *= std::sqrt(double(m[r][0]) * m[r][0] + double(m[r][1]) * m[r][1] + double(m[r][2]) * m[r][2]);
    return norms > 0 ? std::fabs(det) / norms : 0;
}
}  // namespace

namespace gsys {
u32 GetGraphicsDepthMode() { return g_depth; }
}  // namespace gsys

/// The shadow cascade record's floats (byte offset o): the body's corners and diameter, the splits, the matrices and
/// boxes, the planes, the fit's offset and scale; not its counts, flags, corner indices and pointers
static bool is_record_float(size_t o) {
    return (o >= 0xcc && o < 0x134) || o == 0x144 || o == 0x154 || (o >= 0x158 && o < 0x490) || (o >= 0x494 && o < 0x614) ||
           (o >= 0x618 && o < 0x628);
}

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    uint8_t* data = (uint8_t*)kData;
    if (mmap(data, kRegion, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != data) {
        std::perror("mmap");
        return 2;
    }
    f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    uint32_t n;
    rd(&n, 4);
    const long only = argc > 2 ? std::atol(argv[2]) : -1;
    std::vector<uint8_t> after(kRegion), before(kRegion), perturbed(kRegion);
    uint32_t bad = 0, inexact = 0, apart = 0;
    for (uint32_t c = 0; c < n; c++) {
        rd(before.data(), kRegion);
        std::memcpy(data, before.data(), kRegion);
        uint32_t w2, cvo, depth, mask;
        float a0, a1, regs[12], inverse[16];
        rd(&w2, 4), rd(&cvo, 4), rd(&a0, 4), rd(&a1, 4), rd(&depth, 4);
        rd(regs, sizeof regs), rd(inverse, sizeof inverse), rd(&mask, 4);
        rd(after.data(), kRegion);
        if (only >= 0 && c != only) continue;
        auto& record = *reinterpret_cast<gsys::ShadowCascadeRecord*>(data);
        nn::util::MatrixRowMajor4x3f cv;
        std::memcpy(&cv, data + cvo, sizeof cv);
        s32 grid[2];
        std::memcpy(grid, data + 0x3100, sizeof grid);
        g_depth = depth;
        // (the set-apart tests on the inputs)
        bool apartCase = det34_rel(cv) < 1e-6 || huge(a0) || huge(a1) || huge(record.samePointEpsilon) ||
                         huge(record.nearDistance) || huge(record.farDistance) || huge(record.body.diameter);
        for (int i = 0; i < 12; i++) apartCase |= huge((&cv.m[0][0])[i]) || huge((&record.lightView.m[0][0])[i]);
        for (int i = 0; i < 16; i++) apartCase |= huge((&record.lightProj.m[0][0])[i]);
        const gsys::ShadowBodyPolygonList& list = record.body.lists[record.body.current < 2 ? record.body.current : 0];
        for (s32 i = 0; i < list.count; i++)
            for (s32 k = 0; k < list.At(i)->count; k++) {
                const nn::util::Float3& v = list.At(i)->At(k);
                apartCase |= huge(v.x) || huge(v.y) || huge(v.z);
            }
        {   // (the perturbed run)
            auto nudge = [](f32* p, int n) { for (int i = 0; i < n; i++) p[i] *= (i & 1) ? 1.0f - 4e-7f : 1.0f + 4e-7f; };
            nn::util::MatrixRowMajor4x3f cvp = cv;
            nudge(&cvp.m[0][0], 12);
            nudge(&record.lightView.m[0][0], 12), nudge(&record.lightProj.m[0][0], 16), nudge(&record.cameraView.m[0][0], 12);
            const gsys::ShadowBodyPolygonList& nl = record.body.lists[record.body.current < 2 ? record.body.current : 0];
            for (s32 i = 0; i < nl.count; i++)
                for (s32 k = 0; k < nl.At(i)->count; k++) nudge(&const_cast<gsys::ShadowBodyPolygon*>(nl.At(i))->At(k).x, 3);
            gsys::FitShadowCascade(record, cvp, w2, grid, a0, a1);
            std::memcpy(perturbed.data(), data, kRegion);
            std::memcpy(data, before.data(), kRegion);
        }
        gsys::FitShadowCascade(record, cv, w2, grid, a0, a1);
        std::vector<uint32_t> got(kRegion / 4), want(kRegion / 4);
        std::memcpy(got.data(), data, kRegion), std::memcpy(want.data(), after.data(), kRegion);
        const int cmp = libs_compare::compare(got, want, [](size_t i) { return is_record_float(4 * i); });
        if (cmp == 2) {
            std::vector<uint32_t> pert(kRegion / 4);
            std::memcpy(pert.data(), perturbed.data(), kRegion);
            // (the nudged inputs themselves differ; the outputs past them are what is compared)
            for (size_t i = 0; i < pert.size(); i++)
                if (pert[i] != got[i] && !libs_compare::near(pert[i], got[i])) { apartCase = apartCase || i * 4 >= 0x1c8; }
            // (sensitive: the largest relative move of an output word under the nudge is at least 1/30 of the largest
            // relative distance to the engine's, over the words beyond tolerance: the engine's own chain of roundings
            // explains that much)
            double moved = 0, off = 0;
            bool finite = true;
            for (size_t i = 0x1c8 / 4; i < got.size(); i++) {
                if (libs_compare::near(got[i], want[i])) continue;
                float g, w, p;
                std::memcpy(&g, &got[i], 4), std::memcpy(&w, &want[i], 4), std::memcpy(&p, &pert[i], 4);
                finite = finite && std::isfinite(g) && std::isfinite(w) && std::isfinite(p);
                const double scale = std::max(std::fabs(double(g)), 1e-3);
                moved = std::max(moved, std::fabs(double(p) - g) / scale);
                off = std::max(off, std::fabs(double(w) - g) / scale);
            }
            apartCase = apartCase || (finite && moved * 30 >= off);
            // (an ill-conditioned warp: its frustum's near n and far f, read back from a warp projection (libs', or the
            // engine's when libs built none), with f = depth + n cancelling (|f| under n / 4) or n or f past 100 depths:
            // the frustum's depth terms then scale the rounding of n by n / depth)
            if (w2 >= 3 || w2 == 0) {
                const auto& lw = reinterpret_cast<const gsys::ShadowCascadeRecord*>(data)->warpProj;
                const auto& ew = reinterpret_cast<const gsys::ShadowCascadeRecord*>(after.data())->warpProj;
                const auto& bw = reinterpret_cast<const gsys::ShadowCascadeRecord*>(before.data())->warpProj;
                const auto& wp = std::memcmp(&lw, &bw, sizeof lw) != 0 ? lw : ew;
                const double nn = wp.m[0][0], k = wp.m[2][2];
                const double ff = depth == 1 ? k * nn / (k - 1) : nn * (k + 1) / (k - 1);
                const double dd = std::fabs(ff - nn);
                const double diameter = reinterpret_cast<const gsys::ShadowCascadeRecord*>(before.data())->body.diameter;
                if (depth <= 1 && std::isfinite(ff) &&
                    (std::fabs(ff) < 0.25 * std::fabs(nn) || std::fabs(nn) > 100 * dd || std::fabs(ff) > 100 * dd))
                    apartCase = true;
                // (any depth mode: n past 50 depths of the body's box in the warp's light space)
                const auto& in = *reinterpret_cast<const gsys::ShadowCascadeRecord*>(before.data());
                const auto& wv = reinterpret_cast<const gsys::ShadowCascadeRecord*>(after.data())->warpView;
                nn::util::MatrixRowMajor4x4f warpLight{};
                static const int swap[4] = {0, 2, 1, 3};
                for (int i = 0; i < 4; i++)
                    for (int j = 0; j < 4; j++) {
                        double s = 0;
                        for (int q = 0; q < 4; q++) s += (i < 3 ? double(wv.m[i][swap[q]]) : (swap[q] == 3 ? 1.0 : 0.0)) * in.lightProj.m[q][j];
                        warpLight.m[i][j] = float(s);
                    }
                gsys::ShadowBox box = {{FLT_MAX, FLT_MAX, FLT_MAX}, {-FLT_MAX, -FLT_MAX, -FLT_MAX}};
                gsys::CalcShadowBodyLightBox(&box, in.body, warpLight, in.lightView);
                const double boxDepth = double(box.max.z) - box.min.z;
                if (std::fabs(nn) > 50 * boxDepth) apartCase = true;
                // (a depth mode without depth terms: also n past 100 body diameters)
                if (depth > 1 && std::fabs(nn) > 100 * std::max(diameter, 1e-3)) apartCase = true;
            }
        }
        if (cmp == 2) {
            const u32 type = w2 < 3 ? w2 : 0;
            apartCase = apartCase || (type == 0 && warp_singular(*reinterpret_cast<const gsys::ShadowCascadeRecord*>(after.data()),
                                                                 *reinterpret_cast<const gsys::ShadowCascadeRecord*>(before.data())));
        }
        if (cmp == 2 && (w2 < 3 ? w2 : 0) == 0) {
            // (the nearest point: a vertex whose depth below the nearest is within 1e-4 (relative) of the epsilon
            // decides whether it is averaged in)
            const auto& in = *reinterpret_cast<const gsys::ShadowCascadeRecord*>(before.data());
            std::vector<double> zs;
            const gsys::ShadowBodyPolygonList& l = in.body.lists[in.body.current < 2 ? in.body.current : 0];
            for (s32 i = 0; i < l.count; i++)
                for (s32 k = 0; k < l.At(i)->count; k++) {
                    const nn::util::Float3& v = l.At(i)->At(k);
                    zs.push_back(double(cv.m[2][0]) * v.x + double(cv.m[2][1]) * v.y + double(cv.m[2][2]) * v.z + cv.m[2][3]);
                }
            for (double a : zs)
                for (double b : zs)
                    if (a > b && std::fabs((a - b) - in.samePointEpsilon) <= 1e-4 * (std::fabs(a) + std::fabs(in.samePointEpsilon))) apartCase = true;
        }
        if (cmp == 2 && w2 == 2) {
            // (the type-2 snap: the offset in half texels within 1e-3 of an integer floors either way)
            const auto& in = *reinterpret_cast<const gsys::ShadowCascadeRecord*>(before.data());
            gsys::ShadowBox box = {{FLT_MAX, FLT_MAX, FLT_MAX}, {-FLT_MAX, -FLT_MAX, -FLT_MAX}};
            gsys::CalcShadowBodyLightBox(&box, in.body, in.lightProj, in.lightView);
            const double mins[2] = {box.min.x, box.min.y}, maxs[2] = {box.max.x, box.max.y};
            for (int a = 0; a < 2; a++) {
                const double e = maxs[a] - mins[a], w = e > 0 ? e : 1, c0 = (maxs[a] + mins[a]) / 2, h = in.body.diameter / 2.0;
                const double v = grid[a] * 0.5 * (-(c0 + h) / w - (c0 - h) / w);
                if (std::fabs(v - std::nearbyint(v)) <= 1e-3 * std::max(1.0, std::fabs(v))) apartCase = true;
            }
        }
        if (cmp == 2 && apartCase) { apart++; continue; }
        if (cmp == 1) inexact++;
        if (cmp == 2 && bad++ < 8) {
            std::printf("case %u (w2 %u, mask %#x) differs:", c, w2, mask);
            for (size_t i = 0, k = 0; i < got.size() && k < 12; i++)
                if (!libs_compare::near(got[i], want[i])) std::printf(" +%zx %08x/%08x", 4 * i, got[i], want[i]), k++;
            std::printf("\n");
        }
    }
    libs_compare::summary(n, bad, inexact);
    std::printf("set apart: %u (singular, special or ill-conditioned input)\n", apart);
    return bad ? 1 : 0;
}
