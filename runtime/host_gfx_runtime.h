#pragma once
#include "graphics_host_api.h"

void host_gfx_install(const HostGfxApi *api);
HostGfxHandle host_gfx_buffer_create(const HostGfxBufferDesc *desc);
void host_gfx_buffer_release(HostGfxHandle buffer);
void *host_gfx_buffer_map(HostGfxHandle buffer, uint64_t offset, uint64_t size);
HostGfxHandle host_gfx_texture_create(const HostGfxTextureDesc *desc);
void host_gfx_texture_release(HostGfxHandle texture);
void host_gfx_texture_upload(HostGfxHandle texture, const HostGfxUpload *upload);
HostGfxHandle host_gfx_program_create(const HostGfxProgramDesc *desc);
void host_gfx_program_release(HostGfxHandle program);
HostGfxHandle host_gfx_state_create(const HostGfxRenderStateDesc *desc);
void host_gfx_state_release(HostGfxHandle state);
void host_gfx_ui_state_begin(void);
void host_gfx_ui_state_end(void);
void host_gfx_ui_state_bind(uint32_t kind, const void *bytes, uint32_t size);
int host_gfx_ui_active(void);
typedef HostGfxHandle (*HostGfxUiProgramResolver)(uint64_t guest_program);
void host_gfx_ui_set_program_resolver(HostGfxUiProgramResolver resolver);
void host_gfx_ui_program_bind(uint64_t guest_program);
void host_gfx_ui_blend_color(const float rgba[4]);
void host_gfx_ui_state_read(HostGfxRenderStateDesc *desc);
void host_gfx_ui_draw_prepare(const HostGfxDraw *draw, const HostGfxBinding *bindings, const void *data,
                              uint64_t index_address);
void host_gfx_ui_context_update(HostGfxHandle program, const HostGfxBinding *bindings, uint32_t binding_count,
                               const void *data);
void host_gfx_ui_binding_update(const HostGfxBinding *binding);
int host_gfx_ui_draw_execute(uint64_t command_buffer, uint32_t primitive, uint32_t index_type, uint32_t count,
                             int32_t base_vertex, int32_t base_instance, uint32_t instances, uint64_t index_address);
void host_gfx_pass_submit(const HostGfxPass *pass);
void host_gfx_stats(uint64_t *passes, uint64_t *draws, uint64_t *errors);
