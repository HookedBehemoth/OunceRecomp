#ifndef OUNCE_HOST_GFX_API_H
#define OUNCE_HOST_GFX_API_H

/* Host-owned graphics API for the wholesale OoT renderer.
   This API carries resources and semantic work, never NVN command records. The runtime and renderer are built together,
   so callers do not negotiate versions. */
#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct { uint64_t value; } HostGfxHandle;
typedef struct { uint64_t lo, hi; } HostGfxRange;

enum {
    HOST_GFX_FORMAT_RGBA8 = 1,
    HOST_GFX_FORMAT_BGRA8,
    HOST_GFX_FORMAT_R8,
    HOST_GFX_FORMAT_R11G11B10F,
    HOST_GFX_FORMAT_D32F,
};

enum {
    HOST_GFX_BUFFER_VERTEX = 1,
    HOST_GFX_BUFFER_INDEX = 2,
    HOST_GFX_BUFFER_UNIFORM = 4,
    HOST_GFX_BUFFER_STORAGE = 8,
    HOST_GFX_BUFFER_CPU_READ = 16,
    HOST_GFX_BUFFER_CPU_WRITE = 32,
    HOST_GFX_BUFFER_FRAME = 64,
};

typedef struct HostGfxBufferDesc {
    uint64_t size;
    uint32_t flags;
    uint32_t alignment;
} HostGfxBufferDesc;

typedef struct HostGfxTextureDesc {
    uint32_t width, height, depth, levels, layers, format;
} HostGfxTextureDesc;

typedef struct HostGfxUpload {
    uint32_t source;                /* logical owner/source, not an NVN enum */
    uint32_t level, layer;
    uint32_t x, y, width, height;
    const void *data;
    uint64_t row_bytes, layer_bytes;
} HostGfxUpload;

/* A program made from the game's own shader code: one entry per stage, the code and its control section as the game
   handed them to its shader setup. They are compatibility data (the code by GPU address, the control section by guest
   address), read by the renderer's translator; the stage of each comes from its control section. */
#define HOST_GFX_PROGRAM_STAGES 6
typedef struct HostGfxProgramDesc {
    uint32_t stage_count;
    struct { uint64_t code_source, control_source; } stages[HOST_GFX_PROGRAM_STAGES];
} HostGfxProgramDesc;

/* A renderer-owned snapshot of the game's UI render state. Values use the NVN numeric enums at the boundary.
   Arrays are zero-initialized by callers. */
typedef struct HostGfxBlendTarget {
    uint32_t enabled;
    uint32_t src_rgb, dst_rgb, src_alpha, dst_alpha;
    uint32_t op_rgb, op_alpha;
} HostGfxBlendTarget;

typedef struct HostGfxRenderStateDesc {
    uint32_t polygon_cull, polygon_front, polygon_mode, polygon_offset_enable;
    uint32_t multisample_enable, samples, alpha_to_coverage, alpha_to_coverage_dither;
    uint32_t raster_samples, coverage_modulation, coverage_to_color_enable, coverage_to_color_output;
    uint32_t logic_enable, logic_op, alpha_test, alpha_func;
    uint32_t channel_mask[8];
    HostGfxBlendTarget blend[8];
    float blend_color[4];
} HostGfxRenderStateDesc;

/* Draw records. A record binds one of the game's own shader programs with resources and issues one draw, the way the game
   issued it; the host does not reinterpret what the shader reads. Records are grouped into passes. A pass carries its
   records, their bindings and the bytes their blocks and indices use, by value: the renderer copies what it keeps before
   the call returns. */
enum {
    HOST_GFX_STAGE_VERTEX,
    HOST_GFX_STAGE_TESS_CONTROL,
    HOST_GFX_STAGE_TESS_EVAL,
    HOST_GFX_STAGE_GEOMETRY,
    HOST_GFX_STAGE_FRAGMENT,
    HOST_GFX_STAGE_COMPUTE,
    HOST_GFX_STAGES,
};

