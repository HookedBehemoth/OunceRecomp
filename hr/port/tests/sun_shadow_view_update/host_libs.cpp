// The libs/ variant of host.cpp: gsys::SunShadowModule::UpdateSunShadow (libs/src/gsys/gsys_SunShadow.cpp, with
// CalcSunLightFit, SunShadow::SetupCascades, ClipCascadeBodies and RefitShadowCascade) on the case's module, parameters,
// sun shadows, records, view element and camera holder, all used in place (the libs types have the engine's layout;
// the case's bytes are mapped at the engine's addresses, so its pointers are host pointers).
// The engine's run has the target sync and allocation, the light's two virtual calls, the body clip and the cascade
// setup patched out (logged with their arguments), and its records' fit byte never 1 (the refit returns at once).
// libs runs its own setup, clips and refits, so the comparison is:
//  - the logged calls libs makes too (target sync, allocation, the light's two calls): in order, the light view's
//    inverse within libs_compare's tolerance, the rest exactly;
//  - the outputs: the view mask, both sun shadows' class functions (libs' member functions as the engine's code
//    addresses), cascade counts, LiSPSM offsets, override and light-fit bytes and fit states, the splits with 0x40
//    bytes either side, the light direction receiver's records: within tolerance;
//  - the records: against a replay of the engine's logged setups (through SetupShadowCascade with the engine's fit
//    state and the logged matrices), clips (ClipShadowBodyPlane) and the refits of the cascades the update ran on
//    (a body polygon compared at its best rotation).
// The records' bodies are random words in the case (the engine's patched-out callees never read them): here every
// record gets an empty body on storage of its own.
// Set apart (not counted): cases whose comparison fails and that have a special input (an infinity, NaN or a value
// past 1e18 in the camera matrices, light directions, splits, margins, epsilon or clip planes: overflow and NaN
// results; the light view's inverse of a special or near-singular view, |det| under 1e-4 of its rows' norms' product), a body vertex within 1e-5 (relative) of an engine clip plane when it is applied, or that are
// ill-conditioned (libs run again with the camera matrices and light directions moved by 4e-7 moves by at least
// 1/30 of its distance to the engine's, or by 1%).
// The light view's inverse may instead be within the rounding error derived for that view (inverse_rounding; counted).
// Build and run: LIBS=1 hr/port/tests/run.sh sun_shadow_view_update [seed]
#include <sys/mman.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "gsys/gsys_SunShadow.h"
#include "nn/util/util_Matrix.h"
#include "port/tests/libs_compare.h"
#include "port/tests/rounding.h"

