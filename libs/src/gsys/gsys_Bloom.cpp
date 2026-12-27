// The bloom: what is bright in the picture, blurred over a chain of smaller textures and added to the picture.
#include <algorithm>
#include <iterator>

#include "agl/agl_LocalTargets.h"
#include "agl/agl_RecordSampler.h"
#include "agl/agl_RecordTexture.h"
#include "agl/agl_TextureDraw.h"
#include "engine/engine_Calls.h"
#include "engine/engine_System.h"
#include "gsys/gsys_PostStage.h"
#include "nn/util/util_MinMax.h"

namespace gsys {

namespace {

using engine::TexturePlace;

constexpr u32 kTexture_Mask = 3;
constexpr u32 kKeep_First = 1;        // BeginTargets: nothing is kept of the first target
constexpr u32 kKeep_Both = 3;
constexpr u8 kBlend_One = 2;
constexpr u8 kBlend_ConstantColor = 0x61;

agl::TextureSamplerData& AsData(ShadowTextureSampler& sampler) { return sampler; }
agl::TextureSampler& AsSampler(ShadowTextureSampler& sampler) { return sampler; }
agl::TextureSamplerData& AsData(agl::record::Sampler& sampler) { return sampler.Get(); }

/// The drawing program as it copies without a mask or color
const agl::ShaderProgram& GetCopyProgram() {
    const agl::ShaderProgramVariations& variations = agl::record::GetSystemProgramVariations(agl::SystemShaderProgram::BloomCompose);
    return *variations.GetVariation(variations.GetOptionStride(0));
}

void BeginBuffer(agl::DrawHolder& holder, agl::RenderBuffer& buffer, u32 flags) {
    const agl::Viewport viewport = agl::record::MakeViewport(buffer);
    agl::record::BeginTargets(buffer, holder, flags);
    agl::record::SetViewport(viewport, holder, buffer);
}

/// Wait until what was drawn into the texture can be read
void WaitForTexture(agl::DrawHolder& holder, const agl::TextureData& texture) {
    constexpr u32 kTargetWrites = 2;
    agl::record::Barrier(texture.memory, holder, {kTargetWrites});
}

void SetPlain(agl::DrawState& state) {
    agl::record::Initialize(state);
    state.depthTest = 0;
    state.depthWrite = 0;
    state.flags &= ~1u;
}

void SetAdded(agl::DrawState& state) {
    state.flags |= 1u;
    state.blend[0].srcColor = state.blend[0].srcAlpha = kBlend_One;
    state.blend[0].dstColor = state.blend[0].dstAlpha = kBlend_One;
}

void ApplyPlain(agl::DrawHolder& holder) {
    agl::DrawState state;
    SetPlain(state);
    agl::record::Apply(state, holder);
}

void BindQuad(agl::DrawHolder& holder) {
    const auto& arrays = agl::s_pPrimitiveVertexArrays->screenQuad;
    agl::record::BindVertexStates(arrays, holder);
    agl::record::BindVertexBuffers(arrays, holder);
}

void DrawQuad(agl::DrawHolder& holder) {
    const auto& meshes = *agl::s_pPrimitiveMeshes;
    const auto& quad = meshes.screenQuad.triangles;
    agl::record::DrawIndices(quad, holder, quad.primitive, 1);
}

agl::DynamicTexture& Allocate(agl::DrawHolder& holder, const char* pName, u32 format, u32 width, u32 height, TexturePlace place) {
    agl::DynamicTextureDesc desc;
    desc.pName = pName;
    desc.format = static_cast<agl::TextureFormat>(format);
    desc.width = width;
    desc.height = height;
    return agl::record::AllocateTexture(holder, desc, place);
}

void Free(agl::DynamicTexture*& pTexture) {
    void* pOld = pTexture;
    agl::record::FreeTexture(pOld);
    pTexture = nullptr;
}

/// A color whose last component has been multiplied in
struct Color {
    explicit Color(const f32 (&color)[4]) : r(color[0] * color[3]), g(color[1] * color[3]), b(color[2] * color[3]), a(color[3]) {}
    f32 r, g, b, a;
};

/// The texture times a color, added; what was there before times another color
void DrawColored(agl::DrawHolder& holder, f32 value, ShadowTextureSampler& source, const f32 (&color)[4], const f32 (&before)[4],
                 const void* pMask) {
    const agl::ShaderProgram& program = *agl::record::GetSystemProgramVariations(agl::SystemShaderProgram::BloomCompose).pDefault;
    agl::record::BindProgram(program, holder);
    const Color multiplied(color);
    agl::record::SetConstant(holder, program, agl::BloomConstant::ComposeColor, multiplied);
    const f32 values[4] = {value, 0.0f, 0.0f, 0.0f};
    agl::record::SetConstant(holder, program, agl::BloomConstant::Param6, values);
    if (pMask == nullptr) {
        pMask = agl::s_pPrimitiveTextures->Get(agl::PrimitiveTexture::White2D);
    }
    agl::record::BindTexture(program, holder, kTexture_Mask, *static_cast<agl::TextureSampler*>(const_cast<void*>(pMask)));

    const Color blend(before);
    agl::DrawState state;
    SetPlain(state);
    state.flags |= 1u;
    state.blendColor[0] = blend.r;
    state.blendColor[1] = blend.g;
    state.blendColor[2] = blend.b;
    state.blendColor[3] = blend.a;
    state.blend[0].srcColor = state.blend[0].srcAlpha = kBlend_One;
    state.blend[0].dstColor = state.blend[0].dstAlpha = kBlend_ConstantColor;
    agl::record::Apply(state, holder);
    agl::record::BindTexture(program, holder, 0, AsSampler(source));
    DrawQuad(holder);
}

/// Entry `index`, or the first when it is past the count
u32 ClampIndex(u32 index, u32 count) { return index < count ? index : 0; }

bool IsViewOn(u32 viewMask, u32 view) { return (viewMask >> (view & 31) & 1) != 0; }

constexpr f32 kWhite[4] = {1.0f, 1.0f, 1.0f, 1.0f};

}  // namespace

void Bloom::View::SetSize(u32 width, u32 height) {
    buffer.SetVirtualSize(static_cast<f32>(width), static_cast<f32>(height));
    buffer.SetPhysicalArea(0.0f, 0.0f, static_cast<f32>(width), static_cast<f32>(height));
}

const BloomContext& Bloom::GetContext(u32 view) const {
    const u32 index = contextMask & view;
    return *ppContexts[index < contextCount ? index : 0u];
}

const agl::ShaderProgram& Bloom::GetDetectProgram(const BloomContext& context, const View& view, bool isOtherFormat) const {
    const agl::ShaderProgramVariations& variations = agl::record::GetSystemProgramVariations(agl::SystemShaderProgram::BloomMask);
    constexpr BloomSizeFlag kSizeBits = static_cast<BloomSizeFlag>(3);
    const bool options[] = {
        context.unk490 == 1,
        context.hasNear == 1 && context.nearAmount > 0.0f,
        context.hasFar == 1 && context.farAmount > 0.0f,
        isOtherFormat,
        context.streak != 0,
        context.hasThird == 1,
        enableLuminanceOffset == 1,
        enableClampedLuminance == 1,
        (sizeFlags & kSizeBits) == static_cast<BloomSizeFlag>(2) && view.scale < 0.5f,
    };
    u32 index = 0;
    for (u32 i = 0; i < std::size(options); ++i) {
        if (options[i]) index += variations.GetOptionStride(i);
    }
    return *variations.GetVariation(index);
}

void Bloom::SetDetectConstants(agl::DrawHolder& holder, const agl::ShaderProgram& program, const BloomContext& context,
                               const View& view) const {
    constexpr f32 kLast = 10000.0f;
    const auto inverse = [](f32 range) { return range > 0.0f ? 1.0f / range : 0.0f; };
    const f32 first = inverse(view.exposure * context.range);
    const f32 limit[4] = {first * clampedLuminance, 0.0f, context.limit, kLast};
    const f32 scaled[4] = {first * weights[0], first * weights[1], first * weights[2], -(view.exposure * context.start) * first};
    agl::record::SetConstant(holder, program, agl::BloomConstant::ThresholdParam, limit);
    agl::record::SetConstant(holder, program, agl::BloomConstant::LuminanceWeight, scaled);
    const f32 second[4] = {inverse(view.exposure * context.range2), 0.0f, context.limit2, kLast};
    agl::record::SetConstant(holder, program, agl::BloomConstant::Param6, second);
}

void Bloom::SetDepthConstants(agl::DrawHolder& holder, const agl::ShaderProgram& program, const BloomContext& context,
                              const View& view, const agl::TextureData& picture) const {
    const f32 depth = view.farZ - view.nearZ;
    const f32 inverse = 1.0f / depth;
    // (a value as a share of a range: its factor and its offset)
    struct Range {
        Range(f32 depth, f32 inverse, f32 from, f32 to) : factor(depth / (to - from)), offset(inverse * -(from * factor)) {}
        f32 factor, offset;
    };
    const Range nearRange(depth, inverse, context.nearFrom, context.nearTo);
    const Range farRange(depth, inverse, context.farFrom, context.farTo);
    const Range thirdRange(depth, inverse, context.thirdFrom, context.thirdTo);
    const f32 ranges[4] = {nearRange.factor, nearRange.offset, farRange.factor, farRange.offset};
    const f32 amounts[4] = {context.nearValue, context.nearAmount, context.farAmount, 0.0f};
    const f32 planes[4] = {1.0f - view.nearZ / view.farZ, view.nearZ * inverse, 1.0f / static_cast<f32>(picture.GetWidth()),
                           1.0f / static_cast<f32>(picture.GetHeight())};
    const f32 third[4] = {thirdRange.factor, thirdRange.offset, context.thirdAmount, context.thirdValue};
    agl::record::SetConstant(holder, program, agl::BloomConstant::DepthParam0, ranges);
    agl::record::SetConstant(holder, program, agl::BloomConstant::DepthParam1, amounts);
    agl::record::SetConstant(holder, program, agl::BloomConstant::NearFarTexSize, planes);
    agl::record::SetConstant(holder, program, agl::BloomConstant::Param7, third);
}

void Bloom::Detect(agl::DrawHolder& holder, u32 viewIndex, const BloomDrawArg& arg, u32 width, u32 height) {
    View& view = GetView(viewIndex);
    const BloomContext& context = GetContext(viewIndex);
    const auto* pPicture = arg.pPicture;
    if (pPicture == nullptr) pPicture = &agl::record::GetShown(*arg.pBuffer->GetRenderTargetColor(0));

    agl::record::Sampler picture(false);
    AsData(picture).Show(*pPicture);
    constexpr u8 kChannels[4] = {2, 3, 4, 1};   // (one for the alpha)
    std::copy(std::begin(kChannels), std::end(kChannels), AsData(picture).viewSwizzle);
    AsData(picture).flags |= agl::TextureSamplerData::Flag_Swizzle;
    AsData(picture).dirty |= agl::TextureSamplerData::Dirty_Texture;

    BindQuad(holder);
    agl::DynamicTexture* pReduced = nullptr;
    if (NN_UTIL_HAS_ANY(sizeFlags, BloomSizeFlag::Reduce) && arg.pPicture == nullptr) {
        pReduced = &Allocate(holder, "reduce", format, width * 2, height * 2, TexturePlace::BloomReduce);
        Set& set = view.sets[0];
        view.SetSize(width * 2, height * 2);
        auto& target = set.target;
        target.Show(*pReduced, 0, target.layer);
        view.buffer.SetRenderTargetColor(0, &set.target);
        ApplyPlain(holder);
        WaitForTexture(holder, AsData(picture));
        BeginBuffer(holder, view.buffer, kKeep_First);
        const agl::ShaderProgram& program = agl::record::GetSystemProgram(agl::SystemShaderProgram::BloomReduce);
        agl::record::BindProgram(program, holder);
        picture.Bind(holder, program, 0);
        DrawQuad(holder);
        agl::record::PopTarget(holder);
        AsData(picture).Show(*pReduced);
    }

    static constexpr const char* kNames[2] = {"detect0", "detect1"};
    static constexpr TexturePlace kPlaces[2][LevelCount] = {
        {TexturePlace::BloomLevel0, TexturePlace::BloomLevel1, TexturePlace::BloomLevel2, TexturePlace::BloomLevel3, TexturePlace::BloomLevel4},
        {TexturePlace::BloomStreakLevel0, TexturePlace::BloomStreakLevel1, TexturePlace::BloomStreakLevel2,
         TexturePlace::BloomStreakLevel3, TexturePlace::BloomStreakLevel4}};
    for (s32 i = 0; i < 2; ++i) {
        Set& set = view.sets[i];
        for (u32 level = 0; level < LevelCount; ++level) {
            Free(set.levels[level]);
            set.levels[level] = &Allocate(holder, kNames[i], format, width >> level, height >> level, kPlaces[i][level]);
        }
        agl::record::SetTargetTexture(set.target, *set.levels[0]);
        AsData(set.sampler).Show(*set.levels[0]);
        view.buffer.SetRenderTargetColor(i, &set.target);
    }

    agl::record::Sampler depth(true);
    bool isOtherFormat = arg.isOtherFormat != 0;
    if (arg.pTexture == nullptr || NN_UTIL_HAS_ANY(flags, BloomFlag::NoDepth)) {
        isOtherFormat = false;
        agl::RenderTarget* pDepth = arg.pBuffer->GetRenderTargetDepth();
        if (pDepth != nullptr) AsData(depth).Show(agl::record::GetShown(*pDepth));
    } else {
        AsData(depth).Show(*reinterpret_cast<const agl::TextureData*>(arg.pTexture));
    }

    agl::DrawState state;
    SetPlain(state);
    state.flags = 0;
    state.colorMask = context.streak != 0 ? 0xffu : 0xfu;
    agl::record::Apply(state, holder);
    const agl::ShaderProgram& program = GetDetectProgram(context, view, isOtherFormat);
    agl::record::BindProgram(program, holder);
    SetDetectConstants(holder, program, context, view);
    {
        agl::record::Sampler info(true);
        if (arg.pBufferInfo != nullptr) {
            AsData(info).Show(*static_cast<const agl::TextureData*>(arg.pBufferInfo));
            info.Bind(holder, program, 2);
            const f32 values[4] = {luminanceIntensity + luminanceIntensity, 0.0f, 0.0f, 0.0f};
            agl::record::SetConstant(holder, program, agl::BloomConstant::LuminanceParam, values);
        }
        depth.Bind(holder, program, 1);
        SetDepthConstants(holder, program, context, view, AsData(picture));
        const agl::record::Size size = agl::record::GetSize(view.sets[0].target);
        view.SetSize(static_cast<u32>(size.width), static_cast<u32>(size.height));
        WaitForTexture(holder, AsData(picture));
        BeginBuffer(holder, view.buffer, kKeep_Both);
        picture.Bind(holder, program, 0);
        DrawQuad(holder);
        agl::record::PopTarget(holder);
    }
    view.buffer.SetRenderTargetColor(1, nullptr);
    Free(pReduced);
}

void Bloom::Blur(agl::DrawHolder& holder, View& view, u32 level) const {
    Set& set = view.sets[0];
    ApplyPlain(holder);
    AsData(set.sampler).Show(*set.levels[level]);
    agl::record::SetTargetTexture(set.target, *set.levels[level + 1]);
    const agl::DynamicTexture& next = *set.levels[level + 1];
    const u32 width = next.GetWidth();
    const u32 height = next.GetHeight();
    view.SetSize(width, height);
    WaitForTexture(holder, AsData(set.sampler));
    BeginBuffer(holder, view.buffer, kKeep_First);
    const agl::ShaderProgram& copy = GetCopyProgram();
    agl::record::BindProgram(copy, holder);
    agl::record::BindTexture(copy, holder, 0, AsSampler(set.sampler));
    DrawQuad(holder);
    agl::record::PopTarget(holder);

    // along the rows, then along the columns
    const agl::ShaderProgramVariations& variations = agl::record::GetSystemProgramVariations(agl::SystemShaderProgram::BloomGaussian);
    agl::DynamicTexture* pTemporary = &Allocate(holder, "blur", format, width, height, TexturePlace::BloomBlur);
    agl::record::ShownTexture& target = agl::record::GetShown(set.target);
    AsData(set.sampler).Show(target);
    WaitForTexture(holder, target);
    agl::record::SetTargetTexture(set.target, *pTemporary);
    agl::record::BeginTargets(view.buffer, holder, kKeep_First);
    agl::record::BindProgram(*variations.pDefault, holder);
    const f32 rows[4] = {1.0f / static_cast<f32>(width), 0.0f, 0.0f, 0.0f};
    agl::record::SetConstant(holder, *variations.pDefault, agl::BloomConstant::GaussianParam, rows);
    agl::record::BindTexture(*variations.pDefault, holder, 0, AsSampler(set.sampler));
    DrawQuad(holder);
    agl::record::PopTarget(holder);

    agl::record::SetTargetTexture(set.target, AsData(set.sampler));
    AsData(set.sampler).Show(*pTemporary);
    WaitForTexture(holder, AsData(set.sampler));
    BeginBuffer(holder, view.buffer, kKeep_First);
    const agl::ShaderProgram& second = variations.pPrograms[0];
    agl::record::BindProgram(second, holder);
    const f32 columns[4] = {0.0f, 1.0f / static_cast<f32>(height), 0.0f, 0.0f};
    agl::record::SetConstant(holder, second, agl::BloomConstant::GaussianParam, columns);
    agl::record::BindTexture(second, holder, 0, AsSampler(set.sampler));
    DrawQuad(holder);
    agl::record::PopTarget(holder);
    AsData(set.sampler).Show(target);
    Free(pTemporary);
}

void Bloom::Combine(agl::DrawHolder& holder, View& view, const BloomContext& context, const BloomDrawArg& arg) const {
    constexpr f32 kThird = 0.3333333432674408f;
    f32 colors[4][4] = {{0.0f, 0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 0.0f, 1.0f}};
    if (editType == LevelMode_Own) {
        std::copy(std::begin(context.levelColor0), std::end(context.levelColor0), colors[0]);
        std::copy(std::begin(context.levelColor1), std::end(context.levelColor1), colors[1]);
        std::copy(std::begin(context.levelColor2), std::end(context.levelColor2), colors[2]);
        std::copy(std::begin(context.levelColor3), std::end(context.levelColor3), colors[3]);
    } else if (editType == LevelMode_Spread) {
        const bool isWide = context.spread >= kThird;
        const f32 second = isWide ? 1.0f : context.spread * 3.0f;
        const f32 third = isWide ? context.spread * 3.0f + -1.0f : 0.0f;
        const f32 inverse = 1.0f / (third + second + 1.0f);
        const f32 weights[4] = {inverse, second * inverse, third * inverse, inverse * 0.0f};
        for (s32 i = 0; i < 4; ++i) {
            for (s32 c = 0; c < 3; ++c) colors[i][c] = 1.0f;
            colors[i][3] = weights[i];
        }
    }

    Set& set = view.sets[0];
    const u32 firstWidth = set.levels[0]->GetWidth();
    const u32 firstHeight = set.levels[0]->GetHeight();
    for (u32 level = 3; level >= 1; --level) {
        agl::record::SetTargetTexture(set.target, *set.levels[level]);
        AsData(set.sampler).Show(*set.levels[level + 1]);
        view.SetSize(firstWidth >> level, firstHeight >> level);
        WaitForTexture(holder, AsData(set.sampler));
        BeginBuffer(holder, view.buffer, 0);
        const f32 (&before)[4] = colors[level - 1];
        if (level == 1) {
            if (!NN_UTIL_HAS_ANY(flags, BloomFlag::NotLast)) {
                f32 last[4];
                for (s32 c = 0; c < 4; ++c) last[c] = before[c] * context.color[c];
                const bool hasExposure = context.autoExposurePowerEnable == 1 && arg.pAutoExposure != nullptr;
                DrawColored(holder, hasExposure ? context.autoExposurePower : 1.0f, set.sampler, context.color, last, hasExposure ? arg.pAutoExposure : nullptr);
            }
        } else if (enableOldCalc == 1 || level == 3) {
            DrawColored(holder, 1.0f, set.sampler, colors[level], before, nullptr);
        } else {
            DrawColored(holder, 1.0f, set.sampler, kWhite, before, nullptr);
        }
        agl::record::PopTarget(holder);
    }
}

void Bloom::DrawStreakStep(agl::DrawHolder& holder, View& view, const BloomContext& context, f32 width, f32 height,
                           agl::DynamicTexture*& pStreak) const {
    Set& set = view.sets[0];
    Set& streaks = view.sets[1];
    const bool isWide = context.streak == BloomContext::Streak_Wide;
    agl::DynamicTexture* pTarget =
        &Allocate(holder, "bloom_ex_tgt", format, static_cast<u32>(width), static_cast<u32>(height), TexturePlace::BloomStreakTarget);
    AsData(set.sampler).Show(*pTarget);
    agl::record::SetTargetTexture(set.target, *pTarget);
    view.buffer.SetVirtualSize(width, height);
    view.buffer.SetPhysicalArea(0.0f, 0.0f, width, height);
    agl::record::SetViewport(agl::record::MakeViewport(view.buffer), holder, view.buffer);
    const agl::ShaderProgram& copy = GetCopyProgram();
    agl::record::BindProgram(copy, holder);
    const f32 none[4] = {};
    agl::record::SetConstant(holder, copy, agl::BloomConstant::ComposeColor, none);
    view.buffer.SetRenderTargetColor(0, &set.target);
    WaitForTexture(holder, AsData(streaks.sampler));
    agl::record::BeginTargets(view.buffer, holder, kKeep_First);
    agl::record::BindTexture(copy, holder, 0, AsSampler(streaks.sampler));
    DrawQuad(holder);
    agl::record::PopTarget(holder);

    Free(pStreak);
    pStreak = &Allocate(holder, "bloom_ex", format, static_cast<u32>(width), static_cast<u32>(height), TexturePlace::BloomStreak);
    agl::record::SetTargetTexture(streaks.target, *pStreak);
    AsData(streaks.sampler).Show(*pStreak);
    const agl::ShaderProgramVariations& variations = agl::record::GetSystemProgramVariations(agl::SystemShaderProgram::BloomGaussian);
    const agl::ShaderProgram& program = isWide ? *variations.pDefault : variations.pPrograms[0];
    agl::record::BindProgram(program, holder);
    const f32 texel[4] = {isWide ? 1.0f / width : 0.0f, context.streak == BloomContext::Streak_High ? 1.0f / height : 0.0f, 0.0f, 0.0f};
    agl::record::SetConstant(holder, program, agl::BloomConstant::GaussianParam, texel);
    view.buffer.SetRenderTargetColor(0, &streaks.target);
    WaitForTexture(holder, *pTarget);
    WaitForTexture(holder, AsData(set.sampler));
    agl::record::BeginTargets(view.buffer, holder, kKeep_First);
    agl::record::BindTexture(program, holder, 0, AsSampler(set.sampler));
    DrawQuad(holder);
    agl::record::PopTarget(holder);
    Free(pTarget);
}

void Bloom::DrawStreaks(agl::DrawHolder& holder, View& view, const BloomContext& context) const {
    const agl::record::ShownTexture& first = agl::record::GetShown(view.sets[1].target);
    f32 width = static_cast<f32>(first.GetWidth());
    f32 height = static_cast<f32>(first.GetHeight());
    ApplyPlain(holder);
    agl::DynamicTexture* pStreak = nullptr;
    for (s32 i = 0; i < context.streakCount; ++i) {
        if (context.streak == BloomContext::Streak_High) height *= 0.5f;
        if (context.streak == BloomContext::Streak_Wide) width *= 0.5f;
        if (width >= 1.0f && height >= 1.0f) DrawStreakStep(holder, view, context, width, height, pStreak);
    }

    // over the result
    Set& set = view.sets[0];
    agl::TextureSamplerData& result = AsData(view.sampler);
    const u32 level = nn::util::Min(static_cast<u32>(view.sampler.desc.minLod), result.shape.levels - 1u);
    const u32 resultWidth = nn::util::Max(static_cast<u32>(result.shape.width) >> level, 1u);
    const u32 resultHeight = nn::util::Max(static_cast<u32>(result.shape.height) >> level, 1u);
    set.target.Show(result, level, 0);
    view.buffer.SetRenderTargetColor(0, &set.target);
    view.SetSize(resultWidth, resultHeight);
    WaitForTexture(holder, AsData(view.sets[1].sampler));
    BeginBuffer(holder, view.buffer, 0);
    DrawColored(holder, 1.0f, view.sets[1].sampler, context.streakColor, kWhite, nullptr);
    agl::record::PopTarget(holder);
    Free(pStreak);
}

void Bloom::AddExtra(agl::DrawHolder& holder, View& view) const {
    Set& set = view.sets[0];
    agl::record::SetTargetTexture(set.target, *view.pExtra);
    view.buffer.SetRenderTargetColor(0, &set.target);
    view.SetSize(view.pExtra->GetWidth(), view.pExtra->GetHeight());
    WaitForTexture(holder, AsData(view.sampler));
    BeginBuffer(holder, view.buffer, 0);
    agl::DrawState state;
    SetPlain(state);
    SetAdded(state);
    agl::record::Apply(state, holder);
    const agl::ShaderProgram& program = GetCopyProgram();
    agl::record::BindProgram(program, holder);
    agl::record::BindTexture(program, holder, 0, AsSampler(view.sampler));
    DrawQuad(holder);
    AsData(view.sampler).Show(*view.pExtra);
    view.sampler.SetLod(0.0f, 0.0f, 0.0f);
    agl::record::PopTarget(holder);
}

void Bloom::DrawResult(agl::DrawHolder& holder, View& view, const BloomContext& context, const BloomDrawArg& arg) const {
    auto& buffer = const_cast<agl::RenderBuffer&>(*arg.pBuffer);
    agl::record::BeginTargets(buffer, holder, 0);
    agl::record::SetViewport(*arg.pViewport, holder, buffer);
    const agl::ShaderProgramVariations& variations = agl::record::GetSystemProgramVariations(agl::SystemShaderProgram::BloomCompose);
    const u32 index = variations.GetOptionStride(0) + (composePowerEnable == 1 ? variations.GetOptionStride(1) : 0u);
    const agl::ShaderProgram& program = *variations.GetVariation(index);
    const f32 values[4] = {composePower, 0.0f, 0.0f, 0.0f};
    agl::record::SetConstant(holder, program, agl::BloomConstant::Param6, values);
    agl::DrawState state;
    SetPlain(state);
    constexpr u32 kAlpha = 8;
    state.colorMask &= ~kAlpha;
    if (!NN_UTIL_HAS_ANY(flags, BloomFlag::NotAdded) && context.isAdded == 1) SetAdded(state);
    agl::record::Apply(state, holder);
    agl::record::BindProgram(program, holder);
    agl::record::BindTexture(program, holder, 0, AsSampler(view.sampler));
    DrawQuad(holder);
    agl::record::PopTarget(holder);
}

void Bloom::DrawPass(agl::DrawHolder& holder, u32 viewIndex, const BloomDrawArg& arg, u32 isKept) {
    constexpr f32 kLeastView = 64.0f;
    constexpr u32 kLeastSize = 16;
    if (enabled != 1) return;
    if ((viewIndex == AllViews ? viewMask : viewMask & 1u << (viewIndex & 31u)) == 0) return;
    View& view = GetView(viewIndex);
    const BloomContext& context = GetContext(viewIndex);

    const agl::ViewportBounds& bounds = arg.pViewport->bounds;
    f32 viewWidth = bounds.x1 - bounds.x0;
    f32 viewHeight = bounds.y1 - bounds.y0;
    if (bounds.mode == sead::DeviceRotation::kRot90 || bounds.mode == sead::DeviceRotation::kRot270) {
        std::swap(viewWidth, viewHeight);
    }
    const f32* pArea = arg.pBuffer->GetPhysicalArea();
    const f32 fullWidth = (pArea[2] - pArea[0]) * viewWidth / arg.pBuffer->GetVirtualWidth();
    const f32 fullHeight = (pArea[3] - pArea[1]) * viewHeight / arg.pBuffer->GetVirtualHeight();
    const bool isLarge = fullWidth >= kLeastView && fullHeight >= kLeastView;
    const f32 scale = view.scale * view.scale2;
    const u32 width = isLarge ? static_cast<u32>(fullWidth * scale) : 0u;
    const u32 height = isLarge ? static_cast<u32>(fullHeight * scale) : 0u;
    if (width < kLeastSize || height < kLeastSize) {
        AsData(view.sampler).ShowDefault();
        return;
    }

    Detect(holder, viewIndex, arg, width, height);
    if (!NN_UTIL_HAS_ANY(flags, BloomFlag::NoBlur)) {
        for (u32 level = 0; level + 1 < LevelCount; ++level) Blur(holder, view, level);
    }
    if (!NN_UTIL_HAS_ANY(flags, BloomFlag::NotCombined)) Combine(holder, view, context, arg);
    for (Set& set : view.sets) {
        AsData(set.sampler).Show(*set.levels[0]);
        agl::record::SetTargetTexture(set.target, *set.levels[0]);
    }
    AsData(view.sampler).Show(*view.sets[0].levels[1]);
    if (context.streak != 0) DrawStreaks(holder, view, context);
    for (agl::DynamicTexture*& pTexture : view.sets[1].levels) Free(pTexture);
    if (view.pExtra != nullptr) AddExtra(holder, view);
    WaitForTexture(holder, AsData(view.sampler));
    const bool isDropped = (isKept & 1) == 0;
    if (isDropped && !NN_UTIL_HAS_ANY(flags, BloomFlag::NotDrawn)) DrawResult(holder, view, context, arg);
    // (a picture of its steps, bloom_debug_draw: the constructor clears the flags and nothing else writes them)
    // DEVIATION(bloom-debug-picture)
    if (NN_UTIL_HAS_ANY(flags, Flags_Debug)) engine::Fatal("the bloom's debug picture is on, which libs does not draw");
    if (!isDropped) return;
    for (Set& set : view.sets) {
        for (agl::DynamicTexture*& pTexture : set.levels) Free(pTexture);
    }
}

const void* BloomStage::GetAutoExposureTarget(u32 view) const {
    if (pAutoExposure == nullptr || pOptions->autoExposure != 1) return nullptr;
    const u32 exposureContext = ClampIndex(pAutoExposure->contextMask & view, pAutoExposure->contextCount);
    if (pAutoExposure->ppContexts[exposureContext]->enabled != 1) return nullptr;
    const u32 bloomContext = ClampIndex(pBloom->contextMask & view, pBloom->contextCount);
    if (pBloom->ppContexts[bloomContext]->autoExposurePowerEnable != 1) return nullptr;
    return pAutoExposure->pViews[ClampIndex(view, pAutoExposure->viewCount)].GetCurrentTarget();
}

bool BloomStage::IsTakenByHdr() const {
    const bool allowed = pOptions->hdr == 1 && pHdr != nullptr &&
        !NN_UTIL_HAS_ANY(flags, BloomStageFlag::NoHdr);
    return (allowed && (isHdrReady & 1) != 0) || NN_UTIL_HAS_ANY(flags, BloomStageFlag::KeepsBloom);
}

void BloomStage::Draw(agl::DrawHolder& holder, const BloomView& view, const PostTexture* pTexture) {
    if (!IsWanted()) return;
    if (pOptions->bloom != 1 || pBloom == nullptr || pBloom->enabled != 1) return;
    if (!IsViewOn(pBloom->viewMask, view.index)) return;

    BloomDrawArg arg;
    arg.pBuffer = view.pBuffer;
    arg.pViewport = view.pViewport;
    arg.pTexture = pTexture;
    arg.isOtherFormat = pTexture != nullptr && !(pTexture->format >= 0x5a && pTexture->format <= 0x5e);
    arg.pBufferInfo = view.pBuffer->GetRenderTargetColor(0)->GetTexture();
    arg.pAutoExposure = GetAutoExposureTarget(view.index);
    pBloom->DrawPass(holder, view.index, arg, IsTakenByHdr() ? 1 : 0);
}

}  // namespace gsys
