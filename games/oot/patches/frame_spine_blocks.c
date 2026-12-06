/* Game patch: the uniform and storage blocks of the views and the environment (docs/graphics/seam/gpu-memory.md): libs' functions write them instead of the game's */
#include "hos.h"
#include "os.h"
#include "patches.h"
#include "../../../hrhost/hr_host.h"


/* (a line at the first call and at each 10,000th) */
static void count_call(volatile int32_t *n, const char *what) {
    const int32_t k = os_atomic_inc(n);
    if (k % 10000 == 1) hos_log("frame spine: %s: %d calls by libs", what, k);
}

PATCH_FUNC(0x8034f8c0, word(0xd503237f), body(0x824c86bf355ec9ff), aapcs, none, blocks_sun_occlusion_view, as(x0, occlusion), as(w1, view), as(x2, frustum), as(x3, direction)) {
    static volatile int32_t n;
    count_call(&n, "f_8034f8c0");
    hr_host_spine_sun_occlusion_view(GP(occlusion), (uint32_t)view, GP(frustum), GP(direction));
}

PATCH_FUNC(0x80350060, word(0xd503237f), body(0x23227bd76dc3e5fa), aapcs, none, blocks_item_camera, as(x0, camera), as(w1, copy), as(x2, view), as(x3, projection)) {
    static volatile int32_t n;
    count_call(&n, "f_80350060");
    hr_host_spine_item_camera(GP(camera), (uint32_t)copy, GP(view), GP(projection));
}

PATCH_FUNC(0x80350610, word(0xd503237f), body(0x50d328b94dac0375), aapcs, none, blocks_cull_camera, as(x0, camera), as(x1, event)) {
    static volatile int32_t n;
    count_call(&n, "f_80350610");
    hr_host_spine_cull_camera(GP(camera), GP(G64(event + 0x18) + 0x60));   /* (the view camera's frustum) */
}

PATCH_FUNC(0x80350840, word(0xd503237f), body(0x6717e540673593ff), aapcs, none, blocks_ssao_blur, as(x0, ssao)) {
    static volatile int32_t n;
    count_call(&n, "f_80350840");
    hr_host_spine_ssao_blur(GP(ssao));
}

PATCH_FUNC(0x80351bb0, word(0xd503237f), body(0x12ea51d73d728ab4), aapcs, none, blocks_grid_view, as(x0, grid), as(w1, view), as(x2, frustum)) {
    static volatile int32_t n;
    count_call(&n, "f_80351bb0");
    hr_host_spine_grid_view(GP(grid), (uint32_t)view, GP(frustum));
}

PATCH_FUNC(0x80355990, word(0x3947a008), body(0x9d6c6d3f2707bb38), aapcs, none, blocks_ssao_view, as(x0, ssao), as(x1, frustum), as(w2, view)) {
    static volatile int32_t n;
    count_call(&n, "f_80355990");
    hr_host_spine_ssao_view(GP(ssao), GP(frustum), (uint32_t)view);
}

PATCH_FUNC(0x80355d20, word(0xd503237f), body(0x0edeab4f2b150bbb), aapcs, none, blocks_white_balance, as(x0, balance)) {
    static volatile int32_t n;
    count_call(&n, "scene_white_balance_update");
    hr_host_spine_white_balance(GP(balance));
}

PATCH_FUNC(0x8034eff0, word(0x394c6008), body(0xd9fd71049efdddc5), aapcs, none, blocks_screen_space_shadow_view, as(x0, shadow), as(x1, direction), as(x2, frustum)) {
    static volatile int32_t n;
    count_call(&n, "screen_space_shadow_view_update");
    hr_host_spine_screen_space_shadow_view(GP(shadow), GP(direction), GP(frustum));
}

PATCH_FUNC(0x8034fc80, word(0x39400008), body(0xf79592185d4fda65), aapcs, none, blocks_shape_block, as(x0, shapes)) {
    static volatile int32_t n;
    count_call(&n, "f_8034fc80");
    hr_host_spine_shape_block(GP(shapes));
}

PATCH_FUNC(0x80075d40, word(0xb9400008), body(0xf07fddd7184e89b8), aapcs, none, blocks_cluster_block, as(x0, cluster)) {
    static volatile int32_t n;
    count_call(&n, "ubo_view_small_block_write");
    hr_host_spine_cluster_block(GP(cluster));
}

