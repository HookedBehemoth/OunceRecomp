// The sun shadow's depth textures at half and at quarter size, which the passes after the shadow's sample.

#include "agl/agl_LocalTargets.h"
#include "agl/agl_RecordSampler.h"
#include "agl/agl_TextureDraw.h"
#include "gsys/gsys_PostStage.h"
#include "gsys/gsys_SunShadow.h"
#include "nn/util/util_MinMax.h"

namespace gsys {

namespace {

using Shape = agl::DynamicTextureShape;

constexpr u32 kBound = 1u << 0;
constexpr s32 kAllLayers = -1;

agl::TextureFormat GetReducedFormat(agl::TextureFormat format) {
    switch (format) {
    case agl::TextureFormat::D16_Unorm: return agl::TextureFormat::R16_Unorm;
    case agl::TextureFormat::D32_Float: return agl::TextureFormat::R32_Float;
    default: return format;
    }
}

agl::TextureSamplerData& GetSampler(agl::TextureSamplerData& sampler) { return sampler; }

u32 GetLayers(const Shape& shape) {
    switch (shape.type) {
    case Shape::Type_2dArray:
    case Shape::Type_2dMultisampleArray:
    case Shape::Type_Cube:
    case Shape::Type_CubeArray: return shape.depth;
    }
    return nn::util::Max<u32>(shape.depth, 1);
}

/// What a texture is drawn with, at half its size
struct ReduceDraw {
    static constexpr u32 Filter_A = 0;
    static constexpr u32 Filter_B = 1;
    static constexpr u32 Filter_Copy = 2;
    static constexpr u32 Filter_CopyNearest = 3;

    agl::DrawHolder& holder;
    agl::record::Sampler& source;
    u32 filter;
    bool isDepth;

