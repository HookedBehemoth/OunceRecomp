// The libs/ variant of host.cpp: gsys::BuildCascadePlanes (libs/src/gsys/gsys_SunShadow.cpp) on emu.py's cases; the
// count exactly, the 24 planes (the slot past the last included: the engine writes its candidate there) within
// libs_compare's tolerance, or a normal's components within 3e-5 and a plane's d (n . p) within 3e-5 of the volume's
// size (its largest corner coordinate): the volume's corners carry the rounding of two inverses, which the conditioning
// test below bounds at 1e-5 per normal for each side; within 1e-4 (and 1e-4 of the size) for a plane whose libs and
// engine normals are both within 1e-4 of the exact (double) normal of one face or edge (a thin face's normal carries
// the cancellation of its edge vectors on both sides).
// Set apart (counted): planes at most 1e-3 from the engine's, when libs run again with the matrices moved by 4e-7
// (relative, 8 fixed patterns of signs) moves at least as far.
// Set apart (not counted): a singular or ill-conditioned (|det| under 1e-6 of the rows' norms' product) projection or
// view (the engine then goes on with the cofactor sums left in its registers), inputs with an infinity, NaN or a value
// past 1e18, ill-conditioned volumes (the corners libs computes in float off by more than 1e-6 of the volume's size
// from the exact ones, or a face normal from them off by more than 1e-5), and knife edges a rounding decides: a face normal's n . L within 1e-4 of -0.001, two normals' dot within
// 1e-5 of the merge tolerance, a corner within 1e-5 (of the volume's size) of an edge plane, the centre within 1e-5
// of a face plane, or a unit test (|n . n - 1|) within 1e-6 of its tolerance.
// Build and run: LIBS=1 hr/port/tests/run.sh cascade_planes_build [seed]
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "gsys/gsys_SunShadow.h"
#include "nn/util/util_Matrix.h"
#include "port/tests/libs_compare.h"