PATCH_FUNC(0x8034cea0, word(0x394a4008), body(0x517389c5da3767f0), aapcs, none, blocks_water_volumes, as(x0, volumes), as(w1, view), as(x2, frustum)) {
    static volatile int32_t n;
    count_call(&n, "water_volume_view_list_build");
    hr_host_spine_water_volumes(GP(volumes), (uint32_t)view, GP(frustum));
}

PATCH_FUNC(0x80493950, word(0xd503237f), body(0xd93527a290e2b7cf), aapcs, none, blocks_tone_curve, as(x0, exposure), as(w1, view)) {
    static volatile int32_t n;
    count_call(&n, "f_80493950");
    hr_host_spine_tone_curve(GP(exposure), (uint32_t)view);
}

PATCH_FUNC(0x80499dd0, word(0x35000ce1), body(0x43571ffe94801baf), aapcs, none, blocks_entry_block, as(x0, object), as(w1, view)) {
    static volatile int32_t n;
    count_call(&n, "f_80499dd0");
    hr_host_spine_entry_block(GP(object), (uint32_t)view);
}

PATCH_FUNC(0x8049a0c0, word(0xd503237f), body(0x1c080bed1e818192), aapcs, none, blocks_sky_block, as(s0, height), as(s1, near), as(s2, far), as(x0, sky), as(w1, view)) {
    static volatile int32_t n;
    count_call(&n, "sky_atmosphere_block_write");
    hr_host_spine_sky_block(height, near, far, GP(sky), (uint32_t)view);
}

PATCH_FUNC(0x808462f0, word(0xd503237f), body(0x8f427d894aaf0a8c), aapcs, none, blocks_sky_sizes, as(x0, sky)) {
    static volatile int32_t n;
    count_call(&n, "sky_dims_block_write");
    hr_host_spine_sky_sizes(GP(sky));
}

PATCH_FUNC(0x80491580, word(0xd503237f), body(0x523e8bb0a3099c1a), aapcs, none, blocks_volume_fog, as(x0, fog), as(x1, scene), as(x2, view)) {
    static volatile int32_t n;
    count_call(&n, "volume_fog_update");
    hr_host_spine_volume_fog(GP(fog), GP(scene), GP(view));
}

PATCH_FUNC(0x80364ee0, word(0xd503237f), body(0x4a628d681315ae58), aapcs, none, blocks_scene_view, as(x0, view), as(w1, copy)) {
    static volatile int32_t n;
    count_call(&n, "ubo_model_scene_view_write");
    hr_host_spine_scene_view(GP(view), (int32_t)copy);
}

PATCH_FUNC(0x80354ac0, word(0xd503237f), body(0x32d2c46f6f1225ef), aapcs, none, blocks_view_pool, as(x0, view), as(w1, index), as(x2, world_to_view), as(x3, projection), as(x4, frustum), as(w5, always), as(w6, cut)) {
    static volatile int32_t n;
    count_call(&n, "ubo_view_pool_write");
    hr_host_spine_view_pool(GP(view), (uint32_t)index, GP(world_to_view), GP(projection), GP(frustum), (uint32_t)always, (uint32_t)cut);
}

PATCH_FUNC(0x805283d0, word(0xd503237f), body(0xb027fc48af3e1243), aapcs, none, blocks_projection_shadows, as(x0, shadow)) {
    static volatile int32_t n;
    count_call(&n, "proj_shadow_items_update");
    hr_host_spine_projection_shadows(GP(shadow));
}

PATCH_FUNC(0x80364ac0, word(0xd503237f), body(0xf72c25b5deb0a159), aapcs, none, blocks_local_shadow_begin, as(x0, manager), as(x1, pipeline), as(x2, sun)) {
    static volatile int32_t n;
    count_call(&n, "ubo_view_copy_flip");
    hr_host_spine_local_shadow_begin(GP(manager), GP(pipeline), GP(sun));
}

PATCH_FUNC(0x803521d0, word(0xd503237f), body(0xbab8f5750b6c8a09), aapcs, none, blocks_local_shadow_lights, as(x0, lights), as(w1, view), as(x2, manager)) {
    static volatile int32_t n;
    count_call(&n, "f_803521d0");
    hr_host_spine_local_shadow_lights(GP(lights), (uint32_t)view, GP(manager));
}

PATCH_FUNC(0x8048fee0, word(0xd503237f), body(0xd9307b466dd7d371), aapcs, none, blocks_effects_view, as(x0, vfx), as(w1, view), as(x2, light_set), as(x3, env_view)) {
    static volatile int32_t n;
    count_call(&n, "f_8048fee0");
    hr_host_spine_effects_view(GP(vfx), (uint32_t)view, GP(light_set), GP(env_view));
}

