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
    if (!block) return;
    add("a block's current copy", block + 0x18, 8);
    add("a block's copy number", block + 0x4a, 1);
    const uint64_t memory = G64(block + 0x38), pool = memory ? G64(memory + 0x10) : 0, base = pool ? G64(pool + 0x100) : 0;
    if (base) add(name, base + G64(block + 0x20), G32(block + 0x44));
}
/* an index that the game takes as 0 when it is not below the count */
static uint64_t element(uint64_t count, uint64_t index) { return (uint32_t)index < G32(count) ? (uint32_t)index : 0; }
#define MODEL_VOLUMES 0x40   /* (the first index of the water volumes that are models) */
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

PATCH_FUNC(0x8034fc80, word(0x39400008), body(0xf79592185d4fda65), aapcs, none, blocks_shape_block, orig, guest(0x8356c200), sp, as(x0, shapes)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, shapes);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "f_8034fc80");
    const int checked = spine_check_state_begin();
    if (checked) {
        add("the shapes' copy", shapes + 0xb4, 1);
        add_block("the shapes", shapes + 0x18);
        const uint32_t count = *(const uint8_t *)GP(shapes) & 1 ? G32(shapes + 8) : 0;
        for (uint32_t i = 0; i < count; i++) add("a shape's frame", G64(G64(shapes + 0x10) + 8 * (uint64_t)i) + 0xf, 1);
        guest_orig(orig, shapes);
        spine_check_state_libs();
    }
    api->spine_shape_block(GP(shapes));
    if (checked) spine_check_state_end("f_8034fc80");
}

PATCH_FUNC(0x80075d40, word(0xb9400008), body(0xf07fddd7184e89b8), aapcs, none, blocks_cluster_block, orig, as(x0, cluster)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, cluster);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "ubo_view_small_block_write");
    const int checked = spine_check_state_begin();
    if (checked) {
        add("the cluster's flags", cluster, 4);
        add("the cluster's sizes", cluster + 0x18, 4);
        add("the cluster's header", cluster + 0x390, 0x60);
        /* (its copies, without the rest of the last vector of counters: the game writes leftovers of its stack there) */
        const uint64_t block = cluster + 0x430, copies = G64(G64(G64(block + 0x38) + 0x10) + 0x100) + G64(block + 0x20);
        const uint32_t size = G32(block + 0x44) / 2;
        add("a block's current copy", block + 0x18, 8);
        add("a block's copy number", block + 0x4a, 1);
        for (uint64_t copy = copies; copy < copies + 2 * size; copy += size)
            add("the cluster's block", copy, 0xc0 + 4u * *(const uint8_t *)GP(cluster + 0x24));
        guest_orig(orig, cluster);
        spine_check_state_libs();
    }
    api->spine_cluster_block(GP(cluster));
    if (checked) spine_check_state_end("ubo_view_small_block_write");
}

PATCH_FUNC(0x8034cea0, word(0x394a4008), body(0x517389c5da3767f0), aapcs, none, blocks_water_volumes, orig, guest(0x8356c200), sp, as(x0, volumes), as(w1, view), as(x2, frustum)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, volumes, view, frustum);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "water_volume_view_list_build");
    const int checked = spine_check_state_begin();
    if (checked) {
        const uint64_t list = G64(volumes + 0x10) + 200 * element(volumes + 8, view);
        add("the volumes' count", list, 4);
        add("the volumes' kinds", list + 0xc0, 2);
        add("the volumes' list", G64(list + 8), 8 * G32(list + 4));
        add_block("the volumes' table", list + 0x30);
        const uint32_t count = G32(volumes + 0xb8);
        for (uint32_t i = 0; i < count; i++) {
            const uint64_t item = G64(G64(volumes + 0xc0) + 8 * (uint64_t)i), index = G32(item + 8) + (G64(item + 0x18) ? MODEL_VOLUMES : 0);
            add_block("a volume's block", G64(G64(list + 0x18) + 8 * index));
        }
        guest_orig(orig, volumes, view, frustum);
        spine_check_state_libs();
    }
    api->spine_water_volumes(GP(volumes), (uint32_t)view, GP(frustum));
    if (checked) spine_check_state_end("water_volume_view_list_build");
}