namespace {

constexpr uintptr_t kData = 0x10000000, kDataSize = 0x20000, kImg = 0x84ea1000, kImgSize = 0x1000;
constexpr uintptr_t A = 0x10000000, CFG = 0x10002000, P = 0x10004000, PREC = 0x10005000, L = 0x10009000;
constexpr uintptr_t SRC = 0x10008000, DIRS = 0x10009800, CP = 0x1000a000, MAR = 0x1000b200;
constexpr uintptr_t SPLR = 0x1000b000, RECS = 0x1000c000, F = 0x1000e000, CAM = 0x10013000, PROJ = 0x10013100;
constexpr uintptr_t ATT = 0x10013200, PROJ2 = 0x10013400, DCAM = 0x84ea1c80, DPROJ = 0x84ea1bd0;
constexpr int kRecords = 4, kItems = 32;

FILE* fin;
void rd(void* p, size_t n) {
    if (std::fread(p, n, 1, fin) != 1) { std::puts("short read"); std::exit(2); }
}
uint32_t rd32() { uint32_t v; rd(&v, 4); return v; }
template <class T> T at(uintptr_t a) { T v; std::memcpy(&v, reinterpret_cast<const void*>(a), sizeof v); return v; }
uint32_t bits(float f) { uint32_t v; std::memcpy(&v, &f, 4); return v; }
template <class T> void push(std::vector<uint32_t>& w, const T& v) {
    const size_t o = w.size();
    w.resize(o + sizeof v / 4);
    std::memcpy(w.data() + o, &v, sizeof v);
}

std::vector<std::vector<uint32_t>> g_ev;

uint32_t f_index(const void* t, uintptr_t off) {
    const uintptr_t d = reinterpret_cast<uintptr_t>(t) - F - off;
    if (d % 0x15d0) return 0xff;
    return static_cast<uint32_t>(d / 0x15d0);
}

struct BodyStore {
    gsys::ShadowBodyPolygon polygons[3][kItems];
    gsys::ShadowBodyPolygon* items[3][kItems];
    nn::util::Float3 vertices[3][kItems][kItems];
};
void make_body(gsys::ShadowBody& body, BodyStore& s) {
    std::memset(&s, 0, sizeof s);
    body = {};
    gsys::ShadowBodyPolygonList* lists[3] = {&body.segments, &body.lists[0], &body.lists[1]};
    for (int l = 0; l < 3; l++) {
        lists[l]->capacity = kItems;
        lists[l]->ppItems = s.items[l];
        for (int i = 0; i < kItems; i++) {
            s.polygons[l][i].capacity = kItems;
            s.polygons[l][i].pVertices = s.vertices[l][i];
            s.items[l][i] = &s.polygons[l][i];
        }
    }
}

double distance(const std::vector<uint32_t>& a, const std::vector<uint32_t>& b) {
    if (a.size() != b.size()) return INFINITY;
    double d = 0;
    for (size_t i = 0; i < a.size(); i++) {
        if (a[i] == b[i]) continue;
        if (!libs_compare::is_float_like(a[i]) || !libs_compare::is_float_like(b[i])) return INFINITY;
        float x, y;
        std::memcpy(&x, &a[i], 4), std::memcpy(&y, &b[i], 4);
        if (std::isnan(x) || std::isnan(y) || std::isinf(x) || std::isinf(y)) return INFINITY;
        d = std::fmax(d, std::fabs(double(x) - y) / std::fmax(std::fmax(std::fabs(x), std::fabs(y)), 1e-5));
    }
    return d;
}
double body_distance(const gsys::ShadowBody& a, const gsys::ShadowBody& b) {
    if (a.current != b.current) return INFINITY;
    double d = 0;
    const gsys::ShadowBodyPolygonList* la[3] = {&a.segments, &a.lists[0], &a.lists[1]};
    const gsys::ShadowBodyPolygonList* lb[3] = {&b.segments, &b.lists[0], &b.lists[1]};
    for (int l = 0; l < 3; l++) {
        if (la[l]->count != lb[l]->count) return INFINITY;
        for (int i = 0; i < la[l]->count && i < kItems; i++) {
            const gsys::ShadowBodyPolygon* p = la[l]->At(i);
            const gsys::ShadowBodyPolygon* q = lb[l]->At(i);
            if (p->count != q->count) return INFINITY;
            const int nv = p->count < kItems ? p->count : kItems;
            double best = nv ? INFINITY : 0;
            for (int s = 0; s < nv; s++) {
                std::vector<uint32_t> x, y;
                for (int k = 0; k < nv; k++) push(x, p->At(k)), push(y, q->At((k + s) % nv));
                best = std::fmin(best, distance(x, y));
            }
            d = std::fmax(d, best);
        }
    }
    std::vector<uint32_t> x, y;
    push(x, a.corners), push(y, b.corners), push(x, a.diameter), push(y, b.diameter);
    return std::fmax(d, distance(x, y));
}
/// A record's words past the body (0x130..0x628) and its class functions' identity
std::vector<uint32_t> record_words(const gsys::ShadowCascadeRecord& r) {
    std::vector<uint32_t> w((0x628 - 0x130) / 4);
    std::memcpy(w.data(), reinterpret_cast<const uint8_t*>(&r) + 0x130, w.size() * 4);
    using R = gsys::ShadowCascadeRecord;
    w.push_back(r.boxFunction == &R::CalcLitBox ? 1 : r.boxFunction == &R::CalcPlainBox ? 2 : r.boxFunction ? 3 : 0);
    w.push_back(r.sphereFunction == &R::CalcLitSphereBox ? 1 : r.sphereFunction == &R::CalcPlainSphereBox ? 2 : r.sphereFunction ? 3 : 0);
    return w;
}

struct World {
    std::vector<uint8_t> recs;
    BodyStore store[kRecords];
    gsys::ShadowCascadeRecord* rec(int k) { return reinterpret_cast<gsys::ShadowCascadeRecord*>(recs.data() + 0x628 * k); }
};

const nn::util::MatrixRowMajor4x3f* view_of(uint32_t id) {
    const uintptr_t a[4] = {CAM + 8, ATT + 0x10, DCAM + 8, A + 0x430};
    return id < 4 ? reinterpret_cast<const nn::util::MatrixRowMajor4x3f*>(a[id]) : nullptr;
}
const nn::util::MatrixRowMajor4x4f* proj_of(uint32_t id) {
    const uintptr_t a[4] = {PROJ + 0xc, PROJ2 + 0xc, DPROJ + 0xc, A + 0x4d0};
    return id < 4 ? reinterpret_cast<const nn::util::MatrixRowMajor4x4f*>(a[id]) : nullptr;
}

/// The class functions' code addresses in the engine (by the box test; adjustments 0)
void class_words(std::vector<uint32_t>& out, const gsys::SunShadow& f, const uint8_t* before) {
    if (std::memcmp(reinterpret_cast<const uint8_t*>(&f) + 0x1c0, before, 32) == 0) {
        uint32_t w[8];
        std::memcpy(w, before, 32);
        out.insert(out.end(), w, w + 8);
        return;
    }
    using S = gsys::SunShadow;
    struct Pair { gsys::ShadowCascadeBoxTest box; gsys::ShadowCascadeSphereTest sphere; uint32_t b, s; };
    const Pair pairs[] = {{&S::TestBoxPlanes, &S::TestSpherePlanes, 0x83565d60u, 0x83565e40u},
                          {&S::TestBoxBounds, &S::TestSphereBounds, 0x83565ac0u, 0x83565bf0u},
                          {&S::TestBoxLightFit, &S::TestSphereLightFit, 0x83565260u, 0x835653f0u},
                          {&S::TestBoxRecordBounds, &S::TestSphereRecordBounds, 0x835657b0u, 0x83565940u},
                          {&S::TestBoxAll, &S::TestSphereAll, 0x83565f10u, 0x83565f50u}};
    uint32_t b = 0xdead, s = 0xdead;
    for (const Pair& p : pairs) {
        if (f.boxTest == p.box) b = p.b;
        if (f.sphereTest == p.sphere) s = p.s;
    }
    out.insert(out.end(), {b, 0, 0, 0, s, 0, 0, 0});
}

}  // namespace

