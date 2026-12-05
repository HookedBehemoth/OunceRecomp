/* Game patch: the 2D layouts of the translated frame (docs/graphics/ui.md): with hr.spine, libs' code (libs/src/ui2d) draws
   them instead of the game's. Off: the game's own functions */
#include "hos.h"
#include "os.h"
#include "patches.h"
#include "nvn_pool_role.h"
#include "rx_nvn.h"
#include "image_symbols.h"
#include "../../../hrhost/hr_host.h"

const hr_host_api *frame_spine(void);   /* frame_spine.c */

/* (a line at the first call and at each 100,000th) */
static void count_call(volatile int32_t *n, const char *what) {
    const int32_t k = os_atomic_inc(n);
    if (k % 100000 == 1) hos_log("frame spine: %s: %d calls by libs", what, k);
}

/* A layer's item that is a layout */
PATCH_FUNC(0x802f3ae0, word(0xd503237f), body(0x135eaacf1ff79c20), aapcs, none, ui_layout_draw, orig, as(x0, drawer), as(x1, info), as(x2, commands)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, drawer, info, commands);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "ui_layout_draw");
    api->spine_ui_layout_draw(GP(drawer), GP(info), GP(commands));
}

PATCH_FUNC(0x8155e9c0, word(0xd503237f), body(0xc51352d17ad52ae6), aapcs, none, ui_constants_write, orig, as(x0, block), as(x1, ring), as(x2, alignment), as(x8, out)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, block, ring, alignment);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "ui_constants_write");
    api->spine_ui_constants_write(GP(block), GP(ring), alignment, GP(out));
}

PATCH_FUNC(0x802f2ba0, word(0xd503237f), body(0x84e7c37432b3fa7a), aapcs, none, ui_view_constants, orig, as(x0, view), as(x1, ring)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, view, ring);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "ui_view_constants");
    api->spine_ui_view_constants(GP(view), GP(ring));
}

PATCH_FUNC(0x81519e90, word(0xd503237f), body(0x31fcf8b837c84890), aapcs, none, ui_picture_masks, orig, as(x0, picture), as(x1, ring)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, picture, ring);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "ui_picture_masks");
    api->spine_ui_picture_masks(GP(picture), GP(ring));
}

PATCH_FUNC(0x81532340, word(0xb9809c08), body(0xbace752d1e04b0bf), aapcs, none, ui_text_glyphs, orig, as(x0, glyphs), as(x1, ring)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, glyphs, ring);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "ui_text_glyphs");
    api->spine_ui_text_glyphs(GP(glyphs), GP(ring));
}

PATCH_FUNC(0x815419c0, word(0xd503237f), body(0x617c73f76e907c8d), aapcs, none, ui_effect_constants, orig, as(x0, effects), as(x1, ring), as(w2, buffer)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, effects, ring, buffer);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "ui_effect_constants");
    api->spine_ui_effect_constants(GP(effects), GP(ring), (int32_t)buffer);
}

PATCH_FUNC(0x80451ba0, word(0xd503237f), body(0x84fa3c5381205521), aapcs, none, shader_params_update, orig, as(x0, params), as(w1, buffer)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, params, buffer);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "shader_params_update");
    api->spine_shader_params(GP(params), (int32_t)buffer);
}

/* ---- The constants' memory ---- */
#define CONSTANTS_AT 0xe20   /* (in the drawing's resources) */
#define HALF_AT 0x228
PATCH_FUNC(0x80f6a950, word(0xd503237f), body(0x25ec9ef18c98e21d), aapcs, none, ui_constants_memory, orig, as(x0, memory), as(x1, heap), as(x2, sizes)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, memory, heap, sizes);
        return;
    }
    hos_log("frame spine: the 2D constants' memory by libs: 2 x 0x%llx", (unsigned long long)G64(sizes + 8));
    nvn_pool_role_begin(NVN_POOL_ROLE_DYNAMIC, "the 2D constants' memory");   /* (as pools.c's two rows inside the game's) */
    api->spine_ui_constants_memory(GP(memory), GP(heap), GP(sizes));
    nvn_pool_role_end();
}

