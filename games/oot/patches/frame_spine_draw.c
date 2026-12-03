/* Game patch: the drawing helpers of the translated frame (docs/graphics/seam/frame-spine.md): with hr.spine, libs'
   functions (libs/src/agl/agl_DrawRecord.cpp) instead of the game's. Off: the game's own functions */
#include "hos.h"
#include "os.h"
#include "patches.h"
#include <string.h>
#include "image_symbols.h"
#include "renderer.h"
#include "spine_check.h"
#include "../../../hrhost/hr_host.h"

const hr_host_api *frame_spine(void);   /* frame_spine.c */

/* (a line at the first call and at each 100,000th) */
static void count_call(volatile int32_t *n, const char *what) {
    const int32_t k = os_atomic_inc(n);
    if (k % 100000 == 1) hos_log("frame spine: %s: %d calls by libs", what, k);
}

/* (hr.spine_check: what SetTargets does once for a target: its view is made, its texture is marked as used) */
#define TARGET_COUNT 9            /* eight color targets and the depth target */
#define BUFFER_TARGETS 0x20
#define TARGET_TEXTURE_ID 0x70
#define TARGET_VIEW 0xc8          /* the view, its dirty word, layer and level */
#define TARGET_VIEW_SIZE 0x18
#define TARGET_VIEW_DIRTY 0x10
#define VIEW_BUFFER 0x520
#define MANAGER_TEXTURE_COUNT 0x9f0
#define MANAGER_TEXTURES 0x9f8
#define MANAGER_FIRST_ID 0xa62
#define TEXTURE_SIZE 0x28
#define TEXTURE_FLAGS 4
static uint64_t check_use_values(const hr_host_api *api, uint64_t buffer) {   /* (the GPU writes them) */
    uint64_t sum = 0;
    for (int i = 0; i < TARGET_COUNT; i++) {
        const uint64_t target = G64(buffer + BUFFER_TARGETS + 8 * (uint64_t)i);
        if (target) sum = sum * 3 + (api->spine_use_value(GP(target)) != 0 ? 1 : 2);
    }
    return sum;
}
static void check_keep_targets(uint64_t buffer) {
    const uint64_t manager = g_84e9fca8;
    for (int i = 0; i < TARGET_COUNT; i++) {
        const uint64_t target = G64(buffer + BUFFER_TARGETS + 8 * (uint64_t)i);
        if (!target) continue;
        spine_check_keep(GP(target + TARGET_VIEW), TARGET_VIEW_SIZE);
        spine_check_keep_lock(TARGET_VIEW_DIRTY);
        const uint32_t index = G32(target + TARGET_TEXTURE_ID) - *(const uint16_t *)GP(manager + MANAGER_FIRST_ID);
        if (index < G32(manager + MANAGER_TEXTURE_COUNT))
            spine_check_keep(GP(G64(manager + MANAGER_TEXTURES) + index * (uint64_t)TEXTURE_SIZE + TEXTURE_FLAGS), 4);
    }
}
#define DRAW_STATE_SIZE 0x74
PATCH_FUNC(0x802a2bf0, word(0xb2091be9), body(0x42c61cdd973edb1b), aapcs, none, spine_draw_state_init, orig, as(x0, state)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, state);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "draw_state_init");
    const int checked = spine_check_game("draw_state_init", 0, 0, 0, 0);
    uint8_t game[DRAW_STATE_SIZE];
    if (checked) {   /* (no NVN calls: the states written are compared) */
        spine_check_keep(GP(state), DRAW_STATE_SIZE);
        guest_orig(orig, state);
        memcpy(game, GP(state), DRAW_STATE_SIZE);
        spine_check_dry();
    }
    api->spine_init_state(GP(state));
    if (checked) {
        const int differs = memcmp(game, GP(state), DRAW_STATE_SIZE) != 0;
        spine_check_end();
        spine_check_result("draw_state_init", (uint32_t)differs, 0);
    }
}
PATCH_FUNC(0x802a2fc0, word(0xd503237f), body(0x3df4ea84416d2faa), aapcs, none, spine_draw_state_blend, orig, as(x0, state), as(x1, holder)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, state, holder);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "draw_state_blend");
    const int checked = spine_check_game("draw_state_blend", 0, holder, 0, 0);
    if (checked) {
        guest_orig(orig, state, holder);
        spine_check_dry();
    }
    api->spine_apply_state(GP(state), GP(holder));
    if (checked) spine_check_end();
}
PATCH_FUNC(0x802a1760, word(0xd503237f), body(0x1dbbab54ad95f22b), aapcs, none, spine_shader_program_bind, orig, guest(0x8353a610), sp, as(x0, program), as(x1, holder)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, program, holder);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "shader_program_bind");
    const int checked = spine_check_game("shader_program_bind", 0, holder, 0, 0);
    if (checked) {
        guest_orig(orig, program, holder);
        spine_check_dry();
    }
    api->spine_bind_program(GP(program), GP(holder));
    if (checked) spine_check_end();
}
PATCH_FUNC(0x80654cc0, word(0xb8bfc008), body(0x0a8fc1861fb10e22), aapcs, w0, spine_program_resolve_dirty, orig, guest(0x8353a610), sp, as(x0, dirty), as(x1, program)) {
    const hr_host_api *api = frame_spine();
    if (!api) return (uint32_t)guest_orig(orig, dirty, program);
    static volatile int32_t n;
    count_call(&n, "program_resolve_dirty");
    return api->spine_resolve_program(GP(dirty), GP(program));
}
PATCH_FUNC(0x802a67c0, word(0xd503237f), body(0x2f4d8d6152ccfe14), aapcs, w0, spine_shader_program_texture_bind, orig, guest(0x8353a610), sp, as(x0, program), as(x1, holder), as(w2, slot), as(x3, sampler)) {
    const hr_host_api *api = frame_spine();
    if (!api) return (uint32_t)guest_orig(orig, program, holder, slot, sampler);
    static volatile int32_t n;
    count_call(&n, "shader_program_texture_bind");
    const int checked = spine_check_game("shader_program_texture_bind", 0, holder, 0, 0);
    uint32_t game = 0;
    if (checked) {
        game = (uint32_t)guest_orig(orig, program, holder, slot, sampler);
        spine_check_dry();
    }
    const uint32_t result = api->spine_bind_texture(GP(program), GP(holder), slot, GP(sampler));
    if (checked) {
        spine_check_end();
        spine_check_result("shader_program_texture_bind", result, game);
        return game;
    }
    return result;
}
PATCH_FUNC(0x8029f590, word(0xd503237f), body(0x55242cb5a0c61df1), aapcs, w0, spine_ubo_object_bind_uniform, orig, guest(0x8353e5d0, 0x834bc160), sp, as(x0, block), as(x1, holder), as(x2, location), as(w3, element)) {
    const hr_host_api *api = frame_spine();
    if (!api) return (uint32_t)guest_orig(orig, block, holder, location, element);
    /* (the location by pointer; ubo_object_bind takes the word itself) */
    static volatile int32_t n;
    count_call(&n, "ubo_object_bind_uniform");
    const int checked = spine_check_game("ubo_object_bind_uniform", 0, holder, 0, 0);
    uint32_t game = 0;
    if (checked) {
        game = (uint32_t)guest_orig(orig, block, holder, location, element);
        spine_check_dry();
    }
    const uint32_t result = api->spine_bind_block(GP(block), GP(holder), *(const uint32_t *)GP(location), (int32_t)element);
    if (checked) {
        spine_check_end();
        spine_check_result("ubo_object_bind_uniform", result, game);
        return game;
    }
    return result;
}
PATCH_FUNC(0x80296c30, word(0xd503237f), body(0x840e73d84268e710), aapcs, w0, spine_ubo_object_bind, orig, guest(0x8353e5d0, 0x834bc160), sp, as(x0, block), as(x1, holder), as(w2, location), as(w3, element)) {
    const hr_host_api *api = frame_spine();
    if (!api) return (uint32_t)guest_orig(orig, block, holder, location, element);
    static volatile int32_t n;
    count_call(&n, "ubo_object_bind");
    const int checked = spine_check_game("ubo_object_bind", 0, holder, 0, 0);
    uint32_t game = 0;
    if (checked) {
        game = (uint32_t)guest_orig(orig, block, holder, location, element);
        spine_check_dry();
    }
    const uint32_t result = api->spine_bind_block(GP(block), GP(holder), location, (int32_t)element);
    if (checked) {
        spine_check_end();
        spine_check_result("ubo_object_bind", result, game);
        return game;
    }
    return result;
}
PATCH_FUNC(0x802a46e0, word(0xd503237f), body(0xaf9f538d67ae596a), aapcs, none, spine_draw_viewport_scissor, orig, as(x0, viewport), as(x1, holder), as(x2, buffer)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, viewport, holder, buffer);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "draw_viewport_scissor");
    const int checked = spine_check_game("draw_viewport_scissor", 0, holder, 0, 0);
    if (checked) {
        guest_orig(orig, viewport, holder, buffer);
        spine_check_dry();
    }
    api->spine_set_viewport(GP(viewport), GP(holder), GP(buffer));
    if (checked) spine_check_end();
}
PATCH_FUNC(0x802aa8f0, word(0xd503237f), body(0x363998e39985beee), aapcs, none, spine_draw_target_push, orig, guest(0x8025dae0, 0x802801f0), sp, as(x0, holder), as(x1, target), as(x2, name)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, holder, target, name);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "draw_target_push");
    const int checked = spine_check_game("draw_target_push", 0, holder, 0, 0);
    if (checked) {
        guest_orig(orig, holder, target, name);
        spine_check_dry();
    }
    api->spine_push_target(GP(holder), GP(target), GP(name));
    if (checked) spine_check_end();
}
PATCH_FUNC(0x802801f0, word(0xb9411828), body(0xf3868ce6a80f7c19), aapcs, none, spine_draw_target_end, orig, guest(0x8025dae0), sp, as(x0, target), as(x1, holder)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, target, holder);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "draw_target_end");
    api->spine_pop_target(GP(target), GP(holder));
}
PATCH_FUNC(0x809f0900, word(0xd503237f), body(0xe4a2e921246d60b8), aapcs, none, spine_agl_index_mesh_draw, orig, as(x0, indices), as(x1, holder), as(w2, primitive), as(w3, instances)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, indices, holder, primitive, instances);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "agl_index_mesh_draw");
    const int checked = spine_check_game("agl_index_mesh_draw", 0, holder, 0, 0);
    if (checked) {
        guest_orig(orig, indices, holder, primitive, instances);
        spine_check_dry();
    }
    api->spine_draw_indices(GP(indices), GP(holder), primitive, instances);
    if (checked) spine_check_end();
}
PATCH_FUNC(0x809f0a20, word(0xb9810808), body(0x768fff4160073b86), aapcs, none, spine_agl_vertex_array_buffers_bind, orig, as(x0, array), as(x1, holder)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, array, holder);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "agl_vertex_array_buffers_bind");
    const int checked = spine_check_game("agl_vertex_array_buffers_bind", 0, holder, 0, 0);
    if (checked) {
        guest_orig(orig, array, holder);
        spine_check_dry();
    }
    api->spine_bind_vertex_buffers(GP(array), GP(holder));
    if (checked) spine_check_end();
}
PATCH_FUNC(0x809f1180, word(0xd503237f), body(0x703f249a9028ba51), aapcs, none, spine_vertex_states_bind, orig, as(x0, array), as(x1, holder)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, array, holder);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "vertex_states_bind");
    const int checked = spine_check_game("vertex_states_bind", 0, holder, 0, 0);
    if (checked) {
        guest_orig(orig, array, holder);
        spine_check_dry();
    }
    api->spine_bind_vertex_states(GP(array), GP(holder));
    if (checked) spine_check_end();
}
PATCH_FUNC(0x809ebc00, word(0xf9400808), body(0x16b04eac745a27ad), aapcs, none, spine_draw_barrier, orig, as(x0, target), as(x1, holder), as(x2, stages)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, target, holder, stages);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "draw_barrier");
    const int checked = spine_check_game("draw_barrier", 0, holder, 0, 0);
    if (checked) {
        guest_orig(orig, target, holder, stages);
        spine_check_dry();
    }
    api->spine_barrier(GP(target), GP(holder), GP(stages));
    if (checked) spine_check_end();
}
PATCH_FUNC(0x80265760, word(0xd503237f), body(0xdf5073be64a4a463), aapcs, none, spine_draw_set_render_targets, orig, guest(0x8353a290, 0x8025d9f0), sp, as(x0, buffer), as(x1, holder), as(w2, flags), as(w3, keep)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, buffer, holder, flags, keep);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "draw_set_render_targets");
    uint64_t use[3] = {0};
    const int checked = spine_check_game("draw_set_render_targets", 0, holder, 0, 0);
    if (checked) {
        check_keep_targets(buffer);
        use[0] = check_use_values(api, buffer);
        guest_orig(orig, buffer, holder, flags, keep);
        spine_check_dry();
        use[1] = check_use_values(api, buffer);
    }
    api->spine_set_targets(GP(buffer), GP(holder), flags, keep);
    if (!checked) return;
    use[2] = check_use_values(api, buffer);
    const int shared = spine_check_shared();
    if (spine_check_end()) {
        hos_log("spine check: targets differ: use values %llx before the game's, %llx before libs', %llx after; %d kept places shared with another thread",
                (unsigned long long)use[0], (unsigned long long)use[1], (unsigned long long)use[2], shared);
        spine_check_print_kept();
    }
}
PATCH_FUNC(0x809ebaf0, word(0xd503237f), body(0xa3b337702dccbe79), aapcs, none, spine_draw_targets_begin, orig, guest(0x8025dae0, 0x802801f0), sp, as(x0, buffer), as(x1, holder), as(x2, unused), as(w3, flags)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, buffer, holder, unused, flags);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "draw_targets_begin");
    const int checked = spine_check_game("draw_targets_begin", 0, holder, 0, 0);
    if (checked) {
        check_keep_targets(buffer);
        guest_orig(orig, buffer, holder, unused, flags);
        spine_check_dry();
    }
    api->spine_begin_targets(GP(buffer), GP(holder), flags);
    if (checked) spine_check_end();
}
PATCH_FUNC(0x80265350, word(0xf9429009), body(0xb60937f393befbc4), aapcs, none, spine_draw_viewport, orig, guest(0x8025dae0, 0x802801f0), sp, as(x0, view), as(x1, holder)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, view, holder);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "draw_viewport");
    const int checked = spine_check_game("draw_viewport", 0, holder, 0, 0);
    if (checked) {
        if (G64(view + VIEW_BUFFER)) check_keep_targets(G64(view + VIEW_BUFFER));
        guest_orig(orig, view, holder);
        spine_check_dry();
    }
    api->spine_begin_view(GP(view), GP(holder));
    if (checked) spine_check_end();
}
PATCH_FUNC(0x800656b0, word(0xd503237f), body(0x28ec7115e1c0529d), aapcs, x0, spine_desc_texture_slot_b, orig, as(x0, manager), as(x1, id)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        return guest_orig(orig, manager, id);
    }
    static volatile int32_t n;
    count_call(&n, "desc_texture_slot_b");
    return (uint64_t)(uintptr_t)api->spine_texture_handle_take(GP(manager), GP(id));
}
PATCH_FUNC(0x80065880, word(0xd503237f), body(0x3b7b278b4e8f7e88), aapcs, none, spine_desc_texture_slot_c, orig, as(x0, shape), as(x1, builder)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, shape, builder);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "desc_texture_slot_c");
    api->spine_texture_builder_set(GP(shape), GP(builder));
}
PATCH_FUNC(0x80064920, word(0xd503237f), body(0x6ef2acf1d929e05b), aapcs, x0, spine_desc_register_texture, orig, as(x0, manager), as(x1, texture), as(x2, view), as(x3, name)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        return guest_orig(orig, manager, texture, view, name);
    }
    static volatile int32_t n;
    count_call(&n, "desc_register_texture");
    return (uint32_t)api->spine_texture_register(GP(manager), GP(texture), GP(view), GP(name));
}
PATCH_FUNC(0x80557420, word(0xd503237f), body(0x0134b4cb29cc661c), aapcs, none, spine_desc_deferred_free_drain, orig, as(x0, manager), as(w1, list)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, manager, list);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "desc_deferred_free_drain");
    api->spine_textures_drain(GP(manager), list);
}
PATCH_FUNC(0x80057c40, word(0xd503237f), body(0x175e367afdcc8c93), aapcs, none, spine_texdata_init_from_desc_b, orig, as(x0, shape)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, shape);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "texdata_init_from_desc_b");
    api->spine_texture_measure(GP(shape));
}
PATCH_FUNC(0x80064180, word(0xd503237f), body(0x0ec395458fca5055), aapcs, none, spine_dta_resize_a, orig, as(x0, texture)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, texture);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "dta_resize_a");
    api->spine_texture_reset_swizzle(GP(texture));
}
PATCH_FUNC(0x80065b10, word(0xd503237f), body(0x4b898a6ce186c092), aapcs, none, spine_dta_alloc_b, orig, as(x0, texture), as(x1, memory), as(w2, flags)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, texture, memory, flags);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "dta_alloc_b");
    api->spine_texture_set_memory(GP(texture), GP(memory), flags);
}
PATCH_FUNC(0x800634b0, word(0xd503237f), body(0xc7633136fc343149), aapcs, none, spine_desc_reregister, orig, as(x0, texture), as(x1, view), as(w2, forced)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, texture, view, forced);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "desc_reregister");
    api->spine_texture_reregister(GP(texture), GP(view), forced);
}
PATCH_FUNC(0x834bf750, word(0xd503237f), body(0xa23784e57b226092), aapcs, x0, spine_desc_register_view, orig, as(x0, manager), as(x1, memory), as(x2, shape), as(x3, view), as(x4, name)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        return guest_orig(orig, manager, memory, shape, view, name);
    }
    static volatile int32_t n;
    count_call(&n, "desc_register_view");
    return (uint32_t)api->spine_texture_view_register(GP(manager), GP(memory), GP(shape), GP(view), GP(name));
}
PATCH_FUNC(0x800662e0, word(0xd503237f), body(0x3e5959cff405c491), aapcs, x0, spine_texview_mip_chain_register, orig, as(x0, image), as(x1, holder), as(w2, location), as(w3, slot)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        return guest_orig(orig, image, holder, location, slot);
    }
    static volatile int32_t n;
    count_call(&n, "texview_mip_chain_register");
    return (uint32_t)api->spine_image_bind(GP(image), GP(holder), location, (int32_t)slot);
}
PATCH_FUNC(0x80667d20, word(0xd503237f), body(0x1718034e14793f5e), aapcs, none, spine_system_texture_table_write, orig, as(x0, view), as(w1, table)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, view, table);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "system_texture_table_write");
    api->spine_system_textures_write(GP(view), table);
}
PATCH_FUNC(0x802a6d70, word(0xd503237f), body(0x89a1ab223732a9cc), aapcs, none, spine_texture_sampler_update, orig, as(x0, sampler), as(w1, dirty)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, sampler, dirty);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "texture_sampler_update");
    api->spine_texture_sampler_update(GP(sampler), dirty);
}
PATCH_FUNC(0x834c1070, word(0xb8bfc008), body(0x44a40d8d128a5949), aapcs, x0, spine_texture_sampler_refresh, orig, as(x0, state), as(x1, sampler)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        return guest_orig(orig, state, sampler);
    }
    static volatile int32_t n;
    count_call(&n, "texture_sampler_refresh");
    return (uint32_t)api->spine_texture_sampler_refresh(GP(state), GP(sampler));
}
PATCH_FUNC(0x802a6e80, word(0xd503237f), body(0xc8fef86e3a51e6b4), aapcs, x0, spine_sampler_desc_register, orig, as(x0, manager), as(x1, desc), as(x2, name)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        return guest_orig(orig, manager, desc, name);
    }
    static volatile int32_t n;
    count_call(&n, "sampler_desc_register");
    return (uint32_t)api->spine_sampler_register(GP(manager), GP(desc), GP(name));
}
PATCH_FUNC(0x80ce3570, word(0xd503237f), body(0xf39654b25eef4c65), aapcs, x0, spine_sampler_register_at, orig, as(x0, manager), as(w1, index), as(x2, desc), as(w3, hash), as(x4, name)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        return guest_orig(orig, manager, index, desc, hash, name);
    }
    static volatile int32_t n;
    count_call(&n, "sampler_register_at");
    return (uint32_t)api->spine_sampler_register_at(GP(manager), index, GP(desc), hash, GP(name));
}
PATCH_FUNC(0x802a6cc0, word(0x79c00008), body(0x88280809e37988cf), aapcs, none, spine_sampler_release, orig, as(x0, id)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, id);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "sampler_release");
    api->spine_sampler_release(GP(id));
}
PATCH_FUNC(0x806569a0, word(0xd503237f), body(0x76ef9c2f02c56f62), aapcs, none, spine_shader_program_create, orig, guest(0x8353a610), sp, as(x0, program)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, program);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "shader_program_create");
    api->spine_program_create(GP(program));
}
PATCH_FUNC(0x80654d70, word(0xd503237f), body(0x0556f8c21a70ba2d), aapcs, none, spine_program_resolve, orig, guest(0x8353a610), sp, as(x0, program), as(w1, dirty)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, program, dirty);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "program_resolve");
    api->spine_program_resolve(GP(program), dirty);
}
PATCH_FUNC(0x802a8fc0, word(0xd503237f), body(0x591d5e6086a0e086), aapcs, none, spine_ubo_ring_16mb, orig, sp, as(x0, result), as(x1, data), as(x2, size)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, result, data, size);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "ubo_ring_16mb");
    G64(result) = (uint64_t)(uintptr_t)api->spine_uniform_ring_allocate(GP(data), size);
}
PATCH_FUNC(0x809e8270, word(0xd503237f), body(0xc628da9aeebfc4cd), aapcs, none, spine_texture_sampler_set, orig, sp, as(x0, sampler), as(x1, texture)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, sampler, texture);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "texture_sampler_set");
    api->spine_sampler_show(GP(sampler), GP(texture), 0);
}
PATCH_FUNC(0x8093b8b0, word(0xd503237f), body(0x314c1c4538b51bbd), aapcs, none, spine_texture_sampler_init, orig, sp, as(x0, sampler), as(x1, texture)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, sampler, texture);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "texture_sampler_init");
    api->spine_sampler_show(GP(sampler), GP(texture), 1);
}
PATCH_FUNC(0x802b6720, word(0xf0025f48), body(0x759866851357db24), aapcs, none, spine_texture_sampler_show_default, orig, sp, as(x0, sampler)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, sampler);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "texture_sampler_show_default");
    api->spine_sampler_show_default(GP(sampler));
}
PATCH_FUNC(0x802b2020, word(0xd503237f), body(0x65ebb1f7c9a4e182), aapcs, none, spine_texture_image_set, orig, sp, as(x0, image), as(x1, texture), as(w2, level), as(w3, layer)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, image, texture, level, layer);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "texture_image_set");
    api->spine_image_show(GP(image), GP(texture), level, layer);
}
PATCH_FUNC(0x809ec680, word(0xd503237f), body(0xf6600d21934c4e67), aapcs, none, spine_color_target_set, orig, sp, as(x0, target), as(x1, texture), as(w2, level), as(w3, layer)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, target, texture, level, layer);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "color_target_set");
    api->spine_target_show(GP(target), GP(texture), level, layer);
}
PATCH_FUNC(0x809ecae0, word(0xd503237f), body(0x1657d5b0a34e2835), aapcs, none, spine_depth_target_set, orig, sp, as(x0, target), as(x1, texture), as(w2, level), as(w3, layer)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, target, texture, level, layer);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "depth_target_set");
    api->spine_target_show(GP(target), GP(texture), level, layer);
}
PATCH_FUNC(0x8028c7b0, word(0xd503237f), body(0xc42c93a56e1c420e), aapcs, none, spine_color_target_init, orig, sp, as(x0, target), as(x1, texture), as(w2, level), as(w3, layer)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, target, texture, level, layer);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "color_target_init");
    api->spine_target_init(GP(target), GP(texture), level, layer, 0);
}
PATCH_FUNC(0x80264e70, word(0xd503237f), body(0x7c3b58f1bdbba9aa), aapcs, none, spine_depth_target_init, orig, sp, as(x0, target), as(x1, texture), as(w2, level), as(w3, layer)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, target, texture, level, layer);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "depth_target_init");
    api->spine_target_init(GP(target), GP(texture), level, layer, 1);
}
PATCH_FUNC(0x806650d0, word(0xd503237f), body(0x1ebafa0690c7dc53), aapcs, none, spine_frame_compute_list_begin, orig, sp, as(x0, holder), as(x1, parent), as(w2, kind), as(w3, options), as(w4, sort_key)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, holder, parent, kind, options, sort_key);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "frame_compute_list_begin");
    api->spine_compute_list_begin(GP(holder), GP(parent), kind, options, (int32_t)sort_key);
}
PATCH_FUNC(0x8067e030, word(0xb9400808), body(0xb91581b5c027ff7f), aapcs, none, spine_depth_grid_end, orig, sp, as(x0, buffer), as(x1, holder), as(w2, has_xlu)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, buffer, holder, has_xlu);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "depth_buffer_effects_end");
    const int alternate = spine_alternate_begin("depth_buffer_effects_end");
    if (alternate == 1) guest_orig(orig, buffer, holder, has_xlu);
    else api->spine_depth_grid_end(GP(buffer), GP(holder), (uint32_t)has_xlu);
    if (alternate) spine_alternate_end();
}
PATCH_FUNC(0x8067e350, word(0xd503237f), body(0x9c6c2578a5c731ce), aapcs, none, spine_depth_grid_pass_bind, orig, guest(0x8353e5d0, 0x834bc160), sp, as(x0, grid), as(x1, holder), as(x2, program), as(w3, view)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, grid, holder, program, view);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "depth_grid_pass_bind");
    const int checked = spine_check_game("depth_grid_pass_bind", 0, holder, 0, 0);
    if (checked) {
        guest_orig(orig, grid, holder, program, view);
        spine_check_dry();
    }
    api->spine_depth_grid_bind(GP(grid), GP(holder), GP(program), (int32_t)view);
    if (checked) spine_check_end();
}
PATCH_FUNC(0x8025dae0, word(0xd503237f), body(0xefcfdb5bbaadd24f), aapcs, none, spine_pass_set_rt_b, orig, guest(0x8025dae0, 0x802801f0), sp, as(x0, buffer), as(x1, holder)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, buffer, holder);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "pass_set_rt_b");
    const int checked = spine_check_game("pass_set_rt_b", 0, holder, 0, 0);
    if (checked) {
        check_keep_targets(buffer);
        guest_orig(orig, buffer, holder);
        spine_check_dry();
    }
    api->spine_begin_targets(GP(buffer), GP(holder), 0);
    if (checked) spine_check_end();
}
PATCH_FUNC(0x80263b60, word(0xd503237f), body(0x7ee00549dedf4e86), aapcs, none, spine_pass_clear_helper, orig, sp, as(x0, buffer), as(x1, holder), as(w2, index), as(w3, flags), as(x4, color), as(w5, stencil), as(x6, viewport), as(w7, unused), as(s0, depth)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, buffer, holder, index, flags, color, stencil, viewport, unused, depth);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "pass_clear_helper");
    const int checked = spine_check_game("pass_clear_helper", 0, holder, 0, 0);
    if (checked) {
        check_keep_targets(buffer);
        guest_orig(orig, buffer, holder, index, flags, color, stencil, viewport, unused, depth);
        spine_check_dry();
    }
    api->spine_clear_target(GP(buffer), GP(holder), (int32_t)index, flags, GP(color), (int32_t)stencil, GP(viewport), depth);
    if (checked) spine_check_end();
}
PATCH_FUNC(0x8028f500, word(0xd503237f), body(0x6074f3fb9c8cec5a), aapcs, none, spine_pass_rt_setup, orig, guest(0x8025dae0, 0x802801f0), sp, as(x0, buffer), as(x1, holder), as(x2, viewport), as(w3, flags), as(w4, clear_flags), as(x5, values)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, buffer, holder, viewport, flags, clear_flags, values);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "pass_rt_setup");
    uint64_t use[2] = {0};
    const int checked = spine_check_game("pass_rt_setup", 0, holder, 0, 0);
    if (checked) {
        check_keep_targets(buffer);
        use[0] = check_use_values(api, buffer);
        guest_orig(orig, buffer, holder, viewport, flags, clear_flags, values);
        spine_check_dry();
        use[1] = check_use_values(api, buffer);
    }
    api->spine_set_up_targets(GP(buffer), GP(holder), GP(viewport), flags, clear_flags, GP(values));
    if (checked && spine_check_end())
        hos_log("spine check: pass_rt_setup: use values %llx before the game's, %llx before libs', %llx after", (unsigned long long)use[0],
                (unsigned long long)use[1], (unsigned long long)check_use_values(api, buffer));
}
PATCH_FUNC(0x8028ffc0, word(0xd503237f), body(0xa052b55ef3ef1e80), aapcs, none, spine_agl_quad_texture_draw, orig, guest(0x8353a610), sp, as(x0, holder), as(x1, program), as(x2, draw)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, holder, program, draw);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "agl_quad_texture_draw");
    const int checked = spine_check_game("agl_quad_texture_draw", 0, holder, 0, 0);
    if (checked) {
        guest_orig(orig, holder, program, draw);
        spine_check_dry();
    }
    api->spine_draw_texture(GP(holder), GP(program), GP(draw));
    if (checked) spine_check_end();
}
PATCH_FUNC(0x8028fd90, word(0xd503237f), body(0x88c3fd5f991e7bbe), aapcs, none, spine_reduced_texture_draw, orig, guest(0x8353a610), sp, as(x0, holder), as(x1, draw), as(w2, reduction), as(s0, value)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, holder, draw, reduction, value);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "f_8028fd90");
    const int checked = spine_check_game("f_8028fd90", 0, holder, 0, 0);
    if (checked) {
        guest_orig(orig, holder, draw, reduction, value);
        spine_check_dry();
    }
    api->spine_draw_reduced_texture(GP(holder), GP(draw), reduction, value);
    if (checked) spine_check_end();
}
PATCH_FUNC(0x8066bec0, word(0xd503237f), body(0x0c8a0649990f1eec), aapcs, none, spine_pass_deferred_lighting, orig, guest(0x8353a610, 0x8025dae0, 0x802801f0), sp, as(x0, pass), as(x1, holder), as(x2, unused), as(x3, input)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, pass, holder, unused, input);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "pass_deferred_lighting");
    const int alternate = spine_alternate_begin("pass_deferred_lighting");
    if (alternate == 1) guest_orig(orig, pass, holder, unused, input);
    else api->spine_deferred_lighting(GP(pass), GP(holder), GP(input));
    if (alternate) spine_alternate_end();
}
PATCH_FUNC(0x809ed4d0, word(0x39423408), body(0xd1625b0859568871), aapcs, none, spine_lens_flare_occlusion, orig, guest(0x8353a610, 0x8025dae0),
           sp, as(x0, occlusion), as(x1, holder), as(w2, view), as(x3, depth)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, occlusion, holder, view, depth);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "lens_flare_occlusion");
    const int alternate = spine_alternate_begin("lens_flare_occlusion");
    if (alternate == 1) guest_orig(orig, occlusion, holder, view, depth);
    else api->spine_lens_flare_occlusion(GP(occlusion), GP(holder), view, GP(depth));
    if (alternate) spine_alternate_end();
}
PATCH_FUNC(0x809d0690, word(0xd503237f), body(0x9462bfc0d27f479b), aapcs, none, spine_lens_flare, orig, guest(0x8353a610, 0x8025dae0, 0x802801f0, 0x8356dd10),
           sp, as(x0, flare), as(x1, holder), as(w2, view), as(x3, buffer), as(x4, viewport), as(x5, flare_view), as(x6, occlusion)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, flare, holder, view, buffer, viewport, flare_view, occlusion);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "lens_flare");
    const int alternate = spine_alternate_begin("lens_flare");
    if (alternate == 1) guest_orig(orig, flare, holder, view, buffer, viewport, flare_view, occlusion);
    else api->spine_lens_flare(GP(flare), GP(holder), view, GP(buffer), GP(viewport), GP(occlusion));
    if (alternate) spine_alternate_end();
}
PATCH_FUNC(0x8026a9e0, word(0xd503237f), body(0xab432c14da866584), aapcs, none, spine_pass_bloom_detect, orig,
           guest(0x8353a610, 0x8025dae0, 0x802801f0, 0x8354c2e0), sp, as(x0, bloom), as(x1, holder), as(w2, view), as(x3, argument), as(w4, is_kept)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, bloom, holder, view, argument, is_kept);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "pass_bloom_detect");
    const int alternate = spine_alternate_begin("pass_bloom_detect");
    if (alternate == 1) guest_orig(orig, bloom, holder, view, argument, is_kept);
    else api->spine_bloom(GP(bloom), GP(holder), view, GP(argument), is_kept);
    if (alternate) spine_alternate_end();
}
PATCH_FUNC(0x80280270, word(0xd503237f), body(0x107f8a362fbba03a), aapcs, none, spine_pass_dof, orig,
           guest(0x8353a610, 0x8025dae0, 0x802801f0), sp, as(x0, stage), as(x1, holder), as(x2, draw)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, stage, holder, draw);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "pass_dof");
    const int alternate = spine_alternate_begin("pass_dof");
    if (alternate == 1) guest_orig(orig, stage, holder, draw);
    else api->spine_dof(GP(stage), GP(holder), GP(draw));
    if (alternate) spine_alternate_end();
}
PATCH_FUNC(0x8028ca00, word(0xd503237f), body(0x6d0bb761a2c371fe), aapcs, none, spine_pass_skin_shading, orig, guest(0x8353a610, 0x8025dae0, 0x802801f0, 0x8028a2a0), sp, as(x0, pass), as(x1, holder), as(x2, view), as(x3, config)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, pass, holder, view, config);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "pass_skin_shading");
    const int alternate = spine_alternate_begin("pass_skin_shading");
    if (alternate == 1) guest_orig(orig, pass, holder, view, config);
    else api->spine_skin_shading(GP(pass), GP(holder), GP(view), GP(config));
    if (alternate) spine_alternate_end();
}
PATCH_FUNC(0x80669b80, word(0xd503237f), body(0x11361c533a51cc86), aapcs, none, spine_pass_wet_mask, orig, guest(0x8353a610, 0x8025dae0, 0x802801f0), sp, as(x0, pass), as(x1, holder), as(w2, view_slot), as(x3, input)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, pass, holder, view_slot, input);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "pass_wet_mask");
    const int alternate = spine_alternate_begin("pass_wet_mask");
    if (alternate == 1) guest_orig(orig, pass, holder, view_slot, input);
    else api->spine_wet_mask(GP(pass), GP(holder), (uint32_t)view_slot, GP(input));
    if (alternate) spine_alternate_end();
}
PATCH_FUNC(0x8360b600, word(0xd503237f), body(0xfd6367f077409705), aapcs, none, spine_pass_reflection, orig, guest(0x8353a610, 0x8025dae0, 0x802801f0), sp, as(x0, reflection), as(x1, holder), as(w2, view_slot), as(x3, buffer)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, reflection, holder, view_slot, buffer);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "pass_reflection");
    const int alternate = spine_alternate_begin("pass_reflection");
    if (alternate == 1) guest_orig(orig, reflection, holder, view_slot, buffer);
    else api->spine_reflection(GP(reflection), GP(holder), (uint32_t)view_slot, GP(buffer));
    if (alternate) spine_alternate_end();
}
PATCH_FUNC(0x8113f120, word(0xd503237f), body(0xbf6505d63c3cad63), aapcs, none, spine_blit_copy, orig, guest(0x8353a610, 0x8025dae0, 0x802801f0), sp, as(x0, holder), as(x1, draw)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, holder, draw);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "blit_copy");
    const int alternate = spine_alternate_begin("blit_copy");
    if (alternate == 1) guest_orig(orig, holder, draw);
    else api->spine_blit_copy(GP(holder), GP(draw));
    if (alternate) spine_alternate_end();
}
PATCH_FUNC(0x8360c100, word(0xb982e809), body(0xcc285e2c73a7dbd5), aapcs, none, spine_reflection_channels, orig, as(x0, reflection), as(x8, channels)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, reflection, channels);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "pass_reflection_channels");
    api->spine_reflection_channels(GP(reflection), GP(channels));
}
PATCH_FUNC(0x80658660, word(0x39703008), body(0x3a7bfc473f909ed9), aapcs, none, spine_light_visibility, orig, guest(0x8353a610), sp, as(x0, shadows), as(x1, holder), as(x2, input)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, shadows, holder, input);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "light_visibility_pass");
    const int alternate = spine_alternate_begin("light_visibility_pass");
    if (alternate == 1) guest_orig(orig, shadows, holder, input);
    else api->spine_light_visibility(GP(shadows), GP(holder), GP(input));
    if (alternate) spine_alternate_end();
}
const hr_host_api *frame_spine_any(void);   /* frame_spine.c */
/* (also in the game's version of a checked function: the maps' sizes are libs') */
PATCH_FUNC(0x802640a0, word(0xd503237f), body(0x85bf43162063b4ea), aapcs, none, spine_shadow_map, orig, guest(0x8353a610, 0x8025dae0, 0x802801f0), sp, as(x0, map), as(x1, holder), as(w2, mode)) {
    const hr_host_api *api = frame_spine_any();
    if (!api) {
        guest_orig(orig, map, holder, mode);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "pass_local_shadow_depth");
    api->spine_shadow_map(GP(map), GP(holder), (uint32_t)mode);
}
/* (what calls a pass key's member function: it holds a copy of draw_bias_per_shape 0x831e5d50, which it runs in its place) */
PATCH_FUNC(0x806ae220, word(0xf9400408), body(0xac9b563d9857b935), aapcs, none, spine_shadow_bias, orig, as(x0, call), as(x1, draw)) {
    const hr_host_api *api = G64(call + 0x10) == CODE_PTR(f_draw_bias_per_shape) && G64(call + 0x18) == 0 && G64(call + 8) ? frame_spine() : NULL;
    if (!api) {
        guest_orig(orig, call, draw);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "draw_bias_per_shape");
    api->spine_shadow_bias((void *)G64(call + 8), GP(draw));
}
PATCH_FUNC(0x806ae3a0, word(0xb9401428), body(0x67bcc6fc32b0f374), aapcs, none, spine_static_shadow_bias, orig, as(x0, shadows), as(x1, draw)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, shadows, draw);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "f_806ae3a0");
    api->spine_static_shadow_bias(GP(shadows), GP(draw));
}
PATCH_FUNC(0x8065dca0, word(0x39492008), body(0x4dade391f0636538), aapcs, x0, spine_light_prepass_textures, orig, sp, as(x0, receiver), as(x1, holder), as(w2, slot), as(w3, width), as(w4, height)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        return guest_orig(orig, receiver, holder, slot, width, height);
    }
    static volatile int32_t n;
    count_call(&n, "pass_shadow_prepass_light");
    return (uint64_t)(uintptr_t)api->spine_light_prepass_textures(GP(receiver), GP(holder), slot, width, height);
}

