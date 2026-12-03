#include "gsys/gsys_DeferredLighting.h"

#include <algorithm>
#include <cmath>

#include "agl/agl_LocalTargets.h"
#include "agl/agl_RecordSampler.h"
#include "agl/agl_TextureDraw.h"
#include "agl/agl_UniformRing.h"
#include "engine/engine_Calls.h"
#include "nvn/nvn_Procs.h"

namespace gsys {

namespace {

using agl::record::ShownTexture;
using engine::TexturePlace;

constexpr u32 kTargetBarrier = 0x12;
constexpr u32 kL2Cache = 0x100;
constexpr u32 kTextureOption = 4;   // (DynamicTextureDesc::unk30, meaning unknown)
constexpr u32 kUsedTarget0 = 1;
constexpr u32 kClearTarget0 = 1;
constexpr u8 kBlendFactorOne = 2;
constexpr u8 kBlendMax = 4;         // (NVN's equation 4)
constexpr u32 kChannelMask = 0xf;
constexpr u32 kBlurVariation_Composite = 0;
constexpr u32 kBlurVariation_Y = 1;
constexpr u32 kBlurVariation_X = 2;

template <typename T>
T& GetObject(const void* pAddress) { return **static_cast<T* const*>(pAddress); }

/// The targets' writes end before the texture is read
void WaitForTexture(agl::DrawHolder& holder, const agl::GPUMemAddress& memory) {
    if (memory.pPool == nullptr) return;
    const bool takesL2 = (agl::GetRenderManager().barrierFlags & agl::RenderManager::BarrierFlag_L2Cache) != 0;
    nvn::GetProcs().CommandBufferBarrier(holder.pCommands, takesL2 ? kTargetBarrier | kL2Cache : kTargetBarrier);
}

void DrawTriangle(agl::DrawHolder& holder) {
    constexpr u32 kTriangles = 4;
    nvn::GetProcs().CommandBufferDrawArrays(holder.pCommands, kTriangles, 0, 3);
}

agl::TextureSamplerData& GetData(agl::record::Sampler& sampler) { return reinterpret_cast<agl::TextureSamplerData&>(sampler.Get()); }

/// Only the first level is read
void SetOneLevel(agl::record::Sampler& sampler) {
    constexpr u8 kMipNone = 1;
    constexpr u32 kDirty = 0xd;
    agl::TextureSamplerData& data = GetData(sampler);
    data.desc.mipFilter = kMipNone;
    data.desc.minLod = data.desc.maxLod = data.desc.lodBias = 0.0f;
    data.dirty |= kDirty;
}

agl::RenderBufferClearValues MakeBlack() {
    agl::RenderBufferClearValues values;
    for (auto& color : values.colors) color[3] = 1.0f;
    values.depth = 1.0f;
    return values;
}

agl::record::Size GetTextureSize(const agl::DynamicTextureShape& shape) {
    constexpr u16 kType_1dArray = 3;
    const u32 height = shape.type == kType_1dArray ? shape.height : std::max<u32>(shape.height, 1);
    return {static_cast<f32>(std::max<u32>(shape.width, 1)), static_cast<f32>(height)};
}

void BindUniform(agl::DrawHolder& holder, const agl::ShaderProgram& program, u32 slot, const agl::UniformBlock& block) {
    agl::record::ResolveProgram(program.state.lock, program);
    agl::record::BindBlock(holder, block, program.GetUniformBlockLocation(slot), 0);
}

void BindStorage(agl::DrawHolder& holder, const agl::ShaderProgram& program, u32 slot, const agl::UniformBlock& block) {
    agl::record::ResolveProgram(program.state.lock, program);
    agl::record::BindBlock(holder, block, program.GetStorageBlockLocation(slot), 0);
}

void BindTexture(agl::DrawHolder& holder, const agl::ShaderProgram& program, u32 slot, agl::TextureSamplerData& sampler) {
    agl::record::BindTexture(holder, program, slot, reinterpret_cast<agl::TextureSampler&>(sampler));
}

/// What the Gauss blur's program reads
struct BlurValues {
    static constexpr s32 WeightCount = 8;

    f32 size[2] = {};
    f32 texel[2] = {};
    f32 weights[WeightCount] = {};
    s32 weightCount = 0;
    f32 value = 0.0f;
    u32 unused[2] = {};

