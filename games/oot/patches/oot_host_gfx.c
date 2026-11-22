/* OoT replacement seam for graphics work owned by the host. UI pane dispatch is observed here as semantic host items
   (pane classes, materials and glyph runs read the way the pane renderers f_81550720, f_8155cd80 and f_8154ee50 read them);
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
static _Thread_local uint64_t ui_text_renderer; /* the collected text item waiting for its sheet count */
static _Thread_local uint32_t ui_width, ui_height; /* the layer's target size, from its first drawing pane */
static uint64_t n_ui_items, n_ui_overflow, n_ui_batches, n_ui_wrong_owner, n_ui_segments, n_ui_unknown, n_ui_glyphs;

static int oot_ui_visible(uint64_t pane) {
    return hos_guest_range(pane, 0xb0) && !(*(uint8_t *)GP(pane + 0xac) & 1);
}

/* Pane renderer classes, told by the vtable ui_pane_build stores at pane + 8 (its GOT entry's value + 0x10). Only three
   classes draw (their slot +0x28); kinds 0, 3, 4, 6 and 7 have an empty draw and produce no host item. */
#define OOT_UI_GOT_NULL 0x84cb7100    /* kind 0 */
#define OOT_UI_GOT_PICTURE 0x84cb7120 /* kind 1: f_81550720, one material quad, a mask quad first when the mask is on */
#define OOT_UI_GOT_TEXT 0x84cb7128    /* kind 2: f_8155cd80, glyph instances per font sheet */
#define OOT_UI_GOT_KIND3 0x84cb70a0
#define OOT_UI_GOT_KIND4 0x84cb7110
#define OOT_UI_GOT_CAPTURE 0x84cb70b0 /* kind 5: f_8154ee50, one material quad over a captured texture */
#define OOT_UI_GOT_KIND6 0x84cb7118
#define OOT_UI_GOT_KIND7 0x84cb7108
#ifndef OOT_UI_VT
#define OOT_UI_VT(got) (G64(got) + 0x10)
#endif
enum { OOT_UI_UNKNOWN = ~0u };

/* the host item kind of a pane renderer, 0 for a class that draws nothing, OOT_UI_UNKNOWN for no class of ui_pane_build */
static uint32_t oot_ui_kind(uint64_t renderer) {
    if (!hos_guest_range(renderer, 8)) return OOT_UI_UNKNOWN;
    const uint64_t vt = G64(renderer);
    if (vt == OOT_UI_VT(OOT_UI_GOT_PICTURE)) return HOST_GFX_UI_TEXTURE;
    if (vt == OOT_UI_VT(OOT_UI_GOT_TEXT)) return HOST_GFX_UI_GLYPH_RUN;
    if (vt == OOT_UI_VT(OOT_UI_GOT_CAPTURE)) return HOST_GFX_UI_CAPTURE;
    if (vt == OOT_UI_VT(OOT_UI_GOT_NULL) || vt == OOT_UI_VT(OOT_UI_GOT_KIND3) || vt == OOT_UI_VT(OOT_UI_GOT_KIND4) ||
        vt == OOT_UI_VT(OOT_UI_GOT_KIND6) || vt == OOT_UI_VT(OOT_UI_GOT_KIND7))
        return 0;
    return OOT_UI_UNKNOWN;
}

/* f_8150a630's reading of the material (renderer + 0x30): +0x58 bit 14 enables it, bits 15..17 count its texture maps,
   bits 5..6 select the blend preset (f_8150b6e0); +0x30 holds the maps at a 0x50 stride, each one's texture descriptor at
   +0x48 (-1: the layout's default texture). */
static void oot_ui_decode_material(uint64_t mat, HostGfxUiItem *item) {
    if (!hos_guest_range(mat, 0x78) || !(G32(mat + 0x58) & (1u << 14))) {
        item->flags |= HOST_GFX_UI_ITEM_NO_MATERIAL;
        return;
    }
    const uint32_t bits = G32(mat + 0x58);
    item->blend = (bits >> 5) & 3;
    item->texture_count = (bits >> 15) & 7;
    if (!item->texture_count) return;
    const uint64_t maps = G64(mat + 0x30);
    item->texture_source = maps && hos_guest_range(maps + 0x48, 8) ? G64(maps + 0x48) : HOST_GFX_UI_TEXTURE_DEFAULT;
}

/* f_81550720's mask test (f_81519e70, f_8151b400): the mask object's flags byte +0xd0, bit 6 */
static int oot_ui_masked(uint64_t renderer) {
    const uint64_t p = G64(renderer + 8);
    const uint64_t q = p && hos_guest_range(p, 0x10) ? G64(p + 8) : 0;
    const uint64_t m = q && hos_guest_range(q, 0x10) ? G64(q + 8) : 0;
    return m && hos_guest_range(m, 0xd8) && (*(uint8_t *)GP(m + 0xd0) & 0x40);
}

/* f_8155cd80 over the text box t (renderer + 8) with its font's sheet count: a hidden box (+0x17c bit 2 without the
   f_8152d970 exception) draws nothing; each sheet with glyphs (u16 at [t + 0x248]) and a texture ([t + 0x110], -1 none)
   draws f_8152c510's instance count. */
