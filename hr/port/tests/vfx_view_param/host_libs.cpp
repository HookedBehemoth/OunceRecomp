// The libs/ variant of vfx_view_param: nn::vfx::ViewParam::Build and Finish (libs/src/vfx/vfx_ViewParam.cpp, the hash
// libs/src/util/util_Hash.cpp) against the engine's vfx_view_param_build 0x8027d040 and vfx_view_param_finish
// 0x8027cde0 (emu.py).
// Build: the words Build leaves (+0x0c, +0x1c, +0x30, +0x34, +0x3c), the viewport and near / far exactly; the floats
// within libs_compare's tolerance relative to their group (a vector, a matrix column: the engine's inverses and
// products are SIMD with fused multiply-adds and an estimated reciprocal, libs' plain arithmetic, so a word that cancels
// is compared against its column's scale). The hash: libs' CalculateFarmHash64 of the engine's own 0x200 bytes must give
// the engine's hash, and libs' hash must equal the engine's when libs' bytes do.
// Finish (no arithmetic): run on the engine's block after Build, all 0x208 bytes exactly.
// Counted apart (with a reason), when beyond tolerance only: "special" (a NaN, infinity or denormal among the view's
// or projection's words, or in the engine's results), "singular" (a matrix singular in double: the determinant is
// exactly 0 on one side only, the engine's then all-zero inverse against libs' huge one, or the reverse) and
// "ill-conditioned" (an inverted matrix of condition number above 1e3, in double: the inverses differ by rounding times
// the condition number, 1e3 FLT_EPSILON already beyond the tolerance; accepted only when every other word is within tolerance and libs' inverse is about as good as
// the engine's, max |A X - I| within 16 times the engine's).
// The view's lane 3 (not part of the matrix) is random in a third of the cases, finite and small: the engine's
// determinant sums w0 w1 w2 - w0 w1 w2 (0 unless it overflows), libs reads only x, y, z.
// Build and run: LIBS=1 hr/port/tests/run.sh vfx_view_param [seed]
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "../libs_compare.h"
#include "nn/util/util_Hash.h"
#include "nn/vfx/vfx_Renderer.h"