    void SetWeights(u8 width);
};
static_assert(sizeof(BlurValues) == 0x40);

/// (the game uses an expf of its own: a wider blur than the one seen, 3, may differ in the last digits)
void BlurValues::SetWeights(u8 width) {
    constexpr f32 kLeastSum = 0x1p-23f;
    constexpr f32 kOuterBase = 0.3f;   // (as the game adds it)
    const u32 taps = width + 1u;
    weightCount = static_cast<s32>(taps / 2);
    if (width == 0) return;

    const f32 variance = static_cast<f32>(static_cast<s32>(taps & 0x1fe) - 2);
    const f32 inverse = 1.0f / variance;
    weights[0] = std::exp(-0.0f / variance);
    f32 sum = weights[0];
    for (s32 i = 1; i < weightCount; i++) {
        weights[i] = std::exp(static_cast<f32>(i * i) * -2.0f * inverse);
        sum = std::fma(weights[i], 2.0f, sum);
    }
    const f32 total = sum < kLeastSum ? kLeastSum : sum;
    weights[0] /= total;
    for (s32 i = 1; i < weightCount; i++) weights[i] = std::fma(weights[i], 1.0f / total, kOuterBase);
}

/// agl's program for a blur along an axis (f_809ebf80)
void DrawKernel(agl::DrawHolder& holder, const agl::record::TextureDraw& draw, u32 kernel, bool isX) {
    struct Programs {
        struct List {
            u8 unk00[0x80] = {};
            const agl::ShaderProgram* pKernel = nullptr;   // +0x80
        };
        u8 unk00[0x10] = {};
        const List* pList = nullptr;   // +0x10
    };
    constexpr u32 kOption1 = 1;
    constexpr u32 kOptionX = 2;
    constexpr u32 kKernelShift = 2;
    const auto& programs = GetObject<Programs>(engine::GetAddresses().pAglPrograms);
    const u32 variation = kOption1 | (isX ? kOptionX : 0) | kernel << kKernelShift;
    const agl::ShaderProgram& program = *programs.pList->pKernel->pVariations->GetVariation(variation);
    agl::record::BindProgram(holder, program);
    agl::record::DrawTexture(holder, program, draw);
}

u32 GetKernel(u8 width) {
    constexpr u32 kKernelCount = 6;
    return width < 4 ? 0u : std::min<u32>((width - 2u) / 2u, kKernelCount - 1);
}

/// A texture drawn over the viewport's whole area
agl::record::TextureDraw MakeDraw(agl::record::Sampler& sampler, const agl::Viewport& viewport) {
    agl::record::TextureDraw draw;
    draw.pSampler = &GetData(sampler);
    draw.pViewport = &viewport;
    draw.pScale = static_cast<const f32*>(engine::GetAddresses().pBlitUnkA);      // 1, 1
    draw.pPosition = static_cast<const f32*>(engine::GetAddresses().pBlitUnkB);   // 0, 0
    draw.level = 0;
    return draw;
}

/// The blur of what was lit
class Blur {
public:
    Blur(const DeferredLighting& pass, agl::DrawHolder& holder, const DeferredLighting::Input& input)
        : m_Pass(pass), m_Holder(holder), m_Input(input), m_Color(*input.pColor) {}

    void Draw() {
        const agl::record::Size full = GetTextureSize(m_Color.shape);
        const u32 reduction = m_Pass.blurReduction <= 2 ? m_Pass.blurReduction : 0u;
        m_Width = static_cast<u32>(full.width) >> reduction;
        m_Height = static_cast<u32>(full.height) >> reduction;
        void* pBlur0 = &Allocate("Blur0", TexturePlace::LightingBlur0);
        void* pBlur1 = &Allocate("Blur1", TexturePlace::LightingBlur1);
        void* pReduced = nullptr;
        const bool isReduced = reduction != 0;
        if (isReduced) pReduced = &Allocate("Reduce", TexturePlace::LightingReduce);
        const ShownTexture& blur0 = GetShown(pBlur0);
        const ShownTexture& blur1 = GetShown(pBlur1);
        const ShownTexture& source = isReduced ? GetShown(pReduced) : m_Color;

        MakeState();
        {
            agl::record::Sampler color(false);
            GetData(color).Show(m_Color);
            {
                agl::record::LocalColorTarget target;
                agl::record::LocalBuffer buffer;
                agl::record::SetTargetTexture(target.Get(), source);
                buffer.buffer.SetRenderTargetColor(0, &target.Get());
                buffer.SetSize(agl::record::GetSize(target.Get()));
                agl::record::SetViewport(m_Holder, buffer.viewport, buffer.buffer);
                WaitForTexture(m_Holder, GetData(color).memory);
                if (isReduced) Reduce(buffer, target, reduction);
                if (m_Pass.blurKind == DeferredLighting::BlurKind::Gauss) {
                    DrawGauss(buffer, target, source, blur1, isReduced);
                    GetData(color).Show(blur0);
                } else if (m_Pass.blurKind == DeferredLighting::BlurKind::Kernel) {
                    DrawKernels(buffer, target, source, blur1, isReduced);
                    GetData(color).Show(blur0);
                }
            }
            if (isReduced) Composite(source, color);
        }
        agl::record::FreeTexture(pReduced);
        agl::record::FreeTexture(pBlur1);
        agl::record::FreeTexture(pBlur0);
    }

private:
    static const ShownTexture& GetShown(const void* pTexture) {
        return agl::record::GetShown(*static_cast<const agl::DynamicTexture*>(pTexture));
    }