PATCH_FUNC(0x80493950, word(0xd503237f), body(0xd93527a290e2b7cf), aapcs, none, blocks_tone_curve, orig, as(x0, exposure), as(w1, view)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, exposure, view);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "f_80493950");
    const int checked = spine_check_state_begin();
    if (checked) {
        if (*(const uint8_t *)GP(exposure + 0x1e8) == 1) {
            const uint64_t own = G64(exposure + 0x1c8) + 0x388 * element(exposure + 0x1c0, view);
            add_block("the exposure", own);
            add_block("the tone curve", own + 0x88);
        }
        guest_orig(orig, exposure, view);
        spine_check_state_libs();
    }
    api->spine_tone_curve(GP(exposure), (uint32_t)view);
    if (checked) spine_check_state_end("f_80493950");
}

PATCH_FUNC(0x80499dd0, word(0x35000ce1), body(0x43571ffe94801baf), aapcs, none, blocks_entry_block, orig, as(x0, object), as(w1, view)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, object, view);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "f_80499dd0");
    const int checked = spine_check_state_begin();
    if (checked) {
        add_block("the entry", object + 0x58);
        guest_orig(orig, object, view);
        spine_check_state_libs();
    }
    api->spine_entry_block(GP(object), (uint32_t)view);
    if (checked) spine_check_state_end("f_80499dd0");
}

PATCH_FUNC(0x8049a0c0, word(0xd503237f), body(0x1c080bed1e818192), aapcs, none, blocks_sky_block, orig, as(s0, height), as(s1, near), as(s2, far), as(x0, sky), as(w1, view)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, sky, view);   /* (the floats stay in their registers) */
        return;
    }
    static volatile int32_t n;
    count_call(&n, "sky_atmosphere_block_write");
    const int checked = spine_check_state_begin();
    if (checked) {
        const uint64_t own = G64(sky + 0x528) + 0xb78 * element(sky + 0x520, view);
        add("the sky's copy", own + 0x508, 4);
        add("the sky's radius", own + 0xb70, 8);
        add_block("the sky", own + 0x480);
        guest_orig(orig, sky, view);   /* (the floats stay in their registers) */
        spine_check_state_libs();
    }
    api->spine_sky_block(height, near, far, GP(sky), (uint32_t)view);
    if (checked) spine_check_state_end("sky_atmosphere_block_write");
}

PATCH_FUNC(0x808462f0, word(0xd503237f), body(0x8f427d894aaf0a8c), aapcs, none, blocks_sky_sizes, orig, as(x0, sky)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, sky);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "sky_dims_block_write");
    const int checked = spine_check_state_begin();
    if (checked) {
        add_block("the sky tables' sizes", sky + 0xb18);
        guest_orig(orig, sky);
        spine_check_state_libs();
    }
    api->spine_sky_sizes(GP(sky));
    if (checked) spine_check_state_end("sky_dims_block_write");
}

/* (its queues of added and removed areas: other threads fill them, so a check only runs in a frame with none) */
PATCH_FUNC(0x80491580, word(0xd503237f), body(0x523e8bb0a3099c1a), aapcs, none, blocks_volume_fog, orig, as(x0, fog), as(x1, scene), as(x2, view)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, fog, scene, view);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "volume_fog_update");
    const int checked = G64(fog + 0x1088) == G64(fog + 0x1090) && G64(fog + 0x10b0) == G64(fog + 0x10b8) && spine_check_state_begin();
    if (checked) {
        add("the fog's state", fog + 0x18, 0x18);
        add("the fog's clock", fog + 0xc88, 8);
        add("the fog's areas", fog + 0x10c8, 4);
        add("the fog's values", fog + 0x10e8, 0x11c8 - 0x10e8);
        add("the fog's distances", fog + 0x1258, 0x24);
        add("the fog's context", G64(fog + 0x1250), 0x39e0);
        add_block("the fog's block", fog + 0x11c8);
        guest_orig(orig, fog, scene, view);
        spine_check_state_libs();
    }
    api->spine_volume_fog(GP(fog), GP(scene), GP(view));
    if (checked) spine_check_state_end("volume_fog_update");
}