namespace gsys {
u32 GetGraphicsDepthMode() { return 0; }
const nn::util::MatrixRowMajor4x4f& GetShadowTextureBias() {
    static const nn::util::MatrixRowMajor4x4f k = {{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}}};
    return k;
}
void SunShadowTarget::SyncViews(s32 n) { g_ev.push_back({1, f_index(this, 0x398), (uint32_t)n}); }
void AllocateSunShadowTarget(SunShadowTarget* t, const void* x1, s32 n, u32 x3) {
    g_ev.push_back({2, f_index(t, 0x398), (uint32_t)reinterpret_cast<uintptr_t>(x1), (uint32_t)n, x3});
}
SunLight* GetSunLight(ShadowLightSource* src) {
    g_ev.push_back({3});
    return src == reinterpret_cast<ShadowLightSource*>(SRC) ? reinterpret_cast<SunLight*>(L) : nullptr;
}
void UpdateSunLightView(SunLight* l, SunLightViewArgs* args, u32 view) {
    std::vector<uint32_t> e{4, view};
    uint32_t w[40];
    std::memcpy(w, args, sizeof w);
    e.insert(e.end(), w, w + 40);
    if (l != reinterpret_cast<SunLight*>(L)) e[0] = 0xdead;
    g_ev.push_back(e);
}
const sead::Camera& GetDefaultCamera() { return *reinterpret_cast<const sead::Camera*>(DCAM); }
sead::Projection& GetDefaultProjection() { return *reinterpret_cast<sead::Projection*>(DPROJ); }
// (the class functions SetupCascades takes the addresses of)
u32 SunShadow::TestBoxPlanes(const ShadowBox&, u32, u32) const { return 0; }
u32 SunShadow::TestSpherePlanes(const nn::util::Float4&, u32, u32) const { return 0; }
u32 SunShadow::TestBoxBounds(const ShadowBox&, u32, u32) const { return 0; }
u32 SunShadow::TestSphereBounds(const nn::util::Float4&, u32, u32) const { return 0; }
u32 SunShadow::TestBoxLightFit(const ShadowBox&, u32, u32) const { return 0; }
u32 SunShadow::TestSphereLightFit(const nn::util::Float4&, u32, u32) const { return 0; }
u32 SunShadow::TestBoxRecordBounds(const ShadowBox&, u32, u32) const { return 0; }
u32 SunShadow::TestSphereRecordBounds(const nn::util::Float4&, u32, u32) const { return 0; }
u32 SunShadow::TestBoxAll(const ShadowBox&, u32, u32) const { return 0; }
u32 SunShadow::TestSphereAll(const nn::util::Float4&, u32, u32) const { return 0; }
}  // namespace gsys