    agl::DynamicTexture& Allocate(const char* pName, TexturePlace place) {
        agl::DynamicTextureDesc desc;
        desc.pName = pName;
        desc.format = m_Color.format;
        desc.width = m_Width;
        desc.height = m_Height;
        desc.unk30 = kTextureOption;
        return agl::record::AllocateTexture(m_Holder, desc, place);
    }

    /// The channels the blur writes; m_State also blends (only then applied again)
    void MakeState() {
        agl::record::Initialize(m_State);
        m_State.depthTest = 0;
        m_State.depthWrite = 0;
        m_State.flags = 0;
        u32 channels = m_Pass.flags >> DeferredLighting::BlurMaskShift & 0xe;
        constexpr u32 kRed = DeferredLighting::Flag_BlurRed | DeferredLighting::Flag_Texture6;
        if ((m_Pass.flags & kRed) == kRed && m_Input.pTexture6 != nullptr) channels |= 1;
        m_State.colorMask = (m_State.colorMask & ~kChannelMask) | channels;
        agl::record::Apply(m_Holder, m_State);
        m_State.flags |= 1;
        m_State.blend[0] = {kBlendFactorOne, kBlendFactorOne, kBlendFactorOne, kBlendFactorOne, kBlendMax, kBlendMax};
    }

    void ApplyBlending() {
        if ((m_Pass.flags & DeferredLighting::Flag_BlurBlends) != 0) agl::record::Apply(m_Holder, m_State);
    }

    void SetUp(agl::record::LocalBuffer& buffer, bool isCleared) {
        agl::record::SetUpTargets(m_Holder, buffer.buffer, buffer.viewport, kUsedTarget0, isCleared ? kClearTarget0 : 0u, MakeBlack());
    }

    void Show(agl::record::LocalColorTarget& target, const ShownTexture& texture) {
        agl::record::SetTargetTexture(target.Get(), texture);
    }

    /// The drawing into the targets ends; they are read next
    void End(const ShownTexture& drawn) {
        agl::record::PopTarget(m_Holder);
        WaitForTexture(m_Holder, drawn.memory);
    }

    void Reduce(agl::record::LocalBuffer& buffer, agl::record::LocalColorTarget& target, u32 reduction) {
        SetUp(buffer, true);
        {
            agl::record::Sampler sampler(false);
            GetData(sampler).Show(m_Color);
            SetOneLevel(sampler);
            agl::record::DrawReducedTexture(m_Holder, MakeDraw(sampler, buffer.viewport), reduction, 1.0f);
        }
        End(agl::record::GetShown(target.Get()));
    }

    void DrawGaussStep(agl::record::LocalBuffer& buffer, const agl::ShaderProgram& program, const BlurValues& values,
                       agl::record::Sampler& source) {
        const agl::UniformBlock& block = agl::GetUniformRing().Allocate(&values, sizeof(values));
        BindUniform(m_Holder, program, 0, block);
        source.Bind(m_Holder, program, 0);
        BindTexture(m_Holder, program, 2, *m_Input.pTexture0);
        DrawTriangle(m_Holder);
    }