PATCH_FUNC(0x80364ee0, word(0xd503237f), body(0x4a628d681315ae58), aapcs, none, blocks_scene_view, orig, as(x0, view), as(w1, copy)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, view, copy);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "ubo_model_scene_view_write");
    /* (one call of 32: it is called for each view, and the blocks' memory is slow to read) */
    static _Thread_local uint32_t calls;
    const int checked = calls++ % 32 == 0 && spine_check_state_begin();
    if (checked) {
        add("the view's flags", view + 0xa, 5);
        add("the view's textures", view + 0x20, 0x420);
        add("the view's viewports", view + 0x520, 0x10);
        add("the view's inline argument", G64(view + 0x5e8), 0xa8);
        for (uint32_t i = 0; i < G32(view + 0x10); i++) {
            const uint64_t camera = G64(view + 0x18) + 0x480 * (uint64_t)i;
            add("a camera's flags", camera + 0x46a, 1);
            add_block("a camera's block", camera + 0x3e0);
        }
        for (uint32_t i = 0; i < G32(view + 0x590); i++) {
            const uint64_t env = G64(view + 0x598) + 0xc8 * (uint64_t)i;
            add("an environment block's fog", env + 0x88, 8);
            add("an environment block's claim", env + 0xc0, 4);
            add("an environment block's copy", env + 0x18, 8);
            add("an environment block's copy number", env + 0x4a, 1);
        }
        for (uint32_t i = 0; i < G32(view + 0x448); i++) add("a texture table's copy", G64(view + 0x450) + 0x18 * (uint64_t)i + 0x10, 2);
        guest_orig(orig, view, copy);
        spine_check_state_libs();
    }
    api->spine_scene_view(GP(view), (int32_t)copy);
    if (checked) spine_check_state_end("ubo_model_scene_view_write");
}

PATCH_FUNC(0x80354ac0, word(0xd503237f), body(0x32d2c46f6f1225ef), aapcs, none, blocks_view_pool, orig, as(x0, view), as(w1, index), as(x2, world_to_view), as(x3, projection), as(x4, frustum), as(w5, always), as(w6, cut)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, view, index, world_to_view, projection, frustum, always, cut);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "ubo_view_pool_write");
    const int checked = spine_check_state_begin();
    if (checked) {
        /* (not the frustum member's bytes at 0x218 and from 0x224 on: the game copies what was on its stack) */
        const uint64_t block = G64(view + 0x18) + 0x480 * element(view + 0x10, index) + 0x3e0, data = G64(block + 0x18);
        const uint32_t frustum_member = G32(G64(G64(block + 0x10)) + 0x10c), kept = frustum_member + 0x218, rest = frustum_member + 0x240;
        add("a camera's block", data, kept);
        add("a camera's block, in its frustum", data + frustum_member + 0x220, 4);
        add("a camera's block, after its frustum", data + rest, G32(block + 0x44) - rest);
        guest_orig(orig, view, index, world_to_view, projection, frustum, always, cut);
        spine_check_state_libs();
    }
    api->spine_view_pool(GP(view), (uint32_t)index, GP(world_to_view), GP(projection), GP(frustum), (uint32_t)always, (uint32_t)cut);
    if (checked) spine_check_state_end("ubo_view_pool_write");
}

/* (a shadow's texture view is counted in the view manager: a check only runs in a frame with none) */
PATCH_FUNC(0x805283d0, word(0xd503237f), body(0xb027fc48af3e1243), aapcs, none, blocks_projection_shadows, orig, as(x0, shadow)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, shadow);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "proj_shadow_items_update");
    int has_texture = 0;
    for (uint32_t i = 0; i < G32(shadow + 0xed8); i++) has_texture |= G64(G64(shadow + 0xee0) + 0x5d8 * (uint64_t)i + 0x498) != 0;
    const int checked = spine_check_state_begin();
    if (checked) {
        /* (the sampler counts its texture view: with a projector it is not put back, so both runs release and take one) */
        const uint64_t from = has_texture ? 0x2b8 : 0x1c0;
        for (uint32_t i = 0; i < G32(shadow + 0xed8); i++) add("a projection shadow's state", G64(shadow + 0xee0) + 0x5d8 * (uint64_t)i + from, 0x5d8 - from);
        guest_orig(orig, shadow);
        spine_check_state_libs();
    }
    api->spine_projection_shadows(GP(shadow));
    if (checked) spine_check_state_end("proj_shadow_items_update");
}

