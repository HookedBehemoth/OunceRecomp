// The libs/ variant of host.cpp: runs gsys::CalcShadowSliceBody (libs/src/gsys/gsys_SunShadow.cpp) on the cases
// emu.py wrote and compares the whole data region after the call (the body, its lists, polygons and vertex arrays)
// with the engine's, word by word within libs_compare's tolerance; then nn::util::MatrixInverse (4x4) against
// math_mtx44_inverse.
// Cases set apart (not counted as differences):
//  - a singular projection or view (libs' inverse fails): the engine then reads its uninitialized stack slots where
//    libs uses zeros;
//  - rounding: where only float words differ and the engine's corners and libs' are both within 1e-5 of the body's
//    scale (its largest coordinate) of a double-precision reference (a small coordinate of a large body loses its
//    relative precision to cancellation), or the engine's own are not (ill-conditioned; a matrix whose determinant is
//    under 1e-6 of its rows' norms' product is taken as singular);
//  - inputs with an infinity, NaN or a value past 1e18 (overflow and NaN results differ between fused and plain
//    arithmetic) and corners whose w is within 1e-6 of zero (the division's sign is the rounding).
// Build and run: LIBS=1 hr/port/tests/run.sh sun_shadow_slice_body [seed]
#include <sys/mman.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <vector>

#include "gsys/gsys_SunShadow.h"
#include "nn/util/util_Matrix.h"
#include "port/tests/libs_compare.h"

namespace {
constexpr uintptr_t kData = 0x10000000;
constexpr size_t kRegion = 0x4000;
FILE* f;
void rd(void* p, size_t n) {
    if (std::fread(p, n, 1, f) != 1) { std::puts("short read"); std::exit(2); }
}
bool huge(f32 x) { return !std::isfinite(x) || std::fabs(x) > 1e18f; }

/// 4x4 inverse in double (Gauss-Jordan with partial pivoting); false when singular
bool inverse_d(const double a[4][4], double out[4][4]) {
    double m[4][8];
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 8; j++) m[i][j] = j < 4 ? a[i][j] : (j - 4 == i);
    for (int c = 0; c < 4; c++) {
        int piv = c;
        for (int r = c + 1; r < 4; r++) if (std::fabs(m[r][c]) > std::fabs(m[piv][c])) piv = r;
        if (m[piv][c] == 0) return false;
        for (int j = 0; j < 8; j++) std::swap(m[c][j], m[piv][j]);
        const double d = m[c][c];
        for (int j = 0; j < 8; j++) m[c][j] /= d;
        for (int r = 0; r < 4; r++)
            if (r != c) { const double k = m[r][c]; for (int j = 0; j < 8; j++) m[r][j] -= k * m[c][j]; }
    }
    for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) out[i][j] = m[i][j + 4];
    return true;
}
bool rel_off(double got, double ref, double scale) { return std::fabs(got - ref) > 1e-5 * (std::fabs(ref) + scale); }

double det_rel(const double a[4][4]) {
    double m[4][4];
    std::memcpy(m, a, sizeof m);
    double det = 1, norms = 1;
    for (int i = 0; i < 4; i++) norms *= std::sqrt(a[i][0] * a[i][0] + a[i][1] * a[i][1] + a[i][2] * a[i][2] + a[i][3] * a[i][3]);
    for (int c = 0; c < 4; c++) {
        int piv = c;
        for (int r = c + 1; r < 4; r++) if (std::fabs(m[r][c]) > std::fabs(m[piv][c])) piv = r;
        if (m[piv][c] == 0) return 0;
        if (piv != c) { for (int j = 0; j < 4; j++) std::swap(m[c][j], m[piv][j]); det = -det; }
        det *= m[c][c];
        for (int r = c + 1; r < 4; r++) { const double k = m[r][c] / m[c][c]; for (int j = c; j < 4; j++) m[r][j] -= k * m[c][j]; }
    }
    return norms > 0 ? std::fabs(det) / norms : 0;
}

