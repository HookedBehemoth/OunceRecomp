#include "agl/agl_DrawRecord.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/gfx/gfx_Enum.h"

namespace agl {

DrawState::DrawState() { record::Initialize(*this); }

void record::Initialize(DrawState& state) {
    state.depthTest = 1;
    state.depthWrite = 1;
    state.alphaTest = 0;
    state.stencilTest = 0;
    state.flags = nn::util::ToUnderlying(DrawState::BlendTarget::All);
    for (f32& channel : state.blendColor) channel = 1.0f;
    state.alphaRef = 0;
    state.colorMask = 0xffffffffu;
    state.stencilRef = 0;
    state.stencilValueMask = 0xffffffffu;
    for (DrawStateBlend& blend : state.blend) {
        blend.srcColor = blend.srcAlpha = static_cast<u8>(nn::gfx::BlendFunc::SrcAlpha);
        blend.dstColor = blend.dstAlpha = static_cast<u8>(nn::gfx::BlendFunc::OneMinusSrcAlpha);
        blend.colorEquation = blend.alphaEquation = static_cast<u8>(nn::gfx::BlendEquation::Add);
    }
    state.polygonOffsetFactor = 0.0f;
    state.polygonOffsetUnits = 0.0f;
    state.polygonOffsetClamp = 0.0f;
    state.depthFunc = static_cast<u8>(nn::gfx::CompareFunc::Lequal);
    state.cullMode = static_cast<u8>(nn::gfx::Face::Back);
    state.alphaFunc = 5;
    state.stencilFail = 1;
    state.stencilDepthFail = 1;
    state.stencilDepthPass = 1;
    state.stencilFunc = 1;
    state.polygonMode = static_cast<u8>(nn::gfx::PolygonMode::Fill);
    state.polygonModeBack = static_cast<u8>(nn::gfx::PolygonMode::Fill);
    state.polygonOffset = 0;
    state.depthClamp = 0;
    state.unk70 = 0xffffffffu;
}

}  // namespace agl