/* As the screens begin: the other half is written from now on (0x837a1a60), and its memory is empty */
PATCH_AT(0x837a1aec, word(0x4b0902a9), instead, w9, ui_constants_swap, as(x20, resources), as(x21, one), as(x9, frame)) {
    const uint32_t game = (uint32_t)(one - frame);   /* sub w9, w21, w9; the game's store after it writes the returned value */
    const hr_host_api *api = frame_spine();
    if (!api) return game;
    static volatile int32_t n;
    count_call(&n, "ui_constants_swap");
    const uint8_t *half = (const uint8_t *)GP(resources + CONSTANTS_AT + HALF_AT);
    api->spine_ui_constants_swap(GP(resources + CONSTANTS_AT));
    return *half;
}

PATCH_FUNC(0x8156abc0, word(0x9100a008), body(0x9d206a72cb4ec2f0), aapcs, none, ui_ring_empty, orig, as(x0, ring)) {
    const hr_host_api *api = frame_spine();
    if (!api) guest_orig(orig, ring);
    else api->spine_ui_ring_empty(GP(ring));
}

PATCH_FUNC(0x8156ab70, word(0x91004008), body(0x68c45ec1869a0ba7), aapcs, none, ui_scratch_empty, orig, as(x0, scratch)) {
    const hr_host_api *api = frame_spine();
    if (!api) guest_orig(orig, scratch);
    else api->spine_ui_scratch_empty(GP(scratch));
}

/* ---- The text boxes' glyph textures ---- */
volatile int64_t ui_glyph_cells, ui_glyph_uploads;   /* (assets.c's line) */
#define GLYPHS_TEXELS 0xf0
#define GLYPHS_WIDTH 0x140   /* (then height, x, y, the row's height) */

PATCH_FUNC(0x8152f260, word(0xd503237f), body(0x46a868717ff42f20), aapcs, none, ui_glyphs_make, orig, as(x0, texture), as(x1, info)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, texture, info);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "ui_glyphs_make");
    api->spine_ui_glyphs_make(GP(texture), GP(info));
}

PATCH_FUNC(0x8152f430, word(0xd503237f), body(0x6632b4e212eae6d9), aapcs, none, ui_glyphs_end, orig, as(x0, texture), as(x1, info)) {
    const hr_host_api *api = frame_spine();
    if (!api) guest_orig(orig, texture, info);
    else api->spine_ui_glyphs_end(GP(texture), GP(info));
}

PATCH_FUNC(0x8152f4d0, word(0x39402008), body(0x047e789ec32390d5), aapcs, none, ui_glyphs_begin, orig, as(x0, texture)) {
    const hr_host_api *api = frame_spine();
    if (!api) guest_orig(orig, texture);
    else api->spine_ui_glyphs_begin_plots(GP(texture));
}

PATCH_FUNC(0x8152f520, word(0x39402008), body(0xfee8973629694fcf), aapcs, none, ui_glyphs_unmap, orig, as(x0, texture)) {
    const hr_host_api *api = frame_spine();
    if (api) {
        if (api->spine_ui_glyphs_end_plots(GP(texture))) os_atomic_inc(&ui_glyph_uploads);
        return;
    }
    const uint64_t memory = G64(texture + GLYPHS_TEXELS);
    const uint32_t width = G32(texture + GLYPHS_WIDTH), height = G32(texture + GLYPHS_WIDTH + 4),
                   rows = G32(texture + GLYPHS_WIDTH + 0xc) + G32(texture + GLYPHS_WIDTH + 0x10);
    nvn_tex t;
    if (memory && rows && nvn_tex_live_at(memory, &t)) {
        const NVNcopyRegion r = {0, 0, 0, (int)width, (int)(rows < height ? rows : height), 1};
        rx_direct()->texels(GPU_TEXELS_GLYPH, &t, 0, 0, &r, GP(memory), width, 0);
        os_atomic_inc(&ui_glyph_uploads);
    }
    guest_orig(orig, texture);
}

PATCH_FUNC(0x81539300, word(0xd503237f), body(0xee537395c207a3f6), aapcs, none, ui_glyphs_plot, orig, as(x0, texture), as(x1, picture), as(x2, record),
           as(w3, missing), as(x4, style), as(x5, sizes), as(w6, character)) {
    const hr_host_api *api = frame_spine();
    os_atomic_inc(&ui_glyph_cells);
    const uint64_t place = record + 0x10;
    if (!api) {
        guest_orig(orig, texture, picture, record, missing, style, sizes, character);
        return;
    }
    api->spine_ui_glyphs_plot(GP(texture), GP(picture), GP(place), (int)(missing & 1), GP(style), GP(sizes), (int)character);
}
