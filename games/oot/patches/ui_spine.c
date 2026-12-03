/* Game patch: the 2D layouts of the translated frame (docs/graphics/ui.md): with hr.spine, libs' code (libs/src/ui2d) draws
   them instead of the game's. Off: the game's own functions */
#include "hos.h"
#include <stdlib.h>
#include <string.h>
#include "os.h"
#include "patches.h"
#include "nvn_pool_role.h"
#include "rx_nvn.h"
#include "image_symbols.h"
#include "spine_check.h"
#include "../../../hrhost/hr_host.h"

const hr_host_api *frame_spine(void);   /* frame_spine.c */

/* (a line at the first call and at each 100,000th) */
static void count_call(volatile int32_t *n, const char *what) {
    const int32_t k = os_atomic_inc(n);
    if (k % 100000 == 1) hos_log("frame spine: %s: %d calls by libs", what, k);
}

/* A layer's item that is a layout */
PATCH_FUNC(0x802f3ae0, word(0xd503237f), body(0x135eaacf1ff79c20), aapcs, none, ui_layout_draw, orig, sp, as(x0, drawer), as(x1, info), as(x2, commands)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, drawer, info, commands);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "ui_layout_draw");
    const int alternate = spine_alternate_begin_for("ui_layout_draw", drawer);
    if (alternate == 1) guest_orig(orig, drawer, info, commands);
    else api->spine_ui_layout_draw(GP(drawer), GP(info), GP(commands));
    if (alternate) spine_alternate_end();
}

/* ---- The constants ----
   hr.spine_check: the game's version writes, libs' writes after it (to other memory of the frame's: what the shaders read is
   then libs'), and the bytes are compared */
static int is_checked(volatile int32_t *n) {   /* (one call in 16, so the memory does not run full) */
    return spine_check_control() == 1 && spine_check_mode() == SPINE_CHECK_OFF && os_atomic_inc(n) % 16 == 0;
}
typedef struct { const char *what; volatile int32_t runs, differ; volatile int64_t bytes; } compared;
static void compare(compared *c, const void *game, const void *libs, size_t size) {
    c->bytes += (int64_t)size;
    if (memcmp(game, libs, size)) {
        const int32_t k = os_atomic_inc(&c->differ);
        size_t at = 0;
        while (((const uint8_t *)game)[at] == ((const uint8_t *)libs)[at]) at++;
        if (k <= 20) hos_log("spine check: %s DIFFERS at byte 0x%zx of 0x%zx", c->what, at, size);
    }
    const int32_t k = os_atomic_inc(&c->runs);
    if (k % 2000 == 1 || (k < 2000 && k % 50 == 0)) hos_log("spine check: %s: %d compared, %d differ, %lld bytes", c->what, k, c->differ, (long long)c->bytes);
}
static const void *ring_data(const hr_host_api *api, uint64_t ring, uint64_t address) { return api->spine_ui_ring_data(GP(ring), address); }