    void DrawGauss(agl::record::LocalBuffer& buffer, agl::record::LocalColorTarget& target, const ShownTexture& source,
                   const ShownTexture& blur1, bool isReduced) {
        agl::record::Sampler sourceSampler(false);
        GetData(sourceSampler).Show(source);
        agl::record::Sampler blurSampler(false);
        GetData(blurSampler).Show(blur1);
        SetOneLevel(blurSampler);

        const f32 width = static_cast<f32>(m_Width);
        const f32 height = static_cast<f32>(m_Height);
        BlurValues values;
        values.size[0] = width;
        values.size[1] = height;
        values.texel[0] = 1.0f / width;
        values.texel[1] = 1.0f / height;
        values.value = m_Pass.blurValue;
        values.SetWeights(m_Pass.blurWidth);

        const agl::ShaderProgramVariations& programs = *m_Pass.pBlurProgram->pVariations;
        const agl::ShaderProgram& programX = *programs.GetVariation(kBlurVariation_X);
        agl::record::BindProgram(m_Holder, programX);
        Show(target, blur1);
        SetUp(buffer, true);
        DrawGaussStep(buffer, programX, values, sourceSampler);
        End(blur1);

        const agl::ShaderProgram& programY = *programs.GetVariation(kBlurVariation_Y);
        agl::record::BindProgram(m_Holder, programY);
        Show(target, source);
        if (!isReduced) ApplyBlending();
        SetUp(buffer, isReduced);
        DrawGaussStep(buffer, programY, values, blurSampler);
        End(source);
    }

    void DrawKernels(agl::record::LocalBuffer& buffer, agl::record::LocalColorTarget& target, const ShownTexture& source,
                     const ShownTexture& blur1, bool isReduced) {
        agl::record::Sampler sourceSampler(false);
        GetData(sourceSampler).Show(source);
        agl::record::Sampler blurSampler(false);
        GetData(blurSampler).Show(blur1);
        SetOneLevel(blurSampler);
        const u32 kernel = GetKernel(m_Pass.blurWidth);

        Show(target, blur1);
        SetUp(buffer, true);
        DrawKernel(m_Holder, MakeDraw(sourceSampler, buffer.viewport), kernel, true);
        End(blur1);

        Show(target, source);
        if (!isReduced) ApplyBlending();
        SetUp(buffer, isReduced);
        DrawKernel(m_Holder, MakeDraw(blurSampler, buffer.viewport), kernel, false);
        End(source);
    }

    /// The reduced blur back onto the color
    void Composite(const ShownTexture& reduced, agl::record::Sampler& color) {
        WaitForTexture(m_Holder, reduced.memory);
        const agl::ShaderProgram& program = *m_Pass.pBlurProgram->pVariations->GetVariation(kBlurVariation_Composite);
        agl::record::BindProgram(m_Holder, program);
        agl::record::LocalColorTarget target;
        agl::record::LocalBuffer buffer;
        Show(target, m_Color);
        buffer.buffer.SetRenderTargetColor(0, &target.Get());
        buffer.SetSize(agl::record::GetSize(target.Get()));
        agl::record::SetViewport(m_Holder, buffer.viewport, buffer.buffer);
        ApplyBlending();
        SetUp(buffer, false);
        {
            agl::record::Sampler reducedSampler(false);
            GetData(reducedSampler).Show(reduced);
            SetOneLevel(reducedSampler);
            GetData(color).Show(m_Color);
            BindUniform(m_Holder, program, 1, agl::GetUniformRing().Allocate(m_Pass.blurColor, sizeof(m_Pass.blurColor)));
            color.Bind(m_Holder, program, 0);
            reducedSampler.Bind(m_Holder, program, 1);
            DrawTriangle(m_Holder);
        }
        End(m_Color);
    }

