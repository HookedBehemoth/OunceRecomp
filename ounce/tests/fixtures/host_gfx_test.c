#include "host_gfx_runtime.h"
#include <assert.h>
#include <stdint.h>
#include <stdlib.h>

static uint64_t creates, releases, maps, uploads, submits, submitted_items;
static unsigned char mapping[256];

static HostGfxHandle buffer_create(const HostGfxBufferDesc *d) {
    assert(d && d->size == 128 && d->flags == HOST_GFX_BUFFER_FRAME);
    creates++;
    return (HostGfxHandle){11};
}
static void buffer_release(HostGfxHandle h) { assert(h.value == 11); releases++; }
static void *buffer_map(HostGfxHandle h, uint64_t off, uint64_t n) {
    assert(h.value == 11 && off == 4 && n == 8);
    maps++;
    return mapping + off;
}
static HostGfxHandle texture_create(const HostGfxTextureDesc *d) {
    assert(d && d->width == 16 && d->height == 8 && d->format == HOST_GFX_FORMAT_RGBA8);
    creates++;
    return (HostGfxHandle){12};
}
static void texture_release(HostGfxHandle h) { assert(h.value == 12); releases++; }
static void texture_upload(HostGfxHandle h, const HostGfxUpload *u) {
    assert(h.value == 12 && u && u->width == 4 && u->height == 2 && u->row_bytes == 16);
    uploads++;
}
static void ui_submit(const HostGfxUiBatch *b) {
    assert(b && b->target.value == 12 && b->width == 640 && b->height == 480 && b->item_count == 2);
    assert(b->items[0].kind == HOST_GFX_UI_TEXTURE && b->items[1].kind == HOST_GFX_UI_GLYPH_RUN);
    submits++;
    submitted_items += b->item_count;
}

int main(void) {
    const HostGfxApi api = {
        buffer_create, buffer_release, buffer_map,
        texture_create, texture_release, texture_upload, ui_submit
    };
    host_gfx_install(&api);
    HostGfxBufferDesc bd = {128, HOST_GFX_BUFFER_FRAME, 64};
    HostGfxTextureDesc td = {16, 8, 1, 1, 1, HOST_GFX_FORMAT_RGBA8};
    HostGfxHandle b = host_gfx_buffer_create(&bd);
    assert(host_gfx_buffer_map(b, 4, 8) == mapping + 4);
    host_gfx_buffer_release(b);
    HostGfxHandle t = host_gfx_texture_create(&td);
    uint8_t bytes[32] = {0};
    HostGfxUpload upload = {1, 0, 0, 1, 2, 4, 2, bytes, 16, 32};
    host_gfx_texture_upload(t, &upload);
    HostGfxUiItem items[2] = {0};
    items[0].kind = HOST_GFX_UI_TEXTURE;
    items[0].color = 0xffffffffu;
    items[0].width = items[0].height = 8;
    items[1].kind = HOST_GFX_UI_GLYPH_RUN;
    items[1].color = 0xffffffffu;
    items[1].x = 8;
    items[1].width = items[1].height = 8;
    HostGfxUiBatch batch = {0x1234, t, {0}, 640, 480, 2, items};
    host_gfx_ui_submit(&batch);
    host_gfx_texture_release(t);
    uint64_t batches, item_count, errors;
    host_gfx_stats(&batches, &item_count, &errors);
    assert(batches == 1 && item_count == 2 && errors == 0);
    assert(creates == 2 && releases == 2 && maps == 1 && uploads == 1 && submits == 1 && submitted_items == 2);
    return 0;
}
