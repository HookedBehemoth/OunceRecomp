#include "gsys/gsys_NoiseTexture.h"

#include <algorithm>
#include <cmath>
#include <new>

#include "agl/agl_DrawContext.h"
#include "sead/sead_Delegate1.h"

namespace gsys {

namespace {

constexpr u16 kTextureCreatedFlags = 0x100;
constexpr f32 kInvLog2 = 1.442695f;
constexpr u32 kVolumeMemoryKind = 4;
constexpr u32 kCompressedMemoryKind = 8;
constexpr s32 kCellularProgram = 223;

const nn::util::Float3 kOne = {1.0f, 1.0f, 1.0f};

// The uniform block "CellularNoiseParam"
struct CellularNoiseParam {
    f32 randomScale;
    f32 unk04[3];
};
static_assert(sizeof(CellularNoiseParam) == 0x10);

bool IsCube(const ShadowViewSource& texture) {
    const u16 dimension = texture.depthView.info.dimension;
    return dimension == 8 || dimension == 9;
}

// A texture without a height or a depth of its own counts as one
u16 GetMinHeight(const ShadowTextureInfo& info) {
    if (info.dimension == ShadowTextureDimension::Array2d) return info.height;
    return 1;
}

u16 GetMinDepth(const ShadowTextureInfo& info) {
    switch (info.dimension) {
        case 4:
        case 6:
        case 8:
        case 9:
            return info.depth;
        default:
            return 1;
    }
}

}  // namespace

void ShadowTextureSampler::SetSwizzle(s32 source) {
    u8 channel = 0;
    switch (source) {
        case 0:
            flags &= static_cast<u8>(~Flag_Swizzle);
            dirty |= Dirty_Texture;
            return;
        case 1: channel = ShadowTextureChannel::Red; break;
        case 2: channel = ShadowTextureChannel::Green; break;
        case 3: channel = ShadowTextureChannel::Blue; break;
        case 4: channel = ShadowTextureChannel::Alpha; break;
        default: return;
    }
    for (u8& to : swizzle) to = channel;
    flags |= Flag_Swizzle;
    dirty |= Dirty_Texture;
}

NoiseTexture::NoiseTexture() {
    texture.viewFlags = kTextureCreatedFlags;
    sampler.Construct();
    dirty = Dirty_Parameter;

    coordScale.initializeParameter("coord_scale", "座標系のスケール", "", this);
    coordScale.setValue(kOne);
    coordOffset.initializeParameter("coord_offset", "座標系のオフセット", "", this);
    coordOffset.setValue({0.0f, 0.0f, 0.0f});
}

void NoiseTexture::CreateVolume(s32 format, const NoiseTextureSize& size, bool mips, sead::Heap* pHeap) {
    u32 mipCount = 1;
    u8 mipFilter = ShadowSamplerFilter::None;
    if (mips) {
        const s32 largest = std::max({size.width, size.height, size.depth});
        mipCount = static_cast<s32>(std::log(static_cast<f32>(largest)) * kInvLog2) + 1;
        mipFilter = ShadowSamplerFilter::MipLinear;
    }
    InitTextureInfo(texture, ShadowTextureDimension::Volume, format, static_cast<u16>(size.width),
                    static_cast<u16>(size.height), static_cast<u16>(size.depth), mipCount, 0, 0, 1);

    agl::GPUMemBlockDesc desc;
    desc.size = texture.depthView.info.memorySize;
    desc.pHeap = pHeap;
    desc.alignment = static_cast<u32>(texture.depthView.info.memoryAlignment);
    desc.kind = kVolumeMemoryKind;
    desc.pName = "Unknown";
    memory = agl::NewGPUMemBlock(desc);
    CreateTexture(texture, memory, 0);

    sampler.ApplyTextureData(texture);
    sampler.SetWrap(ShadowSamplerWrap::Repeat);
    sampler.SetFilter(ShadowSamplerFilter::Value1, ShadowSamplerFilter::Value1, mipFilter);
    if (!mips) {
        sampler.maxLod = 0.0f;
        sampler.dirty |= ShadowTextureSampler::Dirty_Lod;
    }
    sampler.SetSwizzle(swizzle);
    // (The engine also forms the texture's name from the noise's and does not use it)
}

CausticsNoiseTexture::CausticsNoiseTexture() {
    valueScale.initializeParameter("value_scale", "ノイズの強さ", "", this);
    valueScale.setValue(2.2f);
    featureIntensity.initializeParameter("feature_intensity", "特徴の強さ", "", this);
    featureIntensity.setValue(-0.25f);
    noiseType.initializeParameter("caustics_noise_type", "ノイズ種類", "", this);
    noiseType.setValue(0);
    power.initializeParameter("caustics_power", "コースティクスのパワー", "", this);
    power.setValue(2.5f);
    colorShift.initializeParameter("caustics_col_shift", "コースティクスの色収差", "", this);
    colorShift.setValue(-0.05f);
    smoothness.initializeParameter("smoothness", "Voronoise 滑らかさ", "Min=0,Max=1,Mode=MinMaxLock", this);
    smoothness.setValue(0.7f);
}

CellularNoiseTexture::CellularNoiseTexture() {
    randomScale.initializeParameter("random_scale", "ランダムのばらけ具合", "Min=0.0,Max=1.0", this);
    randomScale.setValue(1.0f);
}

void CellularNoiseTexture::Create(s32 width, s32 height, s32 depth, sead::Heap* pHeap, bool mips) {
    CreateVolume(NoiseTextureFormat::Noise, {width, height, depth}, mips, pHeap);
}

void CellularNoiseTexture::Draw(agl::JobHolder& holder) const {
    const agl::ShaderProgramVariations& variations = *agl::GetSystemShaderProgram(kCellularProgram)->pVariations;
    // The first option is the cube's
    const agl::ShaderProgram* pProgram = variations.pDefault;
    if (IsCube(texture)) pProgram = variations.GetVariation(variations.pOptions[0].stride);
    pProgram->Activate(holder);

    CellularNoiseParam param{};
    param.randomScale = randomScale.ref();
    const u32 location = pProgram->FindUniformBlockLocation("CellularNoiseParam");
    const agl::UniformBlock* pBlock = agl::AllocFrameUniformBlock(&param, sizeof param);
    pBlock->Bind(&holder.commandBuffer, location, 0);

    DrawSlices(holder, *pProgram);
}

GradientNoiseTexture::GradientNoiseTexture() {
    valueScale.initializeParameter("value_scale", "グラディエントノイズの強さ", "", this);
    valueScale.setValue(2.2f);
    featureIntensity.initializeParameter("feature_intensity", "特徴の強さ", "", this);
    featureIntensity.setValue(1.0f);
    noiseType.initializeParameter("gradient_noise_type", "ノイズ種類", "", this);
    noiseType.setValue(1);
}

NoiseTextureEntry::NoiseTextureEntry() {
    compressed.viewFlags = kTextureCreatedFlags;
    sampler.Construct();
}

void NoiseTextureEntry::CreateCompressed(sead::Heap* pHeap) {
    const ShadowTextureInfo& source = pNoise->texture.depthView.info;
    const u16 width = std::max<u16>(source.width, 1);
    const u16 height = std::max(GetMinHeight(source), source.height);
    const u16 depth = std::max(GetMinDepth(source), source.depth);
    InitTextureInfo(compressed, ShadowTextureDimension::Volume, NoiseTextureFormat::Compressed, width, height, depth,
                    source.mipCount, 0, 0, 1);

    const ShadowTextureInfo& info = compressed.depthView.info;
    u64 size = info.memorySize;
    if (source.mipCount > 1) {
        const u64 alignment = static_cast<u64>(static_cast<s64>(info.memoryAlignment));
        size = (size + alignment - 1) / alignment * alignment;
        size += info.mipMemorySize;
    }

    agl::GPUMemBlockDesc desc;
    desc.size = size;
    desc.pHeap = pHeap;
    desc.alignment = static_cast<u32>(info.memoryAlignment);
    desc.kind = kCompressedMemoryKind;
    desc.pName = "Unknown";
    memory = agl::NewGPUMemBlock(desc);
    CreateTexture(compressed, memory, 0);

    sampler.SetWrap(ShadowSamplerWrap::Repeat);
    sampler.ApplyTextureData(compressed);
}

void NoiseTextureSet::Create(sead::Heap* pHeap) {
    constexpr s32 kCount = 3;
    if (NoiseTextureEntry* pEntries = new (pHeap, 8, std::nothrow) NoiseTextureEntry[kCount]) {
        entries.setBuffer(kCount, pEntries);
    }

    auto* pCaustics = new (pHeap, 8) CausticsNoiseTexture();
    pCaustics->noiseType.setValue(0);
    pCaustics->SetCoordScale({3.0f, 2.0f, 3.0f});
    pCaustics->SetValueScale(2.0f);
    pCaustics->SetPower(4.0f);
    pCaustics->SetFeatureIntensity(-0.5f);
    pCaustics->SetColorShift(0.02f);
    pCaustics->Create(512, 512, 64, pHeap, false);
    entries[Caustics].pNoise = pCaustics;

    auto* pCellular = new (pHeap, 8) CellularNoiseTexture();
    pCellular->SetCoordScale({3.0f, 3.0f, 3.0f});
    pCellular->Create(64, 64, 64, pHeap, false);
    NoiseTextureEntry& cellular = entries.get(Cellular);
    cellular.pNoise = pCellular;
    cellular.CreateCompressed(pHeap);

    auto* pGradient = new (pHeap, 8) GradientNoiseTexture();
    pGradient->noiseType.setValue(2);
    pGradient->SetCoordScale({2.0f, 2.0f, 2.0f});
    pGradient->SetValueScale(4.4f);
    pGradient->SetFeatureIntensity(0.8f);
    pGradient->Create(64, 64, 64, pHeap, false);
    NoiseTextureEntry& gradient = entries.get(Gradient);
    gradient.pNoise = pGradient;
    gradient.CreateCompressed(pHeap);
}

}  // namespace gsys