static int oot_ui_decode_text(uint64_t t, uint32_t sheets, HostGfxUiItem *item) {
    if (!hos_guest_range(t, 0x250)) return 0;
    const uint32_t mode = G32(t + 0x17c);
    if (mode & 4) {
        const uint64_t s = G64(t + 8);
        const int shown = (*(uint8_t *)GP(t + 0x182) & 1) && s && hos_guest_range(s, 4) && !(*(uint8_t *)GP(s + 2) & 0x36);
        if (!shown) return 0;
    }
    const uint64_t counts = G64(t + 0x248), textures = G64(t + 0x110);
    if (!counts || !textures || !hos_guest_range(counts, 2ull * sheets) || !hos_guest_range(textures, 8ull * sheets))
        return 1;
    const uint32_t shift = (mode & 0x1800) == 0x1000 && (mode & 0x600) != 0x200;
    for (uint32_t i = 0; i < sheets; i++) {
        const uint32_t n = *(uint16_t *)GP(counts + 2ull * i);
        const uint64_t tex = G64(textures + 8ull * i);
        if (!n || !tex || !hos_guest_range(tex, 8) || G64(tex) == UINT64_MAX) continue;
        item->glyphs += (n << shift) + (mode & 0x10 ? n : 0);
        item->glyph_sheets++;
    }
    return 1;
}

/* The pane's quad as the renderer's vertex constants place it (f_815505b0 builds them, f_8155e9c0 writes them).
   pane + 0x28 is the pane's global matrix, 3 x 4 column-major (column 3 the translation). The size is +0x58/+0x5c; when
   +0xa8 bit 10 is set, +0x80 extends the width (bit 9 set) or the height (f_8154ac30). The base position's offset of the
   quad's corner is +0x84/+0x88 (ui_pane_build: 0, -w/2 or -w across; -h, -h/2 or 0 down). The vertex constants hold the
   matrix moved to the quad's centre, and the shader spans +-size/2 around it; the alpha is +0x78 times +0x74 unless
   +0xa8 bit 3 is set. */
static void oot_ui_decode_geometry(uint64_t pane, HostGfxUiItem *item) {
    const float *p = (const float *)GP(pane);
    const uint32_t bits = G32(pane + 0xa8);
    float w = p[0x58 / 4], h = p[0x5c / 4];
    const float cx = p[0x84 / 4] + w / 2, cy = p[0x88 / 4] + h / 2;
    if (bits & (1u << 10)) {
        if (bits & (1u << 9)) w += p[0x80 / 4];
        else h += p[0x80 / 4];
    }
    const float m00 = p[0x28 / 4], m10 = p[0x2c / 4], m01 = p[0x34 / 4], m11 = p[0x38 / 4];
    item->transform[0] = m00;
    item->transform[1] = m01;
    item->transform[2] = p[0x4c / 4] + m00 * cx + m01 * cy;
    item->transform[3] = m10;
    item->transform[4] = m11;
    item->transform[5] = p[0x50 / 4] + m10 * cx + m11 * cy;
    item->x = -w / 2;
    item->y = -h / 2;
    item->width = w;
    item->height = h;
    item->alpha = p[0x78 / 4] * (bits & 8 ? 1.f : p[0x74 / 4]);
}

/* One drawing pane as a host item, 0 when it draws nothing. sheets is the text box font's sheet count (text only). */
static int oot_ui_decode_item(uint64_t pane, uint32_t kind, uint32_t sheets, HostGfxUiItem *item) {
    if (!oot_ui_visible(pane) || !kind || kind == OOT_UI_UNKNOWN) return 0;
    const uint64_t renderer = G64(pane + 8);
    if (!hos_guest_range(renderer, 0x48)) return 0;
    memset(item, 0, sizeof *item);
    item->kind = kind;
    item->color = 0xffffffffu;
    oot_ui_decode_geometry(pane, item);
    oot_ui_decode_material(G64(renderer + 0x30), item);
    if (kind == HOST_GFX_UI_GLYPH_RUN && !oot_ui_decode_text(G64(renderer + 8), sheets, item)) return 0;
    if (kind == HOST_GFX_UI_TEXTURE && oot_ui_masked(renderer)) item->flags |= HOST_GFX_UI_ITEM_MASKED;
    if (!item->width || !item->height) item->flags |= HOST_GFX_UI_ITEM_EMPTY;
    return 1;
}

