/* Game patch: the uniform and storage blocks of the views and the environment (docs/graphics/seam/gpu-memory.md): with hr.spine,
   libs' functions write them instead of the game's. Off: the game's own functions. With hr.spine_check=1 both run from the
   same state and every byte they write is compared (spine_check.h) */
#include "hos.h"
#include "os.h"
#include "patches.h"
#include "spine_check.h"
#include "../../../hrhost/hr_host.h"

const hr_host_api *frame_spine(void);   /* frame_spine.c */

/* (a line at the first call and at each 10,000th) */
static void count_call(volatile int32_t *n, const char *what) {
    const int32_t k = os_atomic_inc(n);
    if (k % 10000 == 1) hos_log("frame spine: %s: %d calls by libs", what, k);
}

/* ---- what the check compares */
#define add spine_check_state_add
/* (agl::UniformBlock: +0x18 the current copy, +0x20 its place in the pool, +0x38 the memory, +0x44 the size of all copies, +0x4a
   the copy's number) */
static void add_block(const char *name, uint64_t block) {
    add("a block's current copy", block + 0x18, 8);
    add("a block's copy number", block + 0x4a, 1);
    const uint64_t memory = G64(block + 0x38), pool = memory ? G64(memory + 0x10) : 0, base = pool ? G64(pool + 0x100) : 0;
    if (base) add(name, base + G64(block + 0x20), G32(block + 0x44));
}
/* an index that the game takes as 0 when it is not below the count */
static uint64_t element(uint64_t count, uint64_t index) { return (uint32_t)index < G32(count) ? (uint32_t)index : 0; }
#define SSAO_DETECT 0x100   /* (in a view of the ambient occlusion: the search's block) */

PATCH_FUNC(0x8034f8c0, word(0xd503237f), body(0x824c86bf355ec9ff), aapcs, none, blocks_sun_occlusion_view, orig, as(x0, occlusion), as(w1, view), as(x2, frustum), as(x3, direction)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, occlusion, view, frustum, direction);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "f_8034f8c0");
    const int checked = spine_check_state_begin();
    if (checked) {
        add("the sun's position", occlusion + 0x28, 0xc);
        add_block("the sun on the picture", G64(occlusion + 0x10) + 0x118 * element(occlusion + 8, view) + 0x90);
        guest_orig(orig, occlusion, view, frustum, direction);
        spine_check_state_libs();
    }
    api->spine_sun_occlusion_view(GP(occlusion), (uint32_t)view, GP(frustum), GP(direction));
    if (checked) spine_check_state_end("f_8034f8c0");
}

PATCH_FUNC(0x80350060, word(0xd503237f), body(0x23227bd76dc3e5fa), aapcs, none, blocks_item_camera, orig, as(x0, camera), as(w1, copy), as(x2, view), as(x3, projection)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, camera, copy, view, projection);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "f_80350060");
    const int checked = spine_check_state_begin();
    if (checked) {
        add("the item's camera", camera + 8, 0xc);
        add_block("the item's matrix", camera + 0x18);
        guest_orig(orig, camera, copy, view, projection);
        spine_check_state_libs();
    }
    api->spine_item_camera(GP(camera), (uint32_t)copy, GP(view), GP(projection));
    if (checked) spine_check_state_end("f_80350060");
}

PATCH_FUNC(0x80350610, word(0xd503237f), body(0x50d328b94dac0375), aapcs, none, blocks_cull_camera, orig, as(x0, camera), as(x1, event)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, camera, event);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "f_80350610");
    const int checked = spine_check_state_begin();
    if (checked) {
        add("the cull's camera", camera + 0x21c, 0x80);
        add_block("the cull camera's block", camera + 0x2a0);
        guest_orig(orig, camera, event);
        spine_check_state_libs();
    }
    api->spine_cull_camera(GP(camera), GP(G64(event + 0x18) + 0x60));   /* (the view camera's frustum) */
    if (checked) spine_check_state_end("f_80350610");
}