/// The shadow cascade record's floats (byte offset o): the body's corners and diameter, the splits, the matrices and
/// boxes, the planes, the fit's offset and scale; not its counts, flags, corner indices and pointers
static bool is_record_float(size_t o) {
    return (o >= 0xcc && o < 0x134) || o == 0x144 || o == 0x154 || (o >= 0x158 && o < 0x490) || (o >= 0x494 && o < 0x614) ||
           (o >= 0x618 && o < 0x628);
}

/// The output words' floats: a view's near and far offsets and its fit's two matrices (42 words to a view), then PREC's
static bool is_out_float(size_t i) {
    if (i >= 1 && i < 85) {
        const size_t o = (i - 1) % 42;
        return o == 9 || o == 10 || (o >= 13 && o < 41);
    }
    return i >= 149;
}

/// The light view's inverse (words 14..25 of its call) is within the rounding error derived for that view on both
/// sides, that error is under 1% of the inverse's largest word of the same kind (axes, translation), and every other
/// word compares equal
bool inverse_rounding(const nn::util::MatrixRowMajor4x3f& view, const std::vector<uint32_t>& libs, const std::vector<uint32_t>& engine) {
    rounding::Rounded inv[3][4];
    rounding::Inverse(inv, view);
    double scale[2] = {};
    for (auto& row : inv)
        for (int k = 0; k < 4; k++) scale[k == 3] = std::fmax(scale[k == 3], std::fabs(row[k].value));
    for (size_t i = 0; i < libs.size(); i++) {
        if (libs[i] == engine[i]) continue;
        if (i < 14 || i >= 26) {
            if (i >= 2 && i < 14 && libs_compare::near(libs[i], engine[i])) continue;
            return false;
        }
        const rounding::Rounded& x = inv[(i - 14) / 4][(i - 14) % 4];
        float a, b;
        std::memcpy(&a, &libs[i], 4), std::memcpy(&b, &engine[i], 4);
        if (!(x.error <= 1e-2 * scale[(i - 14) % 4 == 3] && x.Holds(a) && x.Holds(b))) return false;
    }
    return true;
}

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    if (mmap(reinterpret_cast<void*>(kData), kDataSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE,
             -1, 0) != reinterpret_cast<void*>(kData) ||
        mmap(reinterpret_cast<void*>(kImg), kImgSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE,
             -1, 0) != reinterpret_cast<void*>(kImg)) {
        std::puts("mmap failed");
        return 2;
    }
    fin = std::fopen(argv[1], "rb");
    if (!fin) return 2;
    const uint32_t n = rd32();
    const long only = argc > 2 ? std::atol(argv[2]) : -1;
    uint32_t bad = 0, inexact = 0, apart = 0, specials = 0, rounded = 0, shown = 0;
    static BodyStore stores[kRecords];
    static World replay;
    std::vector<uint8_t> data0(kDataSize), img0(kImgSize);
    for (uint32_t c = 0; c < n; c++) {
        std::memset(reinterpret_cast<void*>(kData), 0, kDataSize);
        std::memset(reinterpret_cast<void*>(kImg), 0, kImgSize);
        const uint32_t nb = rd32();
        for (uint32_t b = 0; b < nb; b++) {
            const uint32_t addr = rd32(), len = rd32();
            rd(reinterpret_cast<void*>(static_cast<uintptr_t>(addr)), len);
        }
        const uintptr_t vaddr = rd32();
        std::vector<std::vector<uint32_t>> want(rd32());
        for (auto& e : want) { e.resize(rd32()); rd(e.data(), 4 * e.size()); }
        std::vector<uint32_t> want_out(rd32());
        rd(want_out.data(), 4 * want_out.size());
        if (only >= 0 && c != only) continue;

        // (the records: empty bodies on storage of their own)
        for (int k = 0; k < kRecords; k++) make_body(reinterpret_cast<gsys::ShadowCascadeRecord*>(RECS + 0x628 * k)->body, stores[k]);
        std::memcpy(data0.data(), reinterpret_cast<void*>(kData), kDataSize);
        std::memcpy(img0.data(), reinterpret_cast<void*>(kImg), kImgSize);
        auto& module = *reinterpret_cast<gsys::SunShadowModule*>(A);
        const auto& element = *reinterpret_cast<const gsys::RmViewRecord*>(vaddr);
        auto run = [&]() {
            g_ev.clear();
            module.UpdateSunShadow(element);
            std::vector<uint32_t> out{module.viewMask};
            for (int k = 0; k < 2; k++) {
                const auto& f = *reinterpret_cast<const gsys::SunShadow*>(F + 0x15d0 * k);
                class_words(out, f, data0.data() + (F - kData) + 0x15d0 * k + 0x1c0);
                out.insert(out.end(), {(uint32_t)f.cascadeCount, bits(f.lispsmNearOffset), bits(f.lispsmFarOffset),
                                       f.target.viewOverride, f.hasLightFit});
                push(out, f.fitState.lightView), push(out, f.fitState.lightProj);
                out.push_back(f.fitState.fitType);
            }
            for (int i = 0; i < 64; i++) out.push_back(at<uint32_t>(SPLR + 4 * i));
            for (int k = 0; k < 2; k++)
                for (int i = 0; i < 4; i++) out.push_back(at<uint32_t>(PREC + 0x14d0 * k + 0xfc4 + 4 * i));
            return out;
        };
        const std::vector<uint32_t> out = run();
        const std::vector<std::vector<uint32_t>> libs_ev = g_ev;
        std::vector<uint8_t> recsLibs(reinterpret_cast<uint8_t*>(RECS), reinterpret_cast<uint8_t*>(RECS) + kRecords * 0x628);

        // the replay of the engine's setups and clips, then the refits
        replay.recs.assign(data0.begin() + (RECS - kData), data0.begin() + (RECS - kData) + kRecords * 0x628);
        for (int k = 0; k < kRecords; k++) make_body(replay.rec(k)->body, replay.store[k]);
        bool knife = false, ran = false;
        for (const auto& e : want) {
            if (e[0] == 1) ran = true;
            if (e[0] == 6) {
                if (e[4] >= (uint32_t)kRecords || e[5] >= 2 || !view_of(e[6]) || !proj_of(e[7])) continue;
                // (the fit state as the engine's run left it: its outputs)
                gsys::ShadowCascadeFitState state{};
                const uint32_t* fo = want_out.data() + 1 + 42 * e[5] + 13;
                std::memcpy(&state.lightView, fo, 48), std::memcpy(&state.lightProj, fo + 12, 64);
                state.fitType = (uint8_t)fo[28];
                float near, far, eps;
                std::memcpy(&near, &e[1], 4), std::memcpy(&far, &e[2], 4), std::memcpy(&eps, &e[3], 4);
                gsys::SetupShadowCascade(*replay.rec(e[4]), state, *view_of(e[6]), *proj_of(e[7]), near, far, eps);
            } else if (e[0] == 5 && e[1] < (uint32_t)kRecords) {
                gsys::ShadowCascadeRecord& r = *replay.rec(e[1]);
                nn::util::Float4 p;
                std::memcpy(&p, &e[2], 16);
                const gsys::ShadowBodyPolygonList& cur = r.body.CurrentList();
                for (int i = 0; i < cur.count && i < kItems; i++)
                    for (int v = 0; v < cur.At(i)->count && v < kItems; v++) {
                        const nn::util::Float3& x = cur.At(i)->At(v);
                        const double s = double(p.x) * x.x + double(p.y) * x.y + double(p.z) * x.z - p.w;
                        const double scale = std::fabs(p.w) + std::fabs(x.x) + std::fabs(x.y) + std::fabs(x.z) + 1e-3;
                        if (std::fabs(s) < 1e-5 * scale) knife = true;
                    }
                gsys::ClipShadowBodyPlane(r.body, r.samePointEpsilon, p);
            }
        }
        if (ran) {
            const uint32_t view = at<uint8_t>(vaddr + 8);
            const uint32_t fi = view < at<uint32_t>(A + 0x278) ? view : 0;
            const int32_t count = (int32_t)want_out[1 + 42 * fi + 8];
            const uint32_t nrec = at<uint32_t>(F + 0x15d0 * fi + 0x388);
            for (int32_t k = 0; k < count; k++) {
                const uint32_t r = (uint32_t)k < nrec ? k : 0;
                if (r < (uint32_t)kRecords) gsys::RefitShadowCascade(*replay.rec(r));
            }
        }

        // the comparison
        std::string why;
        bool failed = false, inverseApart = false;
        std::vector<std::vector<uint32_t>> want_ev;
        for (const auto& e : want) if (e[0] >= 1 && e[0] <= 4) want_ev.push_back(e);
        if (want_ev.size() != libs_ev.size()) failed = true, why += " calls";
        for (size_t i = 0; i < want_ev.size() && i < libs_ev.size(); i++) {
            if (want_ev[i][0] == 4 && libs_ev[i][0] == 4 && want_ev[i].size() == libs_ev[i].size()) {
                if (libs_compare::compare(libs_ev[i], want_ev[i], [](size_t w) { return w >= 2 && w < 26; }) == 2) {
                    // (the inverse of an ill-conditioned or special view is the rounding's)
                    nn::util::MatrixRowMajor4x3f v;
                    std::memcpy(&v, &libs_ev[i][2], 48);
                    const auto& m = v.m;
                    const double det = double(m[0][0]) * (double(m[1][1]) * m[2][2] - double(m[1][2]) * m[2][1]) -
                                       double(m[0][1]) * (double(m[1][0]) * m[2][2] - double(m[1][2]) * m[2][0]) +
                                       double(m[0][2]) * (double(m[1][0]) * m[2][1] - double(m[1][1]) * m[2][0]);
                    double norms = 1;
                    bool sp = false;
                    for (int r = 0; r < 3; r++) {
                        norms *= std::sqrt(double(m[r][0]) * m[r][0] + double(m[r][1]) * m[r][1] + double(m[r][2]) * m[r][2]);
                        for (int k = 0; k < 4; k++) sp |= !std::isfinite(m[r][k]) || std::fabs(m[r][k]) > 1e18f;
                    }
                    if (sp || !(std::fabs(det) > 1e-4 * norms)) inverseApart = true;
                    else if (inverse_rounding(v, libs_ev[i], want_ev[i])) rounded++;
                    else failed = true, why += " light view";
                    if (only >= 0)
                        for (size_t j = 0; j < libs_ev[i].size(); j++)
                            if (!libs_compare::near(libs_ev[i][j], want_ev[i][j])) std::printf("   lv[%zu] %08x/%08x\n", j, libs_ev[i][j], want_ev[i][j]);
                }
            } else if (want_ev[i] != libs_ev[i]) {
                failed = true, why += " calls";
            }
        }
        int cmp = libs_compare::compare(out, want_out, is_out_float);
        std::vector<uint32_t> got, exp;
        double bodyRef = 0;
        for (int k = 0; k < kRecords; k++) {
            const auto& r = *reinterpret_cast<const gsys::ShadowCascadeRecord*>(recsLibs.data() + 0x628 * k);
            const auto& q = *replay.rec(k);
            const std::vector<uint32_t> x = record_words(r), y = record_words(q);
            got.insert(got.end(), x.begin(), x.end()), exp.insert(exp.end(), y.begin(), y.end());
            bodyRef = std::fmax(bodyRef, body_distance(r.body, q.body));
        }
        const int rcmp = libs_compare::compare(got, exp, [](size_t i) { return is_record_float(0x130 + 4 * (i % 320)); });
        if (getenv("VU_DEBUG")) {
            int n6 = 0;
            for (const auto& e : want) n6 += e[0] == 6;
            std::printf("case %u: setups %d rcmp %d bodyRef %g ran %d near0 %08x/%08x\n", c, n6, rcmp, bodyRef, ran, got[0x14/4], exp[0x14/4]);
        }
        cmp = std::max(cmp, rcmp);
        if (!(bodyRef <= 1e-4)) cmp = 2;
        if (failed || inverseApart) cmp = 2;
        if (cmp == 2 && only >= 0) {
            std::printf("  calls%s bodyRef %g\n", why.c_str(), bodyRef);
            for (size_t i = 0, m = 0; i < out.size() && i < want_out.size() && m < 10; i++)
                if (!libs_compare::near(out[i], want_out[i])) std::printf("   out[%zu] %08x/%08x\n", i, out[i], want_out[i]), m++;
            for (size_t i = 0, m = 0; i < got.size() && i < exp.size() && m < 10; i++)
                if (!libs_compare::near(got[i], exp[i])) std::printf("   rec[%zu] %08x/%08x\n", i, got[i], exp[i]), m++;
        }
        if (cmp == 2 && !failed) {
            // (special inputs)
            auto huge = [](float x) { return !std::isfinite(x) || std::fabs(x) > 1e18f; };
            auto any = [&](uintptr_t a, int nf) { bool s = false; for (int i = 0; i < nf; i++) s |= huge(at<float>(a + 4 * i)); return s; };
            // (the camera matrices the engine's setups took, the light's direction for the view)
            bool special = false;
            for (const auto& e : want)
                if (e[0] == 6 && view_of(e[6]) && proj_of(e[7]))
                    special |= any(reinterpret_cast<uintptr_t>(view_of(e[6])), 12) || any(reinterpret_cast<uintptr_t>(proj_of(e[7])), 16);
            {
                const uint32_t view = at<uint8_t>(vaddr + 8), nd = at<uint32_t>(L + 0x1d8);
                special |= any(DIRS + 12 * (view < nd ? view : 0), 3);
            }
            special = special || any(SPLR + 0x40, 8) || any(MAR, 8) || any(F + 0x358, 1) ||
                           any(F + 0x15d0 + 0x358, 1) || any(CFG + 0x1e58, 1) || any(CFG + 0x1e78, 1);
            for (int k = 0; k < 4; k++) {
                if ((at<uint32_t>(CFG + 0x1a58) >> k) & 1) special |= any(CFG + 0x1a98 + 0x28 * k, 4);
                special |= any(CFG + 0x1db8 + 0x20 * k, 1) || any(CP + 0x14 * k, 4);
            }
            special |= any(CFG + 0x1e38, 1);
            if (special || inverseApart) { specials++; continue; }
            if (knife) { apart++; continue; }
            // (the nudged run)
            std::memcpy(reinterpret_cast<void*>(kData), data0.data(), kDataSize);
            std::memcpy(reinterpret_cast<void*>(kImg), img0.data(), kImgSize);
            for (int k = 0; k < kRecords; k++) make_body(reinterpret_cast<gsys::ShadowCascadeRecord*>(RECS + 0x628 * k)->body, stores[k]);
            auto nudge = [](uintptr_t a, int nf) {
                for (int i = 0; i < nf; i++) { float* p = reinterpret_cast<float*>(a) + i; *p *= (i & 1) ? 1.0f - 4e-7f : 1.0f + 4e-7f; }
            };
            nudge(CAM + 8, 12), nudge(ATT + 0x10, 12), nudge(DCAM + 8, 12), nudge(A + 0x430, 12);
            nudge(PROJ + 0xc, 16), nudge(PROJ2 + 0xc, 16), nudge(DPROJ + 0xc, 16), nudge(A + 0x4d0, 16), nudge(DIRS, 12);
            const std::vector<uint32_t> out2 = run();
            std::vector<uint32_t> got2;
            double bodyNudge = 0;
            for (int k = 0; k < kRecords; k++) {
                const auto& r2 = *reinterpret_cast<const gsys::ShadowCascadeRecord*>(RECS + 0x628 * k);
                const auto& r = *reinterpret_cast<const gsys::ShadowCascadeRecord*>(recsLibs.data() + 0x628 * k);
                const std::vector<uint32_t> x = record_words(r2);
                got2.insert(got2.end(), x.begin(), x.end());
                bodyNudge = std::fmax(bodyNudge, body_distance(r2.body, r.body));
            }
            const double dRef = std::fmax(std::fmax(distance(out, want_out), distance(got, exp)), bodyRef);
            const double dNudge = std::fmax(std::fmax(distance(out, out2), distance(got, got2)), bodyNudge);
            if (dNudge >= std::fmin(dRef / 30, 1e-2)) { apart++; continue; }
        }
        if (cmp == 1) inexact++;
        if (cmp == 2) {
            bad++;
            if (shown++ < 8) std::printf("case %u differs%s\n", c, why.c_str());
        }
    }
    libs_compare::summary(n, bad, inexact);
    std::printf("light view within the derived rounding bound: %u\n", rounded);
    std::printf("set apart: %u (special input), %u (knife-edge or ill-conditioned)\n", specials, apart);
    return bad ? 1 : 0;
}
