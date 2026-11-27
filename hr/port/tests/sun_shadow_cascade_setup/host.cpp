// Compares hr/port/shadow/sun_shadow_cascade_setup.cpp (with cascade_planes_build.cpp) with the engine's results from
// emu.py: every modelled record field bit for bit (NaN by class), no other record byte changed, and the hooks' calls
// in order with their arguments. Build (repository root):
//   g++ -std=c++20 -O2 -ffp-contract=off -Ihr hr/port/tests/sun_shadow_cascade_setup/host.cpp
//       hr/port/shadow/sun_shadow_cascade_setup.cpp hr/port/shadow/cascade_planes_build.cpp -o host
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "port/shadow/sun_shadow_cascade_setup.h"

using namespace hr::port::shadow;

namespace {
constexpr uint64_t kR = 0x100000, kState = kR + 0x800, kView = kR + 0x900, kProj = kR + 0xa00;
constexpr size_t kRecordSize = 0x628;

struct Case {
    float lv[12], lp[16], fv[12], fp[16], fd[2];
    bool has_fv, has_fd;
    const CascadeFitRecord* rec;
    const CascadeFitState* state;
    const float *view, *proj;
} c;
struct Call { uint32_t kind; uint64_t v[6]; };
std::vector<Call> calls;

uint32_t bits(float f) { uint32_t u; std::memcpy(&u, &f, 4); return u; }
struct Field { size_t off; const void* p; size_t n; };
std::vector<Field> fields(const CascadeFitRecord& r);
/// A host pointer into r as the engine address (by the field it starts; the record itself: R)
uint64_t raddr(const CascadeFitRecord& r, const void* p) {
    if (p == &r) return kR;
    for (auto& f : fields(r))
        if (p == f.p) return kR + f.off;
    return 0;
}
}  // namespace

namespace hr::port::shadow {
void cascade_light_basis(const CascadeFitState& state, float light_view[12], float light_proj[16],
                         const float camera_view[12]) {
    calls.push_back({0, {&state == c.state ? kState : 0, raddr(*c.rec, light_view), raddr(*c.rec, light_proj),
                         camera_view == c.view ? kView : 0, 0, 0}});
    std::memcpy(light_view, c.lv, 48); std::memcpy(light_proj, c.lp, 64);
}
uint64_t g680;
void cascade_light_basis_type2(const CascadeFitState& state, float light_view[12], float light_proj[16],
                               uint64_t g) {
    calls.push_back({1, {&state == c.state ? kState : 0, raddr(*c.rec, light_view), raddr(*c.rec, light_proj), g, 0, 0}});
    std::memcpy(light_view, c.lv, 48); std::memcpy(light_proj, c.lp, 64);
}
void sun_shadow_slice_body(CascadeFitRecord& record, const float camera_view[12], const float camera_proj[16],
                           float near_distance, float far_distance) {
    calls.push_back({2, {raddr(*c.rec, &record) + 0x80, camera_view == c.view ? kView : 0,
                         camera_proj == c.proj ? kProj : 0, bits(near_distance), bits(far_distance), 0}});
}
void sun_shadow_lispsm_fit(CascadeFitRecord& record, float* camera_view, uint32_t w2, const int32_t* x3, float s0,
                           float s1) {
    calls.push_back({3, {raddr(*c.rec, &record), raddr(record, camera_view), w2,
                         x3 == &kLispsmFitArg && *x3 == 1 ? 0x83f4990cu : 0, bits(s0), bits(s1)}});
    if (c.has_fv) { std::memcpy(record.camera_view, c.fv, 48); std::memcpy(record.camera_proj, c.fp, 64); }
    if (c.has_fd) { record.near_distance = c.fd[0]; record.far_distance = c.fd[1]; }
}
}  // namespace hr::port::shadow

