/* OoT replacement seam for graphics work owned by the host. Each ui_layer_draw call becomes one host pass of draw
   records: the program, blocks, textures, states and draws the pane renderers issue are recorded at the game's binding
   helpers, by value, the way the game's own shaders will read them. While the recorder is being completed the helpers
   still issue their NVN calls; the final ui_layer_draw cut stops them. Panes are classified by their renderer class so
   an unknown class is diagnosed. */
#include "host_gfx_runtime.h"
#include "patches.h"
#include "hos.h"
#include <stdlib.h>
#include <string.h>

/* ---- pane classes ---- */

static uint64_t n_ui_passes, n_ui_draws, n_ui_wrong_owner, n_ui_segments, n_ui_unknown, n_ui_unmapped;

static int oot_ui_visible(uint64_t pane) {
    return hos_guest_range(pane, 0xb0) && !(*(uint8_t *)GP(pane + 0xac) & 1);
}

/* Pane renderer classes, told by the vtable ui_pane_build stores at pane + 8 (its GOT entry's value + 0x10). Only three
   classes draw (their slot +0x28); kinds 0, 3, 4, 6 and 7 have an empty draw. */
#ifndef OOT_UI_GOT_NULL
#define OOT_UI_GOT_NULL 0x84cb7100    /* kind 0 */
#define OOT_UI_GOT_PICTURE 0x84cb7120 /* kind 1: f_81550720, one material quad, a mask quad first when the mask is on */
#define OOT_UI_GOT_TEXT 0x84cb7128    /* kind 2: f_8155cd80, glyph instances per font sheet */
#define OOT_UI_GOT_KIND3 0x84cb70a0
#define OOT_UI_GOT_KIND4 0x84cb7110
#define OOT_UI_GOT_CAPTURE 0x84cb70b0 /* kind 5: f_8154ee50, one material quad over a captured texture */
#define OOT_UI_GOT_KIND6 0x84cb7118
#define OOT_UI_GOT_KIND7 0x84cb7108
#endif
#ifndef OOT_UI_VT
#define OOT_UI_VT(got) (G64(got) + 0x10)
#endif
enum { OOT_UI_EMPTY, OOT_UI_PICTURE, OOT_UI_TEXT, OOT_UI_CAPTURE, OOT_UI_UNKNOWN = ~0u };

static uint32_t oot_ui_kind(uint64_t renderer) {
    if (!hos_guest_range(renderer, 8)) return OOT_UI_UNKNOWN;
    const uint64_t vt = G64(renderer);
    if (vt == OOT_UI_VT(OOT_UI_GOT_PICTURE)) return OOT_UI_PICTURE;
    if (vt == OOT_UI_VT(OOT_UI_GOT_TEXT)) return OOT_UI_TEXT;
    if (vt == OOT_UI_VT(OOT_UI_GOT_CAPTURE)) return OOT_UI_CAPTURE;
    if (vt == OOT_UI_VT(OOT_UI_GOT_NULL) || vt == OOT_UI_VT(OOT_UI_GOT_KIND3) || vt == OOT_UI_VT(OOT_UI_GOT_KIND4) ||
        vt == OOT_UI_VT(OOT_UI_GOT_KIND6) || vt == OOT_UI_VT(OOT_UI_GOT_KIND7))
        return OOT_UI_EMPTY;
    return OOT_UI_UNKNOWN;
}

/* ---- the game's enums ---- */

/* The game's helpers take agl enums and turn them into NVN's through tables: f_812c3480 (shader stage), f_812c3470
   (primitive), f_812c34e0 (index type). */
#ifndef OOT_GFX_STAGE_TABLE
#define OOT_GFX_STAGE_TABLE 0x83e79c9c
#define OOT_GFX_PRIMITIVE_TABLE 0x83e79c60
#define OOT_GFX_INDEX_TABLE 0x83e7a994
#endif