PATCH_FUNC(0x80350840, word(0xd503237f), body(0x6717e540673593ff), aapcs, none, blocks_ssao_blur, orig, as(x0, ssao)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, ssao);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "f_80350840");
    const int checked = spine_check_state_begin();
    if (checked) {
        if (*(const uint8_t *)GP(ssao + 0x1e8) == 1) {
            /* (a copy: eight weights, 16 bytes apart, then the count; the game writes leftovers of its stack into the weights past
               the count) */
            enum { WEIGHTS = 8 };
            const uint64_t block = ssao + 0x488, memory = G64(block + 0x38), copies = G64(G64(memory + 0x10) + 0x100) + G64(block + 0x20);
            const uint32_t used = G32(ssao + 0x348) + 2, size = G32(block + 0x44) / 2;
            add("a block's current copy", block + 0x18, 8);
            add("a block's copy number", block + 0x4a, 1);
            for (uint64_t copy = copies; copy < copies + 2 * size; copy += size) {
                for (uint32_t i = 0; i < used && i < WEIGHTS; i++) add("a weight of the blur", copy + 16 * (uint64_t)i, 4);
                add("the blur's count", copy + 16 * WEIGHTS, 8);
            }
        }
        guest_orig(orig, ssao);
        spine_check_state_libs();
    }
    api->spine_ssao_blur(GP(ssao));
    if (checked) spine_check_state_end("f_80350840");
}

PATCH_FUNC(0x80351bb0, word(0xd503237f), body(0x12ea51d73d728ab4), aapcs, none, blocks_grid_view, orig, as(x0, grid), as(w1, view), as(x2, frustum)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, grid, view, frustum);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "f_80351bb0");
    const int checked = spine_check_state_begin();
    if (checked) {
        const uint64_t own = G64(grid + 0x38) + 0xa0 * element(grid + 0x30, view);
        add("the grid's size", own + 0x98, 8);
        add_block("the grid's view", own + 0x10);
        guest_orig(orig, grid, view, frustum);
        spine_check_state_libs();
    }
    api->spine_grid_view(GP(grid), (uint32_t)view, GP(frustum));
    if (checked) spine_check_state_end("f_80351bb0");
}

PATCH_FUNC(0x80355990, word(0x3947a008), body(0x9d6c6d3f2707bb38), aapcs, none, blocks_ssao_view, orig, as(x0, ssao), as(x1, frustum), as(w2, view)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, ssao, frustum, view);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "f_80355990");
    const int checked = spine_check_state_begin();
    if (checked) {
        if (*(const uint8_t *)GP(ssao + 0x1e8) == 1) {
            /* (the game copies a struct from its stack: its gaps, here left out, hold leftovers) */
            const uint64_t block = G64(ssao + 0x1c8) + 0x368 * element(ssao + 0x1c0, view) + SSAO_DETECT;
            const uint64_t copies = G64(G64(G64(block + 0x38) + 0x10) + 0x100) + G64(block + 0x20);
            const uint32_t size = G32(block + 0x44) / 2;
            add("a block's current copy", block + 0x18, 8);
            add("a block's copy number", block + 0x4a, 1);
            for (uint64_t copy = copies; copy < copies + 2 * size; copy += size) {
                add("the occlusion's search", copy, 0x34);
                add("the occlusion's camera", copy + 0x40, 0x218);
                add("the occlusion's far value", copy + 0x260, 4);
                add("the occlusion's screen", copy + 0x280, 0x10);
            }
        }
        guest_orig(orig, ssao, frustum, view);
        spine_check_state_libs();
    }
    api->spine_ssao_view(GP(ssao), GP(frustum), (uint32_t)view);
    if (checked) spine_check_state_end("f_80355990");
}

PATCH_FUNC(0x80355d20, word(0xd503237f), body(0x0edeab4f2b150bbb), aapcs, none, blocks_white_balance, orig, as(x0, balance)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, balance);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "scene_white_balance_update");
    const int checked = spine_check_state_begin();
    if (checked) {
        add("the white balance's rows", balance + 0x98, 0x24);
        add_block("the white balance's block", balance + 0x10);
        guest_orig(orig, balance);
        spine_check_state_libs();
    }
    api->spine_white_balance(GP(balance));
    if (checked) spine_check_state_end("scene_white_balance_update");
}

PATCH_FUNC(0x8034eff0, word(0x394c6008), body(0xd9fd71049efdddc5), aapcs, none, blocks_screen_space_shadow_view, orig, as(x0, shadow), as(x1, direction), as(x2, frustum)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, shadow, direction, frustum);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "screen_space_shadow_view_update");
    const int checked = spine_check_state_begin();
    if (checked) {
        add("the light on the screen", shadow + 0x308, 0x10);
        add_block("the screen space shadow's context", shadow + 0x280);
        guest_orig(orig, shadow, direction, frustum);
        spine_check_state_libs();
    }
    api->spine_screen_space_shadow_view(GP(shadow), GP(direction), GP(frustum));
    if (checked) spine_check_state_end("screen_space_shadow_view_update");
}