/* (it lists its queues in the pipeline for other threads, and counts them: not run twice, so not compared) */
PATCH_FUNC(0x80364ac0, word(0xd503237f), body(0xf72c25b5deb0a159), aapcs, none, blocks_local_shadow_begin, orig, as(x0, manager), as(x1, pipeline), as(x2, sun)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, manager, pipeline, sun);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "ubo_view_copy_flip");
    api->spine_local_shadow_begin(GP(manager), GP(pipeline), GP(sun));
}

/* (it adds the lights to the cluster that other threads fill too: not run twice, so not compared) */
PATCH_FUNC(0x803521d0, word(0xd503237f), body(0xbab8f5750b6c8a09), aapcs, none, blocks_local_shadow_lights, orig, as(x0, lights), as(w1, view), as(x2, manager)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, lights, view, manager);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "f_803521d0");
    api->spine_local_shadow_lights(GP(lights), (uint32_t)view, GP(manager));
}

/* (its ring of points: other threads fill it, so a check only runs in a frame with none) */
PATCH_FUNC(0x8048fee0, word(0xd503237f), body(0xd9307b466dd7d371), aapcs, none, blocks_effects_view, orig, as(x0, vfx), as(w1, view), as(x2, light_set), as(x3, env_view)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, vfx, view, light_set, env_view);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "f_8048fee0");
    const int checked = G64(vfx + 0xf2f8) == G64(vfx + 0xf300) && spine_check_state_begin();
    if (checked) {
        add("the effects' matrices", vfx + 0x310, 0x8c);
        /* (one at a time of the block's copies, the one after the current; without the words the game leaves as they were on its stack) */
        const uint64_t block = G64(vfx + 0xf2c8) + 0x88 * element(vfx + 0xf2c0, view);
        add("the effects' view block's copy", block + 0x18, 8);
        add("the effects' view block's copy number", block + 0x4a, 1);
        const uint64_t all = G64(G64(G64(block + 0x38) + 0x10) + 0x100) + G64(block + 0x20);
        for (uint64_t data = all; data < all + G32(block + 0x44); data += G32(block + 0x44) / 2) {
            add("the effects' view block", data, 0x68);
            add("the effects' view block (0x70)", data + 0x70, 0x1a8 - 0x70);
            add("the effects' view block (0x1b0)", data + 0x1b0, 0x1d0 - 0x1b0);
        }
        guest_orig(orig, vfx, view, light_set, env_view);
        spine_check_state_libs();
    }
    api->spine_effects_view(GP(vfx), (uint32_t)view, GP(light_set), GP(env_view));
    if (checked) spine_check_state_end("f_8048fee0");
}

/* ---- a view's debug readback (the game's own function while it reads lines: it tells its listeners of them) */
#define DEBUG_VIEW 0xf8
#define DEBUG_TARGET 0x3a8
PATCH_FUNC(0x807ce630, word(0x79401828), body(0xd495d9b630dedfd2), aapcs, none, blocks_debug_view, orig, as(x0, debug), as(x1, view)) {
    const hr_host_api *api = frame_spine();
    const uint64_t own = G64(debug + 0x90) + DEBUG_VIEW * element(debug + 0x88, *(const uint8_t *)GP(view + 8));
    const uint32_t count = G32(own + 8), next = (uint8_t)(*(const uint8_t *)GP(own + 1) + 1);
    const uint64_t target = G64(own + 0x10) + DEBUG_TARGET * (next < count ? next : 0);
    if (!api || ((int32_t)G32(target + 0x27c) > 0 && G32(target + 0x280) != 0)) {
        guest_orig(orig, debug, view);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "f_807ce630");
    const int checked = !G64(debug + 0xd8) && (int32_t)G32(target + 0x27c) <= 0 && spine_check_state_begin();
    if (checked) {
        add("the view's flags", view + 9, 5);
        add("the view's debug blocks", view + 0x538, 0x28);
        add("the view's depth biases", view + 0x4d0, 0x18);
        add("the view's setup", view + 0x5d0, 4);
        add("the debug view's target", own + 1, 1);
        add_block("the debug view's block", own + 0x18);
        guest_orig(orig, debug, view);
        spine_check_state_libs();
    }
    api->spine_debug_view(GP(debug), GP(view));
    if (checked) spine_check_state_end("f_807ce630");
}

