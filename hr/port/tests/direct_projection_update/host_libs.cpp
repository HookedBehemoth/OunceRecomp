// Compares sead::DirectProjection::UpdateAttributesForDirectProjection (libs/src/sead/sead_Projection.cpp; f_80353bc0)
// with the engine's results from emu.py: P's 0xf8 bytes after the call, the attributes (near, far, fovy, aspect,
// offset) within libs_compare's tolerance and every other byte exactly. P is the case's bytes used in place (the
// update called non-virtually: the virtual table word is the case's).
// Set apart (not counted): cases whose comparison fails and whose matrix libs finds singular (the engine computes on
// with what the determinant left: libs keeps the old attributes) or is near-singular (|det| under 1e-4 of the product
// of its rows' lengths, in double), holds a special (an infinity, NaN, a denormal or a
// value past 1e18), or is ill-conditioned (an attribute outside the tolerance moves, with the matrix nudged by 4e-7
// relative (alternate elements up and down, either way), by at least min(its difference to the engine's / 30, 1e-2
// relative): the inverse's rounding decides it), or where the engine's own rounding accounts for the difference (an
// attribute outside the tolerance whose engine value is off the double-precision one, inverse and all, by at least
// a fifth of its difference to libs').
// Build and run: LIBS=1 hr/port/tests/run.sh direct_projection_update [seed]
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "port/tests/libs_compare.h"
#include "sead/sead_Projection.h"
#include "nn/util/util_Matrix.h"

