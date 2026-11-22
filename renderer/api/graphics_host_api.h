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

enum { HOST_GFX_UI_SOLID = 1, HOST_GFX_UI_TEXTURE = 2, HOST_GFX_UI_GLYPH_RUN = 3 };
enum { HOST_GFX_UI_ITEM_EMPTY = 1u << 0 };

typedef struct HostGfxUiItem {
    uint32_t kind;
    uint32_t color;
    float x, y, width, height;
    float u0, v0, u1, v1;
    float transform[6];
    HostGfxHandle texture;
    HostGfxHandle clip;
    uint64_t text;                  /* guest text/glyph run identity, consumed while submitted */
    uint32_t text_bytes;
    uint32_t flags;
} HostGfxUiItem;

typedef struct HostGfxUiBatch {
    uint64_t source;
    HostGfxHandle target;
    HostGfxHandle capture;
    uint32_t width, height;
    uint32_t item_count;
    const HostGfxUiItem *items;
} HostGfxUiBatch;

typedef struct HostGfxApi {
    HostGfxHandle (*buffer_create)(const HostGfxBufferDesc *desc);
    void (*buffer_release)(HostGfxHandle buffer);
    void *(*buffer_map)(HostGfxHandle buffer, uint64_t offset, uint64_t size);
    HostGfxHandle (*texture_create)(const HostGfxTextureDesc *desc);
    void (*texture_release)(HostGfxHandle texture);
    void (*texture_upload)(HostGfxHandle texture, const HostGfxUpload *upload);
    void (*ui_submit)(const HostGfxUiBatch *batch);
} HostGfxApi;

#ifdef __cplusplus
}
#endif

#endif /* OUNCE_HOST_GFX_API_H */
