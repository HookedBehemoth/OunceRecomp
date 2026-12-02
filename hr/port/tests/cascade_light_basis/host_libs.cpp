// The libs/ variant of host.cpp: gsys::CalcCascadeLightBasis (f_80733620), gsys::CalcCascadeLightBasisFixedUp
// (f_8356a8f0), gsys::CalcLightViewLookAt (f_80730ec0) and nn::util::MatrixLookAtRightHanded (f_807339c0) on the
// cases emu.py wrote, compared with libs_compare's tolerance (the untouched 0xa5 fill included).
// A view may also be within the rounding error derived for its look-at (axisError, at most 1e-3; counted).
// Set apart (not counted): cases whose inputs hold an infinity, NaN or a value past 1e18 (the engine's fused
// products and NaN payloads), and knife edges: a vector whose length is within 1e-4 of the parallel test's 2^-23 or of
// the unit vectors' zero threshold, a light direction and up whose exact cross product is under 2^-23 (1 + 8 |up|)
// (the parallel test's threshold plus the rounding of its products: the emulator picks parallel ups on purpose), an
// up within 0.05 of parallel to the light direction (ill-conditioned: x = unit(up x z) scales the rounding by
// 1 / |up x z|), or a look-at whose eye and at are within 1e-6 (relative) of equal.
// Build and run: LIBS=1 hr/port/tests/run.sh cascade_light_basis [seed]
#include <bit>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "gsys/gsys_SunShadow.h"
#include "nn/util/util_Matrix.h"
#include "port/tests/libs_compare.h"

