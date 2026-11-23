/* Runtime side of the host-owned graphics API. Patches call these wrappers; the renderer implementation is installed
   while the executable loads its one matching renderer library. There is deliberately no NVN/list fallback. */
#include "host_gfx_runtime.h"
#include "rx_nvn.h"
#ifndef HOST_GFX_TEST
#include "renderer.h"
#endif
#include <stdatomic.h>
#include <string.h>

#ifndef HOST_GFX_TEST
#include "hos.h"
#else
#include <stdlib.h>
static void hos_fatal(void *ctx, const char *fmt, ...) { (void)ctx; (void)fmt; abort(); }
#endif

static _Atomic(const HostGfxApi *) api;
static _Atomic uint64_t passes, draws, errors;
static _Thread_local int ui_state_active;
static _Thread_local HostGfxRenderStateDesc ui_state;
static _Thread_local HostGfxDraw ui_pending_draw;
static _Thread_local const HostGfxBinding *ui_pending_bindings;
static _Thread_local const void *ui_pending_data;
static _Thread_local uint64_t ui_pending_index;
static _Thread_local int ui_draw_pending;
static _Thread_local HostGfxHandle ui_context_program;
#define HOST_GFX_UI_CONTEXT_BINDINGS 128
static _Thread_local HostGfxBinding ui_context_binding_storage[HOST_GFX_UI_CONTEXT_BINDINGS];
static _Thread_local const HostGfxBinding *ui_context_bindings;
static _Thread_local uint32_t ui_context_binding_count;
static _Thread_local const void *ui_context_data;
static _Atomic(HostGfxUiProgramResolver) ui_program_resolver;
static _Atomic uint32_t ui_unmapped_direct_draws;