/* NVNshaderStage (vertex, fragment, geometry, tess control, tess eval, compute) as a host stage, HOST_GFX_STAGES for none */
static uint32_t oot_gfx_stage(uint32_t nvn) {
    static const uint32_t host[] = {HOST_GFX_STAGE_VERTEX, HOST_GFX_STAGE_FRAGMENT, HOST_GFX_STAGE_GEOMETRY,
                                    HOST_GFX_STAGE_TESS_CONTROL, HOST_GFX_STAGE_TESS_EVAL, HOST_GFX_STAGE_COMPUTE};
    return nvn < 6 ? host[nvn] : HOST_GFX_STAGES;
}

/* NVNdrawPrimitive as a host primitive, 0 for one the host does not draw */
static uint32_t oot_gfx_primitive(uint32_t nvn) {
    switch (nvn) {
    case 0: return HOST_GFX_PRIMITIVE_POINTS;
    case 1: return HOST_GFX_PRIMITIVE_LINES;
    case 3: return HOST_GFX_PRIMITIVE_LINE_STRIP;
    case 4: return HOST_GFX_PRIMITIVE_TRIANGLES;
    case 5: return HOST_GFX_PRIMITIVE_TRIANGLE_STRIP;
    case 6: return HOST_GFX_PRIMITIVE_TRIANGLE_FAN;
    default: return 0;
    }
}

/* NVNindexType (unsigned byte, short, int) as a host index type */
static uint32_t oot_gfx_index(uint32_t nvn) {
    return nvn == 0 ? HOST_GFX_INDEX_U8 : nvn == 1 ? HOST_GFX_INDEX_U16 : nvn == 2 ? HOST_GFX_INDEX_U32 : 0;
}

/* ---- the recorder ---- */

#define OOT_REC_DRAWS 4096
#define OOT_REC_BINDINGS (OOT_REC_DRAWS * 12)
#define OOT_REC_DATA (4u << 20)
#define OOT_REC_BOUND 48

typedef struct OotRecorder {
    HostGfxDraw draws[OOT_REC_DRAWS];
    HostGfxBinding bindings[OOT_REC_BINDINGS];
    uint8_t data[OOT_REC_DATA];
    uint32_t draw_count, binding_count;
    uint64_t data_bytes;
    HostGfxBinding bound[OOT_REC_BOUND]; /* in effect now, one per kind, stage and slot */
    uint32_t bound_count;
    uint64_t program, program_handle, state[HOST_GFX_STATES];
    const char *error;                   /* the first binding the recorder could not take */
} OotRecorder;

/* A recorder per thread that draws UI layers, made on its first layer and kept: the pass is copied by the renderer. */
static OotRecorder *oot_rec_new(void) {
    OotRecorder *r = (OotRecorder *)calloc(1, sizeof *r);
    if (!r) hos_fatal(NULL, "host graphics: no memory for the OoT UI recorder");
    return r;
}

static void oot_rec_reset(OotRecorder *r) {
    r->draw_count = r->binding_count = r->bound_count = 0;
    r->data_bytes = 0;
    r->program = r->program_handle = 0;
    memset(r->state, 0, sizeof r->state);
    r->error = NULL;
}

static void oot_rec_fail(OotRecorder *r, const char *why) {
    if (!r->error) r->error = why;
}

/* copies n guest bytes at addr into the pass's data, 16-byte aligned; returns the offset or UINT64_MAX */
static uint64_t oot_rec_bytes(OotRecorder *r, uint64_t addr, uint64_t n) {
    const uint64_t at = (r->data_bytes + 15) & ~15ull;
    if (!n || !hos_guest_range(addr, n)) {
        oot_rec_fail(r, "a block or index range outside guest memory");
        return UINT64_MAX;
    }
    if (at > OOT_REC_DATA || n > OOT_REC_DATA - at) hos_fatal(NULL, "host graphics: OoT UI pass data capacity exceeded");
    memcpy(r->data + at, GP(addr), n);
    r->data_bytes = at + n;
    return at;
}

static void oot_rec_bind(OotRecorder *r, const HostGfxBinding *b) {
    for (uint32_t i = 0; i < r->bound_count; i++) {
        HostGfxBinding *o = &r->bound[i];
        if (o->kind == b->kind && o->stage == b->stage && o->slot == b->slot) {
            *o = *b;
            return;
        }
    }
    if (r->bound_count == OOT_REC_BOUND) hos_fatal(NULL, "host graphics: too many OoT UI bindings at once");
    r->bound[r->bound_count++] = *b;
}

