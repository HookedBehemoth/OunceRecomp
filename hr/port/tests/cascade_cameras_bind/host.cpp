// Compares hr/port/shadow/cascade_cameras_bind.cpp (view_slots_shadow_bind's cascade part and f_80359c80) with the
// engine's results from emu.py: every hook call in order with its arguments (bitwise), all camera slots' sources, all
// projection slots' matrices and flags, and a direct f_80359c80 call's projection. The case's bytes are mapped at the
// engine's addresses (the camera and projection slots are used in place); the module, sun shadows and records are
// models filled from them. No masks.
// Build and run: hr/port/tests/run.sh cascade_cameras_bind [seed]
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "port/shadow/cascade_cameras_bind.h"
#include "port/shadow/cascade_record_fit.h"

using namespace hr::port::shadow;
namespace view = hr::port::view;

namespace {

constexpr uintptr_t kData = 0x10000000, kDataSize = 0x20000;
constexpr uintptr_t A = 0x10000000, CFG = 0x10001000, F = 0x10003000, RECS = 0x10006000, CAMS = 0x10008000;
constexpr uintptr_t PROJS = 0x1000e000, PIPE = 0x1001b000, P2 = 0x1001b400, M2 = 0x1001b500;
constexpr uint32_t kCams = 200;
constexpr uintptr_t kUnk470 = 0x83f0e464;

FILE* fin;
void rd(void* p, size_t n) {
    if (std::fread(p, n, 1, fin) != 1) { std::puts("short read"); std::exit(2); }
}
uint32_t rd32() { uint32_t v; rd(&v, 4); return v; }
template <class T> T at(uintptr_t a) { T v; std::memcpy(&v, reinterpret_cast<const void*>(a), sizeof v); return v; }

std::vector<std::vector<uint32_t>> g_ev;
DepthShadowConfig g_cfg;
SunShadowView g_f[2];
CascadeFitRecord g_rec[4];
SunShadowModuleView g_a;
view::CameraViewArray g_views;

uint32_t off(const void* p) { return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(p) - kData); }

}  // namespace

namespace hr::port::shadow {
void cascade_records_fit(SunShadowView& f) {
    uint32_t k = 0xff;
    for (uint32_t i = 0; i < 2; i++)
        if (&f == &g_f[i]) k = i;
    g_ev.push_back({1, k * 0x15d0});
}
void cascade_camera_update(ShadowCascadeCamera* c, view::Mtx34* v) {
    g_ev.push_back({2, off(c), static_cast<uint32_t>(reinterpret_cast<uintptr_t>(v) - reinterpret_cast<uintptr_t>(c))});
}
}  // namespace hr::port::shadow
namespace hr::port::view {
void view_camera_set(CameraViewArray& pipe, uint32_t index, const Mtx34* v, const void* projection,
                     const Mtx34* frustum_camera, const uint64_t* unk_470_source) {
    g_ev.push_back({3, &pipe == &g_views ? 0u : 0xdeadu, index, off(v), off(projection), off(frustum_camera),
                    static_cast<uint32_t>(reinterpret_cast<uintptr_t>(unk_470_source))});
}
}  // namespace hr::port::view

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
    uint32_t bad = 0, shown = 0;
    for (uint32_t c = 0; c < n; c++) {
        std::memset(reinterpret_cast<void*>(kData), 0, kDataSize);
        const uint32_t nb = rd32();
        for (uint32_t b = 0; b < nb; b++) {
            const uint32_t addr = rd32(), len = rd32();
            rd(reinterpret_cast<void*>(static_cast<uintptr_t>(addr)), len);
        }
        const int32_t rot = static_cast<int32_t>(rd32());
        std::vector<std::vector<uint32_t>> want(rd32());
        for (auto& e : want) { e.resize(rd32()); rd(e.data(), 4 * e.size()); }
        std::vector<uint32_t> want_out(rd32());
        rd(want_out.data(), 4 * want_out.size());

        g_cfg = {};
        g_cfg.unk_4e0 = at<uint8_t>(CFG + 0x4e0), g_cfg.create_depth_shadow = at<uint8_t>(CFG + 0xa40);
        g_cfg.unk_19f8 = at<uint8_t>(CFG + 0x19f8);
        for (int k = 0; k < 4; k++) {
            const uintptr_t b = RECS + 0x628 * k;
            g_rec[k] = {};
            std::memcpy(g_rec[k].planes_view, reinterpret_cast<void*>(b + 0x238), 48);
            std::memcpy(g_rec[k].planes_proj, reinterpret_cast<void*>(b + 0x268), 64);
        }
        for (int k = 0; k < 2; k++) {
            const uintptr_t b = F + 0x15d0 * k;
            g_f[k] = {};
            g_f[k].cascade_count = at<int32_t>(b + 0x250);
            g_f[k].record_count = at<uint32_t>(b + 0x388), g_f[k].records = g_rec;
        }
        g_a = {};
        g_a.config = &g_cfg;
        g_a.shadow_count = at<uint32_t>(A + 0x278), g_a.shadows = g_f;
        g_a.camera_stride = at<int32_t>(A + 0x288), g_a.camera_count = at<uint32_t>(A + 0x28c);
        g_a.cameras = reinterpret_cast<ShadowCascadeCamera*>(at<uint64_t>(A + 0x290));
        g_a.projection_stride = at<int32_t>(A + 0x298), g_a.projection_count = at<uint32_t>(A + 0x29c);
        g_a.projections = reinterpret_cast<ShadowCascadeProjection*>(at<uint64_t>(A + 0x2a0));
        g_a.view_enable = at<uint32_t>(A + 0x360);

        g_ev.clear();
        sun_shadow_cascade_cameras_bind(g_a, at<uint8_t>(PIPE + 8), g_views, reinterpret_cast<const uint64_t*>(kUnk470));
        float m2[16];
        std::memcpy(m2, reinterpret_cast<void*>(M2), 64);
        direct_projection_set(*reinterpret_cast<ShadowCascadeProjection*>(P2), m2, rot);

        std::vector<uint32_t> out;
        for (uint32_t i = 0; i < kCams; i++)
            for (int j = 0; j < 12; j++) out.push_back(at<uint32_t>(CAMS + 0x68 * i + 0x38 + 4 * j));
        auto proj = [&](uintptr_t b) {
            for (int j = 0; j < 16; j++) out.push_back(at<uint32_t>(b + 0x98 + 4 * j));
            out.push_back(at<uint8_t>(b + 8)), out.push_back(at<uint8_t>(b + 0xf0));
        };
        for (uint32_t i = 0; i < kCams; i++) proj(PROJS + 0xf8 * i);
        proj(P2);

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
                    for (size_t i = 0, k = 0; i < out.size() && i < want_out.size() && k < 8; i++)
                        if (out[i] != want_out[i]) std::printf("  out[%zu] port %08x engine %08x\n", i, out[i], want_out[i]), k++;
            }
        }
    }
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
