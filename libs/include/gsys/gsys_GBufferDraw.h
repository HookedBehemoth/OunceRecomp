#pragma once

#include "agl/agl_DrawHolder.h"
#include "gsys/gsys_RenderPipeline.h"

namespace gsys {

/// The G-buffer's textures are made and its drawn set's targets set, with the depth and color of the target (pass_gbuffer_begin).
/// False: it has no channel
bool BeginGBuffer(RenderTargetFormat& format, agl::DrawHolder& holder, agl::RenderBuffer& target);
/// The drawn set's targets are set again (gbuffer_bind)
void BindGBuffer(RenderTargetFormat& format, agl::DrawHolder& holder);
/// The view's jobs read the channels' textures: the drawn set's, the merged set's where nothing is drawn (gbuffer_textures_set)
void SetGBufferTextures(const RenderTargetFormat& format, RmViewRecord& view);
/// The view's material IDs are drawn into the depth before the opaque models (kMergedSet's), and the shading's material
/// ID target shows that texture (the probe capture is not read)
GUEST_REPLACE(pass_pre_deferred_bind) void BindPreDeferred(RenderPipelineDeferred& deferred, agl::DrawHolder& holder,
                                                           RmViewRecord& view, const u8* pProbeCapture);

}  // namespace gsys
