#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "graphics_host_api.h"

static uint8_t guest[0x4000];
#define GP(a) ((guest) + (uint64_t)(a))
#define G32(a) (*(const uint32_t *)GP(a))
#define G64(a) (*(const uint64_t *)GP(a))
static int hos_guest_range(uint64_t a, uint64_t n) { return a <= sizeof guest && n <= sizeof guest - a; }
static void hos_fatal(void *ctx, const char *fmt, ...) { (void)ctx; (void)fmt; abort(); }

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
#define OOT_GFX_STAGE_TABLE 0x1000
#define OOT_GFX_PRIMITIVE_TABLE 0x1100
#define OOT_GFX_INDEX_TABLE 0x1200

@RECORDER@

static void put64(uint64_t a, uint64_t v) { memcpy(guest + a, &v, 8); }
static void put32(uint64_t a, uint32_t v) { memcpy(guest + a, &v, 4); }
static void put16(uint64_t a, uint16_t v) { memcpy(guest + a, &v, 2); }

int main(void) {
    /* classes: drawing ones map to their kind, the empty ones to OOT_UI_EMPTY, anything else is unknown */
    const uint64_t pane = 0x100, renderer = 0x200;
    put64(pane + 8, renderer);
    put64(renderer, OOT_UI_GOT_PICTURE);
    assert(oot_ui_visible(pane) && oot_ui_kind(renderer) == OOT_UI_PICTURE);
    put64(renderer, OOT_UI_GOT_TEXT);
    assert(oot_ui_kind(renderer) == OOT_UI_TEXT);
    put64(renderer, OOT_UI_GOT_CAPTURE);
    assert(oot_ui_kind(renderer) == OOT_UI_CAPTURE);
    put64(renderer, OOT_UI_GOT_KIND7);
    assert(oot_ui_kind(renderer) == OOT_UI_EMPTY);
    put64(renderer, 0x99);
    assert(oot_ui_kind(renderer) == OOT_UI_UNKNOWN);
    guest[pane + 0xac] = 1;
    assert(!oot_ui_visible(pane));

    /* the game's agl enums through its tables: stage 4 is NVN's fragment, primitive 0 triangles, index 0 u16 */
    const uint32_t stages[6] = {0, 3, 4, 2, 1, 5};
    for (int i = 0; i < 6; i++) put32(OOT_GFX_STAGE_TABLE + 4 * i, stages[i]);
    put32(OOT_GFX_PRIMITIVE_TABLE, 4);
    put32(OOT_GFX_PRIMITIVE_TABLE + 4, 9); /* polygons: not drawn by the host */
    put32(OOT_GFX_INDEX_TABLE, 1);
    put32(OOT_GFX_INDEX_TABLE + 4, 7);
    assert(oot_gfx_stage(1) == HOST_GFX_STAGE_FRAGMENT && oot_gfx_stage(3) == HOST_GFX_STAGE_TESS_CONTROL &&
           oot_gfx_stage(6) == HOST_GFX_STAGES);
    assert(oot_gfx_primitive(4) == HOST_GFX_PRIMITIVE_TRIANGLES && !oot_gfx_primitive(9));
    assert(oot_gfx_index(1) == HOST_GFX_INDEX_U16 && !oot_gfx_index(3));

    /* a picture's draw: view block, pane storage, a texture, program, state, then the quad */
    OotRecorder *r = oot_rec_new();
    oot_rec_reset(r);
    const uint64_t view_ref = 0x1300, view = 0x1400, pane_ref = 0x1310, pane_block = 0x1500, ids = 0x1800;
    const uint64_t index_ref = 0x1320, indices = 0x1900;
    put64(view_ref, view);
    put64(pane_ref, pane_block);
    put64(index_ref, indices);
    for (int i = 0; i < 0x90; i++) guest[view + i] = (uint8_t)i;
    for (int i = 0; i < 0xd0; i++) guest[pane_block + i] = (uint8_t)(0x80 + i);
    put32(ids, 0x55);
    put32(ids + 4, 7);
    for (int i = 0; i < 6; i++) put16(indices + 2 * i, (uint16_t)i);
    oot_rec_block(r, HOST_GFX_BIND_UNIFORM, 1, 0, view_ref, 0x90);
    oot_rec_block(r, HOST_GFX_BIND_STORAGE, 6, 4, pane_ref, 0xd0);
    oot_rec_texture(r, 8, 4, ids, ids + 4);
    r->program = 0xabc;
    r->state[HOST_GFX_STATE_BLEND] = 0xb1e;
    oot_rec_draw(r, 0, 0, index_ref, 6, 0, 1, 0);
    assert(!r->error && r->draw_count == 1 && r->binding_count == 3);
    const HostGfxDraw *d = &r->draws[0];
    assert(d->program_source == 0xabc && d->state_source[HOST_GFX_STATE_BLEND] == 0xb1e && !d->program.value);
    assert(d->primitive == HOST_GFX_PRIMITIVE_TRIANGLES && d->index_type == HOST_GFX_INDEX_U16 && d->count == 6 &&
           d->instances == 1 && d->first_binding == 0 && d->binding_count == 3);
    assert(!memcmp(r->data + d->index_offset, guest + indices, 12));
    const HostGfxBinding *b = r->bindings;
    assert(b[0].kind == HOST_GFX_BIND_UNIFORM && b[0].stage == HOST_GFX_STAGE_VERTEX && b[0].slot == 1 && b[0].size == 0x90);
    assert(!memcmp(r->data + b[0].offset, guest + view, 0x90) && b[0].offset % 16 == 0);
    assert(b[1].kind == HOST_GFX_BIND_STORAGE && b[1].stage == HOST_GFX_STAGE_FRAGMENT && b[1].slot == 6);
    assert(!memcmp(r->data + b[1].offset, guest + pane_block, 0xd0) && b[1].offset % 16 == 0);
    assert(b[2].kind == HOST_GFX_BIND_TEXTURE && b[2].slot == 8 && b[2].texture_source == 0x55 && b[2].sampler_source == 7);

    /* blocks are copied at their bind: a later write and a rebind of the slot leave the first draw as it was */
    const uint64_t first_view = b[0].offset;
    guest[view] = 0xee;
    oot_rec_block(r, HOST_GFX_BIND_UNIFORM, 1, 0, view_ref, 0x90);
    oot_rec_draw(r, 0, 0, index_ref, 6, 0, 2, 0);
    assert(r->draw_count == 2 && r->binding_count == 6 && r->draws[1].first_binding == 3 && r->draws[1].binding_count == 3);
    assert(r->data[first_view] == 0 && r->data[r->bindings[3].offset] == 0xee && r->bindings[4].slot == 6);

    /* a draw with no instances is dropped; what the recorder cannot take is an error of the pass */
    oot_rec_draw(r, 0, 0, index_ref, 6, 0, 0, 0);
    assert(r->draw_count == 2 && !r->error);
    oot_rec_draw(r, 1, 0, index_ref, 6, 0, 1, 0);
    assert(r->draw_count == 2 && r->error);
    oot_rec_reset(r);
    assert(!r->error && !r->draw_count && !r->bound_count && !r->data_bytes);
    oot_rec_block(r, HOST_GFX_BIND_UNIFORM, 1, 7, view_ref, 0x90);
    assert(r->error && !r->bound_count);
    oot_rec_reset(r);
    put64(view_ref, sizeof guest - 8);
    oot_rec_block(r, HOST_GFX_BIND_UNIFORM, 1, 0, view_ref, 0x90);
    assert(r->error && !r->bound_count);
    oot_rec_reset(r);
    oot_rec_draw(r, 0, 0, index_ref, 6, 0, 1, 0);
    assert(r->draw_count == 1 && r->error); /* recorded, but no program was bound */
    free(r);
    return 0;
}
