// Runs hr/port/shadow/local_shadow_sources.cpp's light_local_shadow_sources / light_caster_bounds_add and
// hr/port/shadow/local_shadow_entry.cpp's local_shadow_frame_rect / local_shadow_end_viewport on the cases emu.py
// wrote and compares them with the engine's results: every byte of the light (floats NaN-class equal: the host's NaN
// payloads and default NaN sign are not the A64 ones; everything else bitwise), the rect words and the scissor
// arguments bitwise.
// Build: g++ -std=c++20 -O2 -ffp-contract=off -fno-fast-math -Ihr hr/port/tests/local_shadow_sources/host.cpp
//        hr/port/shadow/local_shadow_sources.cpp hr/port/shadow/local_shadow_entry.cpp -o <scratch>/lss_host
// Run: <scratch>/lss_host <cases.bin>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "port/shadow/local_shadow_entry.h"
#include "port/shadow/local_shadow_sources.h"
#include "port/shadow/sun_shadow_cascades.h"
#include "port/shadow/sun_shadow_pass.h"

using namespace hr::port::shadow;

// pass_local_shadow's hooks (not run here)
namespace hr::port::shadow {
void frustum_from_projection_aabb(const uint8_t*, float, float, float, float, float*, float*) { std::abort(); }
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

bool word_equal(const uint8_t* a, const uint8_t* b, int& nan_only) {
    if (std::memcmp(a, b, 4) == 0) return true;
    float x, y;
    std::memcpy(&x, a, 4);
    std::memcpy(&y, b, 4);
    if (std::isnan(x) && std::isnan(y)) {
        nan_only++;
        return true;
    }
    return false;
}

int compare(const Buf& want, const Buf& got, int& nan_only, const char* what, int index) {
    int bad = 0;
    for (size_t off = 0; off < want.size(); off += 4) {
        if (word_equal(want.data() + off, got.data() + off, nan_only)) continue;
        if (bad < 4)
            std::printf("%s %d: +0x%zx engine %08x port %08x\n", what, index, off, at<uint32_t>(want, off),
                        at<uint32_t>(got, off));
        bad++;
    }
    return bad;
}

}  // namespace

int main(int, char** argv) {
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    uint32_t n[4];
    if (std::fread(n, 4, 4, f) != 4) return 2;
    int bad[4] = {}, nan_only = 0;

    for (uint32_t i = 0; i < n[0]; i++) {
        Buf lin(kL), mb(kM), env(kEnv), want(kL);
        uint32_t cfg[3], focus[3], mat[12], s1arg;
        int32_t mode0;
        if (!read(f, lin) || !read(f, mb) || !read(f, env) || !read(f, cfg) || !read(f, focus) || !read(f, mat) ||
            !read(f, mode0) || !read(f, s1arg) || !read(f, want))
            return 2;
        // The box (B16) is light_camera.cpp's: take its words and the flag word from the engine's result
        Buf got = lin;
        std::memcpy(got.data() + 0x668, want.data() + 0x668, 0x18);
        std::memcpy(got.data() + 0x5f8, want.data() + 0x5f8, 4);
        LocalShadowLight l;
        get(got, 0x5f8, l.flags); get(got, 0x7e8, l.type);
        get(got, 0x650, l.aabb_min); get(got, 0x65c, l.aabb_max);
        get(got, 0x668, l.box_min); get(got, 0x674, l.box_max);
        get(got, 0x6a4, l.sphere_position);
        get(got, 0x2a0, l.min_depth); get(got, 0x2a4, l.direction);
        LocalShadowLightWords w;
        get(got, 0x5fc, w.actor_rotation); get(got, 0x698, w.direction_set);
        get(got, 0x7b8, w.length); get(got, 0x7bc, w.length_in_dungeon);
        get(got, 0x7c8, w.distance_fade); get(got, 0x7f8, w.intensity);
        get(got, 0x82c, w.distance_fade_start); get(got, 0x830, w.distance_fade_end);
        LocalShadowSourceFrame fr;
        fr.mode_at_start = mode0;
        get(mb, 0xc08, fr.mode);
        get(env, 0x198, fr.sun_direction); get(env, 0x178, fr.sun_intensity);
        get(mb, 0xc34, fr.unk_c34); get(mb, 0xbc8, fr.unk_bc8); get(mb, 0xac4, fr.unk_ac4);
        get(mb, 0xac8, fr.unk_ac8); get(mb, 0xae0, fr.unk_ae0); get(mb, 0xae1, fr.unk_ae1);
        get(mb, 0xae4, fr.unk_ae4); get(mb, 0xae8, fr.unk_ae8); get(mb, 0xaec, fr.unk_aec);
        get(mb, 0xaf0, fr.unk_af0);
        std::memcpy(&fr.npc_fade_start, &cfg[0], 4);
        std::memcpy(&fr.npc_fade_end, &cfg[1], 4);
        std::memcpy(&fr.z_dir_efficiency_in_dungeon, &cfg[2], 4);
        std::memcpy(fr.focus_position, focus, 12);
        std::memcpy(fr.camera_view, mat, 48);
        light_local_shadow_sources(l, w, fr);
        set(got, 0x2a0, l.min_depth); set(got, 0x2a4, l.direction);
        set(got, 0x7c8, w.distance_fade); set(got, 0x7f8, w.intensity);
        if (compare(want, got, nan_only, "sources", int(i))) bad[0]++;
    }

    for (uint32_t i = 0; i < n[1]; i++) {
        Buf lin(kL), want(kL);
        uint32_t box[6], sph[4];
        uint16_t count;
        if (!read(f, lin) || !read(f, box) || !read(f, sph) || !read(f, count) || !read(f, want)) return 2;
        LocalShadowLight l;
        get(lin, 0x650, l.aabb_min); get(lin, 0x65c, l.aabb_max);
        CasterModelBounds m;
        std::memcpy(m.sphere_center, sph, 12);
        std::memcpy(&m.sphere_radius, &sph[3], 4);
        m.shape_count = count;
        std::memcpy(m.aabb_min, box, 12);
        std::memcpy(m.aabb_max, box + 3, 12);
        light_caster_bounds_add(l, m);
        Buf got = lin;
        set(got, 0x650, l.aabb_min); set(got, 0x65c, l.aabb_max);
        if (compare(want, got, nan_only, "bounds", int(i))) bad[1]++;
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
    std::printf("sources: %u cases, %d differ; bounds: %u, %d differ; rect: %u, %d differ; end: %u, %d differ; "
                "NaN-bit-only words %d\n",
                n[0], bad[0], n[1], bad[1], n[2], bad[2], n[3], bad[3], nan_only);
    return bad[0] || bad[1] || bad[2] || bad[3];
}