/* a block bound by the game: (slot, agl stage, &{GPU address, ...}, bytes) */
static void oot_rec_block(OotRecorder *r, uint32_t kind, uint32_t slot, uint32_t agl_stage, uint64_t ref, uint64_t size) {
    const uint32_t stage = agl_stage < 6 ? oot_gfx_stage(G32(OOT_GFX_STAGE_TABLE + 4ull * agl_stage)) : HOST_GFX_STAGES;
    if (stage == HOST_GFX_STAGES) {
        oot_rec_fail(r, "a block of no shader stage");
        return;
    }
    if (!hos_guest_range(ref, 8) || size > UINT32_MAX) {
        oot_rec_fail(r, "a block of no buffer reference");
        return;
    }
    const uint64_t at = oot_rec_bytes(r, G64(ref), size);
    if (at == UINT64_MAX) return;
    const HostGfxBinding b = {.kind = kind, .stage = stage, .slot = slot, .size = (uint32_t)size, .offset = at};
    oot_rec_bind(r, &b);
}

static void oot_rec_texture(OotRecorder *r, uint32_t slot, uint32_t agl_stage, uint64_t texture_id, uint64_t sampler_id) {
    const uint32_t stage = agl_stage < 6 ? oot_gfx_stage(G32(OOT_GFX_STAGE_TABLE + 4ull * agl_stage)) : HOST_GFX_STAGES;
    if (stage == HOST_GFX_STAGES) {
        oot_rec_fail(r, "a texture of no shader stage");
        return;
    }
    if (!hos_guest_range(texture_id, 4) || !hos_guest_range(sampler_id, 4)) {
        oot_rec_fail(r, "a texture of no ids");
        return;
    }
    const HostGfxBinding b = {.kind = HOST_GFX_BIND_TEXTURE, .stage = stage, .slot = slot,
                              .texture_source = G32(texture_id), .sampler_source = G32(sampler_id)};
    oot_rec_bind(r, &b);
}

/* draw_elements_instanced's arguments after the command holder */
static void oot_rec_draw(OotRecorder *r, uint32_t agl_primitive, uint32_t agl_index, uint64_t ref, uint32_t count,
                         int32_t base_vertex, uint32_t instances, uint32_t base_instance) {
    if (agl_primitive >= 16 || agl_index >= 4) {
        oot_rec_fail(r, "a draw of an unknown primitive or index type");
        return;
    }
    const uint32_t primitive = oot_gfx_primitive(G32(OOT_GFX_PRIMITIVE_TABLE + 4ull * agl_primitive));
    const uint32_t index = oot_gfx_index(G32(OOT_GFX_INDEX_TABLE + 4ull * agl_index));
    if (!primitive || !index) {
        oot_rec_fail(r, "a draw of a primitive or index type the host does not draw");
        return;
    }
    if (!instances || !count) return;
    if (!hos_guest_range(ref, 8)) {
        oot_rec_fail(r, "a draw of no index buffer reference");
        return;
    }
    const uint64_t at = oot_rec_bytes(r, G64(ref), (uint64_t)count * index);
    if (at == UINT64_MAX) return;
    if (r->draw_count == OOT_REC_DRAWS || r->binding_count > OOT_REC_BINDINGS - r->bound_count)
        hos_fatal(NULL, "host graphics: OoT UI pass capacity exceeded");
    HostGfxDraw *d = &r->draws[r->draw_count++];
    memset(d, 0, sizeof *d);
    d->program_source = r->program;
    d->program.value = r->program_handle;
    memcpy(d->state_source, r->state, sizeof d->state_source);
    d->primitive = primitive;
    d->index_type = index;
    d->index_offset = at;
    d->count = count;
    d->base_vertex = base_vertex;
    d->instances = instances;
    d->base_instance = base_instance;
    d->first_binding = r->binding_count;
    d->binding_count = r->bound_count;
    memcpy(r->bindings + r->binding_count, r->bound, r->bound_count * sizeof *r->bound);
    r->binding_count += r->bound_count;
    if (!r->program) oot_rec_fail(r, "a draw with no program");
}