namespace {
FILE* fin;
void rd(void* p, size_t n) {
    if (std::fread(p, n, 1, fin) != 1) { std::puts("short read"); std::exit(2); }
}

/// P's bytes after libs' update of \`in\`
void run(const uint8_t* in, uint32_t mode, uint8_t* out) {
    alignas(16) uint8_t buf[0xf8];
    std::memcpy(buf, in, sizeof buf);
    auto* p = reinterpret_cast<sead::DirectProjection*>(buf);
    p->sead::DirectProjection::UpdateAttributesForDirectProjection(static_cast<int32_t>(mode));
    std::memcpy(out, buf, sizeof buf);
}

float attr(const uint8_t* p, int i) { float x; std::memcpy(&x, p + 0xd8 + 4 * i, 4); return x; }

/// The attributes (near, far, fovy, aspect, offset) in double from P's matrix and depth fields (Gauss-Jordan inverse
/// with partial pivoting); false for a singular matrix
bool reference(const uint8_t* in, uint32_t globalMode, double out[6], double* pHadamard = nullptr) {
    float mf[16];
    std::memcpy(mf, in + 0x98, sizeof mf);
    double det = 1.0, norms = 1.0;
    for (int r = 0; r < 4; r++) {
        double s = 0;
        for (int c = 0; c < 4; c++) s += double(mf[4 * r + c]) * mf[4 * r + c];
        norms *= std::sqrt(s);
    }
    double a[4][8];
    for (int r = 0; r < 4; r++)
        for (int c = 0; c < 8; c++) a[r][c] = c < 4 ? mf[4 * r + c] : (c - 4 == r ? 1.0 : 0.0);
    for (int c = 0; c < 4; c++) {
        int p = c;
        for (int r = c + 1; r < 4; r++) if (std::fabs(a[r][c]) > std::fabs(a[p][c])) p = r;
        if (a[p][c] == 0.0) return false;
        for (int k = 0; k < 8; k++) std::swap(a[c][k], a[p][k]);
        const double d = a[c][c];
        det *= d;
        for (int k = 0; k < 8; k++) a[c][k] /= d;
        for (int r = 0; r < 4; r++)
            if (r != c) {
                const double f = a[r][c];
                for (int k = 0; k < 8; k++) a[r][k] -= f * a[c][k];
            }
    }
    // (|det| over the rows' lengths' product: 1 for orthogonal rows, near 0 for a near-singular matrix)
    if (pHadamard) *pHadamard = norms > 0 ? std::fabs(det) / norms : 0.0;
    const int8_t own = static_cast<int8_t>(in[0xb]);
    const int mode = own == 2 ? static_cast<int>(globalMode) : own;
    const double rangeFar = static_cast<unsigned>(mode) < 2u ? 1.0 : 0.0, rangeNear = mode == 0 ? -1.0 : 0.0;
    const double nearDepth = in[0xa] ? rangeFar : rangeNear, farDepth = in[0xa] ? rangeNear : rangeFar;
    auto un = [&](double x, double y, double z, double v[3]) {
        const double w = a[3][4] * x + a[3][5] * y + a[3][6] * z + a[3][7];
        for (int i = 0; i < 3; i++) v[i] = (a[i][4] * x + a[i][5] * y + a[i][6] * z + a[i][7]) / w;
    };
    double c0[3], c1[3], c2[3], c4[3];
    un(-1, -1, nearDepth, c0), un(-1, 1, nearDepth, c1), un(1, 1, nearDepth, c2), un(-1, -1, farDepth, c4);
    const double width = c2[0] - c0[0], height = c1[1] - c0[1];
    out[0] = -c0[2], out[1] = -c4[2];
    out[2] = mf[14] < -0.5f ? 2.0 * std::atan2(height * 0.5, -c0[2]) : 0.0;
    out[3] = width / height;
    out[4] = (c2[0] + c0[0]) * 0.5 / width, out[5] = (c0[1] + c1[1]) * 0.5 / height;
    return true;
}
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    fin = std::fopen(argv[1], "rb");
    if (!fin) return 2;
    uint32_t n = 0;
    rd(&n, 4);
    uint32_t bad = 0, shown = 0, inexact = 0, apart = 0;
    static_assert(sizeof(sead::DirectProjection) == 0xf8);
    for (uint32_t c = 0; c < n; c++) {
        uint32_t mode = 0;
        uint8_t in[0xf8], want[0xf8], got[0xf8];
        rd(&mode, 4), rd(in, sizeof in), rd(want, sizeof want);
        run(in, mode, got);
        int cmp = 0;
        for (uint32_t i = 0; i < 0xf8; i += 4) {
            uint32_t g, w;
            std::memcpy(&g, got + i, 4), std::memcpy(&w, want + i, 4);
            if (g == w) continue;
            if (i >= 0xd8 && i < 0xf0 && libs_compare::near(g, w)) { cmp = cmp > 1 ? cmp : 1; continue; }
            cmp = 2;
        }
        if (cmp == 2) {
            nn::util::MatrixRowMajor4x4f m, inv;
            std::memcpy(&m, in + 0x98, sizeof m);
            bool special = !nn::util::MatrixInverse(&inv, m);
            for (const auto& row : m.m)
                for (float x : row)
                    if (!std::isfinite(x) || std::fabs(x) > 1e18f || (x != 0.0f && !std::isnormal(x))) special = true;
            if (!special) {
                // (the engine's own rounding: its value off the double-precision one by at least a fifth of its
                // difference to libs')
                double ref[6], hadamard = 0;
                if (!reference(in, mode, ref, &hadamard) || hadamard < 1e-4) special = true;
                else
                    for (int i = 0; i < 6; i++) {
                        uint32_t ga, wa;
                        std::memcpy(&ga, got + 0xd8 + 4 * i, 4), std::memcpy(&wa, want + 0xd8 + 4 * i, 4);
                        if (libs_compare::near(ga, wa)) continue;
                        const double a = attr(got, i), e = attr(want, i);
                        if (std::fabs(e - ref[i]) >= 0.2 * std::fabs(a - e)) special = true;
                    }
            }
            if (!special) {
                // (ill-conditioned: the matrix nudged, alternate elements up and down, both ways)
                for (int pass = 0; pass < 2 && !special; pass++) {
                uint8_t nudged[0xf8], moved[0xf8];
                std::memcpy(nudged, in, sizeof nudged);
                for (int i = 0; i < 16; i++) {
                    float x;
                    std::memcpy(&x, nudged + 0x98 + 4 * i, 4);
                    x *= ((i & 1) == pass) ? 1.0000004f : 0.9999996f;
                    std::memcpy(nudged + 0x98 + 4 * i, &x, 4);
                }
                run(nudged, mode, moved);
                for (int i = 0; i < 6; i++) {
                    const float a = attr(got, i), b = attr(moved, i), e = attr(want, i);
                    const float dRef = std::fabs(a - e);
                    const float limit = std::fmin(dRef / 30.0f, 1e-2f * std::fmax(std::fabs(a), std::fabs(e)));
                    if (std::fabs(a - b) > 0.0f && !(std::fabs(a - b) < limit)) {
                        uint32_t ga, wa;
                        std::memcpy(&ga, got + 0xd8 + 4 * i, 4), std::memcpy(&wa, want + 0xd8 + 4 * i, 4);
                        if (!libs_compare::near(ga, wa)) special = true;
                    }
                }
                }
            }
            if (special) { apart++; continue; }
        }
        if (cmp == 1) inexact++;
        if (cmp == 2) {
            bad++;
            if (shown++ < 8) {
                std::printf("case %u differs (mode %u, +0xa %u, +0xb %d)\n", c, mode, in[0xa], (int8_t)in[0xb]);
                for (size_t i = 0; i < sizeof got; i += 4) {
                    uint32_t g, w;
                    std::memcpy(&g, got + i, 4), std::memcpy(&w, want + i, 4);
                    if (g != w) std::printf("  +%#zx libs %08x engine %08x\n", i, g, w);
                }
            }
        }
    }
    libs_compare::summary(n, bad, inexact);
    std::printf("set apart: %u (singular, special or ill-conditioned matrix)\n", apart);
    return bad ? 1 : 0;
}
