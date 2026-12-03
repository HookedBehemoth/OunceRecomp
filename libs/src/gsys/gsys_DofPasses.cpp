// The passes of the depth of field's other version.
#include <algorithm>
#include <cfloat>
#include <cmath>

#include "agl/agl_LocalTargets.h"
#include "agl/agl_UniformRing.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_PostStage.h"

namespace gsys {

namespace {

constexpr s32 kProgramCocMap = 85;
constexpr s32 kProgramTileReduce = 86;
constexpr s32 kProgramTileBlur = 87;
constexpr s32 kProgramBlur = 88;
constexpr s32 kProgramComposite = 89;
constexpr s32 kMaxTargets = 3;
constexpr u8 kPoint = ShadowSamplerFilter::None;
constexpr u8 kLinear = ShadowSamplerFilter::Value1;
constexpr f32 kPi = 3.14159274f;
constexpr s32 kKernelCapacity = 100;
constexpr f32 kFillRadius = 0.15f;

agl::TextureSamplerData& AsData(ShadowTextureSampler& sampler) { return reinterpret_cast<agl::TextureSamplerData&>(sampler); }

constexpr u32 kMask_Rg = 3;
constexpr u32 kMask_Rgb = 7;
constexpr u32 kTargetWrites = 2;

/// The whole buffer, no depth test and no blending
void BeginPass(agl::DrawHolder& holder, agl::RenderBuffer& buffer, const agl::Viewport& viewport, u32 colorMask) {
    agl::record::BeginTargets(holder, buffer, 0);
    agl::record::SetViewport(holder, viewport, buffer);
    agl::DrawState state;
    agl::record::Initialize(state);
    state.depthTest = 0;
    state.depthWrite = 0;
    state.flags = 0;
    if (colorMask != 0) state.colorMask = (state.colorMask & ~0xfu) | colorMask;
    agl::record::Apply(holder, state);
}

/// A render buffer over textures, with the first one's size
struct TextureBuffer {
    agl::record::LocalColorTarget targets[kMaxTargets];
    agl::record::LocalBuffer local;

