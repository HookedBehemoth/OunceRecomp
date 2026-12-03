/* Game patch: the drawing helpers of the translated frame (docs/graphics/seam/frame-spine.md): with hr.spine, libs'
   functions (libs/src/agl/agl_DrawRecord.cpp) instead of the game's. Off: the game's own functions */
#include "hos.h"
#include "os.h"
#include "patches.h"
#include "renderer.h"
#include "../../../hrhost/hr_host.h"

const hr_host_api *frame_spine(void);   /* frame_spine.c */

/* (a line at the first call and at each 100,000th) */
static void count_call(volatile int32_t *n, const char *what) {
    const int32_t k = os_atomic_inc(n);
    if (k % 100000 == 1) hos_log("frame spine: %s: %d calls by libs", what, k);
}

PATCH_FUNC(0x802a2bf0, word(0xb2091be9), body(0x42c61cdd973edb1b), aapcs, none, spine_draw_state_init, orig, as(x0, state)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, state);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "draw_state_init");
    api->spine_init_state(GP(state));
}
PATCH_FUNC(0x802a2fc0, word(0xd503237f), body(0x3df4ea84416d2faa), aapcs, none, spine_draw_state_blend, orig, as(x0, state), as(x1, holder)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, state, holder);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "draw_state_blend");
    api->spine_apply_state(GP(state), GP(holder));
}
PATCH_FUNC(0x802a1760, word(0xd503237f), body(0x1dbbab54ad95f22b), aapcs, none, spine_shader_program_bind, orig, guest(0x80654d70), sp, as(x0, program), as(x1, holder)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, program, holder);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "shader_program_bind");
    api->spine_bind_program(GP(program), GP(holder));
}
PATCH_FUNC(0x80654cc0, word(0xb8bfc008), body(0x0a8fc1861fb10e22), aapcs, w0, spine_program_resolve_dirty, orig, guest(0x80654d70), sp, as(x0, dirty), as(x1, program)) {
    const hr_host_api *api = frame_spine();
    if (!api) return (uint32_t)guest_orig(orig, dirty, program);
    static volatile int32_t n;
    count_call(&n, "program_resolve_dirty");
    return api->spine_resolve_program(GP(dirty), GP(program));
}
PATCH_FUNC(0x802a67c0, word(0xd503237f), body(0x2f4d8d6152ccfe14), aapcs, w0, spine_shader_program_texture_bind, orig, guest(0x80654d70, 0x802a6d70), sp, as(x0, program), as(x1, holder), as(w2, slot), as(x3, sampler)) {
    const hr_host_api *api = frame_spine();
    if (!api) return (uint32_t)guest_orig(orig, program, holder, slot, sampler);
    static volatile int32_t n;
    count_call(&n, "shader_program_texture_bind");
    return api->spine_bind_texture(GP(program), GP(holder), slot, GP(sampler));
}
PATCH_FUNC(0x8029f590, word(0xd503237f), body(0x55242cb5a0c61df1), aapcs, w0, spine_ubo_object_bind_uniform, orig, guest(0x8353e5d0, 0x834bc160), sp, as(x0, block), as(x1, holder), as(x2, location), as(w3, element)) {
    const hr_host_api *api = frame_spine();
    if (!api) return (uint32_t)guest_orig(orig, block, holder, location, element);
    /* (the location by pointer; ubo_object_bind takes the word itself) */
    static volatile int32_t n;
    count_call(&n, "ubo_object_bind_uniform");
    return api->spine_bind_block(GP(block), GP(holder), *(const uint32_t *)GP(location), (int32_t)element);
}
PATCH_FUNC(0x80296c30, word(0xd503237f), body(0x840e73d84268e710), aapcs, w0, spine_ubo_object_bind, orig, guest(0x8353e5d0, 0x834bc160), sp, as(x0, block), as(x1, holder), as(w2, location), as(w3, element)) {
    const hr_host_api *api = frame_spine();
    if (!api) return (uint32_t)guest_orig(orig, block, holder, location, element);
    static volatile int32_t n;
    count_call(&n, "ubo_object_bind");
    return api->spine_bind_block(GP(block), GP(holder), location, (int32_t)element);
}
PATCH_FUNC(0x802a46e0, word(0xd503237f), body(0xaf9f538d67ae596a), aapcs, none, spine_draw_viewport_scissor, orig, as(x0, viewport), as(x1, holder), as(x2, buffer)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, viewport, holder, buffer);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "draw_viewport_scissor");
    api->spine_set_viewport(GP(viewport), GP(holder), GP(buffer));
}
PATCH_FUNC(0x802aa8f0, word(0xd503237f), body(0x363998e39985beee), aapcs, none, spine_draw_target_push, orig, guest(0x8025dae0, 0x802801f0), sp, as(x0, holder), as(x1, target), as(x2, name)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, holder, target, name);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "draw_target_push");
    api->spine_push_target(GP(holder), GP(target), GP(name));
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
    api->spine_draw_indices(GP(indices), GP(holder), primitive, instances);
}
PATCH_FUNC(0x809f0a20, word(0xb9810808), body(0x768fff4160073b86), aapcs, none, spine_agl_vertex_array_buffers_bind, orig, as(x0, array), as(x1, holder)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, array, holder);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "agl_vertex_array_buffers_bind");
    api->spine_bind_vertex_buffers(GP(array), GP(holder));
}
PATCH_FUNC(0x809f1180, word(0xd503237f), body(0x703f249a9028ba51), aapcs, none, spine_vertex_states_bind, orig, as(x0, array), as(x1, holder)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, array, holder);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "vertex_states_bind");
    api->spine_bind_vertex_states(GP(array), GP(holder));
}
PATCH_FUNC(0x809ebc00, word(0xf9400808), body(0x16b04eac745a27ad), aapcs, none, spine_draw_barrier, orig, as(x0, target), as(x1, holder), as(x2, stages)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, target, holder, stages);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "draw_barrier");
    api->spine_barrier(GP(target), GP(holder), GP(stages));
}
PATCH_FUNC(0x80265760, word(0xd503237f), body(0xdf5073be64a4a463), aapcs, none, spine_draw_set_render_targets, orig, guest(0x8353a290, 0x8025d9f0), sp, as(x0, buffer), as(x1, holder), as(w2, flags), as(w3, keep)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, buffer, holder, flags, keep);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "draw_set_render_targets");
    api->spine_set_targets(GP(buffer), GP(holder), flags, keep);
}
PATCH_FUNC(0x809ebaf0, word(0xd503237f), body(0xa3b337702dccbe79), aapcs, none, spine_draw_targets_begin, orig, guest(0x8025dae0, 0x802801f0), sp, as(x0, buffer), as(x1, holder), as(x2, unused), as(w3, flags)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, buffer, holder, unused, flags);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "draw_targets_begin");
    api->spine_begin_targets(GP(buffer), GP(holder), flags);
}
PATCH_FUNC(0x80265350, word(0xf9429009), body(0xb60937f393befbc4), aapcs, none, spine_draw_viewport, orig, guest(0x8025dae0, 0x802801f0), sp, as(x0, view), as(x1, holder)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, view, holder);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "draw_viewport");
    api->spine_begin_view(GP(view), GP(holder));
}
