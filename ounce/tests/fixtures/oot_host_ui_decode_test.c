#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "graphics_host_api.h"

static uint8_t guest[0x2000];
#define GP(a) ((guest) + (uint64_t)(a))
#define G32(a) (*(const uint32_t *)GP(a))
#define G64(a) (*(const uint64_t *)GP(a))
static int hos_guest_range(uint64_t a, uint64_t n) { return a <= sizeof guest && n <= sizeof guest - a; }

/* the fixture's vtables are the GOT ids themselves */
#define OOT_UI_VT(got) (got)
#define OOT_UI_GOT_NULL 0x10
#define OOT_UI_GOT_PICTURE 0x11
#define OOT_UI_GOT_TEXT 0x12
#define OOT_UI_GOT_KIND3 0x13
#define OOT_UI_GOT_KIND4 0x14
#define OOT_UI_GOT_CAPTURE 0x15
#define OOT_UI_GOT_KIND6 0x16
#define OOT_UI_GOT_KIND7 0x17

@DECODE@

static void put_float(uint64_t a, float f) { memcpy(guest + a, &f, 4); }
static void put64(uint64_t a, uint64_t v) { memcpy(guest + a, &v, 8); }
static void put32(uint64_t a, uint32_t v) { memcpy(guest + a, &v, 4); }
static void put16(uint64_t a, uint16_t v) { memcpy(guest + a, &v, 2); }