enum { HOST_GFX_BIND_UNIFORM = 1, HOST_GFX_BIND_STORAGE = 2, HOST_GFX_BIND_TEXTURE = 3 };

enum {
    HOST_GFX_PRIMITIVE_POINTS = 1,
    HOST_GFX_PRIMITIVE_LINES,
    HOST_GFX_PRIMITIVE_LINE_STRIP,
    HOST_GFX_PRIMITIVE_TRIANGLES,
    HOST_GFX_PRIMITIVE_TRIANGLE_STRIP,
    HOST_GFX_PRIMITIVE_TRIANGLE_FAN,
};

enum { HOST_GFX_INDEX_U8 = 1, HOST_GFX_INDEX_U16 = 2, HOST_GFX_INDEX_U32 = 4 }; /* the value is the index size */

/* Texture and sampler handles name renderer pool ids plus one (so id zero is representable). Render state handles own a
   copied HostGfxRenderStateDesc. Program source remains compatibility data for diagnostics. */
typedef struct HostGfxBinding {
    uint32_t kind;                  /* HOST_GFX_BIND_* */
    uint32_t stage;                 /* HOST_GFX_STAGE_* */
    uint32_t slot;
    uint32_t size;                  /* a block's bytes */
    uint64_t offset;                /* a block: where its bytes start in the pass's data */
    uint64_t source_address;        /* the same block's GPU address for the direct renderer */
    HostGfxHandle texture, sampler;  /* renderer pool ids + 1; zero is no binding */
    uint64_t texture_source, sampler_source;
} HostGfxBinding;

enum { HOST_GFX_STATE_POLYGON, HOST_GFX_STATE_BLEND, HOST_GFX_STATES };

typedef struct HostGfxDraw {
    HostGfxHandle program;
    uint64_t program_source;
    HostGfxHandle state[HOST_GFX_STATES];
    uint32_t primitive;             /* HOST_GFX_PRIMITIVE_* */
    uint32_t index_type;            /* HOST_GFX_INDEX_*, 0 for a non-indexed draw */
    uint64_t index_offset;          /* where the indices start in the pass's data */
    uint32_t count;                 /* indices, or vertices of a non-indexed draw */
    int32_t base_vertex;
    uint32_t instances, base_instance;
    uint32_t first_binding, binding_count; /* the pass's bindings in effect for this draw */
} HostGfxDraw;

typedef struct HostGfxPass {
    uint64_t source;                /* the game's identity of the pass (a UI layer), compatibility data */
    HostGfxHandle target;
    uint32_t width, height;
    uint32_t draw_count, binding_count;
    uint64_t data_bytes;
    const HostGfxDraw *draws;
    const HostGfxBinding *bindings;
    const void *data;
} HostGfxPass;

typedef struct HostGfxApi {
    HostGfxHandle (*buffer_create)(const HostGfxBufferDesc *desc);
    void (*buffer_release)(HostGfxHandle buffer);
    void *(*buffer_map)(HostGfxHandle buffer, uint64_t offset, uint64_t size);
    HostGfxHandle (*texture_create)(const HostGfxTextureDesc *desc);
    void (*texture_release)(HostGfxHandle texture);
    void (*texture_upload)(HostGfxHandle texture, const HostGfxUpload *upload);
    HostGfxHandle (*program_create)(const HostGfxProgramDesc *desc);
    void (*program_release)(HostGfxHandle program);
    HostGfxHandle (*state_create)(const HostGfxRenderStateDesc *desc);
    void (*state_release)(HostGfxHandle state);
    void (*draw_submit)(void *command_list, const HostGfxDraw *draw, const HostGfxBinding *bindings,
                        const void *data, uint64_t index_address);
    void (*pass_submit)(const HostGfxPass *pass);
} HostGfxApi;

#ifdef __cplusplus
}
#endif

#endif /* OUNCE_HOST_GFX_API_H */
