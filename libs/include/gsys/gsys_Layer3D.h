#pragma once

#include "engine/engine_Boundary.h"
#include "nn/types.h"

namespace agl::lyr {
struct Layer;
struct LayerStep;
}  // namespace agl::lyr

namespace gsys {

class RenderPipeline;

/// The steps of a 3D layer
namespace Layer3DStep {
constexpr s32 Setup = 0;
constexpr s32 Camera = 1;
constexpr s32 DecalsStaticShadow = 2;
constexpr s32 OpaqueXlu = 4;
constexpr s32 SceneLayers = 5;
constexpr s32 PostEffects = 7;
constexpr s32 Last = 9;
}  // namespace Layer3DStep

/// A 3D layer's step (layer_3d_draw_method)
GUEST_REPLACE(layer_3d_draw_method) void DrawLayer3D(agl::lyr::Layer& layer, agl::lyr::LayerStep& step);
/// Step 0: the view's target rectangle and viewport, or the picture an earlier turn left (layer_step_kind0)
void DrawLayer3DSetup(RenderPipeline& pipeline, agl::lyr::LayerStep& step, s32 view);
/// Step 1: the view's camera blocks (layer_step_kind1)
void WriteLayer3DCamera(RenderPipeline& pipeline, s32 view);
/// Step 2: the static shadow, the decals' ambient occlusion, the probes' drawing (layer_decals_static_shadow)
void DrawLayer3DDecalsStaticShadow(RenderPipeline& pipeline, agl::lyr::LayerStep& step, s32 view);
/// Step 4: the opaque and translucent passes, with the shadows and the ambient occlusion between them (pass_opaque_xlu)
void DrawLayer3DOpaqueXlu(RenderPipeline& pipeline, agl::lyr::LayerStep& step, s32 view);
/// Step 5: the late translucent, water and indirect passes (layer_scene_layers)
void DrawLayer3DSceneLayers(RenderPipeline& pipeline, agl::lyr::LayerStep& step, s32 view);
/// Step 7: the blurs, the translucent depth and the bloom (layer_post_effects)
void DrawLayer3DEffects(RenderPipeline& pipeline, agl::lyr::LayerStep& step, s32 view);
/// Step 9: the anti-aliasing, the passes after the tone mapping and the output (layer_step_kind9)
void DrawLayer3DLast(RenderPipeline& pipeline, agl::lyr::LayerStep& step, s32 view);

}  // namespace gsys
