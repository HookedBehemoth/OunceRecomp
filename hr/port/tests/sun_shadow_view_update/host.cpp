// Compares hr/port/shadow/sun_shadow_view_update.cpp (with f_80730cc0 / f_83566020 and the ported callees
// sun_shadow_cascade_ranges, sun_shadow_record_refit, light_view_look_at) with the engine's results from emu.py: every
// hook call in order with its arguments (bitwise), and the outputs: A+0x364, both sun shadows' class functions,
// cascade count, LiSPSM offsets, +0x4a8, +0x1528 and fit state, the split array with 0x40 bytes either side, and the
// light direction receiver's two records. The case's bytes are mapped at the engine's addresses, so the guest pointers
// in them are host pointers. No masks.
// Build and run: hr/port/tests/run.sh sun_shadow_view_update [seed]
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "port/shadow/sun_shadow_lispsm_fit.h"
#include "port/shadow/sun_shadow_view_update.h"

using namespace hr::port::shadow;

namespace {

constexpr uintptr_t kData = 0x10000000, kDataSize = 0x20000, kImg = 0x84ea1000, kImgSize = 0x1000;
constexpr uintptr_t A = 0x10000000, CFG = 0x10002000, P = 0x10004000, PREC = 0x10005000, L = 0x10009000;
constexpr uintptr_t SPLR = 0x1000b000, F = 0x1000e000, CAM = 0x10013000, ATT = 0x10013200, DCAM = 0x84ea1c80;
constexpr uintptr_t DPROJ = 0x84ea1bd0;

FILE* fin;
void rd(void* p, size_t n) {
    if (std::fread(p, n, 1, fin) != 1) { std::puts("short read"); std::exit(2); }
}
uint32_t rd32() { uint32_t v; rd(&v, 4); return v; }
template <class T> T at(uintptr_t a) { T v; std::memcpy(&v, reinterpret_cast<const void*>(a), sizeof v); return v; }
uint32_t bits(float f) { uint32_t v; std::memcpy(&v, &f, 4); return v; }

std::vector<std::vector<uint32_t>> g_ev;
DepthShadowConfig g_cfg;
SunShadowView g_f[2];
CascadeFitState g_fit[2];
CascadeFitRecord g_rec[4];
LightDirReceiver g_recv;
ShadowLight g_light;
SunShadowModuleView g_a;

uint32_t f_index(const void* t, uintptr_t off) {
    const uintptr_t d = reinterpret_cast<uintptr_t>(t) - F - off;
    if (d % 0x15d0) return 0xff;
    return static_cast<uint32_t>(d / 0x15d0);
}
uint32_t rec_index(const void* p) {
    for (uint32_t k = 0; k < 4; k++)
        if (p == &g_rec[k] || p == &g_rec[k].body) return k;
    return 0xff;
}

}  // namespace

