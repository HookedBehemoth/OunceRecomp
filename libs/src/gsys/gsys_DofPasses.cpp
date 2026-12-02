// The passes of the depth of field's other version.
#include <algorithm>
#include <cfloat>
#include <cmath>

#include "agl/agl_OcclusionDepth.h"
#include "agl/agl_RenderTarget.h"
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

u32 Max1(u32 size) {
    return size > 1 ? size : 1;
}

f32 GetWidth(const agl::TextureData& texture) {
    return static_cast<f32>(Max1(texture.GetWidth()));
}

f32 GetHeight(const agl::TextureData& texture) {
    return static_cast<f32>(std::max<u32>(texture.GetHeight(), texture.GetMinHeight()));
}

f32 GetWidth(const agl::RenderTarget& target) {
    return static_cast<f32>(Max1(target.GetWidth()));
}

f32 GetHeight(const agl::RenderTarget& target) {
    const u32 minHeight = target.GetImageDimension() == 3 ? target.GetHeight() : 1;
    return static_cast<f32>(std::max<u32>(target.GetHeight(), minHeight));
}

/// A render buffer over textures, with the first one's size
struct TextureBuffer {
    agl::RenderTargetColor targets[kMaxTargets];
    agl::RenderBuffer buffer;

    void SetTextures(const agl::TextureData* const* ppTextures, s32 count) {
        for (s32 i = 0; i < count; ++i) {
            targets[i].ApplyTextureData(ppTextures[i], 0, 0);
            buffer.SetRenderTargetColor(i, &targets[i]);
        }
        const f32 width = GetWidth(*ppTextures[0]);
        const f32 height = GetHeight(*ppTextures[0]);
        buffer.SetVirtualSize(width, height);
        buffer.SetPhysicalArea(0.0f, 0.0f, width, height);
    }
};

/// Binds the buffer's targets, its whole area, no depth test and no blending
agl::Viewport BeginPass(agl::JobHolder& holder, const agl::RenderBuffer& buffer, u32 colorMask) {
    agl::Viewport viewport;
    viewport.bounds = agl::CalcViewportBounds(buffer.GetVirtualWidth(), buffer.GetVirtualHeight(), agl::GetViewportMode());
    buffer.Begin(holder, 0);
    agl::ApplyViewportScissor(viewport, holder, buffer);
    agl::DrawState state;
    state.depthTest = 0;
    state.depthWrite = 0;
    state.flags = 0;
    if (colorMask != 0) state.colorMask = (state.colorMask & ~0xfu) | colorMask;
    state.Apply(holder);
    return viewport;
}

void BindSampler(agl::JobHolder& holder, const agl::ShaderProgram& program, u32 slot, ShadowTextureSampler& sampler) {
    program.state.Update(program);
    const s32 location = program.GetTextureLocation(slot);
    if (location == -1) return;
    sampler.Update();
    agl::BindTexture(holder, location, sampler.GetDescriptor(), sampler.GetStageMask());
}

void BindUniforms(agl::JobHolder& holder, const agl::ShaderProgram& program, const void* pData, u64 size) {
    const agl::UniformBlock* pBlock = agl::AllocFrameUniformBlock(pData, size);
    program.state.Update(program);
    pBlock->Bind(&holder.commandBuffer, program.pUniformLocations[0].location, 0);
}

void DrawScreenQuad(agl::JobHolder& holder) {
    auto& vertices = const_cast<agl::VertexArray&>(agl::GetPrimitiveShapeVertexArrays().screenQuad);
    vertices.BindAttributes(holder);
    vertices.BindBuffers(holder);
    const agl::IndexMesh& mesh = agl::GetPrimitiveShapeMeshes().screenQuad;
    mesh.Draw(holder, mesh.indexCount, 1);
}