/* ---- programs ---- */

/* The game's programs, made as host programs where the game sets up its shaders: nn::gfx Shader::Initialize
   (gfx_shader_initialize: nvnProgramSetShaders, nvnProgramSetShadersExt or a program builder), agl's
   shader_program_create (nvnProgramSetShaders) and the SMAA, NDSR and NDVE setups (program builders). Each stage is
   NVNshaderData {code GPU address, control section}. A program object maps to its host program until the game
   finalizes or sets it up again. The map is keyed by the object's guest address, compatibility data. */
#define OOT_PROGRAMS (1u << 16)
typedef struct { uint64_t object, handle; } OotProgram; /* object 0: a free slot */
static OotProgram oot_programs[OOT_PROGRAMS];
static uint32_t oot_program_count;
static os_mutex oot_programs_lock = OS_MUTEX_INIT;
static uint64_t n_programs_made, n_programs_released;

static uint32_t oot_program_hash(uint64_t object) {
    return (uint32_t)((object >> 4) * 0x9e3779b97f4a7c15ull >> 32) & (OOT_PROGRAMS - 1);
}

/* the object's slot index, or the free slot that ends its probe (with the lock held; the table is never full) */
static uint32_t oot_program_find(uint64_t object) {
    uint32_t k = oot_program_hash(object);
    while (oot_programs[k].object && oot_programs[k].object != object) k = (k + 1) & (OOT_PROGRAMS - 1);
    return k;
}

/* empties slot i and moves later entries of the run back into it (linear probing without tombstones) */
static void oot_program_erase(uint32_t i) {
    for (uint32_t j = i;;) {
        j = (j + 1) & (OOT_PROGRAMS - 1);
        if (!oot_programs[j].object) break;
        const uint32_t home = oot_program_hash(oot_programs[j].object);
        /* j's entry may fill i when its home is not cyclically within (i, j] */
        const int stays = i <= j ? (home > i && home <= j) : (home > i || home <= j);
        if (stays) continue;
        oot_programs[i] = oot_programs[j];
        i = j;
    }
    oot_programs[i].object = oot_programs[i].handle = 0;
    oot_program_count--;
}

/* the host program of a game program object, 0 when the seam has none */
static uint64_t oot_program_handle(uint64_t object) {
    os_mutex_lock(&oot_programs_lock);
    const uint64_t h = oot_programs[oot_program_find(object)].handle;
    os_mutex_unlock(&oot_programs_lock);
    return h;
}

static void oot_program_forget(uint64_t object) {
    if (!object) return;
    os_mutex_lock(&oot_programs_lock);
    const uint32_t k = oot_program_find(object);
    const HostGfxHandle h = {oot_programs[k].handle};
    if (oot_programs[k].object) oot_program_erase(k);
    os_mutex_unlock(&oot_programs_lock);
    if (h.value) {
        host_gfx_program_release(h);
        __atomic_add_fetch(&n_programs_released, 1, __ATOMIC_RELAXED);
    }
}

/* data: n NVNshaderData entries of stride bytes (16, or 0x18 for NVNshaderDataExt), each {code, control, ...} */
static void oot_program_set(uint64_t object, int32_t n, uint64_t data, uint32_t stride) {
    oot_program_forget(object);
    if (!object || n < 1 || n > HOST_GFX_PROGRAM_STAGES || !hos_guest_range(data, (uint64_t)stride * n)) return;
    HostGfxProgramDesc d = {.stage_count = (uint32_t)n};
    for (int32_t i = 0; i < n; i++) {
        d.stages[i].code_source = G64(data + (uint64_t)stride * i);
        d.stages[i].control_source = G64(data + (uint64_t)stride * i + 8);
        if (!d.stages[i].code_source || !d.stages[i].control_source) return;
    }
    const HostGfxHandle h = host_gfx_program_create(&d);
    os_mutex_lock(&oot_programs_lock);
    if (oot_program_count >= OOT_PROGRAMS / 2) hos_fatal(NULL, "host graphics: too many OoT programs");
    OotProgram *e = &oot_programs[oot_program_find(object)];
    if (!e->object) oot_program_count++;
    else host_gfx_program_release((HostGfxHandle){e->handle}); /* set up again by another thread meanwhile */
    e->object = object, e->handle = h.value;
    os_mutex_unlock(&oot_programs_lock);
    __atomic_add_fetch(&n_programs_made, 1, __ATOMIC_RELAXED);
}

