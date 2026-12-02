// The libs/ variant of host.cpp: runs gsys::CalcShadowSliceBody (libs/src/gsys/gsys_SunShadow.cpp) on the cases
// emu.py wrote and compares the whole data region after the call (the body, its lists, polygons and vertex arrays)
// with the engine's, word by word within libs_compare's tolerance; then nn::util::MatrixInverse (4x4) against
// math_mtx44_inverse.
// Cases set apart (not counted as differences):
//  - a singular projection or view (libs' inverse fails): the engine then reads its uninitialized stack slots where
//    libs uses zeros;
//  - rounding: where only float words differ, the corners, the diameter and the polygons' vertices of both sides lie
//    within the rounding error derived for these matrices (rounding.h), or that error is unbounded (a divisor that may
//    be zero within its error; it hangs on the matrices alone). Counted;
//  - an input or inverse with an infinity, NaN or a value past 1e18, when every float that differs overflowed on one of
//    the sides (overflow and NaN results differ between fused and plain arithmetic). Counted.
// A word that is not a float must be equal in every case.
// Build and run: LIBS=1 hr/port/tests/run.sh sun_shadow_slice_body [seed]
#include <sys/mman.h>

#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <vector>

#include "gsys/gsys_SunShadow.h"
#include "nn/util/util_Matrix.h"
#include "port/tests/libs_compare.h"
#include "port/tests/rounding.h"

