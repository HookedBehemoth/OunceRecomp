#pragma once
#include "graphics_host_api.h"

void host_gfx_install(const HostGfxApi *api);
HostGfxHandle host_gfx_buffer_create(const HostGfxBufferDesc *desc);
void host_gfx_buffer_release(HostGfxHandle buffer);
void *host_gfx_buffer_map(HostGfxHandle buffer, uint64_t offset, uint64_t size);
HostGfxHandle host_gfx_texture_create(const HostGfxTextureDesc *desc);
void host_gfx_texture_release(HostGfxHandle texture);
void host_gfx_texture_upload(HostGfxHandle texture, const HostGfxUpload *upload);
void host_gfx_ui_submit(const HostGfxUiBatch *batch);
void host_gfx_stats(uint64_t *batches, uint64_t *items, uint64_t *errors);