/* before the game's nvnProgramSetShaders(program, n, shaderData) calls */
PATCH_AT(0x812c45f4, word(0xd63f0100), before, none, oot_program_setup, as(x0, program), as(w1, n), as(x2, data)) {
    oot_program_set(program, (int32_t)n, data, 16);
}
PATCH_AT_SITE(0x80656ca8, word(0xd63f0100), before, none, oot_program_setup, as(x0, program), as(w1, n), as(x2, data));

/* before gfx_shader_initialize's nvnProgramSetShadersExt(program, n, NVNshaderDataExt *) */
PATCH_AT(0x812c4848, word(0xd63f0100), before, none, oot_program_setup_ext, as(x0, program), as(w1, n), as(x2, data)) {
    oot_program_set(program, (int32_t)n, data, 0x18);
}

/* The builder path: nvnProgramBuilderSetShaders(builder, n, shaderData), then, in the same function,
   nvnProgramInitializeFromBuilder(program, builder). The builder's stages are taken from its SetShaders call; the
   builder object itself belongs to the NVN layer. */
static _Thread_local uint64_t oot_builder, oot_builder_data;
static _Thread_local int32_t oot_builder_n;

PATCH_AT(0x812c4e7c, word(0xd63f0100), before, none, oot_program_builder, as(x0, builder), as(w1, n), as(x2, data)) {
    oot_builder = builder, oot_builder_n = (int32_t)n, oot_builder_data = data;
}
PATCH_AT_SITE(0x8150247c, word(0xd63f0100), before, none, oot_program_builder, as(x0, builder), as(w1, n), as(x2, data));
PATCH_AT_SITE(0x815024f4, word(0xd63f0100), before, none, oot_program_builder, as(x0, builder), as(w1, n), as(x2, data));
PATCH_AT_SITE(0x81502564, word(0xd63f0100), before, none, oot_program_builder, as(x0, builder), as(w1, n), as(x2, data));
PATCH_AT_SITE(0x815025d4, word(0xd63f0100), before, none, oot_program_builder, as(x0, builder), as(w1, n), as(x2, data));
PATCH_AT_SITE(0x81502644, word(0xd63f0100), before, none, oot_program_builder, as(x0, builder), as(w1, n), as(x2, data));
PATCH_AT_SITE(0x81503324, word(0xd63f0100), before, none, oot_program_builder, as(x0, builder), as(w1, n), as(x2, data));
PATCH_AT_SITE(0x81503394, word(0xd63f0100), before, none, oot_program_builder, as(x0, builder), as(w1, n), as(x2, data));
PATCH_AT_SITE(0x815033fc, word(0xd63f0100), before, none, oot_program_builder, as(x0, builder), as(w1, n), as(x2, data));
PATCH_AT_SITE(0x81503464, word(0xd63f0100), before, none, oot_program_builder, as(x0, builder), as(w1, n), as(x2, data));
PATCH_AT_SITE(0x815034cc, word(0xd63f0100), before, none, oot_program_builder, as(x0, builder), as(w1, n), as(x2, data));
PATCH_AT_SITE(0x81503d70, word(0xd63f0100), before, none, oot_program_builder, as(x0, builder), as(w1, n), as(x2, data));
PATCH_AT_SITE(0x8210aa24, word(0xd63f0100), before, none, oot_program_builder, as(x0, builder), as(w1, n), as(x2, data));
PATCH_AT_SITE(0x82106290, word(0xd63f0100), before, none, oot_program_builder, as(x0, builder), as(w1, n), as(x2, data));
PATCH_AT_SITE(0x82106750, word(0xd63f0100), before, none, oot_program_builder, as(x0, builder), as(w1, n), as(x2, data));