namespace {
template <class T> void rd(FILE* f, T* v, size_t n = 1) {
    if (std::fread(v, sizeof(T), n, f) != n) { std::puts("short read"); std::exit(2); }
}
bool huge(double x) { return !std::isfinite(x) || std::fabs(x) > 1e18; }
bool any_huge(const float* p, int n) {
    for (int i = 0; i < n; i++) if (huge(p[i])) return true;
    return false;
}
/// a length within 1e-4 (relative) of a threshold
bool near_threshold(double len, double t) { return std::fabs(len - t) <= 1e-4 * t + 1e-30; }
double len3(const float* v) { return std::sqrt(double(v[0]) * v[0] + double(v[1]) * v[1] + double(v[2]) * v[2]); }
double cross_len(const float* a, const float* b) {
    const double x = double(a[1]) * b[2] - double(a[2]) * b[1], y = double(a[2]) * b[0] - double(a[0]) * b[2],
                 z = double(a[0]) * b[1] - double(a[1]) * b[0];
    return std::sqrt(x * x + y * y + z * z);
}
constexpr double kUnitEps = 9.09e-14;
/// libs_compare on the matrix words; a view's translation (-(axis . eye)) also within 1e-5 of the eye's size, the
/// rounding of its axes times the eye (it cancels to small values)
template <size_t N>
int cmp_words(const void* got, const void* want, double eyeScale = 0) {
    std::vector<uint32_t> g(N / 4), w(N / 4);
    std::memcpy(g.data(), got, N), std::memcpy(w.data(), want, N);
    int r = libs_compare::compare_floats(g, w);
    if (r != 2 || eyeScale == 0) return r;
    for (size_t i = 0; i < g.size(); i++) {
        if (libs_compare::near(g[i], w[i])) continue;
        float a, b;
        std::memcpy(&a, &g[i], 4), std::memcpy(&b, &w[i], 4);
        if (i % 4 != 3 || !(std::fabs(double(a) - b) <= 1e-5 * eyeScale)) return 2;
    }
    return 1;
}
double abs_sum(double a, double b, double c) { return std::fabs(a) + std::fabs(b) + std::fabs(c); }
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    uint32_t n;
    rd(f, &n);
    uint32_t bad = 0, inexact = 0, apart = 0, derived = 0;
    for (uint32_t c = 0; c < n; c++) {
        uint32_t kind;
        rd(f, &kind);
        int cmp = 0;
        bool knife = false;
        if (kind == 3) {
            float in[9];
            nn::util::MatrixRowMajor4x3f ev, v;
            rd(f, in, 9);
            rd(f, &ev);
            std::memset(&v, 0xa5, sizeof v);
            gsys::CalcLightViewLookAt(&v, {in[0], in[1], in[2]}, {in[3], in[4], in[5]}, {in[6], in[7], in[8]});
            cmp = cmp_words<sizeof v>(&v, &ev, abs_sum(in[0], in[1], in[2]));
            const double dl = len3(in + 3), el = len3(in);
            knife = any_huge(in, 9) || near_threshold(len3(in + 6), kUnitEps) || dl <= 1e-6 * el || dl <= 1e-30;
        } else if (kind == 0 || kind == 2) {
            gsys::ShadowCascadeFitState st;
            rd(f, &st.lightView);
            rd(f, &st.lightProj);
            uint8_t b[3];
            rd(f, b, 3);
            st.fitType = b[0];
            nn::util::MatrixRowMajor4x3f cam, ev, ov;
            nn::util::MatrixRowMajor4x4f ep, op;
            rd(f, &cam), rd(f, &ev), rd(f, &ep);
            std::memset(&ov, 0xa5, sizeof ov);
            std::memset(&op, 0xa5, sizeof op);
            const float* camUp = &cam.m[2][0];
            if (kind == 0)
                gsys::CalcCascadeLightBasis(st, b[1] ? nullptr : &ov, b[2] ? nullptr : &op, cam);
            else
                gsys::CalcCascadeLightBasisFixedUp(st, b[1] ? nullptr : &ov, b[2] ? nullptr : &op, {camUp[0], camUp[1], camUp[2]});
            const auto& lv = st.lightView.m;
            double eyeScale = 0;   // (the eye -(R^T t)'s terms)
            for (int r = 0; r < 3; r++) for (int i = 0; i < 3; i++) eyeScale += std::fabs(double(lv[r][i]) * lv[r][3]);
            cmp = std::max(cmp_words<sizeof ov>(&ov, &ev, eyeScale), cmp_words<sizeof op>(&op, &ep));
            const bool projSame = cmp_words<sizeof op>(&op, &ep) != 2;
            // (the light direction and the up: knife edges of the unit vectors and the parallel test)
            const float* d = &st.lightView.m[2][0];
            float du[3], uu[3];
            const double dl = len3(d), ul = len3(camUp);
            for (int i = 0; i < 3; i++) du[i] = dl > kUnitEps ? float(d[i] / dl) : 0, uu[i] = ul > kUnitEps ? float(camUp[i] / ul) : 0;
            if (kind == 2) for (int i = 0; i < 3; i++) uu[i] = camUp[i];
            const double cr = cross_len(du, uu);
            const bool horizontal = std::sqrt(double(du[0]) * du[0] + double(du[2]) * du[2]) > std::fabs(du[1]);
            float up[3] = {uu[0], uu[1], uu[2]};
            if (cr < FLT_EPSILON) up[0] = 0, up[1] = horizontal ? 1 : 0, up[2] = horizontal ? 0 : 1;
            const double upl = len3(up);
            float upu[3];
            for (int i = 0; i < 3; i++) upu[i] = upl > 0 ? float(up[i] / upl) : 0;
            // (the look-at's z is eye - (eye + d): two roundings of the eye's coordinates; its x divides by |up x z|. Each
            // axis is off by at most that, and 16 roundings of unit vectors)
            const double axisError = (2 * eyeScale + 16) * 0x1p-24 / cross_len(du, upu);
            if (cmp == 2 && projSame && axisError <= 1e-3) {
                bool within = true;
                for (int i = 0; i < 12; i++) {
                    const double tol = i % 4 == 3 ? axisError * eyeScale : axisError;
                    const float a = (&ov.m[0][0])[i], b = (&ev.m[0][0])[i];
                    within = within && (std::fabs(double(a) - b) <= tol || libs_compare::near(std::bit_cast<uint32_t>(a), std::bit_cast<uint32_t>(b)));
                }
                if (within) cmp = 1, derived++;
            }
            knife = any_huge(&st.lightView.m[0][0], 12) || any_huge(&cam.m[0][0], 12) || near_threshold(dl, kUnitEps) ||
                    near_threshold(ul, kUnitEps) || cr < FLT_EPSILON * (1 + 8 * len3(uu)) || cross_len(du, upu) < 0.05 ||
                    near_threshold(std::sqrt(double(du[0]) * du[0] + double(du[2]) * du[2]), std::fabs(du[1]));
        } else {
            float up[3];
            double ea[6];
            nn::util::MatrixRowMajor4x3f v, ev;
            rd(f, up, 3), rd(f, ea, 6), rd(f, &v), rd(f, &ev);
            nn::util::MatrixLookAtRightHanded(&v, nn::util::Double3{ea[0], ea[1], ea[2]}, nn::util::Double3{ea[3], ea[4], ea[5]},
                                              nn::util::Float3{up[0], up[1], up[2]});
            cmp = cmp_words<sizeof v>(&v, &ev, abs_sum(ea[0], ea[1], ea[2]));
            const float z[3] = {float(ea[0] - ea[3]), float(ea[1] - ea[4]), float(ea[2] - ea[5])};
            const double zl = len3(z);
            float zu[3];
            for (int i = 0; i < 3; i++) zu[i] = zl > 0 ? float(z[i] / zl) : 0;
            knife = any_huge(up, 3) || huge(ea[0]) || huge(ea[1]) || huge(ea[2]) || huge(ea[3]) || huge(ea[4]) || huge(ea[5]) ||
                    near_threshold(zl, kUnitEps) || near_threshold(cross_len(up, zu), kUnitEps) || zl <= 1e-6 * (std::fabs(ea[0]) + std::fabs(ea[1]) + std::fabs(ea[2]));
        }
        if (cmp == 2 && knife) { apart++; continue; }
        if (cmp == 1) inexact++;
        if (cmp == 2 && bad++ < 8) std::printf("case %u kind %u differs\n", c, kind);
    }
    libs_compare::summary(n, bad, inexact);
    std::printf("within the derived rounding error: %u\n", derived);
    std::printf("set apart: %u (special input or knife edge)\n", apart);
    return bad ? 1 : 0;
}
