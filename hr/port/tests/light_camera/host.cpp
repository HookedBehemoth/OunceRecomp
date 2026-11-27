// Runs hr/port/shadow/light_camera.cpp's light_local_shadow_box / light_local_shadow_camera on the cases emu.py wrote
// and compares them with the engine's results: every byte of the light, floats NaN-class equal (any NaN matches any
// NaN: the host's NaN payloads and default NaN sign are not the A64 ones), everything else bitwise.
// Build: g++ -std=c++20 -O2 -ffp-contract=off -fno-fast-math -Ihr hr/port/tests/light_camera/host.cpp
//        hr/port/shadow/light_camera.cpp -o <scratch>/lc_host; run: <scratch>/lc_host <cases.bin>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "port/shadow/light_camera.h"

using namespace hr::port::shadow;

namespace hr::port::shadow {
void call_light_camera_update(uint64_t, LocalShadowLight&) { std::abort(); }
void call_light_projection_update(uint64_t, LocalShadowLight&) { std::abort(); }
void call_light_projection_rotate(uint64_t, LocalShadowLight&) { std::abort(); }
// emu.py's stubs: near_z + 1, far_z + (-1)
float call_light_projection_near(uint64_t, const LocalShadowLight& l) { return l.projection.near_z + 1.0f; }
float call_light_projection_far(uint64_t, const LocalShadowLight& l) { return l.projection.far_z + -1.0f; }
}  // namespace hr::port::shadow

namespace {

constexpr size_t kSize = 0x900;
using Buf = std::vector<uint8_t>;

template <class T> void get(const Buf& b, size_t off, T& v) { std::memcpy(&v, b.data() + off, sizeof v); }
template <class T> void set(Buf& b, size_t off, const T& v) { std::memcpy(b.data() + off, &v, sizeof v); }

// the light's fields at their engine offsets (both directions)
template <bool kIn> void xfer(Buf& b, LocalShadowLight& l) {
    auto f = [&](size_t off, auto& v) {
        if constexpr (kIn) get(b, off, v);
        else set(b, off, v);
    };
    LightCamera& c = l.camera;
    LightProjection& p = l.projection;
    f(0x110, c.view); f(0x140, c.eye); f(0x14c, c.at); f(0x158, c.up); f(0x168, c.eye_d); f(0x180, c.at_d);
    f(0x1a0, p.dirty); f(0x1a1, p.unk_1a1); f(0x1a2, p.flags); f(0x1a3, p.depth_mode); f(0x1a4, p.matrix);
    f(0x1e4, p.rotated); f(0x224, p.rotation); f(0x228, p.rotate_scale); f(0x22c, p.rotate_offset);
    f(0x230, p.near_z); f(0x234, p.far_z); f(0x238, p.top); f(0x23c, p.bottom); f(0x240, p.left); f(0x244, p.right);
    f(0x248, l.shadow_matrix); f(0x288, l.camera_box_min); f(0x294, l.camera_box_max); f(0x2a0, l.min_depth);
    f(0x2a4, l.direction); f(0x5f8, l.flags); f(0x620, l.box_matrix); f(0x650, l.aabb_min); f(0x65c, l.aabb_max);
    f(0x668, l.box_min); f(0x674, l.box_max); f(0x680, l.box_world_min); f(0x68c, l.box_world_max);
    f(0x6c4, l.box_pad);
}

bool is_double(size_t off) { return off >= 0x168 && off < 0x198; }

// returns the number of differing words; `exact` counts words that differ only in NaN bits
int compare(const Buf& want, const Buf& got, int& nan_only, const char* what, int index) {
    int bad = 0;
    for (size_t off = 0; off < kSize;) {
        const size_t w = is_double(off) ? 8 : 4;
        if (std::memcmp(want.data() + off, got.data() + off, w) != 0) {
            bool nan = false;
            if (w == 8) {
                double a, b;
                get(want, off, a); get(got, off, b);
                nan = std::isnan(a) && std::isnan(b);
            } else {
                float a, b;
                get(want, off, a); get(got, off, b);
                nan = std::isnan(a) && std::isnan(b);
            }
            if (nan) {
                nan_only++;
            } else {
                if (bad < 4) {
                    uint64_t a = 0, b = 0;
                    std::memcpy(&a, want.data() + off, w); std::memcpy(&b, got.data() + off, w);
                    std::printf("%s %d: +0x%zx engine %0*llx port %0*llx\n", what, index, off, int(2 * w),
                                (unsigned long long)a, int(2 * w), (unsigned long long)b);
                }
                bad++;
            }
        }
        off += w;
    }
    return bad;
}

}  // namespace

int main(int, char** argv) {
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    uint32_t n[2];
    if (std::fread(n, 4, 2, f) != 2) return 2;
    int bad_cases[2] = {}, nan_only = 0, returned[2] = {};
    for (uint32_t i = 0; i < n[0]; i++) {
        Buf in(kSize), want(kSize);
        uint32_t res;
        if (std::fread(in.data(), 1, kSize, f) != kSize || std::fread(&res, 4, 1, f) != 1 ||
            std::fread(want.data(), 1, kSize, f) != kSize)
            return 2;
        LocalShadowLight l;
        xfer<true>(in, l);
        const bool r = light_local_shadow_box(l);
        Buf got = in;
        xfer<false>(got, l);
        returned[r]++;
        int bad = compare(want, got, nan_only, "box", int(i));
        if (r != (res != 0)) {
            std::printf("box %d: engine returned %u, port %d\n", int(i), res, r);
            bad++;
        }
        if (bad) bad_cases[0]++;
    }
    for (uint32_t i = 0; i < n[1]; i++) {
        Buf in(kSize), want(kSize);
        int32_t gmode;
        uint64_t near_fn, far_fn;
        uint32_t prev[12];
        if (std::fread(in.data(), 1, kSize, f) != kSize || std::fread(&gmode, 4, 1, f) != 1 ||
            std::fread(&near_fn, 8, 1, f) != 1 || std::fread(&far_fn, 8, 1, f) != 1 ||
            std::fread(prev, 4, 12, f) != 12 || std::fread(want.data(), 1, kSize, f) != kSize)
            return 2;
        LightCameraConstants k;
        k.look_at_update = 0x807339c0;
        k.ortho_update = 0x834a6000;
        k.rotate_default = 0x834a5a20;
        k.near_default = 0x8035f380;
        k.far_default = 0x8035e8f0;
        k.depth_mode = gmode;
        LocalShadowLight l;
        xfer<true>(in, l);
        float min_depth;
        get(in, 0x7b8, min_depth);
        l.min_depth = min_depth;                 // the caller's L+0x2a0 = L+0x7b8
        l.camera.update_function = k.look_at_update;
        l.projection.update_function = k.ortho_update;
        l.projection.rotate_function = k.rotate_default;
        l.projection.near_function = near_fn;
        l.projection.far_function = far_fn;
        Vec4 rows[3];
        std::memcpy(rows, prev, sizeof rows);
        light_local_shadow_camera(l, k, rows);
        Buf got = in;
        xfer<false>(got, l);
        if (compare(want, got, nan_only, "camera", int(i))) bad_cases[1]++;
    }
    std::printf("box: %u cases (%d true, %d false), %d differ; camera: %u cases, %d differ; NaN-bit-only words %d\n",
                n[0], returned[1], returned[0], bad_cases[0], n[1], bad_cases[1], nan_only);
    return bad_cases[0] || bad_cases[1];
}