    void Draw(const agl::ShaderProgram& program, const f32* pLayer) {
        constexpr u32 kConstant_Size = 1;
        constexpr u32 kConstant_Layer = 4;
        agl::record::BindProgram(program, holder);
        if (pLayer != nullptr) agl::record::SetConstant(holder, program, kConstant_Layer, pLayer, sizeof *pLayer);
        const Shape& shape = source.Get().shape;
        const f32 width = nn::util::Max<u16>(shape.width, 1);
        const f32 height = nn::util::Max<u16>(shape.height, shape.type == Shape::Type_1dArray ? shape.height : 1);
        const f32 size[4] = {width, height, 1.0f / width, 1.0f / height};
        agl::record::SetConstant(holder, program, kConstant_Size, size, sizeof size);
        source.Bind(holder, program, 0);
        DrawScreenQuad(holder);
    }
    void DrawLayer(u32 layer) {
        constexpr agl::SystemShaderProgram kPrograms[2][2] = {
            {agl::SystemShaderProgram::Color2dArrayMax, agl::SystemShaderProgram::Depth2dArrayMax},
            {agl::SystemShaderProgram::Color2dArrayMin, agl::SystemShaderProgram::Depth2dArrayMin},
        };   // by the filter, then whether the target is a depth one
        const f32 value = static_cast<f32>(layer);
        if (filter == Filter_Copy || filter == Filter_CopyNearest) {
            Draw(agl::record::GetSystemProgram(isDepth ? agl::SystemShaderProgram::Depth2dArrayQuad
                                                       : agl::SystemShaderProgram::Color2dArrayQuad),
                 &value);
        } else if (filter <= Filter_B) {
            Draw(agl::record::GetSystemProgram(kPrograms[filter][isDepth]), &value);
        }
    }
    void DrawPlain() {
        constexpr agl::SystemShaderProgram kPrograms[2][2] = {
            {agl::SystemShaderProgram::Color2dMax, agl::SystemShaderProgram::Depth2dMax},
            {agl::SystemShaderProgram::Color2dMin, agl::SystemShaderProgram::Depth2dMin},
        };
        if (filter == Filter_Copy || filter == Filter_CopyNearest) {
            if (isDepth) {
                Draw(agl::record::GetSystemProgram(agl::SystemShaderProgram::Depth2d), nullptr);
            } else {
                DrawFullTexture(holder, source.Get(), TextureDrawArg{});
            }
        } else if (filter <= Filter_B) {
            Draw(agl::record::GetSystemProgram(kPrograms[filter][isDepth]), nullptr);
        }
    }
};

void ApplyState(agl::DrawHolder& holder, bool isDepth) {
    constexpr u32 kTargetColorMask = 0xf;
    constexpr u32 kColorMaskX = 0x1;
    constexpr u32 kBlend = 1u << 0;
    constexpr u8 kDepthAlways = 8;
    agl::DrawState state;
    agl::record::Initialize(state);
    state.depthTest = state.depthWrite = isDepth;
    if (isDepth) state.depthFunc = kDepthAlways;
    state.colorMask = (state.colorMask & ~kTargetColorMask) | (isDepth ? 0u : kColorMaskX);
    state.flags &= ~kBlend;
    agl::record::Apply(state, holder);
}

template <typename Target>
void ShowLayer(Target& target, const agl::DynamicTexture& texture, u32 layer) {
    target.Show(agl::record::GetShown(texture), 0, layer);
}

}  // namespace

void SunShadowTarget::DrawReduced(agl::DrawHolder& holder) {
    constexpr u32 kTargetsUsed = 1;
    constexpr u8 kNearest = 0;
    constexpr u8 kLinear = 1;
    if (((secondTextureBound | thirdTextureBound) & kBound) == 0) return;

    agl::TextureSamplerData& depth = GetSampler(depthView);
    const agl::TextureFormat format = GetReducedFormat(depth.format);
    const bool isDepth = agl::IsDepth(format);
    const bool isArray = depth.shape.type == Shape::Type_2dArray;
    ApplyState(holder, isDepth);

    agl::record::LocalColorTarget colorTarget;
    agl::record::LocalDepthTarget depthTarget;
    agl::record::LocalBuffer targets;
    if (isDepth) {
        targets.buffer.SetRenderTargetDepth(&depthTarget.Get());
    } else {
        targets.buffer.SetRenderTargetColor(0, &colorTarget.Get());
    }
    agl::record::Sampler source(false);
    source.Set(&depthView);
    const u8 filter = reduceFilter != ReduceDraw::Filter_CopyNearest ? kLinear : kNearest;
    source.Get().SetFilter(filter, filter, kNearest);

    const u32 allLayers = GetLayers(depth.shape);
    s32 width = mapWidth;
    s32 height = mapHeight;
    const auto drawHalf = [&](s32 wantedLayers) -> agl::DynamicTexture& {
        width /= 2;
        height /= 2;
        targets.SetSize({static_cast<f32>(width), static_cast<f32>(height)});
        agl::record::SetViewport(targets.viewport, holder, targets.buffer);

        agl::DynamicTextureDesc desc;
        desc.pName = "shadow_map_reduce_depth";
        desc.format = format;
        desc.type = isArray ? Shape::Type_2dArray : Shape::Type_2d;
        desc.width = static_cast<u32>(width);
        desc.height = static_cast<u32>(height);
        desc.depth = wantedLayers != kAllLayers ? nn::util::Min(static_cast<u32>(wantedLayers), allLayers) : allLayers;
        agl::DynamicTexture& texture =
            agl::record::AllocateTexture(holder, desc, engine::TexturePlace::SunShadowReduce, (viewOverride & 1) == 0);

        ReduceDraw draw{holder, source, reduceFilter, isDepth};
        const u32 count = isArray ? desc.depth : 1;
        for (u32 layer = 0; layer < count; ++layer) {
            if (isDepth) {
                ShowLayer(depthTarget.Get(), texture, layer);
            } else {
                ShowLayer(colorTarget.Get(), texture, layer);
            }
            agl::record::BeginTargets(targets.buffer, holder, kTargetsUsed);
            if (isArray) {
                draw.DrawLayer(layer);
            } else {
                draw.DrawPlain();
            }
            agl::record::PopTarget(holder);
        }
        agl::record::Barrier(targets.buffer, holder, {2});
        return texture;
    };

    agl::DynamicTexture& half = drawHalf(cascadeCountCopy);
    agl::record::FreeTexture(pHalfDepth);
    pHalfDepth = &half;
    GetSampler(halfDepthView).Show(agl::record::GetShown(half));
    source.Set(&half);
    if ((thirdTextureBound & kBound) != 0) {
        agl::DynamicTexture& quarter = drawHalf(cascadeCountThird);
        agl::record::FreeTexture(pQuarterDepth);
        pQuarterDepth = &quarter;
        GetSampler(quarterDepthView).Show(agl::record::GetShown(quarter));
    }
    if ((secondTextureBound & kBound) == 0) agl::record::FreeTexture(pHalfDepth);
}

}  // namespace gsys
