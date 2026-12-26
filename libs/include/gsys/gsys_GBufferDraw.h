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
/// The deferred shading's targets are set (the drawn set's buffer with the scene color's target; the material ID
/// depth first when the set writes channel 2), and the shading set's textures shown, when the pass is on
GUEST_REPLACE(pass_deferred_shading_begin) bool BeginDeferredShading(RenderPipelineDeferred& deferred, agl::DrawHolder& holder,
                                                                     RmViewRecord& view);
/// After the effects: the view's G-buffer given back, and the textures of the pre-deferred shading when its passes are
/// on (view_targets_free_at_effects)
GUEST_REPLACE(view_targets_free_at_effects) void FreeTargetsAtEffects(RenderPipelineDeferred& deferred, const RmViewRecord& view);
/// The deferred shading's target ends and the material ID depth is given back; the shading set's textures are put back
/// and those kept to its end given back
GUEST_REPLACE(pass_deferred_shading_end) void EndDeferredShading(RenderPipelineDeferred& deferred, agl::DrawHolder& holder,
                                                                 RmViewRecord& view);
/// The view's material IDs are drawn into the depth before the opaque models (kMergedSet's), and the shading's material
/// ID target shows that texture (the probe capture is not read)
GUEST_REPLACE(pass_pre_deferred_bind) void BindPreDeferred(RenderPipelineDeferred& deferred, agl::DrawHolder& holder,
                                                           RmViewRecord& view, const u8* pProbeCapture);

}  // namespace gsys