void host_gfx_install(const HostGfxApi *next) {
    if (!next || !next->buffer_create || !next->buffer_release || !next->buffer_map ||
        !next->texture_create || !next->texture_release || !next->texture_upload || !next->program_create ||
        !next->program_release || !next->state_create || !next->state_release || !next->draw_submit || !next->pass_submit)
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

HostGfxHandle host_gfx_state_create(const HostGfxRenderStateDesc *desc) {
    if (!desc) hos_fatal(NULL, "host graphics: invalid render state");
    return required("render state create")->state_create(desc);
}

void host_gfx_state_release(HostGfxHandle state) {
    required("render state release")->state_release(state);
}

void host_gfx_ui_state_begin(void) {
    memset(&ui_state, 0, sizeof ui_state);
    ui_state.samples = ui_state.raster_samples = 1;
    ui_state.logic_op = NVN_LOGIC_OP_COPY;
    ui_state.alpha_func = NVN_ALPHA_FUNC_ALWAYS;
    for (uint32_t i = 0; i < 8; i++) ui_state.channel_mask[i] = 0xf;
    ui_state_active = 1;
    ui_context_program = (HostGfxHandle){0};
    ui_context_bindings = NULL;
    ui_context_binding_count = 0;
    ui_context_data = NULL;
}

void host_gfx_ui_state_end(void) {
    if (ui_draw_pending) hos_fatal(NULL, "host graphics: UI layer ended with a draw pending execution");
    ui_state_active = 0;
}
int host_gfx_ui_active(void) { return ui_state_active; }
void host_gfx_ui_set_program_resolver(HostGfxUiProgramResolver resolver) { atomic_store(&ui_program_resolver, resolver); }
void host_gfx_ui_program_bind(uint64_t guest_program) {
    if (!ui_state_active) return;
    const HostGfxUiProgramResolver resolver = atomic_load(&ui_program_resolver);
    const HostGfxHandle program = resolver ? resolver(guest_program) : (HostGfxHandle){0};
    host_gfx_ui_context_update(program, ui_context_bindings, ui_context_binding_count, ui_context_data);
}

void host_gfx_ui_state_bind(uint32_t kind, const void *bytes, uint32_t size) {
    if (!ui_state_active || !bytes) return;
    if (kind == 0 && size >= sizeof(nvn_blend_st)) {
        nvn_blend_st b;
        memcpy(&b, bytes, sizeof b);
        HostGfxBlendTarget *o = &ui_state.blend[b.target & 7];
        o->src_rgb = b.src_rgb; o->dst_rgb = b.dst_rgb; o->src_alpha = b.src_a; o->dst_alpha = b.dst_a;
        o->op_rgb = b.eq_rgb; o->op_alpha = b.eq_a;
    } else if (kind == 1 && size >= sizeof(nvn_color_st)) {
        nvn_color_st c;
        memcpy(&c, bytes, sizeof c);
        for (uint32_t i = 0; i < 8; i++) ui_state.blend[i].enabled = (c.blend_en >> i) & 1;
        ui_state.logic_op = c.logic_op;
        ui_state.alpha_func = c.alpha_func;
        ui_state.logic_enable = c.logic_op != 0;
        ui_state.alpha_test = c.alpha_func != 0;
    } else if (kind == 2 && size >= sizeof(nvn_chmask_st)) {
        nvn_chmask_st c;
        memcpy(&c, bytes, sizeof c);
        for (uint32_t i = 0; i < 8; i++) ui_state.channel_mask[i] = (c.mask >> (i * 4)) & 0xf;
    } else if (kind == 3 && size >= sizeof(nvn_ms_st)) {
        nvn_ms_st m;
        memcpy(&m, bytes, sizeof m);
        ui_state.multisample_enable = m.enable; ui_state.samples = m.samples;
        ui_state.alpha_to_coverage = m.a2c; ui_state.alpha_to_coverage_dither = m.a2c_dither;
        ui_state.raster_samples = m.raster_samples; ui_state.coverage_modulation = m.cov_mod;
        ui_state.coverage_to_color_enable = m.cov2color_en; ui_state.coverage_to_color_output = m.cov2color_out;
    } else if (kind == 4 && size >= sizeof(nvn_poly_st)) {
        nvn_poly_st p;
        memcpy(&p, bytes, sizeof p);
        ui_state.polygon_cull = p.cull; ui_state.polygon_front = p.front;
        ui_state.polygon_mode = p.mode; ui_state.polygon_offset_enable = p.offset_en;
    }
}

void host_gfx_ui_blend_color(const float rgba[4]) {
    if (ui_state_active && rgba) memcpy(ui_state.blend_color, rgba, sizeof ui_state.blend_color);
}

void host_gfx_ui_state_read(HostGfxRenderStateDesc *desc) {
    if (desc) *desc = ui_state;
}

void host_gfx_ui_draw_prepare(const HostGfxDraw *draw, const HostGfxBinding *bindings, const void *data,
                              uint64_t index_address) {
    if (!ui_state_active) hos_fatal(NULL, "host graphics: UI draw prepared outside a UI layer");
    if (!draw || !index_address || ui_draw_pending) hos_fatal(NULL, "host graphics: invalid or nested UI draw preparation");
    ui_pending_draw = *draw;
    ui_pending_bindings = bindings;
    ui_pending_data = data;
    ui_pending_index = index_address;
    ui_draw_pending = 1;
}

void host_gfx_ui_context_update(HostGfxHandle program, const HostGfxBinding *bindings, uint32_t binding_count,
                               const void *data) {
    if (!ui_state_active) return;
    if (binding_count > HOST_GFX_UI_CONTEXT_BINDINGS || (binding_count && !bindings))
        hos_fatal(NULL, "host graphics: invalid UI binding context");
    ui_context_program = program;
    if (binding_count) memcpy(ui_context_binding_storage, bindings, binding_count * sizeof *bindings);
    ui_context_bindings = ui_context_binding_storage;
    ui_context_binding_count = binding_count;
    ui_context_data = data;
}

void host_gfx_ui_binding_update(const HostGfxBinding *binding) {
    if (!ui_state_active || !binding) return;
    const int clear_texture = binding->kind == HOST_GFX_BIND_TEXTURE && !binding->texture.value && !binding->sampler.value;
    for (uint32_t i = 0; i < ui_context_binding_count; i++) {
        HostGfxBinding *old = &ui_context_binding_storage[i];
        if (old->kind == binding->kind && old->stage == binding->stage && old->slot == binding->slot) {
            if (clear_texture) {
                memmove(old, old + 1, (ui_context_binding_count - i - 1) * sizeof *old);
                ui_context_binding_count--;
                return;
            } else if (binding->kind == HOST_GFX_BIND_TEXTURE) {
                if (binding->texture.value) old->texture = binding->texture;
                if (binding->sampler.value) old->sampler = binding->sampler;
            } else *old = *binding;
            return;
        }
    }
    if (clear_texture) return;
    if (ui_context_binding_count == HOST_GFX_UI_CONTEXT_BINDINGS)
        hos_fatal(NULL, "host graphics: UI binding context capacity exceeded");
    ui_context_binding_storage[ui_context_binding_count++] = *binding;
    ui_context_bindings = ui_context_binding_storage;
}

int host_gfx_ui_draw_execute(uint64_t command_buffer, uint32_t primitive, uint32_t index_type, uint32_t count,
                             int32_t base_vertex, int32_t base_instance, uint32_t instances, uint64_t index_address) {
    if (!ui_state_active) return 0;
    if (!command_buffer) hos_fatal(NULL, "host graphics: pending UI draw has no command buffer");
#ifndef HOST_GFX_TEST
    void *list = cmd_list(command_buffer);
    if (!list) {
        hos_fatal(NULL, "host graphics: UI draw has no active renderer command list (command %#llx)",
                  (unsigned long long)command_buffer);
    }
    if (ui_draw_pending) {
        required("UI draw submit")->draw_submit(list, &ui_pending_draw, ui_pending_bindings, ui_pending_data, ui_pending_index);
    } else {
        if (!ui_context_program.value) {
            if (atomic_fetch_add(&ui_unmapped_direct_draws, 1) == 0)
                hos_log("host graphics: suppressed an unrecorded direct OoT UI draw with no host program");
            return 1;
        }
        if (!index_address || !count || !instances)
            hos_fatal(NULL, "host graphics: unrecorded OoT UI draw has invalid native parameters");
        HostGfxDraw draw = {0};
        draw.program = ui_context_program;
        switch (primitive) {
        case 0: draw.primitive = HOST_GFX_PRIMITIVE_POINTS; break;
        case 1: draw.primitive = HOST_GFX_PRIMITIVE_LINES; break;
        case 3: draw.primitive = HOST_GFX_PRIMITIVE_LINE_STRIP; break;
        case 4: draw.primitive = HOST_GFX_PRIMITIVE_TRIANGLES; break;
        case 5: draw.primitive = HOST_GFX_PRIMITIVE_TRIANGLE_STRIP; break;
        case 6: draw.primitive = HOST_GFX_PRIMITIVE_TRIANGLE_FAN; break;
        default: hos_fatal(NULL, "host graphics: unrecorded OoT UI draw has unsupported primitive %u", primitive);
        }
        if (index_type > 2) hos_fatal(NULL, "host graphics: unrecorded OoT UI draw has unsupported index type %u", index_type);
        draw.index_type = index_type == 0 ? HOST_GFX_INDEX_U8 : index_type == 1 ? HOST_GFX_INDEX_U16 : HOST_GFX_INDEX_U32;
        draw.count = count;
        draw.base_vertex = base_vertex;
        draw.base_instance = base_instance;
        draw.instances = instances;
        HostGfxRenderStateDesc state;
        host_gfx_ui_state_read(&state);
        draw.state[0] = draw.state[1] = required("UI fallback state create")->state_create(&state);
        draw.first_binding = 0;
        draw.binding_count = ui_context_binding_count;
        required("UI fallback draw submit")->draw_submit(list, &draw, ui_context_bindings, ui_context_data, index_address);
        required("UI fallback state release")->state_release(draw.state[0]);
    }
#else
    (void)command_buffer;
    (void)primitive; (void)index_type; (void)count; (void)base_vertex; (void)base_instance; (void)instances; (void)index_address;
#endif
    ui_draw_pending = 0;
    ui_pending_bindings = NULL;
    ui_pending_data = NULL;
    ui_pending_index = 0;
    return 1;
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