namespace hr::port::shadow {
const float* view_update_projection(const void* o) {
    return reinterpret_cast<const float*>(static_cast<const uint8_t*>(o) + 0xc);
}
void view_update_target_sync(void* t, int32_t n) { g_ev.push_back({1, f_index(t, 0x398), (uint32_t)n}); }
void view_update_target_alloc(void* t, const void* x1, int32_t n, uint32_t x3) {
    g_ev.push_back({2, f_index(t, 0x398), (uint32_t)reinterpret_cast<uintptr_t>(x1), (uint32_t)n, x3});
}
ShadowLight* view_update_light(void* src) {
    g_ev.push_back({3});
    return src == reinterpret_cast<void*>(at<uint64_t>(A + 0x358)) ? &g_light : nullptr;
}
void view_update_light_view(ShadowLight* l, LightViewArgs* args, uint32_t view) {
    std::vector<uint32_t> e{4, view};
    uint32_t w[40];
    std::memcpy(w, args, sizeof w);
    e.insert(e.end(), w, w + 40);
    if (l != &g_light) e[0] = 0xdead;
    g_ev.push_back(e);
}
void shadow_body_clip(ShadowBody* body, const float plane[4]) {
    g_ev.push_back({5, rec_index(body), bits(plane[0]), bits(plane[1]), bits(plane[2]), bits(plane[3])});
}
void sun_shadow_cascade_setup(float near_distance, float far_distance, float epsilon, CascadeFitRecord* record,
                              void* fit_state, const void* a1, const void* a2) {
    uint32_t fs = 0xff;
    for (uint32_t k = 0; k < 2; k++)
        if (fit_state == g_f[k].fit_state) fs = k;
    const uintptr_t v = reinterpret_cast<uintptr_t>(a1), p = reinterpret_cast<uintptr_t>(a2);
    const uint32_t vid = v == CAM + 8 ? 0 : v == ATT + 0x10 ? 1 : v == DCAM + 8 ? 2
                       : a1 == g_a.override_camera ? 3 : 0xff;
    const uint32_t pid = p == 0x10013100 + 0xc ? 0 : p == 0x10013400 + 0xc ? 1 : p == DPROJ + 0xc ? 2
                       : a2 == g_a.override_projection ? 3 : 0xff;
    g_ev.push_back({6, bits(near_distance), bits(far_distance), bits(epsilon), rec_index(record), fs, vid, pid});
}
uint32_t graphics_depth_mode() { return 0; }
}  // namespace hr::port::shadow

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
    uint32_t bad = 0, shown = 0;
    for (uint32_t c = 0; c < n; c++) {
        std::memset(reinterpret_cast<void*>(kData), 0, kDataSize);
        std::memset(reinterpret_cast<void*>(kImg), 0, kImgSize);
        const uint32_t nb = rd32();
        for (uint32_t b = 0; b < nb; b++) {
            const uint32_t addr = rd32(), len = rd32();
            rd(reinterpret_cast<void*>(static_cast<uintptr_t>(addr)), len);
        }
        const uintptr_t v = rd32();
        std::vector<std::vector<uint32_t>> want(rd32());
        for (auto& e : want) { e.resize(rd32()); rd(e.data(), 4 * e.size()); }
        std::vector<uint32_t> want_out(rd32());
        rd(want_out.data(), 4 * want_out.size());

        // the models
        g_cfg = {};
        g_cfg.unk_4e0 = at<uint8_t>(CFG + 0x4e0), g_cfg.unk_600 = at<uint8_t>(CFG + 0x600);
        g_cfg.create_depth_shadow = at<uint8_t>(CFG + 0xa40), g_cfg.unk_19f8 = at<uint8_t>(CFG + 0x19f8);
        g_cfg.clip_plane_mask = at<uint32_t>(CFG + 0x1a58);
        for (int k = 0; k < 4; k++) {
            std::memcpy(g_cfg.clip_planes[k].normal, reinterpret_cast<void*>(CFG + 0x1a98 + 0x28 * k), 12);
            g_cfg.clip_planes[k].d = at<float>(CFG + 0x1a98 + 0x28 * k + 12);
            g_cfg.cascade_near[k] = at<float>(CFG + 0x1db8 + 0x20 * k);
        }
        g_cfg.unk_1b98 = at<uint8_t>(CFG + 0x1b98);
        g_cfg.cascade_far = at<float>(CFG + 0x1e38);
        g_cfg.lispsm_near_scale = at<float>(CFG + 0x1e58), g_cfg.lispsm_far_scale = at<float>(CFG + 0x1e78);
        for (int k = 0; k < 4; k++) {
            g_rec[k] = {};
            g_rec[k].fit_type = at<uint8_t>(0x1000c000 + 0x628 * k + 0x614);
        }
        for (int k = 0; k < 2; k++) {
            const uintptr_t b = F + 0x15d0 * k;
            SunShadowView& f = g_f[k];
            f = {};
            f.box_test_fn = at<uint64_t>(b + 0x1c0), f.box_test_adj = at<int64_t>(b + 0x1c8);
            f.sphere_test_fn = at<uint64_t>(b + 0x1d0), f.sphere_test_adj = at<int64_t>(b + 0x1d8);
            f.cascade_count = at<int32_t>(b + 0x250), f.unk_270 = at<uint32_t>(b + 0x270);
            f.bounding_calc_type = static_cast<BoundingCalcType>(at<int32_t>(b + 0x2b0));
            f.lispsm_near_offset = at<float>(b + 0x2d0), f.lispsm_far_offset = at<float>(b + 0x2f0);
            f.cascade_near = reinterpret_cast<float*>(at<uint64_t>(b + 0x330));
            f.same_point_epsilon = at<float>(b + 0x358);
            f.near_far_margin = reinterpret_cast<float*>(at<uint64_t>(b + 0x378));
            f.record_count = at<uint32_t>(b + 0x388), f.records = g_rec;
            f.target = reinterpret_cast<void*>(b + 0x398);
            f.unk_4a8 = at<uint8_t>(b + 0x4a8), f.unk_1528 = at<uint8_t>(b + 0x1528);
            std::memcpy(g_fit[k].view, reinterpret_cast<void*>(b + 0x152c), 48);
            std::memcpy(g_fit[k].proj, reinterpret_cast<void*>(b + 0x152c + 0x30), 64);
            g_fit[k].fit_type = at<uint8_t>(b + 0x152c + 0x70);
            f.fit_state = &g_fit[k];
        }
        g_recv.record_count = at<uint32_t>(P + 0x1c0);
        g_recv.records = reinterpret_cast<LightDirRecord*>(at<uint64_t>(P + 0x1c8));
        g_recv.flags = at<uint8_t>(P + 0x248);
        g_light.direction_count = at<uint32_t>(L + 0x1d8);
        g_light.directions = reinterpret_cast<const float(*)[3]>(at<uint64_t>(L + 0x1e0));
        g_a = {};
        g_a.config = &g_cfg;
        g_a.light_dir_receiver = at<uint64_t>(A + 0x228) ? &g_recv : nullptr;
        g_a.flags = at<uint16_t>(A + 0x234);
        g_a.shadow_count = at<uint32_t>(A + 0x278), g_a.shadows = g_f;
        g_a.light_source = reinterpret_cast<void*>(at<uint64_t>(A + 0x358));
        g_a.view_enable = at<uint32_t>(A + 0x360), g_a.view_mask = at<uint32_t>(A + 0x364);
        g_a.override_on = at<uint8_t>(A + 0x370);
        g_a.override_shadow = at<int8_t>(A + 0x371), g_a.override_view = at<int8_t>(A + 0x372);
        g_a.override_a = reinterpret_cast<const void*>(at<uint64_t>(A + 0x378));
        g_a.override_b = reinterpret_cast<const void*>(at<uint64_t>(A + 0x380));
        std::memcpy(g_a.override_camera, reinterpret_cast<void*>(A + 0x430), 48);
        std::memcpy(g_a.override_projection, reinterpret_cast<void*>(A + 0x4d0), 64);
        g_a.clip_plane_count = at<int32_t>(A + 0xef8);
        g_a.clip_planes = reinterpret_cast<const ShadowClipPlaneEntry*>(at<uint64_t>(A + 0xf00));
        SunShadowViewElement ve;
        ve.index = at<uint8_t>(v + 8);
        ve.holder = reinterpret_cast<const FocusOwner*>(at<uint64_t>(v + 0x5f0));

        g_ev.clear();
        sun_shadow_view_update(g_a, ve, reinterpret_cast<const FocusMatrixObject*>(DCAM),
                               reinterpret_cast<const void*>(DPROJ));

        std::vector<uint32_t> out{g_a.view_mask};
        for (int k = 0; k < 2; k++) {
            const SunShadowView& f = g_f[k];
            uint64_t q[4] = {f.box_test_fn, (uint64_t)f.box_test_adj, f.sphere_test_fn, (uint64_t)f.sphere_test_adj};
            uint32_t w[8];
            std::memcpy(w, q, 32);
            out.insert(out.end(), w, w + 8);
            out.insert(out.end(), {(uint32_t)f.cascade_count, bits(f.lispsm_near_offset), bits(f.lispsm_far_offset),
                                   f.unk_4a8, f.unk_1528});
            for (float x : g_fit[k].view) out.push_back(bits(x));
            for (float x : g_fit[k].proj) out.push_back(bits(x));
            out.push_back(g_fit[k].fit_type);
        }
        for (int i = 0; i < 64; i++) out.push_back(at<uint32_t>(SPLR + 4 * i));
        for (int k = 0; k < 2; k++)
            for (int i = 0; i < 4; i++) out.push_back(at<uint32_t>(PREC + 0x14d0 * k + 0xfc4 + 4 * i));

        const bool ev_bad = g_ev != want, out_bad = out != want_out;
        if (ev_bad || out_bad) {
            bad++;
            if (shown++ < 8) {
                std::printf("case %u:%s%s\n", c, ev_bad ? " events" : "", out_bad ? " outputs" : "");
                if (ev_bad) {
                    std::printf("  events port %zu engine %zu\n", g_ev.size(), want.size());
                    for (size_t i = 0; i < g_ev.size() || i < want.size(); i++) {
                        if (i < g_ev.size() && i < want.size() && g_ev[i] == want[i]) continue;
                        std::printf("  #%zu port:", i);
                        if (i < g_ev.size()) for (uint32_t x : g_ev[i]) std::printf(" %x", x);
                        std::printf("\n  #%zu engine:", i);
                        if (i < want.size()) for (uint32_t x : want[i]) std::printf(" %x", x);
                        std::printf("\n");
                        break;
                    }
                }
                if (out_bad)
                    for (size_t i = 0; i < out.size() && i < want_out.size(); i++)
                        if (out[i] != want_out[i]) std::printf("  out[%zu] port %08x engine %08x\n", i, out[i], want_out[i]);
            }
        }
    }
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