/* ---- the environment's lights. The lists and what a light tells of itself are the game's; the blocks' copies and what goes
   into them are libs' (a light at a time: the lists call the second function) */
PATCH_FUNC(0x80366e00, word(0xd503237f), body(0xbe46544938ca9b54), aapcs, none, blocks_env_lights, as(x0, scene), as(w1, view)) {
    static volatile int32_t n;
    count_call(&n, "env_light_gather");
    hr_host_spine_env_lights(GP(scene), (uint32_t)view);
}
PATCH_FUNC(0x80366a20, word(0xd503237f), body(0x1f2074aaefdef666), aapcs, none, blocks_env_light, as(x0, callback), as(x1, light)) {
    static volatile int32_t n;
    count_call(&n, "env_light_gather_one");
    const uint64_t scene = G64(callback + 8);
    hr_host_spine_env_light(GP(scene), GP(light));
}

/* ---- the fluid's and the water surface's grids */
PATCH_FUNC(0x8048b8a0, word(0x3940c008), body(0xfec4fb4f1e470427), aapcs, none, blocks_fluid, as(x0, fluid), as(x1, scene), as(x2, view)) {
    static volatile int32_t n;
    count_call(&n, "fluid_update");
    const uint64_t random = G64(determinism_fluid_slot(*(uint64_t *)IMG_PTR(0x84c9df08), fluid));
    hr_host_spine_fluid(GP(fluid), GP(scene), GP(view), GP(random));
}

PATCH_FUNC(0x8048d9a0, word(0x39403008), body(0x82749dae52035503), aapcs, none, blocks_water_surface, as(x0, surface), as(x1, scene), as(x2, view)) {
    static volatile int32_t n;
    count_call(&n, "water_surface_sim_update");
    hr_host_spine_water_surface(GP(surface), GP(scene), GP(view));
}

PATCH_FUNC(0x8049bac0, word(0xd503237f), body(0xccb3fc59b50d2037), aapcs, none, blocks_water_pushes, as(x0, surface)) {
    static volatile int32_t n;
    count_call(&n, "f_8049bac0");
    hr_host_spine_water_pushes(GP(surface));
}

PATCH_FUNC(0x805db6f0, word(0xd503237f), body(0x1390e0638df1960a), aapcs, none, blocks_water_push_weapon, as(x0, surface), as(x1, start), as(x2, end), as(x3, velocity), as(s0, radius)) {
    static volatile int32_t n;
    count_call(&n, "f_805db6f0");
    hr_host_spine_water_push_weapon(GP(surface), GP(start), GP(end), GP(velocity), radius);
}

PATCH_FUNC(0x831fb020, word(0x39403008), body(0x3b9185904db338b9), aapcs, none, blocks_water_push_splash, as(x0, surface), as(x1, pos), as(x2, velocity), as(w3, is_line), as(s0, end_x), as(s1, strength), as(s2, end_z)) {
    static volatile int32_t n;
    count_call(&n, "f_831fb020");
    hr_host_spine_water_push_splash(GP(surface), GP(pos), GP(velocity), (uint32_t)is_line, end_x, strength, end_z);
}

PATCH_FUNC(0x8049ce90, word(0xd503237f), body(0xc475c74f7fc415ae), aapcs, none, blocks_fluid_pushes, as(s0, step), as(x0, fluid)) {
    static volatile int32_t n;
    count_call(&n, "f_8049ce90");
    hr_host_spine_fluid_pushes(step, GP(fluid));
}

PATCH_FUNC(0x831e4a50, word(0x3940c008), body(0x00b8f44244bb4141), aapcs, none, blocks_fluid_push_collider, as(x0, fluid), as(x1, start), as(x2, end), as(x3, velocity), as(w4, is_line), as(s0, radius)) {
    static volatile int32_t n;
    count_call(&n, "f_831e4a50");
    hr_host_spine_fluid_push_collider(GP(fluid), GP(start), GP(end), GP(velocity), (uint32_t)is_line, radius);
}

PATCH_FUNC(0x82ee19d0, word(0xd503237f), body(0xa1474e0c24d45066), aapcs, none, blocks_atk_ripple_update, as(x0, tracker)) {
    static volatile int32_t n;
    count_call(&n, "f_82ee19d0");
    hr_host_spine_atk_ripple_update(GP(tracker));
}