/* ---- agl's DynamicTextureAllocator (frame_spine.c says who owns the transient textures) */
uint64_t dta_alloc_libs(const hr_host_api *api, uint64_t caller, uint64_t dta, uint64_t holder, uint64_t desc, uint64_t flags);
const hr_host_api *frame_spine_started(void);
extern volatile int64_t nvn_texture_inits, nvn_texture_inits_dta;
PATCH_FUNC(0x8005ed00, word(0xd503237f), body(0xa0d86942ab307816), aapcs, x0, spine_dta_alloc,
           orig, guest(0x802737a0, 0x8093dc50, 0x80c49380), as(x0, dta), as(x1, holder), as(x2, desc), as(x3, flags), as(x30, lr), sp) {
    const hr_host_api *api = frame_spine_any();
    if (api) return dta_alloc_libs(api, lr, dta, holder, desc, flags);
    uint64_t entry = 0;
    if (!target_patch || !target_patch->before_alloc(lr, dta, desc, flags, &entry)) entry = guest_orig(orig);
    if (target_patch) target_patch->gave(entry);
    return entry;
}
PATCH_FUNC(0x802737a0, word(0xd503237f), body(0x2ec356fee2c2fb11), aapcs, none, spine_dta_free,
           orig, guest(0x802737a0, 0x8093dc50), as(x0, dta), as(x1, entry), as(x30, lr), sp) {
    const hr_host_api *api = frame_spine_any();
    if (api) api->spine_dta_free(GP(dta), GP(entry));
    else if (!target_patch || !target_patch->before_free(lr, dta, entry)) guest_orig(orig);
}
/* (hooks.c, at each present) libs' places: a line every 600 presents, with the figures of rt_slots.c's */
void dta_frame(void) {
    const hr_host_api *api = frame_spine_started();
    if (!api) return;
    static int64_t present, last_present, last_inits, last_dta_inits;
    static hr_texture_places last;
    api->spine_texture_places_present();
    if (++present % 600) return;
    hr_texture_places t;
    api->spine_texture_places(&t);
    const int64_t inits = nvn_texture_inits, dta_inits = nvn_texture_inits_dta;
    const double frames = (double)(present - last_present);
#define PER_FRAME(field) ((double)(t.field - last.field) / frames)
#define MB(field) ((unsigned long long)(t.field >> 20))
#define ALL(field) ((unsigned long long)t.field)
    hos_log("rt slots: libs, %u slots (%u busy), %llu MB (peak %llu) of %llu; a frame: %.1f allocs, %.1f placed, %.2f slots made, %.1f texture "
            "inits (%.1f by the allocator) | all: %llu slots made, %llu evicted, %llu targets outside the slots; parking: %u parked, %llu "
            "parked in all, %llu handed back, %llu released, %llu slots taken from parked entries; %llu MB held at a present at most since "
            "the last line, %llu MB backed", t.slots, t.used_slots, MB(slot_size), MB(peak_slot_size), MB(range_size), PER_FRAME(allocations),
            PER_FRAME(placed), PER_FRAME(slots_made), (double)(inits - last_inits) / frames, (double)(dta_inits - last_dta_inits) / frames,
            ALL(slots_made), ALL(evicted), ALL(outside), t.parked_now, ALL(parked), ALL(given_again), ALL(released), ALL(stolen),
            MB(peak_held_size), MB(backed_size));
#undef PER_FRAME
#undef MB
#undef ALL
    last = t, last_present = present, last_inits = inits, last_dta_inits = dta_inits;
}

