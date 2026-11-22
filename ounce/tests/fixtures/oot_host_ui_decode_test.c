#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "graphics_host_api.h"

static uint8_t guest[0x1000];
#define GP(a) ((guest) + (uint64_t)(a))
#define G32(a) (*(const uint32_t *)GP(a))
#define G64(a) (*(const uint64_t *)GP(a))
static int hos_guest_range(uint64_t a, uint64_t n) { return a <= sizeof guest && n <= sizeof guest - a; }

@VISIBLE@
@KIND@
@DECODE@

static void put_float(uint64_t a, float f) { memcpy(guest + a, &f, 4); }

int main(void) {
    const uint64_t pane = 0x100, renderer = 0x300;
    *(uint64_t *)(guest + pane + 8) = renderer;
    *(uint32_t *)(guest + pane + 0xa8) = 7u << 22;
    put_float(pane + 0x58, 640.f);
    put_float(pane + 0x5c, 480.f);
    put_float(pane + 0x6c, 12.f);
    put_float(pane + 0x70, 34.f);
    *(uint64_t *)(guest + renderer + 0x188) = 0x12345678;
    *(uint64_t *)(guest + renderer + 0x190) = 5;
    HostGfxUiItem item;
    assert(oot_ui_decode_item(pane, &item));
    assert(item.kind == HOST_GFX_UI_GLYPH_RUN && item.width == 640.f && item.height == 480.f);
    assert(item.x == 12.f && item.y == 34.f && item.text == 0x12345678 && item.text_bytes == 5);
    guest[pane + 0xac] = 1;
    assert(!oot_ui_decode_item(pane, &item));
    guest[pane + 0xac] = 0;
    *(uint32_t *)(guest + pane + 0xa8) = 2u << 22;
    put_float(pane + 0x58, 0.f);
    assert(oot_ui_decode_item(pane, &item));
    assert(item.kind == HOST_GFX_UI_TEXTURE && (item.flags & HOST_GFX_UI_ITEM_EMPTY));
    return 0;
}