namespace {
bool huge(double x) { return !std::isfinite(x) || std::fabs(x) > 1e18; }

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

/// The knife edges of the top, on the corners libs computes (double arithmetic on them)
bool knife_edge(const nn::util::MatrixRowMajor4x3f& v, const nn::util::MatrixRowMajor4x4f& p, const float* light,
                float z0, float z1, const gsys::ShadowCascadePlanes& before, double* pSize,
                std::vector<std::array<double, 3>>* pExact) {
    double P[4][4], V[4][4] = {};
    for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) P[i][j] = p.m[i][j];
    for (int i = 0; i < 3; i++) for (int j = 0; j < 4; j++) V[i][j] = v.m[i][j];
    V[3][3] = 1;
    if (det_rel(P) < 1e-6 || det_rel(V) < 1e-6) return true;
    for (int i = 0; i < 16; i++) if (huge((&p.m[0][0])[i])) return true;
    for (int i = 0; i < 12; i++) if (huge((&v.m[0][0])[i])) return true;
    if (huge(z0) || huge(z1) || (light && (huge(light[0]) || huge(light[1]) || huge(light[2])))) return true;
    for (int i = 0; i < 96; i++) if (huge((&before.planes[0][0])[i])) return true;
    nn::util::MatrixRowMajor4x4f ip{};
    nn::util::MatrixRowMajor4x3f iv{};
    nn::util::MatrixInverse(&ip, p), nn::util::MatrixInverse(&iv, v);
    const double ndc[8][3] = {{-1, -1, z1}, {1, -1, z1}, {1, -1, z0}, {-1, -1, z0}, {-1, 1, z1}, {1, 1, z1}, {1, 1, z0}, {-1, 1, z0}};
    // (the corners in float as libs computes them, for the conditioning test below)
    double cf[8][3];
    for (int k = 0; k < 8; k++) {
        const nn::util::Float3 q = gsys::ProjectShadowPoint(ip, {float(ndc[k][0]), float(ndc[k][1]), float(ndc[k][2])});
        for (int r = 0; r < 3; r++) cf[k][r] = iv.m[r][0] * q.x + iv.m[r][1] * q.y + iv.m[r][2] * q.z + iv.m[r][3];
    }
    double c[8][3], size = 0;
    double IP[4][4], IV[4][4];
    if (!inverse_d(P, IP) || !inverse_d(V, IV)) return true;
    for (int k = 0; k < 8; k++) {
        double q[4];
        for (int r = 0; r < 4; r++) q[r] = IP[r][0] * ndc[k][0] + IP[r][1] * ndc[k][1] + IP[r][2] * ndc[k][2] + IP[r][3];
        if (!(std::fabs(q[3]) > 1e-6 * (std::fabs(IP[3][0]) + std::fabs(IP[3][1]) + std::fabs(IP[3][2] * ndc[k][2]) + std::fabs(IP[3][3])))) return true;
        for (int r = 0; r < 3; r++) c[k][r] = IV[r][0] * q[0] / q[3] + IV[r][1] * q[1] / q[3] + IV[r][2] * q[2] / q[3] + IV[r][3];
        for (int r = 0; r < 3; r++) { if (huge(c[k][r])) return true; size = std::max(size, std::fabs(c[k][r])); }
    }
    *pSize = size;
    // ill-conditioned: a face (or edge) normal from the float corners off by more than 1e-5 from the exact one
    {
        static const int fc[6][3] = {{3, 7, 6}, {1, 5, 4}, {0, 4, 7}, {2, 6, 5}, {7, 4, 5}, {2, 1, 0}};
        for (auto& f : fc) {
            double ne[3], nf[3];
            for (int s = 0; s < 2; s++) {
                const double (*q)[3] = s ? cf : c;
                const double u[3] = {q[f[2]][0] - q[f[0]][0], q[f[2]][1] - q[f[0]][1], q[f[2]][2] - q[f[0]][2]};
                const double w[3] = {q[f[1]][0] - q[f[0]][0], q[f[1]][1] - q[f[0]][1], q[f[1]][2] - q[f[0]][2]};
                double* n = s ? nf : ne;
                n[0] = u[1] * w[2] - u[2] * w[1], n[1] = u[2] * w[0] - u[0] * w[2], n[2] = u[0] * w[1] - u[1] * w[0];
                const double l = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
                if (!(l > 0)) return true;
                for (int i = 0; i < 3; i++) n[i] /= l;
            }
            for (int i = 0; i < 3; i++) if (std::fabs(ne[i] - nf[i]) > 1e-5) return true;
            if (light) {   // (the edge normal unit(unit(L x n) x L) of both)
                const double L[3] = {light[0], light[1], light[2]};
                double me[3], mf[3];
                for (int s = 0; s < 2; s++) {
                    const double* n = s ? nf : ne;
                    double a[3] = {L[1] * n[2] - L[2] * n[1], L[2] * n[0] - L[0] * n[2], L[0] * n[1] - L[1] * n[0]};
                    double* m = s ? mf : me;
                    m[0] = a[1] * L[2] - a[2] * L[1], m[1] = a[2] * L[0] - a[0] * L[2], m[2] = a[0] * L[1] - a[1] * L[0];
                    const double l = std::sqrt(m[0] * m[0] + m[1] * m[1] + m[2] * m[2]);
                    if (!(l > 0)) return true;
                    for (int i = 0; i < 3; i++) m[i] /= l;
                }
                for (int i = 0; i < 3; i++) if (std::fabs(me[i] - mf[i]) > 1e-5) return true;
            }
        }
        for (int k = 0; k < 8; k++) for (int r = 0; r < 3; r++) if (std::fabs(c[k][r] - cf[k][r]) > 1e-6 * (size + std::fabs(c[k][r]))) return true;
    }
    static const int faces[6][4] = {{3, 7, 6, 2}, {1, 5, 4, 0}, {0, 4, 7, 3}, {2, 6, 5, 1}, {7, 4, 5, 6}, {2, 1, 0, 3}};
    auto unit = [](double* x) { const double l = std::sqrt(x[0] * x[0] + x[1] * x[1] + x[2] * x[2]); if (l > 0) for (int i = 0; i < 3; i++) x[i] /= l; return l; };
    auto cross = [](const double* a, const double* b, double* o) { o[0] = a[1] * b[2] - a[2] * b[1]; o[1] = a[2] * b[0] - a[0] * b[2]; o[2] = a[0] * b[1] - a[1] * b[0]; };
    auto dot = [](const double* a, const double* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };
    std::vector<std::array<double, 3>> normals;
    for (int i = 0; i < before.planeCount && i < 24; i++) normals.push_back({before.planes[i][0], before.planes[i][1], before.planes[i][2]});
    const double centre[3] = {(c[0][0] + c[6][0]) / 2, (c[0][1] + c[6][1]) / 2, (c[0][2] + c[6][2]) / 2};
    const double tol = 1.1920929e-6;
    for (auto& f : faces) {
        double u[3], w[3], n[3];
        for (int i = 0; i < 3; i++) u[i] = c[f[2]][i] - c[f[0]][i], w[i] = c[f[1]][i] - c[f[0]][i];
        if (unit(u) < 1e-6 * size || unit(w) < 1e-6 * size) return true;
        cross(u, w, n);
        const double nl = unit(n);
        if (nl < 1e-4) return true;
        const double d = dot(n, c[f[0]]);
        if (std::fabs(dot(n, centre) - d) <= 1e-5 * size) return true;
        if (dot(n, centre) > d) for (double& x : n) x = -x;
        for (auto& m : normals) if (std::fabs(std::fabs(dot(n, m.data()) - 1) - tol) <= 1e-5) return true;
        normals.push_back({n[0], n[1], n[2]});
        pExact->push_back({n[0], n[1], n[2]});
        if (light) {
            const double L[3] = {light[0], light[1], light[2]};
            const double ll = std::sqrt(dot(L, L));
            if (std::fabs(dot(n, L) + 0.001) <= 1e-4 * (1 + ll)) return true;
            double s[3], m[3];
            cross(L, n, s);
            if (unit(s) < 1e-4 * (ll + 1e-30)) return true;
            cross(s, L, m);
            if (unit(m) < 1e-4 * (ll + 1e-30)) return true;
            double e = -1e300;
            for (int k = 0; k < 4; k++) e = std::max(e, dot(m, c[f[k]]));
            for (int k = 0; k < 8; k++) { const double x = dot(m, c[k]) - e; if (x > -1e-5 * size && x != 0 && x < 1e-5 * size) return true; }
            for (auto& q : normals) if (std::fabs(std::fabs(dot(m, q.data()) - 1) - tol) <= 1e-5) return true;
            normals.push_back({m[0], m[1], m[2]});
            pExact->push_back({m[0], m[1], m[2]});
        }
    }
    return false;
}
}  // namespace