/// The engine's and libs' corners are both near the double-precision ones, or the engine's are not (see the top)
bool rounding_only(const nn::util::MatrixRowMajor4x3f& v, const nn::util::MatrixRowMajor4x4f& p, f32 nearD, f32 farD,
                   const gsys::ShadowBody& engine, const gsys::ShadowBody& libs) {
    double P[4][4], IP[4][4], V[4][4] = {}, IV[4][4];
    for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) P[i][j] = p.m[i][j];
    for (int i = 0; i < 3; i++) for (int j = 0; j < 4; j++) V[i][j] = v.m[i][j];
    V[3][3] = 1;
    if (det_rel(P) < 1e-6 || det_rel(V) < 1e-6 || !inverse_d(P, IP) || !inverse_d(V, IV)) return true;
    double scale = 0, ref[8][3];
    for (int c = 0; c < 8; c++) {
        const double d = c < 4 ? nearD : farD;
        const double z = (double(p.m[2][3]) - double(p.m[2][2]) * d) / (double(p.m[3][3]) - double(p.m[3][2]) * d);
        const int k = c % 4;
        const double x = (k == 1 || k == 2) ? 1 : -1, y = k >= 2 ? 1 : -1;
        double q[4];
        for (int r = 0; r < 4; r++) q[r] = IP[r][0] * x + IP[r][1] * y + IP[r][2] * z + IP[r][3];
        for (int r = 0; r < 3; r++) {
            ref[c][r] = IV[r][0] * q[0] / q[3] + IV[r][1] * q[1] / q[3] + IV[r][2] * q[2] / q[3] + IV[r][3];
            scale = std::max(scale, std::fabs(ref[c][r]));
        }
    }
    bool engineOff = false, libsOff = false;
    for (int c = 0; c < 8; c++) {
        const f32* e = &engine.corners[c].x;
        const f32* l = &libs.corners[c].x;
        for (int r = 0; r < 3; r++) {
            engineOff |= std::fabs(e[r] - ref[c][r]) > 1e-5 * scale;
            libsOff |= std::fabs(l[r] - ref[c][r]) > 1e-5 * scale;
        }
    }
    return engineOff || !libsOff;
}

/// The case is degenerate (see the top)
bool set_apart(const nn::util::MatrixRowMajor4x3f& v, const nn::util::MatrixRowMajor4x4f& p, f32 nearD, f32 farD) {
    nn::util::MatrixRowMajor4x3f iv{};
    nn::util::MatrixRowMajor4x4f ip{};
    if (!nn::util::MatrixInverse(&iv, v) || !nn::util::MatrixInverse(&ip, p)) return true;
    for (const auto& r : v.m) for (f32 x : r) if (huge(x)) return true;
    for (const auto& r : p.m) for (f32 x : r) if (huge(x)) return true;
    for (const auto& r : ip.m) for (f32 x : r) if (huge(x)) return true;
    if (huge(nearD) || huge(farD)) return true;
    for (f32 d : {nearD, farD}) {
        const double den = double(p.m[3][3]) - double(p.m[3][2]) * d;
        if (std::fabs(den) <= 1e-6 * (std::fabs(p.m[3][3]) + std::fabs(double(p.m[3][2]) * d))) return true;
        const double z = (double(p.m[2][3]) - double(p.m[2][2]) * d) / den;
        for (int c = 0; c < 4; c++) {
            const double x = (c == 1 || c == 2) ? 1 : -1, y = c >= 2 ? 1 : -1;
            const double w = ip.m[3][0] * x + ip.m[3][1] * y + ip.m[3][2] * z + ip.m[3][3];
            const double s = std::fabs(ip.m[3][0]) + std::fabs(ip.m[3][1]) + std::fabs(ip.m[3][2] * z) + std::fabs(ip.m[3][3]);
            if (!(std::fabs(w) > 1e-6 * s)) return true;
        }
    }
    return false;
}
}  // namespace

