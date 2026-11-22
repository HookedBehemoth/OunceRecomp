/* OoT replacement seam for graphics work owned by the host. UI pane dispatch is observed here as semantic host items;
   while the collector is being completed the game's own dispatch remains, but the final ui_layer_draw cut will remove it.
   The collector is copied into host-owned storage synchronously by the renderer API. */
#include "host_gfx_runtime.h"
#include "patches.h"
#include "hos.h"
#include <string.h>

#define OOT_UI_FRAME_ITEMS 4096

static _Thread_local HostGfxUiItem ui_items[OOT_UI_FRAME_ITEMS];
static _Thread_local uint32_t ui_count;
static _Thread_local uint64_t ui_layer;
static uint64_t n_ui_items, n_ui_overflow, n_ui_batches, n_ui_wrong_owner;

static int oot_ui_visible(uint64_t pane) {
    return hos_guest_range(pane, 0xb0) && !(*(uint8_t *)GP(pane + 0xac) & 1);
}

static uint32_t oot_ui_kind(const uint32_t bits) {
    /* Pane bits 22..25 name the eight engine pane classes. Picture-like/text-like classes map semantically; the
       remaining classes remain opaque solid/transform entries until their leaf is migrated. */
    const uint32_t kind = (bits & 0x03c00000u) >> 22;
    return kind == 7 ? HOST_GFX_UI_GLYPH_RUN : HOST_GFX_UI_TEXTURE;
}

static int oot_ui_decode_item(uint64_t pane, HostGfxUiItem *item) {
    if (!oot_ui_visible(pane)) return 0;
    memset(item, 0, sizeof *item);
    item->kind = oot_ui_kind(G32(pane + 0xa8));
    item->color = 0xffffffffu;
    item->width = *(float *)GP(pane + 0x58);
    item->height = *(float *)GP(pane + 0x5c);
    item->x = *(float *)GP(pane + 0x6c);
    item->y = *(float *)GP(pane + 0x70);
    item->flags = G32(pane + 0xa8);
    const uint64_t renderer = G64(pane + 8);
    if (item->kind == HOST_GFX_UI_GLYPH_RUN && hos_guest_range(renderer, 0x1a0)) {
        item->text = G64(renderer + 0x188);
        item->text_bytes = (uint32_t)G64(renderer + 0x190);
    }
    if (!item->width || !item->height) item->flags |= HOST_GFX_UI_ITEM_EMPTY;
    return 1;
}

static void oot_ui_collect(uint64_t pane, uint64_t draw_arg) {
    if (!ui_layer || !oot_ui_visible(pane)) return;
    if (ui_count >= OOT_UI_FRAME_ITEMS) {
        __atomic_add_fetch(&n_ui_overflow, 1, __ATOMIC_RELAXED);
        hos_fatal(NULL, "host graphics: OoT UI item capacity exceeded");
    }
    HostGfxUiItem *item = &ui_items[ui_count];
    if (!oot_ui_decode_item(pane, item)) return;
    ui_count++;
    (void)draw_arg;
    __atomic_add_fetch(&n_ui_items, 1, __ATOMIC_RELAXED);
}

/* f_8154abb0 is the pane's final renderer-object dispatch. Capture its semantic fields before the guest renderer runs. */
PATCH_FUNC(0x8154abb0, word(0xd503237f), body(0x8ea83e94548e944d), aapcs, none, oot_ui_pane_dispatch,
           orig, as(x0, pane), as(x1, draw_arg), as(x30, lr)) {
    (void)lr;
    oot_ui_collect(pane, draw_arg);
    return guest_orig(orig, pane, draw_arg);
}

/* Stage 2 collector entry. It belongs to one whole ui_layer_draw call and submits exactly once when that call returns. */
uint64_t oot_host_ui_begin(uint64_t layer) {
    if (ui_layer) {
        __atomic_add_fetch(&n_ui_wrong_owner, 1, __ATOMIC_RELAXED);
        hos_fatal(NULL, "host graphics: nested OoT UI collection");
    }
    ui_count = 0;
    ui_layer = layer;
    return 0;
}

void oot_host_ui_end(uint64_t layer, uint32_t width, uint32_t height) {
    if (ui_layer != layer) hos_fatal(NULL, "host graphics: OoT UI collection ended by another layer");
    HostGfxUiBatch batch = { .source = layer, .width = width, .height = height, .item_count = ui_count, .items = ui_items };
    host_gfx_ui_submit(&batch);
    __atomic_add_fetch(&n_ui_batches, 1, __ATOMIC_RELAXED);
    ui_count = 0;
    ui_layer = 0;
}

PATCH_FUNC(0x81557ca0, word(0xd503237f), body(0x69804cbfc5cdbf3c), aapcs, x0, oot_host_ui_layer_draw,
           orig, as(x0, renderer), as(x1, layer), as(x2, frame)) {
    oot_host_ui_begin(layer);
    const uint64_t result = guest_orig(orig, renderer, layer, frame);
    oot_host_ui_end(layer, 0, 0);
    return result;
}

void oot_host_ui_stats(uint64_t out[5]) {
    out[0] = __atomic_load_n(&n_ui_items, __ATOMIC_RELAXED);
    out[1] = __atomic_load_n(&n_ui_overflow, __ATOMIC_RELAXED);
    out[2] = __atomic_load_n(&n_ui_batches, __ATOMIC_RELAXED);
    out[3] = __atomic_load_n(&n_ui_wrong_owner, __ATOMIC_RELAXED);
    out[4] = ui_count;
}