    const DeferredLighting& m_Pass;
    agl::DrawHolder& m_Holder;
    const DeferredLighting::Input& m_Input;
    const ShownTexture& m_Color;
    u32 m_Width = 0;
    u32 m_Height = 0;
    agl::DrawState m_State;
};

}  // namespace

void DeferredLighting::Draw(agl::DrawHolder& holder, const Input& input) const {
    const bool hasLight = (flags & Flag_Light) != 0 && input.pLight != nullptr;
    const bool hasReflection = (flags & Flag_Reflection) != 0 && input.pReflection != nullptr && input.pReflectionB != nullptr;
    const bool hasTexture5 = (flags & Flag_Texture5) != 0 && input.pTexture5 != nullptr;
    const bool hasTexture6 = (flags & Flag_Texture6) != 0 && input.pTexture6 != nullptr;
    const bool hasBase = (flags & Flag_Base) != 0;
    if (!hasBase && !hasLight && !hasReflection && !hasTexture5 && !hasTexture6) return;

    const agl::ShaderProgramVariations& variations = *pProgram->pVariations;
    u32 index = hasTexture5 ? variations.GetOptionStride(0) : 0;
    u32 texture6Kind = hasTexture6 ? 1 : 0;
    if (hasTexture6 && (flags & Flag_Texture6B) != 0) texture6Kind = input.pTexture7 != nullptr ? 3 : 2;
    index += texture6Kind * variations.GetOptionStride(1);
    if (hasLight) index += ((flags & Flag_LightB) != 0 ? 2u : 1u) * variations.GetOptionStride(2);
    if (hasReflection) index += variations.GetOptionStride(3);
    const bool hasBoth = hasBase && (flags & Flag_BaseB) != 0;
    index += (hasBoth ? 2u : hasBase ? 1u : 0u) * variations.GetOptionStride(4);
    const agl::ShaderProgram& program = *variations.GetVariation(index);
    agl::record::BindProgram(holder, program);

    agl::record::LocalColorTarget target;
    agl::record::LocalBuffer buffer;
    agl::record::SetTargetTexture(target.Get(), *input.pColor);
    buffer.buffer.SetRenderTargetColor(0, &target.Get());
    buffer.SetSize(agl::record::GetSize(target.Get()));
    agl::record::SetViewport(holder, buffer.viewport, buffer.buffer);

    agl::DrawState state;
    agl::record::Initialize(state);
    state.depthTest = 0;
    state.depthWrite = 0;
    state.flags |= 1;
    state.blend[0] = {kBlendFactorOne, kBlendFactorOne, kBlendFactorOne, kBlendFactorOne, kBlendMax, kBlendMax};
    constexpr u32 kRed = 1, kGreen = 2, kBlue = 4, kAlpha = 8;
    u32 channels = 0;
    if (hasTexture6) channels |= kRed;
    if (hasLight || hasTexture5 || hasBase) channels |= kGreen;
    if (hasBase) channels |= kBlue;
    if (hasReflection) channels |= kAlpha;
    state.colorMask = (state.colorMask & ~kChannelMask) | channels;
    agl::record::Apply(holder, state);

    struct Values {
        f32 size[2], texel[2];
        f32 inverseB, ratio;
        f32 reflectionSize[2], reflectionTexel[2];
    };
    static_assert(sizeof(Values) == 0x28);
    const agl::record::Size size = GetTextureSize(input.pColor->shape);
    agl::record::Size reflection{1.0f, 1.0f};
    if (input.pReflectionB != nullptr) reflection = GetTextureSize(input.pReflectionB->shape);
    const Values values{{size.width, size.height},
                        {1.0f / size.width, 1.0f / size.height},
                        1.0f / input.valueB,
                        input.valueA / input.valueB,
                        {reflection.width, reflection.height},
                        {1.0f / reflection.width, 1.0f / reflection.height}};
    BindUniform(holder, program, 2, agl::GetUniformRing().Allocate(&values, sizeof(values)));
    BindUniform(holder, program, 0, *input.pUniform0);
    BindUniform(holder, program, 1, *input.pUniform1);
    if (hasTexture5) BindTexture(holder, program, 5, *input.pTexture5);
    if (hasTexture6) BindTexture(holder, program, 6, *input.pTexture6);
    if (input.pTexture7 != nullptr) BindTexture(holder, program, 7, *input.pTexture7);
    BindTexture(holder, program, 0, *input.pTexture0);
    BindTexture(holder, program, 1, *input.pTexture1);
    if (hasLight) BindTexture(holder, program, 2, *input.pLight);
    if (hasReflection) {
        BindTexture(holder, program, 3, *input.pReflection);
        BindTexture(holder, program, 4, *input.pReflectionB);
    }
    BindStorage(holder, program, 1, *input.pStorage1);
    BindStorage(holder, program, 0, *input.pStorage0);
    agl::record::BeginTargets(holder, buffer.buffer, 0);
    DrawTriangle(holder);
    agl::record::PopTarget(holder);

    if ((flags & Flag_Blur) != 0) Blur(*this, holder, input).Draw();
}

}  // namespace gsys