namespace {
constexpr uintptr_t kData = 0x10000000;
constexpr size_t kRegion = 0x4000;
FILE* f;
void rd(void* p, size_t n) {
    if (std::fread(p, n, 1, f) != 1) { std::puts("short read"); std::exit(2); }
}
bool huge(f32 x) { return !std::isfinite(x) || std::fabs(x) > 1e18f; }

uint32_t derived, unbounded;

/// The float words that differ are within the rounding error derived for these matrices (rounding.h), or that error is
/// not bounded (a division whose divisor may be zero: it hangs on the matrices alone, never on the results)
bool rounding_only(const nn::util::MatrixRowMajor4x3f& v, const nn::util::MatrixRowMajor4x4f& p, f32 nearD, f32 farD,
                   const gsys::ShadowBody& engine, const gsys::ShadowBody& libs, const std::vector<uint32_t>& got,
                   const std::vector<uint32_t>& want) {
    using rounding::Rounded;
    Rounded ip[4][4], iv[3][4], corners[8][3], viewCorners[8][3];
    rounding::Inverse(ip, p);
    rounding::Inverse(iv, v);
    for (int c = 0; c < 8; c++) {
        const Rounded d(c < 4 ? nearD : farD);
        const Rounded z = (Rounded(p.m[2][3]) - Rounded(p.m[2][2]) * d) / (Rounded(p.m[3][3]) - Rounded(p.m[3][2]) * d);
        const Rounded x((c % 4 == 1 || c % 4 == 2) ? 1.0 : -1.0), y(c % 4 >= 2 ? 1.0 : -1.0);
        const Rounded w = ip[3][0] * x + ip[3][1] * y + ip[3][2] * z + ip[3][3];
        Rounded* q = viewCorners[c];
        for (int r = 0; r < 3; r++) q[r] = (ip[r][0] / w) * x + (ip[r][1] / w) * y + (ip[r][2] / w) * z + ip[r][3] / w;
        for (int r = 0; r < 3; r++) {
            corners[c][r] = iv[r][0] * q[0] + iv[r][1] * q[1] + iv[r][2] * q[2] + iv[r][3];
            if (!std::isfinite(corners[c][r].value) || !std::isfinite(corners[c][r].error)) {
                unbounded++;
                return true;
            }
        }
    }
    for (int c = 0; c < 8; c++)
        for (int r = 0; r < 3; r++)
            if (!corners[c][r].Holds((&engine.corners[c].x)[r]) || !corners[c][r].Holds((&libs.corners[c].x)[r])) return false;
    // (the diameter: the largest distance between the corners in view space)
    double low = 0, high = 0;
    for (int i = 0; i < 8; i++)
        for (int j = i + 1; j < 8; j++) {
            double d2 = 0, e2 = 0;
            for (int r = 0; r < 3; r++) {
                const Rounded d = viewCorners[i][r] - viewCorners[j][r];
                d2 += d.value * d.value, e2 += d.error * d.error;
            }
            low = std::max(low, std::sqrt(d2) - std::sqrt(e2)), high = std::max(high, std::sqrt(d2) + std::sqrt(e2));
        }
    for (const f32 x : {engine.diameter, libs.diameter})
        if (!(x >= low * (1 - 8 * rounding::unit) && x <= high * (1 + 8 * rounding::unit))) return false;
    // (the polygons' vertices: the same corner's coordinate on both sides)
    for (size_t i = 0x800 / 4; i < got.size(); i++) {
        if (got[i] == want[i]) continue;
        bool same = false;
        for (int c = 0; c < 8; c++)
            for (int r = 0; r < 3; r++)
                same = same || (got[i] == std::bit_cast<uint32_t>((&libs.corners[c].x)[r]) &&
                                want[i] == std::bit_cast<uint32_t>((&engine.corners[c].x)[r]));
        if (!same) return false;
    }
    derived++;
    return true;
}

enum Input { Input_Plain, Input_Singular, Input_Special };
Input classify(const nn::util::MatrixRowMajor4x3f& v, const nn::util::MatrixRowMajor4x4f& p, f32 nearD, f32 farD) {
    nn::util::MatrixRowMajor4x3f iv{};
    nn::util::MatrixRowMajor4x4f ip{};
    if (!nn::util::MatrixInverse(&iv, v) || !nn::util::MatrixInverse(&ip, p)) return Input_Singular;
    bool special = huge(nearD) || huge(farD);
    for (const auto& r : v.m) for (f32 x : r) special |= huge(x);
    for (const auto& r : p.m) for (f32 x : r) special |= huge(x);
    for (const auto& r : iv.m) for (f32 x : r) special |= huge(x);
    for (const auto& r : ip.m) for (f32 x : r) special |= huge(x);
    return special ? Input_Special : Input_Plain;
}

/// Every float word that differs overflowed (an infinity, NaN or a value past 1e18) on one of the sides
bool overflow_only(const std::vector<uint32_t>& got, const std::vector<uint32_t>& want) {
    for (size_t i = 0; i < got.size(); i++)
        if (got[i] != want[i] && !libs_compare::near(got[i], want[i]) && !huge(std::bit_cast<f32>(got[i])) && !huge(std::bit_cast<f32>(want[i]))) return false;
    return true;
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
    uint32_t bad = 0, inexact = 0, apart = 0, singular = 0, overflow = 0, shown = 0;
    for (uint32_t c = 0; c < n[0]; c++) {
        rd(data, kRegion);
        nn::util::MatrixRowMajor4x3f v;
        nn::util::MatrixRowMajor4x4f p;
        f32 nf[2], frame[28];
        rd(&v, sizeof v), rd(&p, sizeof p), rd(nf, sizeof nf), rd(frame, sizeof frame);
        rd(after.data(), kRegion);
        const Input input = classify(v, p, nf[0], nf[1]);
        gsys::CalcShadowSliceBody(*reinterpret_cast<gsys::ShadowBody*>(data), v, p, nf[0], nf[1]);
        std::vector<uint32_t> got(kRegion / 4), want(kRegion / 4);
        std::memcpy(got.data(), data, kRegion), std::memcpy(want.data(), after.data(), kRegion);
        const int cmp = libs_compare::compare(got, want, is_float);
        bool floatsOnly = true;
        for (size_t i = 0; i < got.size(); i++)
            if (got[i] != want[i] && !is_float(i)) floatsOnly = false;
        if (cmp == 2 && floatsOnly) {
            const auto& engine = *reinterpret_cast<const gsys::ShadowBody*>(after.data());
            const auto& libs = *reinterpret_cast<const gsys::ShadowBody*>(data);
            if (input == Input_Singular) { apart++, singular++; continue; }
            if (input == Input_Special && overflow_only(got, want)) { apart++, overflow++; continue; }
            if (rounding_only(v, p, nf[0], nf[1], engine, libs, got, want)) { apart++; continue; }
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
    uint32_t badInv = 0, unboundedInv = 0;
    for (uint32_t c = 0; c < n[1]; c++) {
        nn::util::MatrixRowMajor4x4f m, out, ev;
        uint32_t ew;
        rd(&m, sizeof m), rd(&out, sizeof out), rd(&ev, sizeof ev), rd(&ew, 4);
        const bool r = nn::util::MatrixInverse(&out, m);
        std::vector<uint32_t> got(16), want(16);
        std::memcpy(got.data(), &out, 64), std::memcpy(want.data(), &ev, 64);
        bool special = false;
        for (const auto& row : m.m) for (f32 x : row) special |= huge(x);
        if (special) continue;
        bool holds = true;
        rounding::Rounded ref[4][4];
        rounding::Inverse(ref, m);
        for (int i = 0; i < 16; i++) {
            const auto& x = ref[i / 4][i % 4];
            if (!std::isfinite(x.value) || !std::isfinite(x.error)) special = true;
            else holds = holds && x.Holds(out.m[i / 4][i % 4]) && x.Holds(ev.m[i / 4][i % 4]);
        }
        // (a determinant that may be zero: the rounding decides whether there is an inverse)
        if (special) { unboundedInv++; continue; }
        if (uint32_t(r) != ew || (r && libs_compare::compare_floats(got, want) == 2 && !holds)) badInv++;
    }
    std::printf("mtx44 inverse: %u of %u differ (inputs without specials), %u set apart (the determinant may be zero)\n", badInv, n[1], unboundedInv);
    libs_compare::summary(n[0] + n[1], bad + badInv, inexact);
    std::printf("of them within the derived rounding error: %u, unbounded error: %u, singular: %u, overflow: %u\n", derived, unbounded, singular, overflow);
    std::printf("set apart: %u (singular, special or ill-conditioned input)\n", apart);
    return bad + badInv ? 1 : 0;
}