int main(void) {
    const uint64_t pane = 0x100, renderer = 0x200, mat = 0x300, maps = 0x400, obj = 0x600, mask = 0x700, mask_obj = 0x780;
    put64(pane + 8, renderer);
    put_float(pane + 0x58, 640.f);
    put_float(pane + 0x5c, 480.f);
    /* the global matrix (column-major 3 x 4) turns a quarter left and moves to (100, 200); the base position is the
       top centre, so the quad's corner is (-320, -480) from the pane's origin */
    put_float(pane + 0x2c, 1.f);
    put_float(pane + 0x34, -1.f);
    put_float(pane + 0x48, 1.f);
    put_float(pane + 0x4c, 100.f);
    put_float(pane + 0x50, 200.f);
    put_float(pane + 0x84, -320.f);
    put_float(pane + 0x88, -480.f);
    put_float(pane + 0x74, 0.5f);
    put_float(pane + 0x78, 0.5f);
    put64(renderer + 0x30, mat);
    put64(renderer + 8, obj);
    put32(mat + 0x58, (1u << 14) | (2u << 15) | (3u << 5));
    put64(mat + 0x30, maps);
    put64(maps + 0x48, 0xabcd);
    HostGfxUiItem item;

    /* classes: drawing ones map to kinds, the empty ones to 0, anything else is unknown */
    put64(renderer, OOT_UI_GOT_PICTURE);
    assert(oot_ui_kind(renderer) == HOST_GFX_UI_TEXTURE);
    put64(renderer, OOT_UI_GOT_KIND7);
    assert(oot_ui_kind(renderer) == 0);
    assert(!oot_ui_decode_item(pane, oot_ui_kind(renderer), 0, &item));
    put64(renderer, 0x99);
    assert(oot_ui_kind(renderer) == OOT_UI_UNKNOWN);
    assert(!oot_ui_decode_item(pane, OOT_UI_UNKNOWN, 0, &item));

    /* a picture: geometry, material maps and blend, the mask */
    put64(renderer, OOT_UI_GOT_PICTURE);
    assert(oot_ui_decode_item(pane, oot_ui_kind(renderer), 0, &item));
    assert(item.kind == HOST_GFX_UI_TEXTURE && item.width == 640.f && item.height == 480.f && item.x == -320.f && item.y == -240.f);
    /* the quad's centre (0, -240) from the origin, through the matrix */
    assert(item.transform[0] == 0.f && item.transform[1] == -1.f && item.transform[2] == 340.f);
    assert(item.transform[3] == 1.f && item.transform[4] == 0.f && item.transform[5] == 200.f);
    assert(item.alpha == 0.25f);
    /* +0xa8 bit 3: the inherited alpha is ignored; bit 10 extends by +0x80, the width with bit 9, else the height */
    put32(pane + 0xa8, 8u | (1u << 10) | (1u << 9));
    put_float(pane + 0x80, 10.f);
    assert(oot_ui_decode_item(pane, HOST_GFX_UI_TEXTURE, 0, &item));
    assert(item.alpha == 0.5f && item.width == 650.f && item.height == 480.f && item.x == -325.f && item.transform[2] == 340.f);
    put32(pane + 0xa8, 1u << 10);
    assert(oot_ui_decode_item(pane, HOST_GFX_UI_TEXTURE, 0, &item) && item.width == 640.f && item.height == 490.f);
    put32(pane + 0xa8, 0);
    assert(item.texture_count == 2 && item.texture_source == 0xabcd && item.blend == 3 && item.flags == 0);
    put64(obj + 8, mask);
    put64(mask + 8, mask_obj);
    guest[mask_obj + 0xd0] = 0x40;
    assert(oot_ui_decode_item(pane, HOST_GFX_UI_TEXTURE, 0, &item) && (item.flags & HOST_GFX_UI_ITEM_MASKED));
    guest[mask_obj + 0xd0] = 0x08;
    assert(oot_ui_decode_item(pane, HOST_GFX_UI_TEXTURE, 0, &item) && !(item.flags & HOST_GFX_UI_ITEM_MASKED));
    put64(maps + 0x48, UINT64_MAX);
    assert(oot_ui_decode_item(pane, HOST_GFX_UI_TEXTURE, 0, &item) && item.texture_source == HOST_GFX_UI_TEXTURE_DEFAULT);
    put32(mat + 0x58, 2u << 15);
    assert(oot_ui_decode_item(pane, HOST_GFX_UI_TEXTURE, 0, &item));
    assert((item.flags & HOST_GFX_UI_ITEM_NO_MATERIAL) && item.texture_count == 0);

    /* a text box: three sheets, one without glyphs and one without a texture; bit 4 doubles each sheet's count */
    const uint64_t counts = 0x900, textures = 0x940, tex = 0x980;
    put64(renderer, OOT_UI_GOT_TEXT);
    put64(obj + 0x248, counts);
    put64(obj + 0x110, textures);
    put16(counts + 0, 5);
    put16(counts + 2, 0);
    put16(counts + 4, 7);
    put64(textures + 0, tex);
    put64(textures + 8, tex);
    put64(textures + 16, 0);
    put64(tex, 0x55);
    put32(obj + 0x17c, 0x10);
    assert(oot_ui_decode_item(pane, HOST_GFX_UI_GLYPH_RUN, 3, &item));
    assert(item.kind == HOST_GFX_UI_GLYPH_RUN && item.glyphs == 10 && item.glyph_sheets == 1);
    put32(obj + 0x17c, 0x1000);
    put64(textures + 16, tex);
    assert(oot_ui_decode_item(pane, HOST_GFX_UI_GLYPH_RUN, 3, &item) && item.glyphs == 24 && item.glyph_sheets == 2);
    /* hidden (+0x17c bit 2) unless the f_8152d970 exception holds */
    put32(obj + 0x17c, 4);
    assert(!oot_ui_decode_item(pane, HOST_GFX_UI_GLYPH_RUN, 3, &item));
    guest[obj + 0x182] = 1;
    put64(obj + 8, 0xa00);
    assert(oot_ui_decode_item(pane, HOST_GFX_UI_GLYPH_RUN, 3, &item) && item.glyphs == 12);

    /* a capture, an invisible pane, an empty one */
    put64(renderer, OOT_UI_GOT_CAPTURE);
    assert(oot_ui_decode_item(pane, oot_ui_kind(renderer), 0, &item) && item.kind == HOST_GFX_UI_CAPTURE);
    guest[pane + 0xac] = 1;
    assert(!oot_ui_decode_item(pane, HOST_GFX_UI_CAPTURE, 0, &item));
    guest[pane + 0xac] = 0;
    put_float(pane + 0x58, 0.f);
    assert(oot_ui_decode_item(pane, HOST_GFX_UI_CAPTURE, 0, &item) && (item.flags & HOST_GFX_UI_ITEM_EMPTY));
    return 0;
}
