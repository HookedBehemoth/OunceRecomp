// The port side of the cascade_target test: the view size and bounds T+0x6f0..+0x707 that pass_sun_shadow_cascade
// writes (run with stub hooks, the slice handed in through T+0x752 = 1 and the cascade) and cascade_scissor_rect,
// against emu.py's engine results, bitwise.
// Build (repository root): g++ -std=c++20 -O2 -ffp-contract=off -Ihr hr/port/tests/cascade_target/host.cpp
//   hr/port/shadow/sun_shadow_cascade_target.cpp -o /tmp/cst && /tmp/cst <cases.bin>
#include <cstdio>
#include <cstring>

#include "port/shadow/sun_shadow_cascade_target.h"

using namespace hr::port::shadow;

namespace hr::port::shadow {
uint64_t shadow_viewport_vtable_base() { return 0; }
int32_t shadow_device_rotation() { return 0; }
uint64_t shadow_target_address(ShadowTarget*, uint64_t) { return 0; }
int32_t shadow_target_needed_layers(ShadowTarget*) { return 0; }
void shadow_target_release(ShadowTarget*) {}
void shadow_dta_free(void*) {}
void shadow_draw_viewport_scissor(const ShadowViewport&, PassHolder*, ShadowTarget*) {}
void shadow_draw_scissor(const ShadowViewport&, PassHolder*, ShadowTarget*) {}
void shadow_pass_rt_setup(ShadowTarget*, PassHolder*, const ShadowViewport&, uint32_t, uint32_t,
                          const ShadowClearValues&) {}
void pass_sun_shadow_alloc(ShadowTarget*, PassHolder*, int32_t, uint32_t) {}
}  // namespace hr::port::shadow

static float bf(uint32_t u) { float f; std::memcpy(&f, &u, 4); return f; }
static uint32_t fb(float f) { uint32_t u; std::memcpy(&u, &f, 4); return u; }

int main(int argc, char** argv) {
    FILE* f = std::fopen(argv[1], "rb");
    uint32_t n = 0;
    if (!f || std::fread(&n, 4, 1, f) != 1) return 2;
    uint64_t bad_view = 0, bad_rect = 0;
    for (uint32_t i = 0; i < n; i++) {
        struct { uint32_t slice; int32_t w, h; uint32_t view[6]; uint32_t s9, s8, m, rec[4]; uint32_t rect[4]; } c;
        if (std::fread(&c, sizeof c, 1, f) != 1) return 2;
        ShadowTarget t;
        t.width = c.w; t.height = c.h;
        t.flags_750 = 4; t.layers_per_slice = 1;                         // slice = the cascade (w8 & 0xff after)
        pass_sun_shadow_cascade(&t, nullptr, int32_t(c.slice), nullptr, nullptr, 1);
        const uint32_t view[6] = {fb(t.view_width), fb(t.view_height), fb(t.view_min_x), fb(t.view_min_y),
                                  fb(t.view_max_x), fb(t.view_max_y)};
        if (std::memcmp(view, c.view, sizeof view) != 0 && bad_view++ < 5)
            std::printf("view case %u: slice %u size %d %d\n", i, c.slice, c.w, c.h);
        const float off[2] = {bf(c.rec[0]), bf(c.rec[1])}, scale[2] = {bf(c.rec[2]), bf(c.rec[3])};
        const ScissorRect r = cascade_scissor_rect(bf(c.s9), bf(c.s8), bf(c.m), off, scale);
        const uint32_t rect[4] = {fb(r.x0), fb(r.y0), fb(r.x1), fb(r.y1)};
        if (std::memcmp(rect, c.rect, sizeof rect) != 0 && bad_rect++ < 5)
            std::printf("rect case %u: port %08x %08x %08x %08x engine %08x %08x %08x %08x\n", i, rect[0], rect[1],
                        rect[2], rect[3], c.rect[0], c.rect[1], c.rect[2], c.rect[3]);
    }
    std::printf("%u cases, %llu view and %llu rect differ\n", n, (unsigned long long)bad_view,
                (unsigned long long)bad_rect);
    return bad_view + bad_rect != 0;
}
