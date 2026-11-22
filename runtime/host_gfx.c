/* Runtime side of the host-owned graphics API. Patches call these wrappers; the renderer implementation is installed
   while the executable loads its one matching renderer library. There is deliberately no NVN/list fallback. */
#include "host_gfx_runtime.h"
#include <stdatomic.h>

#ifndef HOST_GFX_TEST
#include "hos.h"
#else
#include <stdlib.h>
static void hos_fatal(void *ctx, const char *fmt, ...) { (void)ctx; (void)fmt; abort(); }
#endif

static _Atomic(const HostGfxApi *) api;
static _Atomic uint64_t ui_batches, ui_items, ui_errors;

void host_gfx_install(const HostGfxApi *next) {
    if (!next || !next->buffer_create || !next->buffer_release || !next->buffer_map ||
        !next->texture_create || !next->texture_release || !next->texture_upload || !next->ui_submit)
        hos_fatal(NULL, "host graphics: incomplete renderer API");
    if (atomic_exchange(&api, next) != NULL) hos_fatal(NULL, "host graphics: installed twice");
}

static const HostGfxApi *required(const char *what) {
    const HostGfxApi *a = atomic_load(&api);
    if (!a) hos_fatal(NULL, "host graphics: %s before install", what);
    return a;
}

HostGfxHandle host_gfx_buffer_create(const HostGfxBufferDesc *desc) {
    if (!desc || !desc->size) hos_fatal(NULL, "host graphics: invalid buffer");
    return required("buffer create")->buffer_create(desc);
}

void host_gfx_buffer_release(HostGfxHandle buffer) {
    required("buffer release")->buffer_release(buffer);
}

void *host_gfx_buffer_map(HostGfxHandle buffer, uint64_t offset, uint64_t size) {
    return required("buffer map")->buffer_map(buffer, offset, size);
}

HostGfxHandle host_gfx_texture_create(const HostGfxTextureDesc *desc) {
    if (!desc || !desc->width || !desc->height) hos_fatal(NULL, "host graphics: invalid texture");
    return required("texture create")->texture_create(desc);
}

void host_gfx_texture_release(HostGfxHandle texture) {
    required("texture release")->texture_release(texture);
}

void host_gfx_texture_upload(HostGfxHandle texture, const HostGfxUpload *upload) {
    required("texture upload")->texture_upload(texture, upload);
}

void host_gfx_ui_submit(const HostGfxUiBatch *batch) {
    const HostGfxApi *a = required("UI submit");
    if (!batch || (!batch->items && batch->item_count)) {
        atomic_fetch_add(&ui_errors, 1);
        hos_fatal(NULL, "host graphics: invalid UI batch");
    }
    atomic_fetch_add(&ui_batches, 1);
    atomic_fetch_add(&ui_items, batch->item_count);
    a->ui_submit(batch);
}

void host_gfx_stats(uint64_t *batches, uint64_t *items, uint64_t *errors) {
    if (batches) *batches = atomic_load(&ui_batches);
    if (items) *items = atomic_load(&ui_items);
    if (errors) *errors = atomic_load(&ui_errors);
}
