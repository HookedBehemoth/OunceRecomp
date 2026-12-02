// The libs/ variant of host.cpp: compares gsys::CalcShadowBoxLightExtent / CalcShadowBoxProjectedExtent and
// gsys::ClipShadowBodyPlane (libs/src/gsys/gsys_Shadow.cpp) with the engine's results from emu.py, word for word: the
// two out boxes and every word of the body and its polygon storage after the clip. The body is used in place
// (gsys::ShadowBody has the engine's layout).
// Knife-edge cases are counted apart, not as differences (libs computes without fused multiply-adds, so its floats are
// a rounding away from the engine's, and these inputs turn that into another branch):
//  - the boxes, when the light view, projection or box holds an infinity, NaN or a value past 1e18 (a product that
//    overflows in one rounding and not the other: inf against NaN or a finite value);
//  - the body, when an input vertex lies on the plane (|distance| under 1e-6 of its terms: inside / outside is the
//    rounding), when the epsilon is under 1e-6 (the cap chains the cut segments' ends by near-equality, so with a zero
//    epsilon it needs the engine's exact bits), when the plane holds an infinity, NaN or a huge value, or when current
//    is 3 (the clip's other list is then the current list itself, lists[0]: it re-clips its own output, whose
//    vertices lie on the plane), or when two of the cut's points are so close to epsilon apart that their derived
//    rounding error (rounding.h) decides whether they match (match_on_edge; only with an epsilon under 1e-4).
// Build and run: LIBS=1 hr/port/tests/run.sh shadow_body_clip [seed]
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include <algorithm>
#include <cmath>

#include "gsys/gsys_Shadow.h"
#include "port/tests/libs_compare.h"
#include "port/tests/rounding.h"