namespace {
// The modelled fields: (engine offset, host pointer, size)
std::vector<Field> fields(const CascadeFitRecord& r) {
    return {{0x38, r.member_fn_38, 16}, {0x48, r.member_fn_48, 16}, {0x70, &r.matrix_calc_type, 4},
            {0x130, &r.same_point_epsilon, 4}, {0x138, r.corner_min, 12}, {0x144, &r.near_distance, 4},
            {0x148, r.corner_max, 12}, {0x154, &r.far_distance, 4}, {0x158, r.light_view, 48},
            {0x188, r.light_proj, 64}, {0x238, r.planes_view, 48}, {0x268, r.planes_proj, 64},
            {0x2e8, r.camera_view, 48}, {0x318, r.camera_proj, 64}, {0x358, r.boxes, 0x120},
            {0x490, &r.planes.plane_count, 4}, {0x494, r.planes.planes, 0x180}, {0x614, &r.fit_type, 1}};
}
CascadeFitRecord from_bytes(const uint8_t* b) {
    CascadeFitRecord r;
    for (auto& f : fields(r)) std::memcpy(const_cast<void*>(f.p), b + f.off, f.n);
    return r;
}
bool same_words(const uint8_t* a, const uint8_t* b, size_t n) {
    for (size_t i = 0; i + 4 <= n; i += 4) {
        float x, y; std::memcpy(&x, a + i, 4); std::memcpy(&y, b + i, 4);
        if (std::isnan(x) && std::isnan(y)) continue;
        if (std::memcmp(a + i, b + i, 4)) return false;
    }
    return n % 4 == 0 || std::memcmp(a + n - n % 4, b + n - n % 4, n % 4) == 0;
}
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    auto rd = [&](void* p, size_t sz) { if (std::fread(p, sz, 1, f) != 1) std::exit(2); };
    uint32_t n = 0, bad = 0, nfit = 0, nplain = 0;
    rd(&n, 4); rd(&hr::port::shadow::g680, 8);
    for (uint32_t k = 0; k < n; k++) {
        float view[12], proj[16], near, far, eps, pad;
        uint8_t fit_type, hv, hd;
        rd(view, 48); rd(proj, 64); rd(&near, 4); rd(&far, 4); rd(&eps, 4); rd(&pad, 4);
        rd(&fit_type, 1); rd(c.lv, 48); rd(c.lp, 64);
        rd(&hv, 1); rd(&hd, 1); rd(c.fv, 48); rd(c.fp, 64); rd(c.fd, 8);
        c.has_fv = hv; c.has_fd = hd;
        uint8_t before[kRecordSize], after[kRecordSize];
        rd(before, kRecordSize); rd(after, kRecordSize);
        uint32_t nl; rd(&nl, 4);
        std::vector<Call> want(nl);
        for (auto& e : want) { rd(&e.kind, 4); rd(e.v, 48); }

        CascadeFitRecord r = from_bytes(before);
        CascadeFitState state; state.fit_type = fit_type;
        c.rec = &r; c.state = &state; c.view = view; c.proj = proj;
        calls.clear();
        cascade_record_setup(r, state, view, proj, near, far, eps, hr::port::shadow::g680);
        (fit_type == 1 ? nfit : nplain)++;

        bool ok = calls.size() == want.size();
        for (size_t i = 0; ok && i < calls.size(); i++) {
            ok = calls[i].kind == want[i].kind;
            for (int j = 0; ok && j < 6; j++) {
                uint64_t w = want[i].v[j];
                if (want[i].kind == 3 && j == 2) w &= 0xffffffffu;
                if (want[i].kind == 3 && j >= 4) w &= 0xffffffffu;   // d0 / d1 = 0
                ok = calls[i].v[j] == w;
            }
        }
        const char* what = ok ? nullptr : "hook calls";
        for (auto& fl : fields(r))
            if (ok && !same_words(static_cast<const uint8_t*>(fl.p), after + fl.off, fl.n)) {
                ok = false; what = "field";
                if (bad < 10) std::printf("  field +0x%zx\n", fl.off);
            }
        // no record byte outside the modelled fields changes (the slice body hook writes nothing here)
        std::vector<bool> mask(kRecordSize);
        for (auto& fl : fields(r)) for (size_t i = 0; i < fl.n; i++) mask[fl.off + i] = true;
        for (size_t i = 0; ok && i < kRecordSize; i++)
            if (!mask[i] && before[i] != after[i]) { ok = false; what = "unmodelled byte"; }
        if (!ok && bad++ < 10) std::printf("case %u differs: %s (fit type %u)\n", k, what, fit_type);
    }
    std::printf("%u cases (%u with fit type 1), %u differ\n", n, nfit, bad);
    return bad != 0;
}