    void SetTextures(const agl::DynamicTexture* const* ppTextures, s32 count) {
        for (s32 i = 0; i < count; ++i) {
            targets[i].SetTexture(ppTextures[i]);
            local.buffer.SetRenderTargetColor(i, &targets[i].Get());
        }
        local.SetSize({static_cast<f32>(ppTextures[0]->GetWidth()), static_cast<f32>(ppTextures[0]->GetHeight())});
    }
    void Begin(agl::DrawHolder& holder, u32 colorMask) { BeginPass(holder, local.buffer, local.viewport, colorMask); }
    void End(agl::DrawHolder& holder) {
        agl::record::PopTarget(holder);
        agl::record::Barrier(holder, local.buffer, {kTargetWrites});
    }
};

const agl::ShaderProgram& GetProgram(s32 index) {
    struct Programs {
        u8 reserved00[0x10] = {};
        const agl::ShaderProgram* const* ppPrograms = nullptr;   // +0x10
    };
    return *(*static_cast<const Programs* const*>(engine::GetAddresses().pAglPrograms))->ppPrograms[index];
}

const agl::ShaderProgram& GetVariation(s32 program, s32 count, const char* const* ppNames, const char* const* ppValues) {
    const agl::ShaderProgram& base = GetProgram(program);
    const s32 index = base.pVariations->FindVariation(count, ppNames, ppValues, base.variation);
    return *base.pVariations->GetVariation(index > 0 ? static_cast<u32>(index) : 0);
}

void BindSampler(agl::DrawHolder& holder, const agl::ShaderProgram& program, u32 slot, ShadowTextureSampler& sampler) {
    agl::record::BindTexture(holder, program, slot, reinterpret_cast<agl::TextureSampler&>(sampler));
}

void BindUniforms(agl::DrawHolder& holder, const agl::ShaderProgram& program, const void* pData, u64 size) {
    const agl::UniformBlock& block = agl::GetUniformRing().Allocate(pData, size);
    agl::record::ResolveProgram(program.state.lock, program);
    agl::record::BindBlock(holder, block, program.GetUniformBlockLocation(0), 0);
}

const char* GetSwitch(bool on) {
    return on ? "1" : "0";
}

/// What the tile passes' programs take
struct TileUniform {
    f32 step[2] = {};
    f32 unk08[10] = {};
};
static_assert(sizeof(TileUniform) == 0x30);

/// What the blur's program takes
struct BlurUniform {
    f32 kernel[kKernelCapacity][4];
    f32 radius[2] = {};              // +0x640
    f32 unk648 = 0.0f;
    u32 unk64c = 0;
    s32 sampleCount[4] = {};         // +0x650
};
static_assert(sizeof(BlurUniform) == 0x660);

/// A point of the unit square on the aperture: the square onto a disc, the disc onto the blades' polygon, which the
/// f-number rounds off (a full polygon from 8 up)
nn::util::Float2 MapToAperture(f32 x, f32 y, f32 bladeCount, f32 fNumber) {
    const f32 px = x * 2.0f - 1.0f;
    const f32 py = y * 2.0f - 1.0f;
    f32 radius;
    f32 angle;
    if (std::fabs(px) > std::fabs(py)) {
        radius = px;
        angle = py / (px + FLT_EPSILON) * (kPi / 4.0f);
    } else {
        radius = py;
        angle = kPi / 2.0f - px / (py + FLT_EPSILON) * (kPi / 4.0f);
    }
    const f32 polygon = std::clamp((fNumber - 1.0f) / 7.0f, 0.0f, 1.0f);
    const f32 blade = std::floor((bladeCount * angle + kPi) / (2.0f * kPi));
    const f32 edge = std::cos(kPi / bladeCount) / std::cos(angle - blade * (2.0f * kPi / bladeCount));
    radius *= std::pow(edge, polygon);
    return {radius * std::cos(angle + polygon), radius * std::sin(angle + polygon)};
}

void MakeKernel(BlurUniform* pUniform, s32 size, s32 bladeCount, f32 fNumber) {
    if (size < 2) return;
    const f32 step = 1.0f / static_cast<f32>(size - 1);
    for (s32 x = 0; x < size; ++x) {
        for (s32 y = 0; y < size; ++y) {
            const nn::util::Float2 point =
                MapToAperture(step * static_cast<f32>(x), step * static_cast<f32>(y), static_cast<f32>(bladeCount), fNumber);
            const s32 index = y * size + x;
            if (index >= kKernelCapacity) continue;
            f32* pSample = pUniform->kernel[index];
            pSample[0] = point.x;
            pSample[1] = point.y;
            pSample[2] = 0.0f;
            pSample[3] = 0.0f;
        }
    }
}

}  // namespace

DofLensUniform DofOther::MakeLensUniform(u32 view, f32 first, f32 second) {
    DofOtherViewParam& lens = GetLensParam(view);
    const f32 aperture = apertureScale * lens.aperture.ref() / 1000.0f;
    const f32 focalLength = lens.fNumber.ref() * aperture;
    DofLensUniform uniform;
    uniform.cocScale = aperture * focalLength / std::max(lens.focus.ref() - focalLength, FLT_EPSILON);
    uniform.focus = lens.focus.ref();
    uniform.unk08 = lens.unk538.ref();
    uniform.unk0c = lens.unk558.ref();
    uniform.invMaxCoc = 1.0f / (apertureScale * maxCoc / 1000.0f);
    uniform.firstZ = first;
    uniform.zRatio = 1.0f - first / second;
    return uniform;
}

void DofOther::DrawCocMap(agl::DrawHolder& holder, u32 view, agl::RenderBuffer& buffer, DofTexturePair& nearCoc,
                          DofTexturePair& farCoc, DofTexturePair& cocMap, f32 first, f32 second) {
    const agl::DynamicTexture* const textures[kMaxTargets] = {farCoc.GetCurrent(), cocMap.GetCurrent(), nearCoc.GetCurrent()};
    TextureBuffer target;
    target.SetTextures(textures, useNear != 0 ? 3 : 2);
    target.Begin(holder, 0);

    const char* const name = "ENABLE_NEAR_COC";
    const char* const value = GetSwitch(useNear != 0);
    const agl::ShaderProgram& program = GetVariation(kProgramCocMap, 1, &name, &value);
    agl::record::BindProgram(holder, program);
    DofOtherViewParam& param = GetViewParam(view);
    agl::RenderTarget& color = *buffer.GetRenderTargetColor(0);
    AsData(param.color).Show(agl::record::GetShown(color));
    param.color.SetFilter(kLinear, kLinear, 1);
    BindSampler(holder, program, 0, param.color);
    AsData(param.depth).Show(agl::record::GetShown(*buffer.GetRenderTargetDepth()));
    param.depth.SetFilter(kPoint, kPoint, 1);
    BindSampler(holder, program, 1, param.depth);

    DofLensUniform uniform = MakeLensUniform(view, first, second);
    uniform.size[0] = 1.0f / agl::record::GetSize(color).width;
    uniform.size[1] = 1.0f / agl::record::GetSize(color).height;
    BindUniforms(holder, program, &uniform, sizeof uniform);
    DrawScreenQuad(holder);

    target.End(holder);
    nearCoc.Swap();
    farCoc.Swap();
    cocMap.Swap();
}

void DofOther::DrawTilePass(agl::DrawHolder& holder, u32 view, const agl::ShaderProgram& program,
                            const agl::DynamicTexture& source, f32 dx, f32 dy) {
    agl::record::BindProgram(holder, program);
    ShadowTextureSampler& sampler = GetViewParam(view).tiles;
    AsData(sampler).Show(source);
    sampler.SetFilter(kLinear, kLinear, 1);
    BindSampler(holder, program, 0, sampler);
    TileUniform uniform;
    uniform.step[0] = dx / static_cast<f32>(source.GetWidth());
    uniform.step[1] = dy / static_cast<f32>(source.GetHeight());
    BindUniforms(holder, program, &uniform, sizeof uniform);
    DrawScreenQuad(holder);
}

void DofOther::DrawTileReduce(agl::DrawHolder& holder, u32 view, agl::DynamicTexture* pTarget, agl::DynamicTexture* pSource) {
    TextureBuffer target;
    target.SetTextures(&pTarget, 1);
    target.Begin(holder, 0);
    DrawTilePass(holder, view, GetProgram(kProgramTileReduce), *pSource, 1.0f, 1.0f);
    target.End(holder);
}

void DofOther::DrawTileBlur(agl::DrawHolder& holder, u32 view, agl::DynamicTexture* pTarget, agl::DynamicTexture* pSource, f32 dx, f32 dy) {
    TextureBuffer target;
    target.SetTextures(&pTarget, 1);
    target.Begin(holder, kMask_Rg);
    DrawTilePass(holder, view, GetProgram(kProgramTileBlur), *pSource, dx, dy);
    target.End(holder);
}

void DofOther::DrawBlur(agl::DrawHolder& holder, u32 view, DofTexturePair& nearCoc, DofTexturePair& farCoc,
                        DofTexturePair& cocMap, agl::DynamicTexture* pTiles, s32 size, bool fill) {
    const agl::DynamicTexture* const textures[2] = {farCoc.GetCurrent(), nearCoc.GetCurrent()};
    TextureBuffer target;
    target.SetTextures(textures, useNear == 1 ? 2 : 1);
    target.Begin(holder, 0);

    const char* const names[2] = {"FLOOD_FILL", "ENABLE_NEAR_COC"};
    const char* const values[2] = {GetSwitch(fill), GetSwitch(useNear != 0)};
    const agl::ShaderProgram& program = GetVariation(kProgramBlur, 2, names, values);
    agl::record::BindProgram(holder, program);
    DofOtherViewParam& param = GetViewParam(view);
    AsData(param.nearCoc).Show(*nearCoc.GetOther());
    AsData(param.farCoc).Show(*farCoc.GetOther());
    AsData(param.tiles).Show(*pTiles);
    param.nearCoc.SetFilter(kLinear, kLinear, 1);
    param.farCoc.SetFilter(kLinear, kLinear, 1);
    param.tiles.SetFilter(kLinear, kLinear, 1);
    BindSampler(holder, program, 0, param.nearCoc);
    BindSampler(holder, program, 1, param.farCoc);
    BindSampler(holder, program, 2, param.tiles);

    BlurUniform uniform;
    MakeKernel(&uniform, size, bladeCount, GetLensParam(view).fNumber.ref());
    const agl::ViewportBounds& area = target.local.viewport.bounds;
    const f32 aspect = (area.x1 - area.x0) / (area.y1 - area.y0);
    const f32 strength = fill ? kFillRadius : 1.0f;
    uniform.radius[0] = radius * strength;
    uniform.radius[1] = radius * aspect * strength;
    uniform.unk648 = unk98;
    for (s32& count : uniform.sampleCount) count = size * size;
    BindUniforms(holder, program, &uniform, sizeof uniform);
    DrawScreenQuad(holder);

    target.End(holder);
    nearCoc.Swap();
    farCoc.Swap();
    cocMap.Swap();
}

void DofOther::DrawComposite(agl::DrawHolder& holder, u32 view, agl::RenderBuffer& buffer, const DofTexturePair& nearCoc,
                             const DofTexturePair& farCoc, f32 first, f32 second) {
    agl::Viewport viewport;
    viewport.bounds = agl::CalcViewportBounds(buffer.GetVirtualWidth(), buffer.GetVirtualHeight(),
                                              *static_cast<const s32*>(engine::GetAddresses().pViewportMode));
    BeginPass(holder, buffer, viewport, kMask_Rgb);

    constexpr const char* kVisualize[4] = {"0", "1", "2", "3"};
    const char* const names[2] = {"ENABLE_NEAR_COC", "VISUALIZE"};
    const char* const values[2] = {GetSwitch(useNear != 0), kVisualize[visualize]};
    const agl::ShaderProgram& program = GetVariation(kProgramComposite, 2, names, values);
    agl::record::BindProgram(holder, program);
    DofOtherViewParam& param = GetViewParam(view);
    agl::RenderTarget& color = *buffer.GetRenderTargetColor(0);
    AsData(param.color).Show(agl::record::GetShown(color));
    param.color.SetFilter(kPoint, kPoint, 1);
    AsData(param.depth).Show(agl::record::GetShown(*buffer.GetRenderTargetDepth()));
    param.depth.SetFilter(kPoint, kPoint, 1);
    AsData(param.nearCoc).Show(*nearCoc.GetOther());
    param.nearCoc.SetFilter(kLinear, kLinear, 1);
    AsData(param.farCoc).Show(*farCoc.GetOther());
    param.farCoc.SetFilter(kLinear, kLinear, 1);
    BindSampler(holder, program, 0, param.color);
    BindSampler(holder, program, 1, param.depth);
    BindSampler(holder, program, 2, param.nearCoc);
    BindSampler(holder, program, 3, param.farCoc);

    DofLensUniform uniform = MakeLensUniform(view, first, second);
    uniform.size[0] = agl::record::GetSize(color).width;
    uniform.size[1] = agl::record::GetSize(color).height;
    BindUniforms(holder, program, &uniform, sizeof uniform);
    DrawScreenQuad(holder);
    constexpr u32 kRenderBufferEnd = 0x28 / 8;
    void* pCode = engine::GetVirtual(&buffer, kRenderBufferEnd);
    if (pCode == engine::GetAddresses().pRenderBufferEnd) {
        agl::record::PopTarget(holder);
    } else {
        engine::GetCalls().render_buffer_end(pCode, &buffer, &holder);
    }
}

}  // namespace gsys