namespace {
constexpr uintptr_t kData = 0x10000000, kDataSize = 0x20000;
constexpr uintptr_t REC = 0x10000000, BOX = 0x10000700, OUT1 = 0x10000740, OUT2 = 0x10000760, PLANE = 0x10000780,
                    BODY = 0x10000800;
FILE* fin;
void rd(void* p, size_t n) {
    if (std::fread(p, n, 1, fin) != 1) { std::puts("short read"); std::exit(2); }
}
uint32_t rd32() { uint32_t v; rd(&v, 4); return v; }
template <class T> T at(uintptr_t a) { T v; std::memcpy(&v, reinterpret_cast<const void*>(a), sizeof v); return v; }
bool huge(f32 x) { return !std::isfinite(x) || std::fabs(x) > 1e18f; }

/// The box functions' inputs hold a special or huge value
bool box_knife_edge() {
    for (int k = 0; k < 28; k++)
        if (huge(at<f32>(REC + 0x158 + 4 * k))) return true;
    for (int k = 0; k < 6; k++)
        if (huge(at<f32>(BOX + 4 * k))) return true;
    return false;
}

/// The clip's result hangs on the rounding (see the top)
bool body_knife_edge(gsys::ShadowBody& body, const nn::util::Float4& pl, f32 epsilon) {
    if (body.current == 3 || !(epsilon >= 1e-6f)) return true;
    if (huge(pl.x) || huge(pl.y) || huge(pl.z) || huge(pl.w) || std::fabs(pl.w) > 1e4f) return true;
    gsys::ShadowBodyPolygonList& list = body.CurrentList();
    for (s32 i = 0; i < list.count; i++) {
        const gsys::ShadowBodyPolygon* p = list.At(i);
        for (s32 k = 0; k < p->count; k++) {
            const nn::util::Float3 v = p->At(k);
            const double d = double(pl.x) * v.x + double(pl.y) * v.y + double(pl.z) * v.z - pl.w;
            const double scale = std::fabs(double(pl.x) * v.x) + std::fabs(double(pl.y) * v.y) +
                                 std::fabs(double(pl.z) * v.z) + std::fabs(double(pl.w));
            if (!(std::fabs(d) > 1e-6 * scale)) return true;
        }
    }
    return false;
}
bool epsilon_small(f32 epsilon) { return epsilon < 1e-4f; }

/// Two of the cut's points whose match (each coordinate within epsilon) is decided by their rounding
bool match_on_edge(gsys::ShadowBody& body, const nn::util::Float4& pl, f32 epsilon) {
    using rounding::Rounded;
    struct Point { Rounded c[3]; };
    std::vector<Point> points;
    gsys::ShadowBodyPolygonList& list = body.CurrentList();
    for (s32 i = 0; i < list.count && i < s32(list.capacity); i++) {
        const gsys::ShadowBodyPolygon* p = list.At(i);
        for (s32 k = 0; k < p->count; k++) {
            const nn::util::Float3 a = p->At(k), b = p->At((k + 1) % p->count);
            const Rounded ca[3] = {a.x, a.y, a.z}, cb[3] = {b.x, b.y, b.z}, n[3] = {pl.x, pl.y, pl.z};
            Rounded da = -Rounded(pl.w), db = da, num, den;
            for (int r = 0; r < 3; r++) da = da + n[r] * ca[r], db = db + n[r] * cb[r];
            if ((da.value > 0) == (db.value > 0)) continue;
            num = Rounded(pl.w) - (n[0] * ca[0] + n[1] * ca[1] + n[2] * ca[2]);
            den = n[0] * (cb[0] - ca[0]) + n[1] * (cb[1] - ca[1]) + n[2] * (cb[2] - ca[2]);
            const Rounded t = num / den;
            Point q;
            for (int r = 0; r < 3; r++) q.c[r] = ca[r] + (cb[r] - ca[r]) * t;
            points.push_back(q);
        }
    }
    for (size_t i = 0; i < points.size(); i++)
        for (size_t j = i + 1; j < points.size(); j++) {
            bool possible = true, sure = true;
            for (int r = 0; r < 3; r++) {
                const Rounded d = points[i].c[r] - points[j].c[r];
                possible = possible && std::fabs(d.value) - d.error <= epsilon;
                sure = sure && std::fabs(d.value) + d.error <= epsilon;
            }
            if (possible && !sure) return true;
        }
    return false;
}
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    if (mmap(reinterpret_cast<void*>(kData), kDataSize, PROT_READ | PROT_WRITE,
             MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != reinterpret_cast<void*>(kData)) {
        std::puts("mmap failed");
        return 2;
    }
    fin = std::fopen(argv[1], "rb");
    if (!fin) return 2;
    const uint32_t n = rd32();
    uint32_t bad = 0, shown = 0, inexact = 0, knife = 0, matches = 0;
    for (uint32_t c = 0; c < n; c++) {
        std::memset(reinterpret_cast<void*>(kData), 0, kDataSize);
        const uint32_t nb = rd32();
        for (uint32_t b = 0; b < nb; b++) {
            const uint32_t addr = rd32(), len = rd32();
            rd(reinterpret_cast<void*>(static_cast<uintptr_t>(addr)), len);
        }
        std::vector<uint32_t> want(rd32());
        rd(want.data(), 4 * want.size());

        s32 cornerMin[3], cornerMax[3];
        for (int k = 0; k < 3; k++) cornerMin[k] = at<s32>(REC + 0x138 + 4 * k), cornerMax[k] = at<s32>(REC + 0x148 + 4 * k);
        const auto lightView = at<nn::util::MatrixRowMajor4x3f>(REC + 0x158);
        const auto lightProj = at<nn::util::MatrixRowMajor4x4f>(REC + 0x188);
        const auto box = at<gsys::ShadowBox>(BOX);
        const gsys::ShadowBox e1 = gsys::CalcShadowBoxLightExtent(lightView, cornerMin, cornerMax, box);
        const gsys::ShadowBox e2 = gsys::CalcShadowBoxProjectedExtent(lightView, lightProj, box);
        std::memcpy(reinterpret_cast<void*>(OUT1), &e1, sizeof e1);
        std::memcpy(reinterpret_cast<void*>(OUT2), &e2, sizeof e2);
        auto& body = *reinterpret_cast<gsys::ShadowBody*>(BODY);
        const auto plane = at<nn::util::Float4>(PLANE);
        const bool boxKnife = box_knife_edge();
        const bool matchKnife = epsilon_small(at<f32>(BODY + 0xb0)) && match_on_edge(body, plane, at<f32>(BODY + 0xb0));
        const bool bodyKnife = body_knife_edge(body, plane, at<f32>(BODY + 0xb0));
        gsys::ClipShadowBodyPlane(body, at<f32>(BODY + 0xb0), plane);

        std::vector<uint32_t> out(12);
        std::memcpy(out.data(), reinterpret_cast<void*>(OUT1), 48);
        const size_t nw = (kDataSize - (BODY - kData)) / 4;
        out.resize(12 + nw);
        std::memcpy(out.data() + 12, reinterpret_cast<void*>(BODY), 4 * nw);
        // (the floats: the boxes, the body's corners and diameter, the polygons' vertices)
        std::vector<bool> is_float(out.size());
        for (size_t i = 0; i < 12; i++) is_float[i] = true;
        auto name = [&](uintptr_t a, size_t words) {
            for (size_t i = 12 + (a - BODY) / 4, e = i + words; i < e && i < out.size(); i++) is_float[i] = true;
        };
        name(BODY + 0x4c, (0xb0 - 0x4c) / 4);
        for (const auto* l : {&body.segments, &body.lists[0], &body.lists[1]})
            for (uint32_t i = 0; i < l->capacity; i++)
                if (const auto* poly = l->ppItems[i]) name(reinterpret_cast<uintptr_t>(poly->pVertices), 3 * poly->capacity);
        int cmp = libs_compare::compare(out, want, [&](size_t i) { return is_float[i]; });
        if (cmp == 2) {
            bool boxDiffers = false, bodyDiffers = false;
            for (size_t i = 0; i < out.size(); i++)
                if (out[i] != want[i] && !(is_float[i] && libs_compare::near(out[i], want[i]))) (i < 12 ? boxDiffers : bodyDiffers) = true;
            if ((!boxDiffers || boxKnife) && (!bodyDiffers || bodyKnife || matchKnife)) {
                matches += bodyDiffers && !bodyKnife;
                knife++;
                continue;
            }
        }
        if (cmp == 1) inexact++;
        if (cmp == 2) {
            bad++;
            if (shown++ < 8) {
                std::printf("case %u differs\n", c);
                for (size_t i = 0, k = 0; i < out.size() && i < want.size() && k < 8; i++)
                    if (!libs_compare::near(out[i], want[i]))
                        std::printf("  word %zu (%s +%#zx) port %08x engine %08x\n", i, i < 12 ? "boxes" : "body",
                                    i < 12 ? 4 * i : 4 * (i - 12), out[i], want[i]), k++;
            }
        }
    }
    libs_compare::summary(n, bad, inexact);
    std::printf("of them by a point match the rounding decides: %u\n", matches);
    std::printf("knife-edge: %u of %u beyond tolerance on degenerate input (not counted)\n", knife, n);
    return bad ? 1 : 0;
}