/* ---- nn::gfx's buffers and memory pools, and the effects' buffers in them ---- */
PATCH_FUNC(0x80905130, word(0xd503237f), body(0x5f5a54db07bb18d8), aapcs, none, gfx_buffer_init, orig, sp, as(x0, buffer), as(x1, device), as(x2, info), as(x3, pool), as(x4, offset)) {
    const hr_host_api *api = frame_spine();
    if (!api) guest_orig(orig, buffer, device, info, pool, offset);
    else api->spine_gfx_buffer_init(GP(buffer), GP(device), *(const uint32_t *)GP(info), GP(*(const uint64_t *)GP(pool)), (int64_t)offset);
}
PATCH_FUNC(0x8093d2e0, word(0xd503237f), body(0xc9adbdfb4a8ea0ef), aapcs, none, gfx_buffer_finalize, orig, sp, as(x0, buffer)) {
    const hr_host_api *api = frame_spine();
    if (!api) guest_orig(orig, buffer);
    else api->spine_gfx_buffer_finalize(GP(buffer));
}
PATCH_FUNC(0x8079cb90, word(0xd503237f), body(0x6a4278b27ea3bf75), aapcs, none, gfx_pool_finalize, orig, sp, as(x0, pool)) {
    const hr_host_api *api = frame_spine();
    if (!api) guest_orig(orig, pool);
    else api->spine_gfx_pool_finalize(GP(pool));
}
PATCH_FUNC(0x812bcdf0, word(0xd503237f), body(0x9031e0a5e4deb118), aapcs, none, vfx_emitter_buffer_init, orig, sp, as(x0, buffer), as(x1, device), as(x2, mapped), as(x3, address), as(x4, extra),
                as(x5, size), as(w6, copies), as(w7, usage)) {
    const hr_host_api *api = frame_spine();
    if (!api) guest_orig(orig, buffer, device, mapped, address, extra, size, copies, usage);
    else api->spine_vfx_emitter_buffer_init(GP(buffer), GP(device), GP(mapped), address, extra, (int64_t)size, (int32_t)copies, usage);
}
/* (the last argument, a name for the debugger, is on the stack: the game's version runs with none) */
PATCH_FUNC(0x812bcb50, word(0xd503237f), body(0x97a8551371a8f797), aapcs, none, vfx_buffer_init, orig, sp, as(x0, buffer), as(x1, device), as(x2, pool),
           as(x3, type), as(x4, offset), as(x5, size), as(x6, copies), as(x7, usage)) {
    const hr_host_api *api = frame_spine();
    if (!api) guest_orig(orig, buffer, device, pool, type, offset, size, copies, usage);
    else api->spine_vfx_buffer_init(GP(buffer), GP(device), GP(pool), (uint32_t)type, (int64_t)offset, size, (int32_t)copies, (uint32_t)usage);
}
PATCH_FUNC(0x812bcca0, word(0xd503237f), body(0xf7fd3aaddf1a51a1), aapcs, none, vfx_buffer_finalize, orig, sp, as(x0, buffer)) {
    const hr_host_api *api = frame_spine();
    if (!api) guest_orig(orig, buffer);
    else api->spine_vfx_buffer_finalize(GP(buffer));
}