#define BLOCK_FLAGS 0x630
#define TEXTURES_AT 0x80   /* (in the storage part; 0x48 for each) */
static void compare_constants(compared *c, const hr_host_api *api, uint64_t ring, const uint64_t game[3], const uint64_t libs[3], uint32_t textures) {
    const uint32_t offset = (uint32_t)game[2], size = (uint32_t)(game[2] >> 32);
    compare(c, &game[2], &libs[2], 8);
    if (game[2] != libs[2]) return;
    const uint8_t *a = ring_data(api, ring, game[0]), *b = ring_data(api, ring, libs[0]);
    const uint32_t gap = offset + TEXTURES_AT + textures * 0x48, after = gap + (textures & 1 ? 8 : 0);
    compare(c, a, b, 0x40);
    compare(c, a + offset, b + offset, gap - offset);
    compare(c, a + after, b + after, offset + size - after);
}
PATCH_FUNC(0x8155e9c0, word(0xd503237f), body(0xc51352d17ad52ae6), aapcs, none, ui_constants_write, orig, sp, as(x0, block), as(x1, ring), as(x2, alignment), as(x8, out)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, block, ring, alignment);
        return;
    }
    static volatile int32_t n, k;
    static compared c = {"ui constants"};
    count_call(&n, "ui_constants_write");
    uint64_t game[3];
    const int checked = is_checked(&k);
    if (checked) {
        guest_orig(orig, block, ring, alignment);
        memcpy(game, GP(out), sizeof game);
    }
    api->spine_ui_constants_write(GP(block), GP(ring), alignment, GP(out));
    if (checked) compare_constants(&c, api, ring, game, GP(out), *(const uint32_t *)GP(block + BLOCK_FLAGS) & 7);
}
/* A view's block */
#define VIEW_ADDRESS 0x98
#define VIEW_SIZE 0x90
PATCH_FUNC(0x802f2ba0, word(0xd503237f), body(0x84e7c37432b3fa7a), aapcs, none, ui_view_constants, orig, sp, as(x0, view), as(x1, ring)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, view, ring);
        return;
    }
    static volatile int32_t n, k;
    static compared c = {"ui view constants"};
    count_call(&n, "ui_view_constants");
    const int checked = is_checked(&k);
    if (checked) guest_orig(orig, view, ring);
    const uint64_t game = G64(view + VIEW_ADDRESS);
    api->spine_ui_view_constants(GP(view), GP(ring));
    if (checked) compare(&c, ring_data(api, ring, game), ring_data(api, ring, G64(view + VIEW_ADDRESS)), VIEW_SIZE);
}
/* A picture's masks */
#define MASK_SIZE 0x40
PATCH_FUNC(0x81519e90, word(0xd503237f), body(0x31fcf8b837c84890), aapcs, none, ui_picture_masks, orig, sp, as(x0, picture), as(x1, ring)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, picture, ring);
        return;
    }
    static volatile int32_t n, k;
    static compared c = {"ui picture masks"};
    static const uint32_t s_address[2] = {0x58, 0xb0}, s_used[2] = {0x6a, 0xc2};
    count_call(&n, "ui_picture_masks");
    const int checked = (*(const uint8_t *)GP(picture + s_used[0]) == 1 || *(const uint8_t *)GP(picture + s_used[1]) == 1) && is_checked(&k);
    if (checked) guest_orig(orig, picture, ring);
    const uint64_t game[2] = {G64(picture + s_address[0]), G64(picture + s_address[1])};
    api->spine_ui_picture_masks(GP(picture), GP(ring));
    for (int i = 0; checked && i < 2; i++)
        if (*(const uint8_t *)GP(picture + s_used[i]) == 1)
            compare(&c, ring_data(api, ring, game[i]), ring_data(api, ring, G64(picture + s_address[i])), MASK_SIZE);
}
/* A text box's characters */
#define GLYPHS_ADDRESS 0x68
#define GLYPHS_COUNT 0x9c
#define GLYPH_SIZE 0xe0
PATCH_FUNC(0x81532340, word(0xb9809c08), body(0xbace752d1e04b0bf), aapcs, none, ui_text_glyphs, orig, sp, as(x0, glyphs), as(x1, ring)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, glyphs, ring);
        return;
    }
    static volatile int32_t n, k;
    static compared c = {"ui text glyphs"};
    count_call(&n, "ui_text_glyphs");
    const int32_t count = *(const int32_t *)GP(glyphs + GLYPHS_COUNT);
    const int checked = count != 0 && is_checked(&k);
    if (checked) guest_orig(orig, glyphs, ring);
    const uint64_t game = G64(glyphs + GLYPHS_ADDRESS);
    api->spine_ui_text_glyphs(GP(glyphs), GP(ring));
    if (checked) compare(&c, ring_data(api, ring, game), ring_data(api, ring, G64(glyphs + GLYPHS_ADDRESS)), (size_t)count * GLYPH_SIZE);
}
/* The effects' blocks */
#define EFFECT_SHAPES 0xb90
#define EFFECT_SHAPE_COUNT 11   /* (three times three, the filter's, the picture's) */
#define SHAPE_CONSTANTS 0x120
#define SHAPE_TEXTURES 0x13c
#define EFFECT_BLOCKS 0xd50
#define EFFECT_BLOCK_SIZE 0x110
#define EFFECT_BLOCK_ADDRESS 0xf8
#define EFFECT_BLOCK_DATA 0xf4
PATCH_FUNC(0x815419c0, word(0xd503237f), body(0x617c73f76e907c8d), aapcs, none, ui_effect_constants, orig, sp, as(x0, effects), as(x1, ring), as(w2, buffer)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, effects, ring, buffer);
        return;
    }
    static volatile int32_t n, k;
    static compared c = {"ui effect shapes"}, blocks = {"ui effect blocks"};
    static const uint32_t s_flags[4] = {0x109c, 0x10b4, 0x10d0, 0x10f8};
    count_call(&n, "ui_effect_constants");
    uint32_t on = 0;
    for (int i = 0; i < 4; i++) on |= *(const uint32_t *)GP(effects + s_flags[i]) & 1;
    const int checked = on && is_checked(&k);
    uint64_t game[EFFECT_SHAPE_COUNT][3] = {{0}}, block[3] = {0};
    if (checked) {
        guest_orig(orig, effects, ring, buffer);
        for (int i = 0; i < EFFECT_SHAPE_COUNT; i++) {
            const uint64_t shape = G64(effects + EFFECT_SHAPES + 8 * (uint64_t)i);
            if (shape) memcpy(game[i], GP(shape + SHAPE_CONSTANTS), sizeof game[i]);
        }
        for (int i = 0; i < 3; i++) block[i] = G64(effects + EFFECT_BLOCKS + EFFECT_BLOCK_SIZE * (uint64_t)i + EFFECT_BLOCK_ADDRESS);
    }
    api->spine_ui_effect_constants(GP(effects), GP(ring), (int32_t)buffer);
    for (int i = 0; checked && i < EFFECT_SHAPE_COUNT; i++) {
        const uint64_t shape = G64(effects + EFFECT_SHAPES + 8 * (uint64_t)i);
        if (!shape || G64(shape + SHAPE_CONSTANTS) == game[i][0]) continue;   /* (not written) */
        compare_constants(&c, api, ring, game[i], GP(shape + SHAPE_CONSTANTS), *(const uint32_t *)GP(shape + SHAPE_TEXTURES) & 7);
    }
    for (int i = 0; checked && i < 3; i++) {
        const uint64_t now = G64(effects + EFFECT_BLOCKS + EFFECT_BLOCK_SIZE * (uint64_t)i + EFFECT_BLOCK_ADDRESS);
        if (now != block[i]) compare(&blocks, ring_data(api, ring, block[i]), ring_data(api, ring, now), EFFECT_BLOCK_DATA);
    }
}
/* The shader options of a material (3D models' too) */
#define PARAMS_WORDS 0x60
#define PARAMS_CHANGED 0x58
#define PARAMS_BUFFER_COUNT 0x68
#define PARAMS_WORD_COUNT 0x6c
#define PARAMS_BITS 0x74
#define PARAMS_SIZE 0x78
PATCH_FUNC(0x80451ba0, word(0xd503237f), body(0x84fa3c5381205521), aapcs, none, shader_params_update, orig, sp, as(x0, params), as(w1, buffer)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, params, buffer);
        return;
    }
    static volatile int32_t n;
    static compared c = {"shader options' state"}, data = {"shader options' block"};
    count_call(&n, "shader_params_update");
    const uint32_t words = *(const uint32_t *)GP(params + PARAMS_WORD_COUNT), buffers = *(const uint32_t *)GP(params + PARAMS_BUFFER_COUNT);
    const uint64_t size = G64(params + 0x48), state_size = 4ull * words * buffers;
    const int due = ((*(const uint8_t *)GP(params + PARAMS_BITS) & 1) || (*(const uint8_t *)GP(params + PARAMS_BITS + 1) >> (buffer & 31) & 1));
    if (!due || !size || state_size > 256 || words * 4 > 64 || size > 1024 || spine_check_control() != 1 || spine_check_mode() != SPINE_CHECK_OFF) {
        api->spine_shader_params(GP(params), (int32_t)buffer);
        return;
    }
    uint8_t before[256], after[256], own[PARAMS_SIZE], own_after[PARAMS_SIZE], changed[64], block_before[1024], block_after[1024];
    uint8_t *state = GP(G64(params + PARAMS_WORDS)), *all = GP(G64(params + PARAMS_CHANGED));
    const uint64_t handle_owner = G64(params + 0x40) + 0x48ull * buffer;
    const uint64_t ring[5] = {handle_owner, 0, 0, 0, 0};   /* (a ring of one block: only for where it is) */
    uint8_t *block = (uint8_t *)(uintptr_t)api->spine_ui_ring_data(ring, 0);
    if ((uintptr_t)block < 0x1000000) {   /* (a model's, not set up yet) */
        api->spine_shader_params(GP(params), (int32_t)buffer);
        return;
    }
    memcpy(before, state, state_size), memcpy(own, GP(params), sizeof own), memcpy(changed, all, words * 4), memcpy(block_before, block, size);
    guest_orig(orig, params, buffer);
    memcpy(after, state, state_size), memcpy(own_after, GP(params), sizeof own), memcpy(block_after, block, size);
    memcpy(state, before, state_size), memcpy(GP(params), own, sizeof own), memcpy(all, changed, words * 4), memcpy(block, block_before, size);
    api->spine_shader_params(GP(params), (int32_t)buffer);
    compare(&c, after, state, state_size);
    compare(&c, own_after, GP(params), sizeof own);
    compare(&data, block_after, block, size);
}

