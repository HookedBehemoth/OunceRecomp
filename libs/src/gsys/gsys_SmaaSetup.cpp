#include "gsys/gsys_Smaa.h"

#include <cstring>

#include "agl/agl_TextureRegistry.h"
#include "engine/engine_Calls.h"
#include "engine/engine_Deviation.h"
#include "engine/engine_Resource.h"
#include "engine/engine_System.h"
#include "nn/gfx/gfx_Device.h"
#include "sead/sead_Heap.h"
#include "sead/sead_SafeString.h"

// the game's two texture callbacks (the image's code: the networks' textures hold their pointers)
extern "C" void f_ndsr_texture_register_cb(struct GuestContext*);
extern "C" void f_ndsr_texture_release_cb(struct GuestContext*);

namespace gsys {

namespace {

constexpr nn::gfx::NvnMemoryPoolFlags kPoolFlags = nn::gfx::NvnMemoryPoolFlags::CpuCached |
                                                   nn::gfx::NvnMemoryPoolFlags::GpuCached |
                                                   nn::gfx::NvnMemoryPoolFlags::ShaderCode;

/// The pack's header: its sections, each where it is (from the pack's start) and its size (from bit 4 on)
struct PackHeader {
    struct Section {
        u32 offset;
        u32 sizeBits;
        u64 GetSize() const { return sizeBits >> 4; }
    };

    u8 reserved00[0xc];
    s32 sectionCount;   // +0x0c
    u8 reserved10[3];
    u8 kind;            // +0x13
    Section sections[1];   // +0x14 (sectionCount of them)