PATCH_AT(0x812c4e94, word(0xd63f0100), before, none, oot_program_from_builder, as(x0, program), as(x1, builder)) {
    if (builder == oot_builder) oot_program_set(program, oot_builder_n, oot_builder_data, 16);
    else oot_program_forget(program);
    oot_builder = 0;
}
PATCH_AT_SITE(0x81502494, word(0xd63f0100), before, none, oot_program_from_builder, as(x0, program), as(x1, builder));
PATCH_AT_SITE(0x81502504, word(0xd63f0100), before, none, oot_program_from_builder, as(x0, program), as(x1, builder));
PATCH_AT_SITE(0x81502574, word(0xd63f0100), before, none, oot_program_from_builder, as(x0, program), as(x1, builder));
PATCH_AT_SITE(0x815025e4, word(0xd63f0100), before, none, oot_program_from_builder, as(x0, program), as(x1, builder));
PATCH_AT_SITE(0x81502654, word(0xd63f0100), before, none, oot_program_from_builder, as(x0, program), as(x1, builder));
PATCH_AT_SITE(0x8150333c, word(0xd63f0100), before, none, oot_program_from_builder, as(x0, program), as(x1, builder));
PATCH_AT_SITE(0x815033a4, word(0xd63f0100), before, none, oot_program_from_builder, as(x0, program), as(x1, builder));
PATCH_AT_SITE(0x8150340c, word(0xd63f0100), before, none, oot_program_from_builder, as(x0, program), as(x1, builder));
PATCH_AT_SITE(0x81503474, word(0xd63f0100), before, none, oot_program_from_builder, as(x0, program), as(x1, builder));
PATCH_AT_SITE(0x815034dc, word(0xd63f0100), before, none, oot_program_from_builder, as(x0, program), as(x1, builder));
PATCH_AT_SITE(0x81503d88, word(0xd63f0100), before, none, oot_program_from_builder, as(x0, program), as(x1, builder));
PATCH_AT_SITE(0x8210aa3c, word(0xd63f0100), before, none, oot_program_from_builder, as(x0, program), as(x1, builder));
PATCH_AT_SITE(0x821062a8, word(0xd63f0100), before, none, oot_program_from_builder, as(x0, program), as(x1, builder));
PATCH_AT_SITE(0x82106768, word(0xd63f0100), before, none, oot_program_from_builder, as(x0, program), as(x1, builder));

/* before the game's nvnProgramFinalize(program) calls */
PATCH_AT(0x812c4f30, word(0xd63f0100), before, none, oot_program_finalize, as(x0, program)) {
    oot_program_forget(program);
}
PATCH_AT_SITE(0x80656dd0, word(0xd63f0100), before, none, oot_program_finalize, as(x0, program));
PATCH_AT_SITE(0x8098aa6c, word(0xd63f0100), before, none, oot_program_finalize, as(x0, program));
PATCH_AT_SITE(0x81502708, word(0xd63f0100), before, none, oot_program_finalize, as(x0, program));
PATCH_AT_SITE(0x81502714, word(0xd63f0100), before, none, oot_program_finalize, as(x0, program));
PATCH_AT_SITE(0x81502720, word(0xd63f0100), before, none, oot_program_finalize, as(x0, program));
PATCH_AT_SITE(0x8150272c, word(0xd63f0100), before, none, oot_program_finalize, as(x0, program));
PATCH_AT_SITE(0x81502738, word(0xd63f0100), before, none, oot_program_finalize, as(x0, program));
PATCH_AT_SITE(0x815035a8, word(0xd63f0100), before, none, oot_program_finalize, as(x0, program));
PATCH_AT_SITE(0x815035b4, word(0xd63f0100), before, none, oot_program_finalize, as(x0, program));
PATCH_AT_SITE(0x815035c0, word(0xd63f0100), before, none, oot_program_finalize, as(x0, program));
PATCH_AT_SITE(0x815035cc, word(0xd63f0100), before, none, oot_program_finalize, as(x0, program));
PATCH_AT_SITE(0x815035d8, word(0xd63f0100), before, none, oot_program_finalize, as(x0, program));
PATCH_AT_SITE(0x81503de0, word(0xd63f0100), before, none, oot_program_finalize, as(x0, program));
PATCH_AT_SITE(0x82106328, word(0xd63f0100), before, none, oot_program_finalize, as(x0, program));
PATCH_AT_SITE(0x821067c0, word(0xd63f0100), before, none, oot_program_finalize, as(x0, program));

