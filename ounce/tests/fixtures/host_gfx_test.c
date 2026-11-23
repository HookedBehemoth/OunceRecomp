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
static uint64_t programs;
static HostGfxHandle program_create(const HostGfxProgramDesc *d) {
    assert(d && d->stage_count == 2 && d->stages[1].code_source == 0x20 && d->stages[1].control_source == 0x28);
    programs++;
    return (HostGfxHandle){13};
}
static void program_release(HostGfxHandle h) { assert(h.value == 13); programs--; }
static HostGfxHandle state_create(const HostGfxRenderStateDesc *d) { assert(d); return (HostGfxHandle){14}; }
static void state_release(HostGfxHandle h) { assert(h.value == 14); }
static void draw_submit(void *list, const HostGfxDraw *d, const HostGfxBinding *b, const void *data, uint64_t index) {
    (void)list; (void)d; (void)b; (void)data; (void)index;
}
static void pass_submit(const HostGfxPass *p) {
    assert(p && p->target.value == 12 && p->width == 640 && p->height == 480 && p->draw_count == 1 && p->binding_count == 2);
    assert(p->draws[0].primitive == HOST_GFX_PRIMITIVE_TRIANGLES && p->bindings[1].kind == HOST_GFX_BIND_TEXTURE);
    submits++;
    submitted_items += p->draw_count;
}

int main(void) {
    const HostGfxApi api = {
        buffer_create, buffer_release, buffer_map,
        texture_create, texture_release, texture_upload, program_create, program_release,
        state_create, state_release, draw_submit, pass_submit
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
    HostGfxProgramDesc pd = {.stage_count = 2, .stages = {{0x10, 0x18}, {0x20, 0x28}}};
    HostGfxHandle prog = host_gfx_program_create(&pd);
    assert(prog.value == 13 && programs == 1);
    host_gfx_program_release(prog);
    assert(programs == 0);
    uint8_t data[64] = {0};
    HostGfxBinding bindings[2] = {
        {.kind = HOST_GFX_BIND_UNIFORM, .stage = HOST_GFX_STAGE_VERTEX, .slot = 1, .size = 32, .offset = 16},
        {.kind = HOST_GFX_BIND_TEXTURE, .stage = HOST_GFX_STAGE_FRAGMENT, .slot = 8, .texture = t},
    };
    HostGfxDraw draw = {.primitive = HOST_GFX_PRIMITIVE_TRIANGLES, .index_type = HOST_GFX_INDEX_U16, .index_offset = 48,
                        .count = 6, .instances = 1, .binding_count = 2};
    HostGfxPass pass = {.source = 0x1234, .target = t, .width = 640, .height = 480, .draw_count = 1, .binding_count = 2,
                        .data_bytes = sizeof data, .draws = &draw, .bindings = bindings, .data = data};
    host_gfx_pass_submit(&pass);
    host_gfx_texture_release(t);
    uint64_t batches, item_count, errors;
    host_gfx_stats(&batches, &item_count, &errors);
    assert(batches == 1 && item_count == 1 && errors == 0);
    assert(creates == 2 && releases == 2 && maps == 1 && uploads == 1 && submits == 1 && submitted_items == 1);
    return 0;
}