/* ---- the environment's lights. The lists and what a light tells of itself are the game's; the blocks' copies and what goes
   into them are libs' (a light at a time: the lists call the second function) */
PATCH_FUNC(0x80366e00, word(0xd503237f), body(0xbe46544938ca9b54), aapcs, none, blocks_env_lights, orig, as(x0, scene), as(w1, view)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, scene, view);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "env_light_gather");
    api->spine_env_lights(GP(scene), (uint32_t)view);
}
PATCH_FUNC(0x80366a20, word(0xd503237f), body(0x1f2074aaefdef666), aapcs, none, blocks_env_light, orig, as(x0, callback), as(x1, light)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, callback, light);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "env_light_gather_one");
    const uint64_t scene = G64(callback + 8), elements = G64(scene + 0x1c818), index = G32(scene + 0x1c828);
    const int checked = index < G32(elements + 8) && spine_check_state_begin();
    if (checked) {
        add("the count", scene + 0x1c828, 4);
        add("a light's element", elements + 0x10 + 0x60 * index, 0x60);
        add("a light's bounds", G64(scene + 0x1c820) + 0x50 * index, 0x50);
        /* (only this function adds to the clusters' first list) */
        add("the cluster's count", G64(G64(scene + 0x1c810) + 0x5e0), 4);
        add("the cluster's range", G64(scene + 0x1c810) + 0x44, 8);
        guest_orig(orig, callback, light);
        spine_check_state_libs();
    }
    api->spine_env_light(GP(scene), GP(light));
    if (checked) spine_check_state_end("env_light_gather_one");
}

/* ---- the fluid's and the water surface's grids */
#define FLUID_VIEW 0x1600
#define RANDOM (*(uint64_t *)IMG_PTR(0x84c9df08))   /* (the variable that points to the random numbers) */
PATCH_FUNC(0x8048b8a0, word(0x3940c008), body(0xfec4fb4f1e470427), aapcs, none, blocks_fluid, orig, as(x0, fluid), as(x1, scene), as(x2, view)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, fluid, scene, view);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "fluid_update");
    const int checked = spine_check_state_begin();
    if (checked) {
        const uint64_t own = G64(fluid + 0x80) + FLUID_VIEW * element(fluid + 0x78, *(const uint8_t *)GP(view + 8));
        add("the fluid's flags", fluid + 8, 4);
        add("the fluid's area", fluid + 0x88, 0x14);
        add("the fluid's areas", fluid + 0xa0, 0x880);
        add("the fluid's grid", fluid + 0x2860, 0x20);
        add("the fluid's state", fluid + 0x2888, 0x20);
        add("the random numbers", G64(RANDOM), 0x10);
        /* (not the samplers, which count their texture views: both runs release and take one) */
        add("the fluid's textures", own + 8, 0xe68);
        add("the fluid's block's copy", own + 0x1538 + 0x18, 8);
        add("the fluid's block's copy number", own + 0x1538 + 0x4a, 1);
        {   /* (not 0x280, 0x2b0, nor 0x21c without the highest quality: the game copies what was on its stack there) */
            const uint64_t block = own + 0x1538, memory = G64(block + 0x38), pool = memory ? G64(memory + 0x10) : 0;
            const uint64_t base = pool ? G64(pool + 0x100) : 0;
            for (uint32_t copy = 0; base && copy < G32(block + 0x44) / 0x300; copy++) {
                const uint64_t data = base + G64(block + 0x20) + 0x300 * (uint64_t)copy;
                add("the fluid's block", data, 0x21c);
                add("the fluid's block (0x220)", data + 0x220, 0x60);
                add("the fluid's block (0x288)", data + 0x288, 0x28);
                add("the fluid's block (0x2bc)", data + 0x2bc, 4);
            }
        }
        add("the fluid's place", own + 0x15c8, 0x38);
        guest_orig(orig, fluid, scene, view);
        spine_check_state_libs();
    }
    api->spine_fluid(GP(fluid), GP(scene), GP(view));
    if (checked) spine_check_state_end("fluid_update");
}