/* ---- the UI layer pass ---- */

static _Thread_local OotRecorder *ui_rec;
static _Thread_local uint64_t ui_layer;
static _Thread_local uint32_t ui_width, ui_height; /* the layer's target size, from its first drawing pane */

/* the recorder of the UI layer this thread is drawing, NULL outside one */
static OotRecorder *oot_ui_rec(void) { return ui_layer ? ui_rec : NULL; }

static void oot_ui_classify(uint64_t pane) {
    if (!ui_layer || !oot_ui_visible(pane)) return;
    const uint64_t renderer = G64(pane + 8);
    if (oot_ui_kind(renderer) != OOT_UI_UNKNOWN) return;
    if (__atomic_add_fetch(&n_ui_unknown, 1, __ATOMIC_RELAXED) == 1)
        hos_log("host graphics: OoT UI pane %#llx has a renderer of no ui_pane_build class (vtable %#llx)",
                (unsigned long long)pane, (unsigned long long)(hos_guest_range(renderer, 8) ? G64(renderer) : 0));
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

/* f_8154abb0 is the pane's final renderer-object dispatch. */
PATCH_FUNC(0x8154abb0, word(0xd503237f), body(0x8ea83e94548e944d), aapcs, none, oot_ui_pane_dispatch,
           orig, as(x0, pane), as(x1, draw_arg)) {
    oot_ui_target(G64(draw_arg + 0x10));
    oot_ui_classify(pane);
    return guest_orig(orig, pane, draw_arg);
}

/* One pass per whole ui_layer_draw call, submitted exactly once when that call returns. */
uint64_t oot_host_ui_begin(uint64_t layer) {
    if (ui_layer) {
        __atomic_add_fetch(&n_ui_wrong_owner, 1, __ATOMIC_RELAXED);
        hos_fatal(NULL, "host graphics: nested OoT UI collection");
    }
    if (!ui_rec) ui_rec = oot_rec_new();
    oot_rec_reset(ui_rec);
    ui_width = ui_height = 0;
    ui_layer = layer;
    return 0;
}

void oot_host_ui_end(uint64_t layer) {
    if (ui_layer != layer) hos_fatal(NULL, "host graphics: OoT UI collection ended by another layer");
    OotRecorder *r = ui_rec;
    if (r->error && __atomic_add_fetch(&n_ui_unmapped, 1, __ATOMIC_RELAXED) <= 8)
        hos_log("host graphics: an OoT UI layer pass is incomplete: %s", r->error);
    const HostGfxPass pass = {.source = layer, .width = ui_width, .height = ui_height, .draw_count = r->draw_count,
                              .binding_count = r->binding_count, .data_bytes = r->data_bytes, .draws = r->draws,
                              .bindings = r->bindings, .data = r->data};
    host_gfx_pass_submit(&pass);
    __atomic_add_fetch(&n_ui_passes, 1, __ATOMIC_RELAXED);
    __atomic_add_fetch(&n_ui_draws, r->draw_count, __ATOMIC_RELAXED);
    ui_layer = 0;
}

PATCH_FUNC(0x81559630, word(0xd503237f), body(0x1c43980018278a50), aapcs, x0, oot_host_ui_segment, orig) {
    if (ui_layer) __atomic_add_fetch(&n_ui_segments, 1, __ATOMIC_RELAXED);
    return guest_orig(orig);
}

PATCH_FUNC(0x81557ca0, word(0xd503237f), body(0x69804cbfc5cdbf3c), aapcs, x0, oot_host_ui_layer_draw,
           orig, as(x0, renderer), as(x1, layer), as(x2, frame)) {
    oot_host_ui_begin(layer);
    const uint64_t result = guest_orig(orig, renderer, layer, frame);
    oot_host_ui_end(layer);
    return result;
}

/* ---- the game's binding helpers, recorded while a UI layer draws on this thread ---- */

/* vfx_emitter_ubo_write: nvnCommandBufferBindUniformBuffer(stage, slot, [ref], size) */
PATCH_FUNC(0x8002d440, word(0xd503237f), body(0x35501ff77ddf41bc), aapcs, x0, oot_gfx_bind_uniform,
           orig, as(x0, holder), as(w1, slot), as(w2, stage), as(x3, ref), as(x4, size)) {
    OotRecorder *r = oot_ui_rec();
    if (r) oot_rec_block(r, HOST_GFX_BIND_UNIFORM, slot, stage, ref, size);
    return guest_orig(orig, holder, slot, stage, ref, size);
}

/* f_812be080: nvnCommandBufferBindStorageBuffer(stage, slot, [ref], size) */
PATCH_FUNC(0x812be080, word(0xd503237f), body(0x3211f2a5e77d9216), aapcs, x0, oot_gfx_bind_storage,
           orig, as(x0, holder), as(w1, slot), as(w2, stage), as(x3, ref), as(x4, size)) {
    OotRecorder *r = oot_ui_rec();
    if (r) oot_rec_block(r, HOST_GFX_BIND_STORAGE, slot, stage, ref, size);
    return guest_orig(orig, holder, slot, stage, ref, size);
}

/* draw_texture_handle: nvnCommandBufferBindTexture(stage, slot, handle of texture id [x3] and sampler id [x4]) */
PATCH_FUNC(0x80104de0, word(0xd503237f), body(0x3b008a619af47d54), aapcs, x0, oot_gfx_bind_texture,
           orig, as(x0, holder), as(w1, slot), as(w2, stage), as(x3, texture_id), as(x4, sampler_id)) {
    OotRecorder *r = oot_ui_rec();
    if (r) oot_rec_texture(r, slot, stage, texture_id, sampler_id);
    return guest_orig(orig, holder, slot, stage, texture_id, sampler_id);
}

/* f_812bd9d0: binds the nn::gfx shader object's NVN program ([shader + 8]) with nvnCommandBufferBindProgram */
PATCH_FUNC(0x812bd9d0, word(0xd503237f), body(0x35b55d5872d1b51c), aapcs, x0, oot_gfx_bind_program,
           orig, as(x0, holder), as(x1, shader), as(w2, stages)) {
    OotRecorder *r = oot_ui_rec();
    if (r) {
        r->program = shader && hos_guest_range(shader, 0x10) ? G64(shader + 8) : 0;
        r->program_handle = r->program ? oot_program_handle(r->program) : 0;
    }
    return guest_orig(orig, holder, shader, stages);
}

/* f_812bd8e0: polygon state, polygon offset clamp, multisample state and sample mask from one game state object */
PATCH_FUNC(0x812bd8e0, word(0xd503237f), body(0x4517cf9f97d380d4), aapcs, x0, oot_gfx_bind_polygon,
           orig, as(x0, holder), as(x1, state)) {
    OotRecorder *r = oot_ui_rec();
    if (r) r->state[HOST_GFX_STATE_POLYGON] = state;
    return guest_orig(orig, holder, state);
}

/* f_800381e0: blend states, channel mask and colour states and blend colour from one game state object */
PATCH_FUNC(0x800381e0, word(0xd503237f), body(0x995d7a5d847b733f), aapcs, x0, oot_gfx_bind_blend,
           orig, as(x0, holder), as(x1, state)) {
    OotRecorder *r = oot_ui_rec();
    if (r) r->state[HOST_GFX_STATE_BLEND] = state;
    return guest_orig(orig, holder, state);
}

/* draw_elements_instanced: (primitive, index type, &{index buffer address}, count, base vertex, instances, base instance) */
PATCH_FUNC(0x8008f840, word(0xd503237f), body(0xe735d639f46de3f1), aapcs, x0, oot_gfx_draw_elements,
           orig, as(x0, holder), as(w1, primitive), as(w2, index), as(x3, ref), as(w4, count), as(w5, base_vertex),
           as(w6, instances), as(w7, base_instance)) {
    OotRecorder *r = oot_ui_rec();
    if (r) oot_rec_draw(r, primitive, index, ref, count, (int32_t)base_vertex, instances, base_instance);
    return guest_orig(orig, holder, primitive, index, ref, count, base_vertex, instances, base_instance);
}
