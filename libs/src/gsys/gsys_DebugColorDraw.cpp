// The debug object's draw that shows the finished picture in other colors.
#include "agl/agl_LocalTargets.h"
#include "agl/agl_RecordSampler.h"
#include "agl/agl_TextureDraw.h"
#include "gsys/gsys_PostStage.h"
#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_SceneDispatch.h"

namespace gsys {

namespace {

constexpr s32 kOptionCount = 2;
constexpr const char* kOptionNames[kOptionCount] = {"COLORIZATION_MODE", "COLOR_COMPARE"};
constexpr const char* kModes[] = {"-1", "0", "1", "2"};
constexpr const char* kComparisons[] = {"0", "1", "2"};

/// From red, green and blue to XYZ, by rows
using Matrix = f32[3][4];
constexpr Matrix kSrgbToXyz50 = {{0.4360747f, 0.3850649f, 0.1430804f, 0.0f}, {0.2225045f, 0.7168786f, 0.0606169f, 0.0f}, {0.0139322f, 0.0971045f, 0.7141733f, 0.0f}};
constexpr Matrix kSrgbToXyz65 = {{0.412391f, 0.357584f, 0.180481f, 0.0f}, {0.212639f, 0.715169f, 0.072192f, 0.0f}, {0.019331f, 0.119195f, 0.950532f, 0.0f}};
constexpr Matrix kNoChange = {{1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f, 0.0f}};

/// How much of red, green and blue the brightness is made of, by ViewWorkEndD8::brightness
constexpr u32 kBrightnessCount = 4;
constexpr f32 kBrightness[kBrightnessCount][4] = {{0.2126f, 0.7152f, 0.0722f, 1.0f},
                                                  {0.298912f, 0.586611f, 0.114478f, 1.0f},
                                                  {0.0f, 1.0f, 0.0f, 1.0f},
                                                  {0.3333f, 0.3333f, 0.3333f, 1.0f}};
constexpr f32 kNoBrightness[4] = {0.0f, 0.0f, 0.0f, 0.0f};

/// What the four channels read, by ViewWorkEndD8::channels
constexpr u32 kChannelsCount = 7;
enum Channel : u8 { Zero = 0, One = 1, Red = 2, Green = 3, Blue = 4, Alpha = 5 };
constexpr u8 kChannels[kChannelsCount][4] = {{Red, Green, Blue, Alpha}, {Red, Red, Red, One},     {Green, Green, Green, One}, {Blue, Blue, Blue, One},
                                             {Alpha, Alpha, Alpha, One}, {Red, Green, Zero, One}, {Red, Alpha, Zero, One}};

const agl::ShaderProgram& GetProgram(s32 mode, s32 comparison) {
    constexpr s32 kProgram_Color = 3;
    const agl::ShaderProgram& base = agl::record::GetSystemProgram(kProgram_Color);
    const char* const ppValues[kOptionCount] = {kModes[mode], kComparisons[comparison]};
    const s32 index = base.pVariations->FindVariation(kOptionCount, kOptionNames, ppValues, base.variation);
    return *base.pVariations->GetVariation(static_cast<u32>(index < 1 ? 0 : index));
}

template <typename Value>
void SetConstant(agl::DrawHolder& holder, const agl::ShaderProgram& program, u32 index, const Value& value) {
    agl::record::SetConstant(holder, program, index, &value, sizeof value);
}

}  // namespace

void ViewWorkEndD8::SetColorConstants(agl::DrawHolder& holder, const agl::ShaderProgram& program) const {
    constexpr u32 kConstant_Range = 0;
    constexpr u32 kConstant_ColorA = 1;
    constexpr u32 kConstant_ColorB = 2;
    constexpr u32 kConstant_Opacity = 3;
    constexpr u32 kConstant_Matrix = 4;
    constexpr u32 kConstant_Brightness = 5;
    constexpr u32 kBrightness_Xyz = 2;
    if (mode == Mode_Range) {
        const f32 range[4] = {rangeBegin, rangeEnd, 0.0f, 0.0f};
        SetConstant(holder, program, kConstant_Range, range);
        SetConstant(holder, program, kConstant_ColorA, colorA);
        SetConstant(holder, program, kConstant_ColorB, colorB);
    }
    const Matrix& matrix = brightness != kBrightness_Xyz ? kNoChange : whitePoint != 0 ? kSrgbToXyz65 : kSrgbToXyz50;
    SetConstant(holder, program, kConstant_Matrix, matrix);
    SetConstant(holder, program, kConstant_Brightness, brightness < kBrightnessCount ? kBrightness[brightness] : kNoBrightness);
    if (mode == Mode_Range) {
        const f32 value[4] = {opacity, opacity, opacity, opacity};
        SetConstant(holder, program, kConstant_Opacity, value);
    }
}

void ViewWorkEndD8::DrawColor(agl::DrawHolder& holder, agl::RenderBuffer& buffer, const agl::Viewport& viewport,
                              const agl::RegisteredTextureData& picture) const {
    constexpr u32 kFlag_KeepTexture = 1u << 0;
    constexpr u32 kBlend = 1u << 0;
    if ((flags & Flag_On) == 0 || mode == Mode_Off || colorOff != 0) return;

    agl::DynamicTextureDesc desc;
    desc.pName = "copy";
    desc.format = picture.format;
    desc.width = picture.GetWidth();
    desc.height = picture.GetHeight();
    agl::DynamicTexture& copy =
        agl::record::AllocateTexture(holder, desc, engine::TexturePlace::DebugColorCopy, (colorFlags & kFlag_KeepTexture) == 0);
    void* pCopy = &copy;
    CopyTexture(holder, static_cast<const agl::DynamicTexture&>(picture), copy);
    agl::record::BeginTargets(holder, buffer, 0);
    agl::record::SetViewport(holder, viewport, buffer);

    const agl::ShaderProgram& program = GetProgram(mode, comparison);
    agl::record::BindProgram(holder, program);
    agl::record::Sampler sampler(false);
    auto& data = reinterpret_cast<ShadowTextureSampler&>(sampler.Get());
    data.flags |= ShadowTextureSampler::Flag_Swizzle;
    if (channels < kChannelsCount) {
        for (s32 i = 0; i < 4; ++i) data.swizzle[i] = kChannels[channels][i];
    }
    data.dirty |= ShadowTextureSampler::Dirty_Texture;
    sampler.Set(&copy);
    sampler.Bind(holder, program, 0);

    agl::DrawState state;
    agl::record::Initialize(state);
    state.depthTest = state.depthWrite = 0;
    state.flags &= ~kBlend;
    if (mode == Mode_Matrix || mode == Mode_Range) SetColorConstants(holder, program);
    if (mode == Mode_Range) state.flags |= kBlend;
    agl::record::Apply(holder, state);
    DrawScreenQuad(holder);
    agl::record::EndBuffer(holder, buffer);
    agl::record::FreeTexture(pCopy);
}

}  // namespace gsys