const agl::ShaderProgram& GetVariation(s32 program, s32 count, const char* const* ppNames, const char* const* ppValues) {
    const agl::ShaderProgram& base = *agl::GetSystemShaderProgram(program);
    const s32 index = base.pVariations->FindVariation(count, ppNames, ppValues, base.variation);
    return *base.pVariations->GetVariation(index > 0 ? static_cast<u32>(index) : 0);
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

void DofOther::DrawCocMap(agl::JobHolder& holder, u32 view, const agl::RenderBuffer& buffer, DofTexturePair& nearCoc,
                          DofTexturePair& farCoc, DofTexturePair& cocMap, f32 first, f32 second) {
    const agl::TextureData* const textures[kMaxTargets] = {farCoc.GetCurrent(), cocMap.GetCurrent(), nearCoc.GetCurrent()};
    TextureBuffer target;
    target.SetTextures(textures, useNear != 0 ? 3 : 2);
    BeginPass(holder, target.buffer, 0);

    const char* const name = "ENABLE_NEAR_COC";
    const char* const value = GetSwitch(useNear != 0);
    const agl::ShaderProgram& program = GetVariation(kProgramCocMap, 1, &name, &value);
    program.Activate(holder);
    DofOtherViewParam& param = GetViewParam(view);
    const agl::RenderTarget& color = *buffer.GetRenderTargetColor(0);
    param.color.ApplyTextureData(GetTargetTexture(color));
    param.color.SetFilter(kLinear, kLinear, 1);
    BindSampler(holder, program, 0, param.color);
    param.depth.ApplyTextureData(GetTargetTexture(*buffer.GetRenderTargetDepth()));
    param.depth.SetFilter(kPoint, kPoint, 1);
    BindSampler(holder, program, 1, param.depth);

    DofLensUniform uniform = MakeLensUniform(view, first, second);
    uniform.size[0] = 1.0f / GetWidth(color);
    uniform.size[1] = 1.0f / GetHeight(color);
    BindUniforms(holder, program, &uniform, sizeof uniform);
    DrawScreenQuad(holder);

    target.buffer.End(holder);
    target.buffer.Barrier(holder, nvn::BarrierBits_OrderFragments);
    nearCoc.Swap();
    farCoc.Swap();
    cocMap.Swap();
}

void DofOther::DrawTilePass(agl::JobHolder& holder, u32 view, const agl::ShaderProgram& program,
                            const agl::TextureData& source, f32 dx, f32 dy) {
    program.Activate(holder);
    ShadowTextureSampler& sampler = GetViewParam(view).tiles;
    sampler.ApplyTextureData(source);
    sampler.SetFilter(kLinear, kLinear, 1);
    BindSampler(holder, program, 0, sampler);
    TileUniform uniform;
    uniform.step[0] = dx / GetWidth(source);
    uniform.step[1] = dy / GetHeight(source);
    BindUniforms(holder, program, &uniform, sizeof uniform);
    DrawScreenQuad(holder);
}

void DofOther::DrawTileReduce(agl::JobHolder& holder, u32 view, agl::TextureData* pTarget, agl::TextureData* pSource) {
    TextureBuffer target;
    target.SetTextures(&pTarget, 1);
    BeginPass(holder, target.buffer, 0);
    DrawTilePass(holder, view, *agl::GetSystemShaderProgram(kProgramTileReduce), *pSource, 1.0f, 1.0f);
    target.buffer.End(holder);
    ShadowTextureBarrier(target.targets[0].GetTexture(), &holder, nvn::BarrierBits_OrderFragments);
}

void DofOther::DrawTileBlur(agl::JobHolder& holder, u32 view, agl::TextureData* pTarget, agl::TextureData* pSource, f32 dx, f32 dy) {
    TextureBuffer target;
    target.SetTextures(&pTarget, 1);
    BeginPass(holder, target.buffer, nvn::ChannelMask_R | nvn::ChannelMask_G);
    DrawTilePass(holder, view, *agl::GetSystemShaderProgram(kProgramTileBlur), *pSource, dx, dy);
    target.buffer.End(holder);
    ShadowTextureBarrier(target.targets[0].GetTexture(), &holder, nvn::BarrierBits_OrderFragments);
}

void DofOther::DrawBlur(agl::JobHolder& holder, u32 view, DofTexturePair& nearCoc, DofTexturePair& farCoc,
                        DofTexturePair& cocMap, agl::TextureData* pTiles, s32 size, bool fill) {
    const agl::TextureData* const textures[2] = {farCoc.GetCurrent(), nearCoc.GetCurrent()};
    TextureBuffer target;
    target.SetTextures(textures, useNear == 1 ? 2 : 1);
    const agl::Viewport viewport = BeginPass(holder, target.buffer, 0);

    const char* const names[2] = {"FLOOD_FILL", "ENABLE_NEAR_COC"};
    const char* const values[2] = {GetSwitch(fill), GetSwitch(useNear != 0)};
    const agl::ShaderProgram& program = GetVariation(kProgramBlur, 2, names, values);
    program.Activate(holder);
    DofOtherViewParam& param = GetViewParam(view);
    param.nearCoc.ApplyTextureData(*nearCoc.GetOther());
    param.farCoc.ApplyTextureData(*farCoc.GetOther());
    param.tiles.ApplyTextureData(*pTiles);
    param.nearCoc.SetFilter(kLinear, kLinear, 1);
    param.farCoc.SetFilter(kLinear, kLinear, 1);
    param.tiles.SetFilter(kLinear, kLinear, 1);
    BindSampler(holder, program, 0, param.nearCoc);
    BindSampler(holder, program, 1, param.farCoc);
    BindSampler(holder, program, 2, param.tiles);

    BlurUniform uniform;
    MakeKernel(&uniform, size, bladeCount, GetLensParam(view).fNumber.ref());
    const agl::ViewportBounds& area = viewport.bounds;
    const f32 aspect = (area.x1 - area.x0) / (area.y1 - area.y0);
    const f32 strength = fill ? kFillRadius : 1.0f;
    uniform.radius[0] = radius * strength;
    uniform.radius[1] = radius * aspect * strength;
    uniform.unk648 = unk98;
    for (s32& count : uniform.sampleCount) count = size * size;
    BindUniforms(holder, program, &uniform, sizeof uniform);
    DrawScreenQuad(holder);

    target.buffer.End(holder);
    target.buffer.Barrier(holder, nvn::BarrierBits_OrderFragments);
    nearCoc.Swap();
    farCoc.Swap();
    cocMap.Swap();
}

void DofOther::DrawComposite(agl::JobHolder& holder, u32 view, const agl::RenderBuffer& buffer, const DofTexturePair& nearCoc,
                             const DofTexturePair& farCoc, f32 first, f32 second) {
    BeginPass(holder, buffer, nvn::ChannelMask_R | nvn::ChannelMask_G | nvn::ChannelMask_B);

    constexpr const char* kVisualize[4] = {"0", "1", "2", "3"};
    const char* const names[2] = {"ENABLE_NEAR_COC", "VISUALIZE"};
    const char* const values[2] = {GetSwitch(useNear != 0), kVisualize[visualize]};
    const agl::ShaderProgram& program = GetVariation(kProgramComposite, 2, names, values);
    program.Activate(holder);
    DofOtherViewParam& param = GetViewParam(view);
    const agl::RenderTarget& color = *buffer.GetRenderTargetColor(0);
    param.color.ApplyTextureData(GetTargetTexture(color));
    param.color.SetFilter(kPoint, kPoint, 1);
    param.depth.ApplyTextureData(GetTargetTexture(*buffer.GetRenderTargetDepth()));
    param.depth.SetFilter(kPoint, kPoint, 1);
    param.nearCoc.ApplyTextureData(*nearCoc.GetOther());
    param.nearCoc.SetFilter(kLinear, kLinear, 1);
    param.farCoc.ApplyTextureData(*farCoc.GetOther());
    param.farCoc.SetFilter(kLinear, kLinear, 1);
    BindSampler(holder, program, 0, param.color);
    BindSampler(holder, program, 1, param.depth);
    BindSampler(holder, program, 2, param.nearCoc);
    BindSampler(holder, program, 3, param.farCoc);

    DofLensUniform uniform = MakeLensUniform(view, first, second);
    uniform.size[0] = GetWidth(color);
    uniform.size[1] = GetHeight(color);
    BindUniforms(holder, program, &uniform, sizeof uniform);
    DrawScreenQuad(holder);
    buffer.End(holder);
}

}  // namespace gsys