PATCH_FUNC(0x8048d9a0, word(0x39403008), body(0x82749dae52035503), aapcs, none, blocks_water_surface, orig, as(x0, surface), as(x1, scene), as(x2, view)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, surface, scene, view);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "water_surface_sim_update");
    const int checked = spine_check_state_begin();
    if (checked) {
        const uint64_t record = G64(surface + 0x28) + 0x8b8 * element(surface + 0x20, *(const uint8_t *)GP(view + 8));
        add("the water surface's flags", surface + 8, 4);
        add("the water surface's words", surface + 0x1c0, 0x28);
        add_block("the water surface's block", record + 0x810);
        add("the water surface's grid", record + 0x898, 0x20);
        guest_orig(orig, surface, scene, view);
        spine_check_state_libs();
    }
    api->spine_water_surface(GP(surface), GP(scene), GP(view));
    if (checked) spine_check_state_end("water_surface_sim_update");
}

/* ---- the pushes on the water and the fluid. The check puts the queues back between its two runs: a push that another thread
   queues in that moment is lost */
static void add_ring(const char *name, uint64_t ring) {
    add(name, ring, 0x28);
    if (G32(ring)) add(name, G64(ring + 8), 0x10 * (uint64_t)G32(ring));
}
static void add_unused(const char *name, uint64_t unused, uint64_t ring, uint32_t size) {
    add(name, unused, 0x10);
    if (G32(ring)) add(name, G64(unused), size * (uint64_t)G32(ring));
}
PATCH_FUNC(0x8049bac0, word(0xd503237f), body(0x0), aapcs, none, blocks_water_pushes, orig, as(x0, surface)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, surface);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "f_8049bac0");
    const int checked = spine_check_state_begin();
    if (checked) {
        add("the water's flags", surface + 8, 4);
        for (uint64_t queue = surface + 0x30; queue < surface + 0x1c0; queue += 0xc8) {
            add("a queue's turn", queue, 1);
            add_block("the pushes' block", queue + 8);
            add_ring("the pushes' ring", queue + 0x90);
            add_unused("the pushes", queue + 0xb8, queue + 0x90, 0x3c);
        }
        guest_orig(orig, surface);
        spine_check_state_libs();
    }
    api->spine_water_pushes(GP(surface));
    if (checked) spine_check_state_end("f_8049bac0");
}

PATCH_FUNC(0x8049ce90, word(0xd503237f), body(0x0), aapcs, none, blocks_fluid_pushes, orig, as(s0, step), as(x0, fluid)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, fluid);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "f_8049ce90");
    const int checked = spine_check_state_begin();
    if (checked) {
        for (uint64_t queue = fluid + 0x2340; queue < fluid + 0x2840; queue += 0x100) {
            add("a queue's turn", queue, 1);
            add_block("the pushes' block", queue + 8);
            for (int i = 0; i < 2; i++) {
                add_ring("the pushes' ring", queue + 0x90 + 0x28 * i);
                add_unused("the pushes", queue + 0xe0 + 0x10 * i, queue + 0x90 + 0x28 * i, 0x40);
            }
        }
        guest_orig(orig, fluid);
        spine_check_state_libs();
    }
    api->spine_fluid_pushes(step, GP(fluid));
    if (checked) spine_check_state_end("f_8049ce90");
}