static void oot_ui_collect(uint64_t pane) {
    ui_text_renderer = 0;
    if (!ui_layer || !oot_ui_visible(pane)) return;
    const uint64_t renderer = G64(pane + 8);
    const uint32_t kind = oot_ui_kind(renderer);
    if (kind == OOT_UI_UNKNOWN) {
        if (__atomic_add_fetch(&n_ui_unknown, 1, __ATOMIC_RELAXED) == 1)
            hos_log("host graphics: OoT UI pane %#llx has a renderer of no ui_pane_build class (vtable %#llx)",
                    (unsigned long long)pane,
                    (unsigned long long)(hos_guest_range(renderer, 8) ? G64(renderer) : 0));
        return;
    }
    if (!kind) return;
    if (ui_count >= OOT_UI_FRAME_ITEMS) {
        __atomic_add_fetch(&n_ui_overflow, 1, __ATOMIC_RELAXED);
        hos_fatal(NULL, "host graphics: OoT UI item capacity exceeded");
    }
    HostGfxUiItem *item = &ui_items[ui_count];
    if (!oot_ui_decode_item(pane, kind, 0, item)) return;
    /* a text item's glyphs are counted once its draw has asked the font for its sheet count (oot_ui_text_sheets) */
    if (kind == HOST_GFX_UI_GLYPH_RUN) ui_text_renderer = renderer;
    ui_count++;
    __atomic_add_fetch(&n_ui_items, 1, __ATOMIC_RELAXED);
}

/* f_8155cd80 (the text renderer x19's draw), after its font's sheet count call (+0xe0): the glyph sheets of the item its
   dispatch just collected. */
PATCH_AT(0x8155ce9c, word(0x7100041f), before, none, oot_ui_text_sheets, as(x0, sheets), as(x19, renderer)) {
    if (!ui_layer || !ui_count || ui_text_renderer != renderer) return;
    ui_text_renderer = 0;
    HostGfxUiItem *item = &ui_items[ui_count - 1];
    item->glyphs = item->glyph_sheets = 0;
    oot_ui_decode_text(G64(renderer + 8), (uint32_t)sheets, item);
    __atomic_add_fetch(&n_ui_glyphs, item->glyphs, __ATOMIC_RELAXED);
}

static void oot_ui_collect_segment(uint64_t resource, uint32_t mode, uint64_t setup) {
    if (!ui_layer || !hos_guest_range(resource, 0xca8)) return;
    (void)mode;
    (void)setup;
    __atomic_add_fetch(&n_ui_segments, 1, __ATOMIC_RELAXED);
}

/* The draw's view object (draw_arg + 0x10, vtable 0x8489afc8, 0xb0 bytes) holds two projections at +0x08 and +0x48 (y up
   and y down, the pane renderers bind them with the target size as the 0x90-byte vertex block at +0x98) and the target
   size as floats at +0x88/+0x8c. */
static void oot_ui_target(uint64_t view) {
    if (!ui_layer || ui_width || !hos_guest_range(view, 0xb0)) return;
    const float w = *(const float *)GP(view + 0x88), h = *(const float *)GP(view + 0x8c);
    if (!(w >= 1.f && w <= 16384.f && h >= 1.f && h <= 16384.f)) return;
    ui_width = (uint32_t)w;
    ui_height = (uint32_t)h;
}

/* f_8154abb0 is the pane's final renderer-object dispatch. Capture its semantic fields before the guest renderer runs. */
PATCH_FUNC(0x8154abb0, word(0xd503237f), body(0x8ea83e94548e944d), aapcs, none, oot_ui_pane_dispatch,
           orig, as(x0, pane), as(x1, draw_arg)) {
    oot_ui_target(G64(draw_arg + 0x10));
    oot_ui_collect(pane);
    return guest_orig(orig, pane, draw_arg);
}

/* Stage 2 collector entry. It belongs to one whole ui_layer_draw call and submits exactly once when that call returns. */
uint64_t oot_host_ui_begin(uint64_t layer) {
    if (ui_layer) {
        __atomic_add_fetch(&n_ui_wrong_owner, 1, __ATOMIC_RELAXED);
        hos_fatal(NULL, "host graphics: nested OoT UI collection");
    }
    ui_count = 0;
    ui_text_renderer = 0;
    ui_width = ui_height = 0;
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

PATCH_FUNC(0x81559630, word(0xd503237f), body(0x1c43980018278a50), aapcs, x0, oot_host_ui_segment,
           orig, as(x1, resource), as(w2, mode), as(x3, setup)) {
    oot_ui_collect_segment(resource, mode, setup);
    return guest_orig(orig);
}

PATCH_FUNC(0x81557ca0, word(0xd503237f), body(0x69804cbfc5cdbf3c), aapcs, x0, oot_host_ui_layer_draw,
           orig, as(x0, renderer), as(x1, layer), as(x2, frame)) {
    oot_host_ui_begin(layer);
    const uint64_t result = guest_orig(orig, renderer, layer, frame);
    oot_host_ui_end(layer, ui_width, ui_height);
    return result;
}

void oot_host_ui_stats(uint64_t out[8]) {
    out[0] = __atomic_load_n(&n_ui_items, __ATOMIC_RELAXED);
    out[1] = __atomic_load_n(&n_ui_overflow, __ATOMIC_RELAXED);
    out[2] = __atomic_load_n(&n_ui_batches, __ATOMIC_RELAXED);
    out[3] = __atomic_load_n(&n_ui_wrong_owner, __ATOMIC_RELAXED);
    out[4] = ui_count;
    out[5] = __atomic_load_n(&n_ui_segments, __ATOMIC_RELAXED);
    out[6] = __atomic_load_n(&n_ui_unknown, __ATOMIC_RELAXED);
    out[7] = __atomic_load_n(&n_ui_glyphs, __ATOMIC_RELAXED);
}