/// The largest difference of two sets of planes: of a normal's component, or of a d over the volume's size
double plane_distance(const gsys::ShadowCascadePlanes& a, const gsys::ShadowCascadePlanes& b, double size) {
    double d = 0;
    for (int i = 0; i < 96; i++) {
        const double x = std::fabs(double((&a.planes[0][0])[i]) - (&b.planes[0][0])[i]);
        d = std::max(d, i % 4 == 3 ? x / size : x);
    }
    return d;
}

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    auto rd = [&](void* p, size_t sz) { if (std::fread(p, sz, 1, f) != 1) std::exit(2); };
    uint32_t n = 0, bad = 0, inexact = 0, apart = 0, illConditioned = 0, shown = 0;
    rd(&n, 4);
    for (uint32_t c = 0; c < n; c++) {
        nn::util::MatrixRowMajor4x3f view;
        nn::util::MatrixRowMajor4x4f proj;
        float light[3], z0, z1;
        uint8_t has;
        uint32_t ext;
        gsys::ShadowCascadePlanes out;
        rd(&view, 48), rd(&proj, 64), rd(light, 12), rd(&has, 1), rd(&ext, 4), rd(&z0, 4), rd(&z1, 4);
        rd(&out.planeCount, 4), rd(out.planes, sizeof out.planes);
        const gsys::ShadowCascadePlanes before = out;
        const nn::util::Float3 L = {light[0], light[1], light[2]};
        gsys::BuildCascadePlanes(out, view, proj, has ? &L : nullptr, (ext & 1) != 0, z0, z1);
        gsys::ShadowCascadePlanes want;
        rd(&want.planeCount, 4), rd(want.planes, sizeof want.planes);
        std::vector<uint32_t> got(97), exp(97);
        std::memcpy(got.data(), &out, sizeof out), std::memcpy(exp.data(), &want, sizeof want);
        int cmp = libs_compare::compare(got, exp, [](size_t i) { return i != 0; });
        double size = 0;
        std::vector<std::array<double, 3>> exact;
        const bool knife = knife_edge(view, proj, has ? light : nullptr, z0, z1, before, &size, &exact);
        if (cmp == 2 && got[0] == exp[0]) {   // (normals within 3e-5, a plane's d within 3e-5 of the volume's size)
            cmp = 1;
            for (int i = 1; i < 97 && cmp == 1; i++) {
                if (libs_compare::near(got[i], exp[i])) continue;
                float a, b;
                std::memcpy(&a, &got[i], 4), std::memcpy(&b, &exp[i], 4);
                // (a plane whose libs and engine normals are both within 1e-4 of the exact normal of one face or
                // edge: both approximate it, each with its own rounding)
                const float* lp = &out.planes[(i - 1) / 4][0];
                const float* ep = &want.planes[(i - 1) / 4][0];
                bool accurate = false;
                auto within = [](const float* p, const std::array<double, 3>& e) {
                    return std::fabs(p[0] - e[0]) <= 1e-4 && std::fabs(p[1] - e[1]) <= 1e-4 && std::fabs(p[2] - e[2]) <= 1e-4;
                };
                for (const auto& e : exact) accurate = accurate || (within(lp, e) && within(ep, e));
                const double k = accurate ? 1e-4 : 3e-5;
                const double tol = (i - 1) % 4 == 3 ? k * size : k;
                if (!(std::fabs(double(a) - b) <= tol)) cmp = 2;
            }
        }
        if (got[0] != exp[0]) cmp = 2;
        if (cmp == 2 && knife) { apart++; continue; }
        // (ill-conditioned: rounding-sized changes of the matrices move libs' own planes as far as they are from the
        // engine's; never for a difference past 1e-3)
        if (cmp == 2 && got[0] == exp[0]) {
            const double d = plane_distance(out, want, size);
            double moved = 0;
            for (uint32_t pattern = 1; pattern <= 8 && d <= 1e-3; pattern++) {
                uint32_t word = 0;
                auto nudge = [&](float* x, int count) {
                    for (int i = 0; i < count; i++, word++)
                        x[i] *= ((pattern * 0x9e3779b9u ^ word * 0x85ebca6bu) >> 17) & 1 ? 1.0f - 4e-7f : 1.0f + 4e-7f;
                };
                auto view2 = view;
                auto proj2 = proj;
                nudge(&view2.m[0][0], 12), nudge(&proj2.m[0][0], 16);
                gsys::ShadowCascadePlanes out2 = before;
                gsys::BuildCascadePlanes(out2, view2, proj2, has ? &L : nullptr, (ext & 1) != 0, z0, z1);
                if (out2.planeCount == out.planeCount) moved = std::max(moved, plane_distance(out, out2, size));
            }
            if (d <= 1e-3 && moved >= d) { illConditioned++; continue; }
        }
        if (cmp == 1) inexact++;
        if (cmp == 2 && bad++ < 8 && shown++ < 8) std::printf("case %u differs (count %d -> engine %d, libs %d)\n", c, before.planeCount, want.planeCount, out.planeCount);
    }
    libs_compare::summary(n, bad, inexact);
    std::printf("ill-conditioned by nudged matrices: %u\n", illConditioned);
    std::printf("set apart: %u (singular, special or knife-edge input)\n", apart);
    return bad ? 1 : 0;
}
