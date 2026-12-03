// The sun shadow's variance shadow map: the cascades' depth turned into depth and squared depth, blurred.
#include <algorithm>

#include "agl/agl_LocalTargets.h"
#include "agl/agl_RecordSampler.h"
#include "agl/agl_TextureDraw.h"
#include "gsys/gsys_SunShadow.h"

namespace gsys {

namespace {

using Shape = agl::DynamicTextureShape;

constexpr u8 kFormat_Variance = 0x27;   // two floats
constexpr u8 kNearest = 0;
constexpr u8 kLinear = 1;

/// The program's variations: what it draws, of a texture or of an array's layer
enum Step : u32 { Step_Moments = 0, Step_BlurX = 2, Step_BlurY = 4 };

u32 GetLayers(const Shape& shape) {
    switch (shape.type) {
    case Shape::Type_2dArray:
    case Shape::Type_2dMultisampleArray:
    case Shape::Type_Cube:
    case Shape::Type_CubeArray: return shape.depth;
    }
    return std::max<u32>(shape.depth, 1);
}

void ApplyState(agl::DrawHolder& holder) {
    constexpr u32 kTargetColorMask = 0xf;
    constexpr u32 kColorMaskXy = 0x3;
    constexpr u32 kBlend = 1u << 0;
    agl::DrawState state;
    agl::record::Initialize(state);
    state.depthTest = state.depthWrite = 0;
    state.colorMask = (state.colorMask & ~kTargetColorMask) | kColorMaskXy;
    state.flags &= ~kBlend;
    agl::record::Apply(holder, state);
}

/// Draws one step of one layer: from a texture to a texture
struct VarianceDraw {
    agl::DrawHolder& holder;
    agl::record::LocalBuffer& targets;
    agl::record::LocalColorTarget& target;
    agl::record::Sampler& source;
    bool isArray;

    void Draw(Step step, u32 layer, const agl::DynamicTexture& from, u8 filter, const f32 (*pTexel)[4], const agl::DynamicTexture& to) {
        constexpr s32 kProgram_Variance = 125;
        constexpr u32 kConstant_Texel = 0;
        constexpr u32 kConstant_Layer = 1;
        const agl::ShaderProgramVariations& variations = *agl::record::GetSystemProgram(kProgram_Variance).pVariations;
        const agl::ShaderProgram& program = *variations.GetVariation(step + (isArray ? 1u : 0u));
        agl::record::BindProgram(holder, program);
        if (pTexel != nullptr) agl::record::SetConstant(holder, program, kConstant_Texel, pTexel, sizeof *pTexel);
        const f32 layerValue = static_cast<f32>(layer);
        agl::record::SetConstant(holder, program, kConstant_Layer, &layerValue, sizeof layerValue);
        source.Set(const_cast<agl::DynamicTexture*>(&from));
        reinterpret_cast<ShadowTextureSampler&>(source.Get()).SetFilter(filter, filter, kNearest);
        source.Bind(holder, program, 0);

        // (the layer stays set for the temporary too, which has only one: the game does the same)
        reinterpret_cast<agl::TargetData&>(target.Get()).Show(agl::record::GetShown(to), 0, layer);
        agl::record::BeginTargets(holder, targets.buffer, 1);
        const auto& quad = reinterpret_cast<const agl::IndexStream&>(agl::record::GetShapeMeshes().screenQuad);
        agl::record::DrawIndices(holder, quad, quad.primitive, 1);
        agl::record::PopTarget(holder);
        agl::record::Barrier(holder, reinterpret_cast<const agl::record::BarrierTarget&>(to), {2});
    }
};

}  // namespace

void SunShadowTarget::DrawVarianceShadowMap(agl::JobHolder* pHolder) {
    auto& holder = *reinterpret_cast<agl::DrawHolder*>(pHolder);
    const auto& depth = *reinterpret_cast<const agl::DynamicTexture*>(pDepthArray);
    const bool isTransient = (viewOverride & 1) == 0;
    const u32 layers = GetLayers(depth.shape);

    agl::DynamicTextureDesc desc;
    desc.pName = "vsm";
    desc.format = kFormat_Variance;
    desc.type = depth.shape.type;
    desc.width = static_cast<u32>(mapWidth);
    desc.height = static_cast<u32>(mapHeight);
    desc.depth = layers;
    agl::record::FreeTexture(pVsmTarget);
    agl::DynamicTexture& variance = agl::record::AllocateTexture(holder, desc, engine::TexturePlace::SunShadowVariance, isTransient);
    pVsmTarget = &variance;
    reinterpret_cast<agl::TextureSamplerData&>(vsmView).Show(agl::record::GetShown(variance));
    pSampledView = vsmView;

    desc.pName = "vsm_temp";
    desc.type = Shape::Type_2d;
    desc.depth = 1;
    agl::DynamicTexture& blurred = agl::record::AllocateTexture(holder, desc, engine::TexturePlace::SunShadowVarianceBlur, isTransient);
    flags750 = static_cast<u8>((flags750 & ~ShadowTargetFlag::Dirty) | viewOverride);

    agl::record::LocalColorTarget target;
    agl::record::LocalBuffer targets;
    agl::record::Sampler source(false);
    const f32 width = static_cast<f32>(mapWidth);
    const f32 height = static_cast<f32>(mapHeight);
    targets.SetSize({width, height});
    targets.buffer.SetRenderTargetColor(0, &target.Get());
    ApplyState(holder);
    agl::record::SetViewport(holder, targets.viewport, targets.buffer);
    const agl::VertexArray& quad = agl::record::GetShapeVertexArrays().screenQuad;
    agl::record::BindVertexStates(holder, quad);
    agl::record::BindVertexBuffers(holder, quad);

    const f32 texelX[4] = {1.0f / width, 0.0f, height / width, 1.0f};
    const f32 texelY[4] = {0.0f, 1.0f / height, height / width, 1.0f};
    VarianceDraw draw{holder, targets, target, source, depth.shape.type == Shape::Type_2dArray};
    for (u32 layer = 0; layer < layers; ++layer) {
        draw.Draw(Step_Moments, layer, depth, kNearest, nullptr, variance);
        draw.Draw(Step_BlurX, layer, variance, kLinear, &texelX, blurred);
        draw.Draw(Step_BlurY, layer, blurred, kLinear, &texelY, variance);
    }
    void* pBlurred = &blurred;
    agl::record::FreeTexture(pBlurred);
    ReleaseDepth();
}

void SunShadowTarget::ReleaseDepth() {
    void* pDepth = const_cast<ShadowDepthArray*>(pDepthArray);
    agl::record::FreeTexture(pDepth);
    pDepthArray = nullptr;
    agl::record::FreeTexture(pDepthBlock);
    agl::record::FreeTexture(pBlock4E0);
    ReleaseReduced();
}

}  // namespace gsys
