/* Game patch: the 2D layouts of the translated frame (docs/graphics/ui.md): libs' code (libs/src/ui2d) draws
   them instead of the game's. Off: the game's own functions */
#include "hos.h"
#include "os.h"
#include "patches.h"
#include "nvn_pool_role.h"
#include "rx_nvn.h"
#include "image_symbols.h"
#include "../../../hrhost/hr_host.h"


/* (a line at the first call and at each 100,000th) */
static void count_call(volatile int32_t *n, const char *what) {
    const int32_t k = os_atomic_inc(n);
    if (k % 100000 == 1) hos_log("frame spine: %s: %d calls by libs", what, k);
}








/* ---- The constants' memory ---- */
#define CONSTANTS_AT 0xe20   /* (in the drawing's resources) */
#define HALF_AT 0x228
PATCH_FUNC(0x80f6a950, word(0xd503237f), body(0x25ec9ef18c98e21d), aapcs, none, ui_constants_memory, as(x0, memory), as(x1, heap), as(x2, sizes)) {
    hos_log("frame spine: the 2D constants' memory by libs: 2 x 0x%llx", (unsigned long long)G64(sizes + 8));
    nvn_pool_role_begin(NVN_POOL_ROLE_DYNAMIC, "the 2D constants' memory");   /* (the game's body's allocator pool, as pools.c's) */
    hr_host_spine_ui_constants_memory(GP(memory), GP(heap), GP(sizes));
    nvn_pool_role_end();
}

/* As the screens begin: the other half is written from now on (0x837a1a60), and its memory is empty */
PATCH_AT(0x837a1aec, word(0x4b0902a9), instead, w9, ui_constants_swap, as(x20, resources), as(x21, one), as(x9, frame)) {
    const uint32_t game = (uint32_t)(one - frame);   /* sub w9, w21, w9; the game's store after it writes the returned value */
    static volatile int32_t n;
    count_call(&n, "ui_constants_swap");
    const uint8_t *half = (const uint8_t *)GP(resources + CONSTANTS_AT + HALF_AT);
    hr_host_spine_ui_constants_swap(GP(resources + CONSTANTS_AT));
    return *half;
}



/* ---- The text boxes' glyph textures ---- */
volatile int64_t ui_glyph_cells, ui_glyph_uploads;   /* (assets.c's line) */




PATCH_FUNC(0x8152f520, word(0x39402008), body(0xfee8973629694fcf), aapcs, none, ui_glyphs_unmap, as(x0, texture)) {
    if (hr_host_spine_ui_glyphs_end_plots(GP(texture))) os_atomic_inc(&ui_glyph_uploads);
}

PATCH_FUNC(0x81539300, word(0xd503237f), body(0xee537395c207a3f6), aapcs, none, ui_glyphs_plot, as(x0, texture), as(x1, picture), as(x2, record),
           as(w3, missing), as(x4, style), as(x5, sizes), as(w6, character)) {
    os_atomic_inc(&ui_glyph_cells);
    const uint64_t place = record + 0x10;
    hr_host_spine_ui_glyphs_plot(GP(texture), GP(picture), GP(place), (int)(missing & 1), GP(style), GP(sizes), (int)character);
}