/* ---- The constants' memory ---- */
#define POOL_FLAGS 0x110
#define POOL_FLAGS_SIZE 0x10
#define BUFFERS_AT 0x120
#define BUFFER_SIZE 0x48
#define RINGS_AT 0x1b0
#define RING_STRIDE 0x30
#define RING_ADDRESS 8
#define RING_SIZES 0x18   /* (size, alignment, used) */
#define SCRATCH_SIZES 0x218   /* (size, used) */
#define HALVES 2
#define HALF_AT 0x228
#define CONSTANTS_AT 0xe20   /* (in the drawing's resources) */
/* hr.spine_check: the game makes a second memory, and all that is not an address is compared, and the halves' distance */
static void compare_memory(const uint8_t *game, const uint8_t *libs) {
    static compared flags = {"ui memory: pool flags"}, buffers = {"ui memory: buffer flags"}, rings = {"ui memory: ring sizes"},
                    scratch = {"ui memory: scratch sizes"}, distance = {"ui memory: distance of the halves"};
    compare(&flags, game + POOL_FLAGS, libs + POOL_FLAGS, POOL_FLAGS_SIZE);
    uint64_t at[HALVES][2];
    for (int i = 0; i < HALVES; i++) {
        compare(&buffers, game + BUFFERS_AT + i * BUFFER_SIZE, libs + BUFFERS_AT + i * BUFFER_SIZE, 8);
        compare(&rings, game + RINGS_AT + i * RING_STRIDE + RING_SIZES, libs + RINGS_AT + i * RING_STRIDE + RING_SIZES, 0x18);
        memcpy(&at[i][0], game + RINGS_AT + i * RING_STRIDE + RING_ADDRESS, 8);
        memcpy(&at[i][1], libs + RINGS_AT + i * RING_STRIDE + RING_ADDRESS, 8);
    }
    const uint64_t between[2] = {at[1][0] - at[0][0], at[1][1] - at[0][1]};
    compare(&distance, &between[0], &between[1], 8);
    compare(&scratch, game + SCRATCH_SIZES, libs + SCRATCH_SIZES, 0x10);
    hos_log("spine check: ui memory: compared with a second one the game made");
}
PATCH_FUNC(0x80f6a950, word(0xd503237f), body(0x25ec9ef18c98e21d), aapcs, none, ui_constants_memory, orig, sp, as(x0, memory), as(x1, heap), as(x2, sizes)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, memory, heap, sizes);
        return;
    }
    hos_log("frame spine: the 2D constants' memory by libs: 2 x 0x%llx", (unsigned long long)G64(sizes + 8));
    nvn_pool_role_begin(NVN_POOL_ROLE_DYNAMIC, "the 2D constants' memory");   /* (as pools.c's two rows inside the game's) */
    api->spine_ui_constants_memory(GP(memory), GP(heap), GP(sizes));
    nvn_pool_role_end();
    if (spine_check_control() == 1) {
        static _Alignas(16) uint8_t second[0x240];
        guest_orig(orig, (uint64_t)(uintptr_t)second, heap, sizes);
        compare_memory(second, GP(memory));
    }
}
/* As the screens begin: the other half is written from now on (0x837a1a60), and its memory is empty */
PATCH_AT(0x837a1aec, word(0x4b0902a9), instead, w9, ui_constants_swap, as(x20, resources), as(x21, one), as(x9, frame)) {
    const uint32_t game = (uint32_t)(one - frame);   /* sub w9, w21, w9; the game's store after it writes the returned value */
    const hr_host_api *api = frame_spine();
    if (!api) return game;
    static compared c = {"ui memory: half"};
    static volatile int32_t n;
    count_call(&n, "ui_constants_swap");
    const uint8_t *half = (const uint8_t *)GP(resources + CONSTANTS_AT + HALF_AT);
    api->spine_ui_constants_swap(GP(resources + CONSTANTS_AT));
    if (spine_check_control() == 1) {
        const uint8_t expected = (uint8_t)game;
        compare(&c, &expected, half, 1);
    }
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

/* ---- The text boxes' glyph textures ----
   Off: the game plots into the texture's memory, and its used rows go to the texture as it unmaps the memory */
volatile int64_t ui_glyph_cells, ui_glyph_uploads;   /* (assets.c's line) */
#define GLYPHS_SIZE 0x158
#define GLYPHS_MADE 8
#define GLYPHS_TEXELS 0xf0
#define GLYPHS_VIEW_OBJECT 0x110
#define GLYPHS_WIDTH 0x140   /* (then height, x, y, the row's height) */
#define PLACE_SIZE 0x10
PATCH_FUNC(0x8152f260, word(0xd503237f), body(0x46a868717ff42f20), aapcs, none, ui_glyphs_make, orig, sp, as(x0, texture), as(x1, info)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, texture, info);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "ui_glyphs_make");
    api->spine_ui_glyphs_make(GP(texture), GP(info));
    static volatile int32_t k;
    const int32_t slot = spine_check_control() == 1 ? os_atomic_inc(&k) : 9;
    if (slot <= 8) {   /* (the game's own, beside it; it stays) */
        static _Alignas(16) uint8_t second[8][GLYPHS_SIZE + 8];
        static compared view = {"ui glyphs: view"}, sizes = {"ui glyphs: sizes"};
        uint8_t *game = second[slot & 7];
        memset(game, 0, GLYPHS_SIZE);
        guest_orig(orig, (uint64_t)(uintptr_t)game, info);
        compare(&view, game + GLYPHS_VIEW_OBJECT, GP(texture + GLYPHS_VIEW_OBJECT), GLYPHS_WIDTH - GLYPHS_VIEW_OBJECT);
        compare(&sizes, game + GLYPHS_WIDTH, GP(texture + GLYPHS_WIDTH), 0x14);
        hos_log("spine check: ui glyphs: a texture made beside libs' (%d x %d)", G32(texture + GLYPHS_WIDTH),
                G32(texture + GLYPHS_WIDTH + 4));
    }
}
PATCH_FUNC(0x8152f430, word(0xd503237f), body(0x6632b4e212eae6d9), aapcs, none, ui_glyphs_end, orig, sp, as(x0, texture), as(x1, info)) {
    const hr_host_api *api = frame_spine();
    if (!api) guest_orig(orig, texture, info);
    else api->spine_ui_glyphs_end(GP(texture), GP(info));
}
PATCH_FUNC(0x8152f4d0, word(0x39402008), body(0x047e789ec32390d5), aapcs, none, ui_glyphs_begin, orig, sp, as(x0, texture)) {
    const hr_host_api *api = frame_spine();
    if (!api) guest_orig(orig, texture);
    else api->spine_ui_glyphs_begin_plots(GP(texture));
}
PATCH_FUNC(0x8152f520, word(0x39402008), body(0xfee8973629694fcf), aapcs, none, ui_glyphs_unmap, orig, sp, as(x0, texture)) {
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
PATCH_FUNC(0x81539300, word(0xd503237f), body(0xee537395c207a3f6), aapcs, none, ui_glyphs_plot, orig, sp, as(x0, texture), as(x1, picture), as(x2, record),
           as(w3, missing), as(x4, style), as(x5, sizes), as(w6, character)) {
    const hr_host_api *api = frame_spine();
    os_atomic_inc(&ui_glyph_cells);
    const uint64_t place = record + 0x10;
    if (!api) {
        guest_orig(orig, texture, picture, record, missing, style, sizes, character);
        return;
    }
    /* hr.spine_check: the game plots into memory of the check's, and the cell, the place and the packing are compared */
    static volatile int32_t k;
    static _Thread_local _Alignas(16) uint8_t copy[GLYPHS_SIZE + 8], memory[1 << 20], game_place[PLACE_SIZE];
    const uint32_t width = G32(texture + GLYPHS_WIDTH), height = G32(texture + GLYPHS_WIDTH + 4);
    const int checked = spine_check_control() == 1 && os_atomic_inc(&k) % 2 == 0 && (uint64_t)width * height <= sizeof memory && *(const uint8_t *)GP(texture + GLYPHS_MADE);
    if (checked) {
        memcpy(copy, GP(texture), GLYPHS_SIZE);
        const uint8_t *now = api->spine_ui_glyphs_texels(GP(texture));
        if (now) memcpy(memory, now, (size_t)width * height);
        else memset(memory, 0, (size_t)width * height);
        *(uint64_t *)(copy + GLYPHS_TEXELS) = (uint64_t)(uintptr_t)memory;
        uint8_t before[PLACE_SIZE];
        memcpy(before, GP(place), PLACE_SIZE);
        guest_orig(orig, (uint64_t)(uintptr_t)copy, picture, record, missing, style, sizes, character);
        memcpy(game_place, GP(place), PLACE_SIZE);
        memcpy(GP(place), before, PLACE_SIZE);
    }
    api->spine_ui_glyphs_plot(GP(texture), GP(picture), GP(place), (int)(missing & 1), GP(style), GP(sizes), (int)character);
    if (checked) {
        static compared texels = {"ui glyphs: texels"}, places = {"ui glyphs: places"}, packing = {"ui glyphs: packing"},
                        boxes = {"ui glyphs: texels of missing characters"};
        const uint8_t *libs = api->spine_ui_glyphs_texels(GP(texture));
        if (libs) compare(missing & 1 ? &boxes : &texels, memory, libs, (size_t)width * height);
        compare(&places, game_place, GP(place), PLACE_SIZE);
        compare(&packing, copy + GLYPHS_WIDTH, GP(texture + GLYPHS_WIDTH), 0x14);
    }
}