namespace {

FILE* g_in;
void rd(void* p, size_t n) {
    if (std::fread(p, n, 1, g_in) != 1) std::exit(2);
}

uint32_t word(const uint8_t* b, size_t o) {
    uint32_t w;
    std::memcpy(&w, b + o, 4);
    return w;
}

float fword(const uint8_t* b, size_t o) {
    float f;
    std::memcpy(&f, b + o, 4);
    return f;
}

bool special(uint32_t w) {
    const float f = std::bit_cast<float>(w);
    return !std::isfinite(f) || (f != 0.0f && !std::isnormal(f));
}

// The words [o, o + 4 n) against the engine's, relative to the group's largest finite magnitude
bool group_near(const uint8_t* got, const uint8_t* want, size_t o, int n, bool* inexact) {
    float scale = 0.0f;
    for (int i = 0; i < n; i++) {
        const float f = fword(want, o + 4 * i);
        if (std::isfinite(f)) scale = std::fmax(scale, std::fabs(f));
    }
    for (int i = 0; i < n; i++) {
        const uint32_t a = word(got, o + 4 * i), b = word(want, o + 4 * i);
        if (a == b) continue;
        *inexact = true;
        const float x = std::bit_cast<float>(a), y = std::bit_cast<float>(b);
        if (std::isnan(x) || std::isnan(y)) {
            if (std::isnan(x) && std::isnan(y)) continue;
            return false;
        }
        if (std::isinf(x) || std::isinf(y)) {
            if (x == y) continue;
            return false;
        }
        const float d = std::fabs(x - y);
        if (d <= libs_compare::absolute || d <= libs_compare::tolerance * scale) continue;
        return false;
    }
    return true;
}

// The condition number of a 4x4 (columns of four words; affine: the 3x3 part only) in double, infinite when singular
double condition(const uint8_t* m, bool affine) {
    const int n = affine ? 3 : 4;
    double a[4][8];
    for (int r = 0; r < n; r++)
        for (int c = 0; c < 2 * n; c++) a[r][c] = c < n ? (double)fword(m, 16 * c + 4 * r) : (c - n == r);
    double norm = 0;
    for (int r = 0; r < n; r++) {
        double s = 0;
        for (int c = 0; c < n; c++) s += std::fabs(a[r][c]);
        norm = std::fmax(norm, s);
    }
    for (int c = 0; c < n; c++) {
        int pv = c;
        for (int r = c + 1; r < n; r++)
            if (std::fabs(a[r][c]) > std::fabs(a[pv][c])) pv = r;
        for (int k = 0; k < 2 * n; k++) std::swap(a[c][k], a[pv][k]);
        if (a[c][c] == 0 || !std::isfinite(a[c][c])) return INFINITY;
        const double d = a[c][c];
        for (int k = 0; k < 2 * n; k++) a[c][k] /= d;
        for (int r = 0; r < n; r++)
            if (r != c) {
                const double f = a[r][c];
                for (int k = 0; k < 2 * n; k++) a[r][k] -= f * a[c][k];
            }
    }
    double inorm = 0;
    for (int r = 0; r < n; r++) {
        double s = 0;
        for (int c = 0; c < n; c++) s += std::fabs(a[r][n + c]);
        inorm = std::fmax(inorm, s);
    }
    return norm * inorm;
}

// max |A X - I| of the matrix at a (columns of four) and its inverse at x, in double (affine: the 3x3 parts)
double residual(const uint8_t* a, const uint8_t* x, bool affine) {
    const int n = affine ? 3 : 4;
    double worst = 0;
    for (int r = 0; r < n; r++)
        for (int c = 0; c < n; c++) {
            double s = 0;
            for (int k = 0; k < n; k++) s += (double)fword(a, 16 * k + 4 * r) * fword(x, 16 * c + 4 * k);
            const double d = std::fabs(s - (r == c));
            if (!(d <= worst)) worst = d;
        }
    return worst;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    g_in = std::fopen(argv[1], "rb");
    if (!g_in) return 2;
    uint32_t n = 0;
    rd(&n, 4);
    uint32_t beyond = 0, inexact = 0, special_n = 0, singular_n = 0, illcond_n = 0, hash_exact = 0, hash_bad = 0, finish_bad = 0;
    for (uint32_t ci = 0; ci < n; ci++) {
        uint8_t pre[0x208], view[0x40], proj[0x40], built[0x208], finished[0x208];
        int32_t width, height;
        uint32_t nearBits, farBits, scaleBits, fovyBits;
        rd(pre, sizeof pre);
        rd(view, sizeof view);
        rd(proj, sizeof proj);
        rd(&width, 4);
        rd(&height, 4);
        rd(&nearBits, 4);
        rd(&farBits, 4);
        rd(&scaleBits, 4);
        rd(&fovyBits, 4);
        rd(built, sizeof built);
        rd(finished, sizeof finished);

        nn::vfx::ViewParam vp;
        std::memcpy(&vp, pre, sizeof vp);
        nn::util::MatrixColumnMajor4x3f viewMatrix;
        nn::util::MatrixColumnMajor4x4f projectionMatrix;
        std::memcpy(&viewMatrix, view, sizeof viewMatrix);
        std::memcpy(&projectionMatrix, proj, sizeof projectionMatrix);
        vp.Build(width, height, viewMatrix, projectionMatrix, std::bit_cast<float>(nearBits),
                 std::bit_cast<float>(farBits));
        uint8_t got[0x208];
        std::memcpy(got, &vp, sizeof got);

        // the class
        bool isSpecial = false;
        for (int c = 0; c < 4; c++)
            for (int r = 0; r < 4; r++) {
                if (r < 3 && special(word(view, 16 * c + 4 * r))) isSpecial = true;
                if (special(word(proj, 16 * c + 4 * r))) isSpecial = true;
            }
        for (size_t o = 0; o < 0x200; o += 4)
            if (o != 0x0c && o != 0x1c && (o < 0x20 || o >= 0x40) && special(word(built, o))) isSpecial = true;
        const double condView = condition(view, true);
        const double condProj = condition(proj, false);
        const double condViewProj = condition(built + 0xc0, false);
        const bool singular = std::isinf(condView) || std::isinf(condProj) || std::isinf(condViewProj);

        // exact: +0x0c, +0x1c, near / far, the viewport, +0x30, +0x34, +0x3c
        bool notBitwise = false;
        bool okScalars = true;
        for (size_t o : {0x0cu, 0x1cu, 0x20u, 0x24u, 0x28u, 0x2cu, 0x30u, 0x34u, 0x3cu})
            if (word(got, o) != word(built, o)) okScalars = false;
        okScalars = group_near(got, built, 0x10, 3, &notBitwise) && okScalars;   // the view direction
        okScalars = group_near(got, built, 0x38, 1, &notBitwise) && okScalars;   // the aspect
        auto columns = [&](size_t lo, size_t hi) {
            bool ok = true;
            for (size_t o = lo; o < hi; o += 0x10) ok = group_near(got, built, o, 4, &notBitwise) && ok;
            return ok;
        };
        const bool okProducts = columns(0x40, 0x100);   // the view, the projection, their product
        const bool okInverseView = group_near(got, built, 0x00, 3, &notBitwise) && columns(0x100, 0x140) &&
                                   columns(0x1c0, 0x200);   // (the eye and the rotation's inverse too)
        const bool okInverseProj = columns(0x140, 0x180);
        const bool okInverseViewProj = columns(0x180, 0x1c0);
        const bool ok = okScalars && okProducts && okInverseView && okInverseProj && okInverseViewProj;

        // an ill-conditioned inverse beyond tolerance: accepted when libs' inverse is about as good as the engine's
        // (max |A X - I| within 16 times the engine's: the engine's fused multiply-adds make its residuals up to about
        // ten times smaller on these)
        auto as_good = [&](bool okInverse, double cond, const uint8_t* a, size_t inv, bool affine) {
            if (okInverse) return true;
            if (!(cond > 1e3)) return false;
            return residual(a, got + inv, affine) <= 16.0 * residual(a, built + inv, affine) + 1e-6;
        };
        const bool illConditionedOk = okScalars && okProducts &&
                                      as_good(okInverseView, condView, view, 0x100, true) &&
                                      as_good(okInverseProj, condProj, proj, 0x140, false) &&
                                      as_good(okInverseViewProj, condViewProj, built + 0xc0, 0x180, false);

        // the hash
        uint64_t engineHash, libsHash;
        std::memcpy(&engineHash, built + 0x200, 8);
        std::memcpy(&libsHash, got + 0x200, 8);
        const bool same = std::memcmp(got, built, 0x200) == 0;
        if (nn::util::CalculateFarmHash64(built, 0x200) != engineHash || (same && libsHash != engineHash)) {
            if (hash_bad++ < 10) std::printf("case %u: hash differs\n", ci);
        }
        if (same) hash_exact++;

        // Finish on the engine's block
        nn::vfx::ViewParam fin;
        std::memcpy(&fin, built, sizeof fin);
        fin.Finish(std::bit_cast<float>(scaleBits), std::bit_cast<float>(fovyBits));
        if (std::memcmp(&fin, finished, sizeof fin) != 0) {
            if (finish_bad++ < 10) std::printf("case %u: Finish differs\n", ci);
        }

        if (!ok) {
            if (isSpecial) {
                special_n++;
            } else if (singular) {
                singular_n++;
            } else if (illConditionedOk) {
                illcond_n++;
            } else if (beyond++ < 10) {
                std::printf("case %u differs (cond %g %g %g; residuals %g/%g %g/%g %g/%g):", ci, condView, condProj,
                            condViewProj, residual(view, got + 0x100, true), residual(view, built + 0x100, true),
                            residual(proj, got + 0x140, false), residual(proj, built + 0x140, false),
                            residual(built + 0xc0, got + 0x180, false), residual(built + 0xc0, built + 0x180, false));
                for (size_t o = 0; o < 0x200; o += 4)
                    if (word(got, o) != word(built, o))
                        std::printf(" +%zx %08x/%08x", o, word(got, o), word(built, o));
                std::printf("\n");
            }
        } else if (notBitwise) {
            inexact++;
        }
    }
    std::printf("apart (beyond tolerance): %u special, %u singular, %u ill-conditioned (residual as good)\n", special_n,
                singular_n, illcond_n);
    std::printf("hash: %u hash differ (the engine's bytes hashed by libs: all; libs' own hash: %u blocks bitwise equal)\n",
                hash_bad, hash_exact);
    std::printf("finish: %u finish differ\n", finish_bad);
    libs_compare::summary(n, beyond + hash_bad + finish_bad, inexact);
    return (beyond + hash_bad + finish_bad) != 0;
}
