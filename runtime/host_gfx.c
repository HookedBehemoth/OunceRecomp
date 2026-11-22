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
static _Atomic uint64_t passes, draws, errors;

void host_gfx_install(const HostGfxApi *next) {
    if (!next || !next->buffer_create || !next->buffer_release || !next->buffer_map ||
        !next->texture_create || !next->texture_release || !next->texture_upload || !next->program_create ||
        !next->program_release || !next->pass_submit)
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

HostGfxHandle host_gfx_program_create(const HostGfxProgramDesc *desc) {
    if (!desc || !desc->stage_count || desc->stage_count > HOST_GFX_PROGRAM_STAGES)
        hos_fatal(NULL, "host graphics: invalid program");
    for (uint32_t i = 0; i < desc->stage_count; i++)
        if (!desc->stages[i].code_source || !desc->stages[i].control_source)
            hos_fatal(NULL, "host graphics: a program stage without code");
    return required("program create")->program_create(desc);
}

void host_gfx_program_release(HostGfxHandle program) {
    required("program release")->program_release(program);
}

/* whether bytes [offset, offset + size) lie in the pass's data */
static int in_data(const HostGfxPass *p, uint64_t offset, uint64_t size) {
    return p->data && offset <= p->data_bytes && size <= p->data_bytes - offset;
}

static const char *pass_error(const HostGfxPass *p) {
    if (!p) return "no pass";
    if (p->draw_count && !p->draws) return "draws missing";
    if (p->binding_count && !p->bindings) return "bindings missing";
    if (p->draw_count && (!p->width || !p->height)) return "a pass with draws has no target size";
    for (uint32_t i = 0; i < p->binding_count; i++) {
        const HostGfxBinding *b = &p->bindings[i];
        if (b->stage >= HOST_GFX_STAGES) return "a binding of no stage";
        if (b->kind == HOST_GFX_BIND_UNIFORM || b->kind == HOST_GFX_BIND_STORAGE) {
            if (!b->size || !in_data(p, b->offset, b->size)) return "a block outside the pass's data";
        } else if (b->kind != HOST_GFX_BIND_TEXTURE) return "a binding of no kind";
    }
    for (uint32_t i = 0; i < p->draw_count; i++) {
        const HostGfxDraw *d = &p->draws[i];
        if (d->first_binding > p->binding_count || d->binding_count > p->binding_count - d->first_binding)
            return "a draw's bindings outside the pass";
        if (!d->primitive || d->primitive > HOST_GFX_PRIMITIVE_TRIANGLE_FAN) return "a draw of no primitive";
        if (!d->instances) return "a draw of no instances";
        if (d->index_type && (d->index_type != HOST_GFX_INDEX_U8 && d->index_type != HOST_GFX_INDEX_U16 &&
                              d->index_type != HOST_GFX_INDEX_U32))
            return "a draw of no index type";
        if (d->index_type && !in_data(p, d->index_offset, (uint64_t)d->count * d->index_type))
            return "a draw's indices outside the pass's data";
    }
    return NULL;
}

void host_gfx_pass_submit(const HostGfxPass *pass) {
    const HostGfxApi *a = required("pass submit");
    const char *e = pass_error(pass);
    if (e) {
        atomic_fetch_add(&errors, 1);
        hos_fatal(NULL, "host graphics: invalid pass: %s", e);
    }
    atomic_fetch_add(&passes, 1);
    atomic_fetch_add(&draws, pass->draw_count);
    a->pass_submit(pass);
}

void host_gfx_stats(uint64_t *pass_count, uint64_t *draw_count, uint64_t *error_count) {
    if (pass_count) *pass_count = atomic_load(&passes);
    if (draw_count) *draw_count = atomic_load(&draws);
    if (error_count) *error_count = atomic_load(&errors);
}