/// The body's floats: its corners and diameter (+0x4c..+0xaf), the polygons' vertices (+0x800 on)
static bool is_float(size_t i) { return (i >= 0x4c / 4 && i < 0xb0 / 4) || i >= 0x800 / 4; }

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    uint8_t* data = (uint8_t*)kData;
    if (mmap(data, kRegion, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != data) {
        std::perror("mmap");
        return 2;
    }
    f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    uint32_t n[2];
    rd(n, 8);
    std::vector<uint8_t> after(kRegion);
    uint32_t bad = 0, inexact = 0, apart = 0, shown = 0;
    for (uint32_t c = 0; c < n[0]; c++) {
        rd(data, kRegion);
        nn::util::MatrixRowMajor4x3f v;
        nn::util::MatrixRowMajor4x4f p;
        f32 nf[2], frame[28];
        rd(&v, sizeof v), rd(&p, sizeof p), rd(nf, sizeof nf), rd(frame, sizeof frame);
        rd(after.data(), kRegion);
        const bool apartCase = set_apart(v, p, nf[0], nf[1]);
        gsys::CalcShadowSliceBody(*reinterpret_cast<gsys::ShadowBody*>(data), v, p, nf[0], nf[1]);
        std::vector<uint32_t> got(kRegion / 4), want(kRegion / 4);
        std::memcpy(got.data(), data, kRegion), std::memcpy(want.data(), after.data(), kRegion);
        const int cmp = libs_compare::compare(got, want, is_float);
        bool floatsOnly = true;
        for (size_t i = 0; i < got.size(); i++)
            if (got[i] != want[i] && !is_float(i)) floatsOnly = false;
        if (cmp == 2 && (apartCase || (floatsOnly && rounding_only(v, p, nf[0], nf[1], *reinterpret_cast<const gsys::ShadowBody*>(after.data()),
                                                                   *reinterpret_cast<const gsys::ShadowBody*>(data))))) {
            apart++;
            continue;
        }
        if (cmp == 1) inexact++;
        if (cmp == 2) {
            bad++;
            if (shown++ < 6) {
                std::printf("slice case %u differs:", c);
                for (size_t i = 0, k = 0; i < got.size() && k < 10; i++)
                    if (!libs_compare::near(got[i], want[i])) std::printf(" +%zx %08x/%08x", 4 * i, got[i], want[i]), k++;
                std::printf("\n");
            }
        }
    }
    uint32_t badInv = 0;
    for (uint32_t c = 0; c < n[1]; c++) {
        nn::util::MatrixRowMajor4x4f m, out, ev;
        uint32_t ew;
        rd(&m, sizeof m), rd(&out, sizeof out), rd(&ev, sizeof ev), rd(&ew, 4);
        const bool r = nn::util::MatrixInverse(&out, m);
        std::vector<uint32_t> got(16), want(16);
        std::memcpy(got.data(), &out, 64), std::memcpy(want.data(), &ev, 64);
        bool special = false;
        for (const auto& row : m.m) for (f32 x : row) special |= huge(x);
        double M[4][4], IM[4][4];
        for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) M[i][j] = m.m[i][j];
        if (!special && inverse_d(M, IM)) {   // (ill-conditioned: the engine's inverse is off from the double one)
            double s = 0;
            for (auto& row : IM) for (double x : row) s = std::max(s, std::fabs(x));
            for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) special |= rel_off(ev.m[i][j], IM[i][j], 1e-3 * s);
            special |= det_rel(M) < 1e-6;
        } else special = true;
        if ((libs_compare::compare_floats(got, want) == 2 || uint32_t(r) != ew) && !special) badInv++;
    }
    std::printf("mtx44 inverse: %u of %u differ (inputs without specials)\n", badInv, n[1]);
    libs_compare::summary(n[0], bad, inexact);
    std::printf("set apart: %u (singular, special or ill-conditioned input)\n", apart);
    return bad ? 1 : 0;
}
