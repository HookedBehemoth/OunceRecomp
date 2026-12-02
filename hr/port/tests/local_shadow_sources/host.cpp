// Runs hr/port/shadow/local_shadow_entry.cpp's local_shadow_frame_rect / local_shadow_end_viewport on the rect and
// end cases emu.py wrote and compares the rect words and the scissor arguments with the engine's bitwise. (The sources
// and bounds cases are libs' gsys::LocalShadowLight::UpdateSources / AddCasterBounds: host_libs.cpp; read past here.)
// Build: g++ -std=c++20 -O2 -ffp-contract=off -fno-fast-math -Ihr hr/port/tests/local_shadow_sources/host.cpp
//        hr/port/shadow/local_shadow_entry.cpp -o <scratch>/lss_host
// Run: <scratch>/lss_host <cases.bin>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "port/shadow/local_shadow_entry.h"
#include "port/shadow/local_shadow_frame_types.h"
#include "port/shadow/sun_shadow_cascades.h"
#include "port/shadow/sun_shadow_pass.h"

using namespace hr::port::shadow;

// pass_local_shadow's hooks (not run here)
namespace hr::port::shadow {
void pass_list_view_take_e8(ViewElement*, uint64_t) { std::abort(); }
void local_shadow_mutex_lock(LocalShadowManager&) { std::abort(); }
void local_shadow_mutex_unlock(LocalShadowManager&) { std::abort(); }
void local_shadow_targets_setup(const LocalShadowEntryInputs&, LocalShadowTargetWords&) { std::abort(); }
void local_shadow_frame_buffer_setup(const LocalShadowEntryInputs&, const LocalShadowFrameRect&) { std::abort(); }
void nvn_command_buffer_set_scissor(uint64_t, int32_t, int32_t, uint32_t, uint32_t) { std::abort(); }
void nvn_command_buffer_set_viewport(uint64_t, int32_t, int32_t, uint32_t, uint32_t) { std::abort(); }
void nvn_command_buffer_set_depth_range(uint64_t, float, float) { std::abort(); }
void local_shadow_frame_buffer_label(PassHolder&) { std::abort(); }
void local_shadow_set_render_targets(PassHolder&) { std::abort(); }
bool local_shadow_vfx_pending() { std::abort(); }
void local_shadow_vfx_draw(const LocalShadowEntryInputs&, PassHolder&, const LocalShadowFrameRect&) { std::abort(); }
void local_shadow_frame_buffer_pop(PassHolder&) { std::abort(); }
void local_shadow_post_pass(LocalShadowManager&, PassHolder&, const LocalShadowEntryInputs&) { std::abort(); }
void local_shadow_targets_release() { std::abort(); }
void system_texture_table_write(ViewElement*, uint32_t) { std::abort(); }
void nvn_command_buffer_barrier(uint64_t, uint32_t) { std::abort(); }
void local_shadow_light(LocalShadowManager&, const LightListEntry&, PassHolder&, const LocalShadowMainCamera&,
                        const LocalShadowPassConstants&) {
    std::abort();
}
}  // namespace hr::port::shadow

namespace {

constexpr size_t kL = 0x900, kM = 0xd00, kEnv = 0x200;
using Buf = std::vector<uint8_t>;

template <class T> void get(const Buf& b, size_t off, T& v) { std::memcpy(&v, b.data() + off, sizeof v); }
template <class T> void set(Buf& b, size_t off, const T& v) { std::memcpy(b.data() + off, &v, sizeof v); }
template <class T> T at(const Buf& b, size_t off) { T v; get(b, off, v); return v; }

bool read(FILE* f, Buf& b) { return std::fread(b.data(), 1, b.size(), f) == b.size(); }
template <class T> bool read(FILE* f, T& v) { return std::fread(&v, sizeof v, 1, f) == 1; }

}  // namespace

int main(int, char** argv) {
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    uint32_t n[4];
    if (std::fread(n, 4, 4, f) != 4) return 2;
    int bad[4] = {};

    for (uint32_t i = 0; i < n[0]; i++) {
        Buf lin(kL), mb(kM), env(kEnv), want(kL);
        uint32_t cfg[3], focus[3], mat[12], s1arg;
        int32_t mode0;
        if (!read(f, lin) || !read(f, mb) || !read(f, env) || !read(f, cfg) || !read(f, focus) || !read(f, mat) ||
            !read(f, mode0) || !read(f, s1arg) || !read(f, want))
            return 2;
    }

    for (uint32_t i = 0; i < n[1]; i++) {
        Buf lin(kL), want(kL);
        uint32_t box[6], sph[4];
        uint16_t count;
        if (!read(f, lin) || !read(f, box) || !read(f, sph) || !read(f, count) || !read(f, want)) return 2;
    }

    for (uint32_t i = 0; i < n[2]; i++) {
        uint16_t w, h, kind;
        uint8_t mip;
        Buf want(0x18);
        if (!read(f, w) || !read(f, h) || !read(f, kind) || !read(f, mip) || !read(f, want)) return 2;
        LocalShadowTargetWords t;
        t.width = w; t.height = h; t.kind = kind; t.mip_shift = mip;
        const LocalShadowFrameRect r = local_shadow_frame_rect(t);
        Buf got(0x18);
        set(got, 0, r.virtual_width); set(got, 4, r.virtual_height); set(got, 8, r.viewport);
        if (std::memcmp(want.data(), got.data(), 0x18) != 0) {
            if (bad[2] < 4) std::printf("rect %u: w %u h %u kind %u mip %u differ\n", i, w, h, kind, mip);
            bad[2]++;
        }
    }

    for (uint32_t i = 0; i < n[3]; i++) {
        uint32_t words[6], res[4];
        int32_t rot;
        if (!read(f, words) || !read(f, rot) || !read(f, res)) return 2;
        LocalShadowFrameRect r;
        std::memcpy(&r.virtual_width, &words[0], 4);
        std::memcpy(&r.virtual_height, &words[1], 4);
        std::memcpy(r.viewport, &words[2], 16);
        const EndViewport vp = local_shadow_end_viewport(r, rot);
        const uint32_t got[4] = {uint32_t(vp.x), uint32_t(vp.y), vp.w, vp.h};
        if (std::memcmp(got, res, 16) != 0) {
            if (bad[3] < 4)
                std::printf("end %u: rot %d engine %08x %08x %08x %08x port %08x %08x %08x %08x\n", i, rot, res[0],
                            res[1], res[2], res[3], got[0], got[1], got[2], got[3]);
            bad[3]++;
        }
    }
    std::printf("rect: %u cases, %d differ; end: %u cases, %d differ\n", n[2], bad[2], n[3], bad[3]);
    return bad[2] || bad[3];
}
