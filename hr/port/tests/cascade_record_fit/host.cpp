// Compares hr/port/shadow/cascade_record_fit.cpp (f_80732900 with f_807329e0, f_83566090 and the body clips, and
// math/mtx34_inverse.cpp) with the engine's results from emu.py: every hook call in order with its arguments (bitwise)
// and the four records' texture matrices, boxes and union boxes. The case's bytes are mapped at the engine's
// addresses; the records are models filled from them. No masks.
// Build and run: hr/port/tests/run.sh cascade_record_fit [seed]
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "port/shadow/cascade_record_fit.h"
#include "port/shadow/sun_shadow_cascade_setup.h"
#include "port/shadow/sun_shadow_lispsm_fit.h"
#include "port/shadow/sun_shadow_slice_body.h"
#include "port/shadow/sun_shadow_view_update.h"

using namespace hr::port::shadow;

namespace {

constexpr uintptr_t kData = 0x10000000, kDataSize = 0x10000;
constexpr uintptr_t F = 0x10000000, RECS = 0x10001000, MODE = 0x10003000, BIASD = 0x10003100;

FILE* fin;
void rd(void* p, size_t n) {
    if (std::fread(p, n, 1, fin) != 1) { std::puts("short read"); std::exit(2); }
}
uint32_t rd32() { uint32_t v; rd(&v, 4); return v; }
template <class T> T at(uintptr_t a) { T v; std::memcpy(&v, reinterpret_cast<const void*>(a), sizeof v); return v; }
uint32_t bits(float f) { uint32_t v; std::memcpy(&v, &f, 4); return v; }

std::vector<std::vector<uint32_t>> g_ev;
CascadeFitRecord g_rec[4];

uint32_t rec_index(const void* p) {
    for (uint32_t k = 0; k < 4; k++)
        if (p == &g_rec[k] || p == &g_rec[k].body) return k;
    return 0xff;
}

}  // namespace

namespace hr::port::shadow {
void record_box_fn(CascadeFitRecord& r, float out[6], const float box[6]) {
    const uint32_t k = rec_index(&r);
    const uint32_t i = static_cast<uint32_t>((box - &r.boxes[0][0]) / 6);
    std::vector<uint32_t> e{3, 0x628 * k + static_cast<uint32_t>(r.box_fn[1] >> 1), 0x628 * k + 0x358 + 0x18 * i};
    for (int j = 0; j < 6; j++) e.push_back(bits(box[j]));
    if (r.box_fn[0] != 0x10004000) e[0] = 0xdead;
    g_ev.push_back(e);
    std::memmove(out, box, 24);
}
const float* shadow_tex_bias_default() { return reinterpret_cast<const float*>(BIASD); }
void shadow_body_clip(ShadowBody* body, const float plane[4]) {
    g_ev.push_back({5, 0x628 * rec_index(body) + 0x80, bits(plane[0]), bits(plane[1]), bits(plane[2]), bits(plane[3])});
}
void shadow_body_box_faces(ShadowBody& body) { g_ev.push_back({6, 0x628 * rec_index(&body) + 0x80}); }
void sun_shadow_lispsm_fit(CascadeFitRecord& r, float* camera_view, uint32_t w2, const int32_t* x3, float s0,
                           float s1) {
    g_ev.push_back({7, 0x628 * rec_index(&r), camera_view == r.camera_view ? 0x2e8u : 0xdeadu, w2, (uint32_t)x3[0],
                    (uint32_t)x3[1], bits(s0), bits(s1)});
}
uint32_t graphics_depth_mode() { return at<uint32_t>(MODE); }
}  // namespace hr::port::shadow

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
        std::vector<std::vector<uint32_t>> want(rd32());
        for (auto& e : want) { e.resize(rd32()); rd(e.data(), 4 * e.size()); }
        std::vector<uint32_t> want_out(rd32());
        rd(want_out.data(), 4 * want_out.size());

        for (int k = 0; k < 4; k++) {
            const uintptr_t b = RECS + 0x628 * k;
            CascadeFitRecord& r = g_rec[k];
            r = {};
            r.box_fn[0] = at<uint64_t>(b + 0x48), r.box_fn[1] = at<uint64_t>(b + 0x50);
            r.matrix_calc_type = at<int32_t>(b + 0x70);
            std::memcpy(&r.body, reinterpret_cast<void*>(b + 0x80), sizeof r.body);
            std::memcpy(r.light_view, reinterpret_cast<void*>(b + 0x158), 48);
            std::memcpy(r.light_proj, reinterpret_cast<void*>(b + 0x188), 64);
            std::memcpy(r.planes_proj, reinterpret_cast<void*>(b + 0x268), 64);
            std::memcpy(r.tex_matrix, reinterpret_cast<void*>(b + 0x2a8), 64);
            std::memcpy(r.camera_view, reinterpret_cast<void*>(b + 0x2e8), 48);
            std::memcpy(r.boxes, reinterpret_cast<void*>(b + 0x358), sizeof r.boxes);
            std::memcpy(r.union_box, reinterpret_cast<void*>(b + 0x478), 24);
            r.fit_type = at<uint8_t>(b + 0x614);
        }
        SunShadowView f;
        f.cascade_count = at<int32_t>(F + 0x250);
        f.lispsm_near_offset = at<float>(F + 0x2d0), f.lispsm_far_offset = at<float>(F + 0x2f0);
        f.unk_310 = at<int32_t>(F + 0x310), f.unk_408 = at<int32_t>(F + 0x408), f.unk_428 = at<int32_t>(F + 0x428);
        f.record_count = at<uint32_t>(F + 0x388), f.records = g_rec;

        g_ev.clear();
        cascade_records_fit(f);

        std::vector<uint32_t> out;
        for (auto& r : g_rec) {
            for (float x : r.tex_matrix) out.push_back(bits(x));
            for (auto& bx : r.boxes)
                for (float x : bx) out.push_back(bits(x));
            for (float x : r.union_box) out.push_back(bits(x));
        }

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
                    for (size_t i = 0, shown_out = 0; i < out.size() && i < want_out.size() && shown_out < 8; i++)
                        if (out[i] != want_out[i])
                            std::printf("  out[%zu] port %08x engine %08x\n", i, out[i], want_out[i]), shown_out++;
            }
        }
    }
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