    const Section& GetSection(s32 index) const { return (&sections[0])[index]; }
    const u8* At(s32 index) const { return reinterpret_cast<const u8*>(this) + GetSection(index).offset; }
};

/// A texture description's bytes in the pack: width, height (u16), the four swizzles (u8), the format (u32)
void ReadTextureDesc(SmaaTextureDesc* pDesc, const u8* pBytes) {
    u16 width = 0;
    u16 height = 0;
    u32 format = 0;
    std::memcpy(&width, pBytes + 0, sizeof width);
    std::memcpy(&height, pBytes + 2, sizeof height);
    std::memcpy(&format, pBytes + 8, sizeof format);
    pDesc->width = width;
    pDesc->height = height;
    pDesc->format = static_cast<nn::gfx::NvnFormat>(format);
    for (u32 i = 0; i < 4; i++) pDesc->swizzle[i] = static_cast<nn::gfx::NvnTextureSwizzle>(pBytes[4 + i]);
}

/// A program of one shader
void InitializeProgram(nn::gfx::Program* pProgram, const void* pControl, u64 code) {
    const nn::gfx::ShaderStageCode shader = {code, pControl};
    pProgram->Create(1, &shader);
}

/// The network's layers: the three parts of each (ndsr_layers_init, ndsr_networks_init)
void InitializeLayers(SmaaNetwork& network, NvnDeviceObject* pNvnDevice, const SmaaNetworkLayer::PartSource* pSources, u64 partCount) {
    network.layerCount = partCount / SmaaNetworkLayer::PartCount;
    for (u64 i = 0; i < network.layerCount; i++) {
        for (u32 j = 0; j < SmaaNetworkLayer::PartCount; j++) {
            const SmaaNetworkLayer::PartSource& source = pSources[i * SmaaNetworkLayer::PartCount + j];
            SmaaNetworkLayer::Part& part = network.layers[i].parts[j];
            InitializeProgram(&part.program, source.pControl, source.code);
            part.weights = source.weights;
            part.weightSize = static_cast<u32>(source.weightSize);
            part.parameter = *source.pParameter;
        }
    }
}

}  // namespace

void SmaaTextureSet::Initialize(s32 index, const SmaaTextureSource& source) {
    const SmaaTextureDesc& desc = *source.pDesc;
    nn::gfx::TextureDesc description;
    description.format = desc.format;
    description.width = desc.width;
    description.height = desc.height;
    description.flags = source.flags;
    for (s32 i = 0; i < 4; ++i) description.swizzle[i] = desc.swizzle[i];
    // the formats with stencil are read as stencil
    constexpr u64 kStencilFormats = (1ull << nn::util::ToUnderlying(nn::gfx::NvnFormat::Stencil8)) |
                                    (1ull << nn::util::ToUnderlying(nn::gfx::NvnFormat::Depth24Stencil8)) |
                                    (1ull << nn::util::ToUnderlying(nn::gfx::NvnFormat::Depth32fStencil8));
    const u32 format = nn::util::ToUnderlying(desc.format);
    if (format <= nn::util::ToUnderlying(nn::gfx::NvnFormat::Depth32fStencil8) && ((1ull << format) & kStencilFormats) != 0) {
        description.depthStencilMode = nn::gfx::NvnTextureDepthStencilMode::Stencil;
    }
    Texture& texture = textures[index];
    texture.object.Initialize(description, desc.pPool, static_cast<s64>(desc.offset), "gsys::SmaaTextureSet::Initialize");
    // (the register callback: the user's +0x10)
    texture.id = static_cast<SmaaDescriptors*>(callbacks.pUser)->RegisterTexture(&texture.object, nullptr);
    texture.handle = nn::gfx::GetTextureHandle(texture.id, source.samplerId);
}

void SmaaPrograms::Initialize(NvnDeviceObject* pNvnDevice, const SmaaTextureCallbacks& textureCallbacks, const Source& source) {
    nn::gfx::Program* const pPrograms[] = {&edge, &weights, &blend, &blendFlagged, &blendFlaggedRgb9e5f};
    for (u32 i = 0; i < 5; i++) InitializeProgram(pPrograms[i], source.shaders[i].pControl, source.shaders[i].code);
    edgeGroup = source.groups[0];
    blendGroup = source.groups[1];
    blendFlaggedGroup = source.groups[2];
    blendFlaggedRgb9e5fGroup = source.groups[3];
    textures.callbacks = textureCallbacks;
    SmaaTextureSource texture;
    texture.pDesc = &source.lookupTexture;
    texture.samplerId = source.samplerId;
    texture.flags = nn::gfx::NvnTextureFlags::None;
    texture.pDevice = pNvnDevice;
    textures.Initialize(0, texture);
    textures.count = 1;
    argumentAddress = source.argumentAddress;
    argumentSize = source.argumentSize;
}

SmaaNetwork* SmaaNetwork::Setup(void* pMemory, u64 unused, const SmaaNetworkSource& source) {
    constexpr s32 kComputeSections = 18;    // the texture, the five programs, the four group sizes, the argument buffer
    constexpr s32 kLayerSections = 12;      // three parts of four: the parameter, the weights, the control, the code
    std::memset(pMemory, 0, NN_OFFSETOF(SmaaNetwork, pool));
    auto& network = *static_cast<SmaaNetwork*>(pMemory);
    network.kind = 7;
    network.programs.textures.textures[0].id = -1;
    network.programs.textures.textures[1].id = -1;
    for (Sampler& sampler : network.samplers) sampler.id = -1;
    std::memset(&network.pool, 0, 0x118);

    // the pool of the pack's memory (0x64, 0.5 MB): the programs and the weights the CPU writes here; the network program
    // binds the weights as a written storage buffer, so the pool is shared
    network.pool.Initialize(static_cast<u8*>(source.pMemory), source.size, kPoolFlags, {nn::gfx::PoolRole::Shared, "gsys::SmaaNetwork::Setup"});
    const auto& header = *reinterpret_cast<const PackHeader*>(network.pool.GetCpuAddress());
    const u8 kind = header.kind;

    // the samplers: linear, nearest, then the same with the border
    for (u32 i = 0; i < SamplerCount; i++) {
        const bool isLinear = i == 0 || i == 2;
        const nn::gfx::WrapMode wrap = i < 2 ? nn::gfx::WrapMode::ClampToEdge : nn::gfx::WrapMode::ClampToBorder;
        Sampler& sampler = network.samplers[i];
        sampler.storage.state = nn::gfx::SamplerState{
            .minFilter = isLinear ? nn::gfx::MinFilter::Linear : nn::gfx::MinFilter::Nearest,
            .magFilter = isLinear ? nn::gfx::MagFilter::Linear : nn::gfx::MagFilter::Nearest,
            .wrap = {wrap, wrap, wrap},
        };
        sampler.id = source.pDescriptors->RegisterSampler(&sampler.storage.state);
    }

    SmaaTextureCallbacks callbacks;
    callbacks.registerTexture = reinterpret_cast<u64>(&f_ndsr_texture_register_cb);
    callbacks.releaseTexture = reinterpret_cast<u64>(&f_ndsr_texture_release_cb);
    callbacks.pUser = source.pDescriptors;
    const auto address = [&](s32 section) { return network.pool.GetGpuAddress() + header.GetSection(section).offset; };
    const auto shader = [&](s32 control, s32 code) {
        SmaaPrograms::Source::Shader result;
        result.pControl = header.At(control);
        result.code = address(code);
        return result;
    };
    // (the kind whose passes are draws: agl_ndsr.pck, which the game does not load)
    if (static_cast<u32>(kind - Kind_FirstCompute) >= ComputeKinds) engine::Fatal("an NDSR network whose passes are draws");   // DEVIATION(no-smaa-graphics)
    SmaaPrograms::Source programs;
    std::memset(reinterpret_cast<u8*>(&programs) + NN_OFFSETOF(SmaaPrograms::Source, groups), 0,
                NN_OFFSETOF(SmaaPrograms::Source, samplerId) - NN_OFFSETOF(SmaaPrograms::Source, groups));
    programs.lookupTexture.offset = header.GetSection(1).offset;
    programs.lookupTexture.size = header.GetSection(1).GetSize();
    ReadTextureDesc(&programs.lookupTexture, header.At(0));
    programs.lookupTexture.pPool = &network.pool;
    // the programs at sections 2, 5, 8, 11, 14 (control) and the next (code); the group sizes after the first four
    constexpr s32 kShaderSections[5] = {2, 5, 8, 11, 14};
    constexpr s32 kGroupSections[5] = {4, 0, 10, 13, 16};   // (after programs 0, 2, 3, 4)
    for (u32 i = 0; i < 5; i++) {
        const s32 at = kShaderSections[i];
        programs.shaders[i] = shader(at, at + 1);
        if (i == 1) continue;
        const PackHeader::Section& group = header.GetSection(kGroupSections[i]);
        std::memcpy(reinterpret_cast<u8*>(&programs.groups[i == 0 ? 0 : i - 1]), header.At(kGroupSections[i]), group.GetSize());
    }
    programs.argumentAddress = address(17);
    programs.argumentSize = header.GetSection(17).GetSize();
    programs.samplerId = network.samplers[Sampler_Linear].id;
    network.programs.Initialize(source.pNvnDevice, callbacks, programs);
    s32 next = kComputeSections;

    // the layers: what sections are left, twelve each
    const s32 left = header.sectionCount - next;
    const s32 layerCount = left / kLayerSections;
    SmaaNetworkLayer::PartSource parts[LayerCount * SmaaNetworkLayer::PartCount] = {};
    if (left >= kLayerSections) {
        for (s32 i = 0; i < layerCount; i++) {
            for (u32 j = 0; j < SmaaNetworkLayer::PartCount; j++) {
                const s32 at = next + 4 * static_cast<s32>(j);
                SmaaNetworkLayer::PartSource& part = parts[i * SmaaNetworkLayer::PartCount + j];
                part.pParameter = reinterpret_cast<const SmaaNetworkLayer::Part::Parameter*>(header.At(at));
                part.weights = address(at + 1);
                part.weightSize = header.GetSection(at + 1).GetSize();
                part.pControl = header.At(at + 2);
                part.code = address(at + 3);
            }
            next += kLayerSections;
        }
    }
    InitializeLayers(network, source.pNvnDevice, parts, static_cast<u64>(layerCount) * SmaaNetworkLayer::PartCount);
    network.kind = kind;
    network.pDescriptors = source.pDescriptors;
    network.pDevice = source.pNvnDevice;
    return &network;
}

void SmaaRenderer::Table::Load(const Source& source) {
    constexpr char kTextureName[] = "ndsr_tmp";
    constexpr s32 kAlignment = 8;
    struct FileInfo {
        u32 offset;   // in the archive's data
        u32 size;
    };
    pShared = static_cast<SmaaShared*>(engine::heap_alloc(sizeof(SmaaShared), source.pHeap, kAlignment));
    for (UpscaleRatios& ratios : pShared->ratios) ratios = {};
    pShared->pHeap = source.pHeap;
    pShared->descriptors.pVtable = engine::pSmaaDescriptorsVirtuals;
    for (s32& id : pShared->ids) id = -1;
    pShared->next = 0;

    // DEVIATION(upscale-networks-left-out)
    OUNCE_DEVIATION(upscale-networks-left-out);
    FileInfo file{};
    void* const pPack = source.pArchive->FindFile(sead::SafeString("agl_ndsr_vr_light.pck"), &file);
    SmaaNetworkSource networkSource;
    networkSource.pNvnDevice = agl::GetGraphicsDevice().pNvnDevice;
    networkSource.pDescriptors = &pShared->descriptors;
    networkSource.pMemory = pPack;
    networkSource.size = file.size;
    pNetworks[0] = SmaaNetwork::Setup(source.pHeap->TryAlloc(sizeof(SmaaNetwork), kAlignment), sizeof(SmaaNetwork), networkSource);
    const SmaaNetwork& network = *pNetworks[0];

    UpscaleRatios& ratios = pShared->ratios[0];
    ratios.count = static_cast<u32>(network.layerCount);
    for (u32 i = 0; i < ratios.count; ++i) {
        const SmaaNetworkLayer::Part::Parameter& parameter = network.layers[i].parts[0].parameter;
        ratios.ratios[i] = static_cast<f32>(parameter.GetOutputTerm()) / static_cast<f32>(parameter.GetInputTerm());
    }

    for (s32& id : pShared->ids) id = agl::ReserveTexture(agl::GetRenderManager(), kTextureName);
}

}  // namespace gsys
