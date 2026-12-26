/* Game patch: the 2D layouts of the translated frame (libs/docs/ui2d.md): libs' code (libs/src/ui2d) draws
   them instead of the game's. Off: the game's own functions */
#include "hos.h"
#include "os.h"
#include "patches.h"
#include "rx_nvn.h"
#include "image_symbols.h"
#include "../../../hrhost/hr_host.h"

/* ---- The constants' memory ---- */
#define CONSTANTS_AT 0xe20   /* (in the drawing's resources) */
#define HALF_AT 0x228
PATCH_FUNC(0x80f6a950, word(0xd503237f), body(0x25ec9ef18c98e21d), aapcs, none, ui_constants_memory, as(x0, memory), as(x1, heap), as(x2, sizes)) {
    hr_host_spine_ui_constants_memory(GP(memory), GP(heap), GP(sizes));
}

/* As the screens begin: the other half is written from now on (0x837a1a60), and its memory is empty */
PATCH_AT(0x837a1aec, word(0x4b0902a9), instead, w9, ui_constants_swap, as(x20, resources), as(x21, one), as(x9, frame)) {
    const uint32_t game = (uint32_t)(one - frame);   /* sub w9, w21, w9; the game's store after it writes the returned value */
    const uint8_t *half = (const uint8_t *)GP(resources + CONSTANTS_AT + HALF_AT);
    hr_host_spine_ui_constants_swap(GP(resources + CONSTANTS_AT));
    return *half;
}

/* ---- The text boxes' glyph textures ---- */
static volatile int64_t ui_glyph_cells, ui_glyph_uploads;

/* (hooks.c, at each present) the glyph work of the last 600 (the smoke test's glyph_up) */
void ui_glyphs_present(void) {
    static long long presents;
    static int64_t last[2];
    if (++presents % 600) return;
    const int64_t now[2] = {ui_glyph_cells, ui_glyph_uploads};
    hos_log("assets: glyphs over the last 600 presents: %lld cells, %lld uploads", (long long)(now[0] - last[0]), (long long)(now[1] - last[1]));
    last[0] = now[0], last[1] = now[1];
}

PATCH_FUNC(0x8152f520, word(0x39402008), body(0xfee8973629694fcf), aapcs, none, ui_glyphs_unmap, as(x0, texture)) {
    if (hr_host_spine_ui_glyphs_end_plots(GP(texture))) os_atomic_inc(&ui_glyph_uploads);
}

PATCH_FUNC(0x81539300, word(0xd503237f), body(0xee537395c207a3f6), aapcs, none, ui_glyphs_plot, as(x0, texture), as(x1, picture), as(x2, record),
           as(w3, missing), as(x4, style), as(x5, sizes), as(w6, character)) {
    os_atomic_inc(&ui_glyph_cells);
    const uint64_t place = record + 0x10;
    hr_host_spine_ui_glyphs_plot(GP(texture), GP(picture), GP(place), (int)(missing & 1), GP(style), GP(sizes), (int)character);
}
