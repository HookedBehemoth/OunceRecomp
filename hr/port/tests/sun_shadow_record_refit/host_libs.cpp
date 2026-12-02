// The libs/ variant of host.cpp: gsys::RefitShadowCascade (libs/src/gsys/gsys_SunShadow.cpp: the plain box fit, then
// the cull planes of the fitted box) on the record in the data region (gsys::ShadowCascadeRecord has the engine's
// layout: used in place), the whole region compared with the engine's after, word by word within libs_compare's
// tolerance.
// Set apart (not counted):
//  - inputs with an infinity, NaN or a value past 1e18 (fused / plain overflow and NaN results);
//  - ill-conditioned cases: libs run again with the record's matrices and the camera view moved by 4e-7 (relative,
//    alternating signs: the rounding of one operation; then 8 fixed patterns of signs, counted, where the words that differ from the
//    engine's must be ones that move) lands beyond the tolerance of its own first result. The
//    warp divides by the difference of two camera depths and inverts products of four matrices, so near-equal depths
//    or a near-singular warp make the rounding order decide (a singular warp matrix also makes the engine read its
//    stack residue);
//  - a fitted view or projection (the engine's) that is singular or ill-conditioned (|det| under 1e-6 of its rows'
//    norms' product): the planes then come from the engine's register residue or amplify the rounding;
//  - a light direction within 1e-3 of a face normal's facing threshold (n . L = -0.001) or a fitted box of zero or
//    rounding-level extent on an axis (its planes' normals are then the rounding's), or a fitted projection that puts
//    a corner of the -1..1 box at infinity (w within 1e-6 of zero through its inverse) or past 1e9 in world space
//    (a light view with a near-zero row: the faces' edge vectors are then differences of huge, rounded values).
// Build and run: LIBS=1 hr/port/tests/run.sh sun_shadow_record_refit [seed]
#include <sys/mman.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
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
u32 g_depth = 0;
bool huge(double x) { return !std::isfinite(x) || std::fabs(x) > 1e18; }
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
    uint32_t bad = 0, inexact = 0, apart = 0, laterPatterns = 0;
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
        const auto& engine = *reinterpret_cast<const gsys::ShadowCascadeRecord*>(after.data());
        bool apartCase = (record.fitType == 1 && (det34_rel(engine.planesView) < 1e-6 || det44_rel(engine.planesProj) < 1e-6)) || huge(a0) || huge(a1) || huge(record.samePointEpsilon) ||
                         huge(record.nearDistance) || huge(record.farDistance) || huge(record.body.diameter);
        for (int i = 0; i < 12; i++) apartCase |= huge((&cv.m[0][0])[i]) || huge((&record.lightView.m[0][0])[i]);
        for (int i = 0; i < 16; i++) apartCase |= huge((&record.lightProj.m[0][0])[i]);
        const gsys::ShadowBodyPolygonList& list = record.body.lists[record.body.current < 2 ? record.body.current : 0];
        for (s32 i = 0; i < list.count; i++)
            for (s32 k = 0; k < list.At(i)->count; k++) {
                const nn::util::Float3& v = list.At(i)->At(k);
                apartCase |= huge(v.x) || huge(v.y) || huge(v.z);
            }
        for (int i = 0; i < 12; i++) apartCase |= huge((&engine.planesView.m[0][0])[i]);
        for (int i = 0; i < 16; i++) apartCase |= huge((&engine.planesProj.m[0][0])[i]);
        for (int i = 0; i < 96; i++) apartCase |= huge((&record.planes.planes[0][0])[i]);
        {   // (the light against the fitted box's face normals: the box's planes in world space are the rows of PV)
            const nn::util::MatrixRowMajor4x4f pv = gsys::MultiplyProjView(engine.planesProj, engine.planesView);
            double L[3] = {-engine.lightView.m[2][0], -engine.lightView.m[2][1], -engine.lightView.m[2][2]};
            const double ll = std::sqrt(L[0] * L[0] + L[1] * L[1] + L[2] * L[2]);
            for (double& x : L) x = ll > 0 ? x / ll : 0;
            for (int r = 0; r < 3; r++)
                for (double s : {1.0, -1.0}) {
                    double nrm[3] = {s * (pv.m[3][0] - pv.m[r][0]), s * (pv.m[3][1] - pv.m[r][1]), s * (pv.m[3][2] - pv.m[r][2])};
                    const double nl = std::sqrt(nrm[0] * nrm[0] + nrm[1] * nrm[1] + nrm[2] * nrm[2]);
                    if (!(nl > 0)) { apartCase = true; continue; }
                    const double d = (nrm[0] * L[0] + nrm[1] * L[1] + nrm[2] * L[2]) / nl;
                    if (std::fabs(std::fabs(d) - 0.001) <= 1e-3) apartCase = true;
                    double nrm2[3] = {s * (pv.m[3][0] + pv.m[r][0]), s * (pv.m[3][1] + pv.m[r][1]), s * (pv.m[3][2] + pv.m[r][2])};
                    const double nl2 = std::sqrt(nrm2[0] * nrm2[0] + nrm2[1] * nrm2[1] + nrm2[2] * nrm2[2]);
                    if (!(nl2 > 0)) { apartCase = true; continue; }
                    if (std::fabs(std::fabs((nrm2[0] * L[0] + nrm2[1] * L[1] + nrm2[2] * L[2]) / nl2) - 0.001) <= 1e-3) apartCase = true;
                }
        }
        {   // (the perturbed run)
            auto nudge = [](f32* p, int n) { for (int i = 0; i < n; i++) p[i] *= (i & 1) ? 1.0f - 4e-7f : 1.0f + 4e-7f; };
            nn::util::MatrixRowMajor4x3f cvp = cv;
            nudge(&cvp.m[0][0], 12);
            nudge(&record.lightView.m[0][0], 12), nudge(&record.lightProj.m[0][0], 16), nudge(&record.cameraView.m[0][0], 12);
            {   // (the fitted box's corners at infinity: one of the NDC box's corners with w within 1e-6 of zero through the
            // inverse of the engine's fitted projection; its planes then pass through points the rounding places)
            nn::util::MatrixRowMajor4x4f inv{};
            if (record.fitType == 1 && nn::util::MatrixInverse(&inv, engine.planesProj)) {
                for (int k = 0; k < 8; k++) {
                    const double x = (k & 1) ? 1 : -1, y = (k & 2) ? 1 : -1, z = (k & 4) ? 1 : -1;
                    const double w = inv.m[3][0] * x + inv.m[3][1] * y + inv.m[3][2] * z + inv.m[3][3];
                    const double s = std::fabs(inv.m[3][0]) + std::fabs(inv.m[3][1]) + std::fabs(inv.m[3][2]) + std::fabs(inv.m[3][3]);
                    if (!(std::fabs(w) > 1e-6 * s)) apartCase = true;
                }
                // (corners past 1e9: their differences, the faces' edges, are rounding)
                nn::util::MatrixRowMajor4x3f iv{};
                if (nn::util::MatrixInverse(&iv, engine.planesView)) {
                    for (int k = 0; k < 8; k++) {
                        const nn::util::Float3 p = gsys::ProjectShadowPoint(inv, {(k & 1) ? 1.0f : -1.0f, (k & 2) ? 1.0f : -1.0f, (k & 4) ? 1.0f : -1.0f});
                        for (int r = 0; r < 3; r++)
                            if (!(std::fabs(double(iv.m[r][0]) * p.x + double(iv.m[r][1]) * p.y + double(iv.m[r][2]) * p.z + iv.m[r][3]) < 1e9)) apartCase = true;
                    }
                } else {
                    apartCase = true;
                }
            }
        }
        gsys::RefitShadowCascade(record);
            std::memcpy(perturbed.data(), data, kRegion);
            std::memcpy(data, before.data(), kRegion);
        }
        gsys::RefitShadowCascade(record);
        std::vector<uint32_t> got(kRegion / 4), want(kRegion / 4);
        std::memcpy(got.data(), data, kRegion), std::memcpy(want.data(), after.data(), kRegion);
        const int cmp = libs_compare::compare(got, want, [](size_t i) { return is_record_float(4 * i); });
        if (cmp == 2) {
            std::vector<uint32_t> pert(kRegion / 4);
            std::memcpy(pert.data(), perturbed.data(), kRegion);
            // (the nudged inputs themselves differ; the outputs past them are what is compared)
            for (size_t i = 0; i < pert.size(); i++)
                if (pert[i] != got[i] && !libs_compare::near(pert[i], got[i])) { apartCase = apartCase || i * 4 >= 0x1c8; }
        }
        // (later nudge patterns: the signs a hash of the pattern and the word gives)
        if (cmp == 2 && !apartCase) {
            for (uint32_t pattern = 1; pattern <= 8 && !apartCase; pattern++) {
                std::memcpy(data, before.data(), kRegion);
                uint32_t word = 0;
                auto nudge = [&](f32* p, int count) {
                    for (int i = 0; i < count; i++, word++)
                        p[i] *= ((pattern * 0x9e3779b9u ^ word * 0x85ebca6bu) >> 17) & 1 ? 1.0f - 4e-7f : 1.0f + 4e-7f;
                };
                nudge(&record.lightView.m[0][0], 12), nudge(&record.lightProj.m[0][0], 16), nudge(&record.cameraView.m[0][0], 12);
                gsys::RefitShadowCascade(record);
                // (only what differs from the engine has to be what moves)
                bool moves = true;
                for (size_t i = 0; i < got.size(); i++)
                    if (got[i] != want[i] && !(is_record_float(4 * i) && libs_compare::near(got[i], want[i])))
                        moves = moves && is_record_float(4 * i) && !libs_compare::near(reinterpret_cast<const uint32_t*>(data)[i], got[i]);
                apartCase = moves;
            }
            laterPatterns += apartCase;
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
    std::printf("ill-conditioned by a later nudge pattern: %u\n", laterPatterns);
    std::printf("set apart: %u (special, singular, ill-conditioned or knife-edge input)\n", apart);
    return bad ? 1 : 0;
}
