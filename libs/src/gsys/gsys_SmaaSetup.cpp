#include "gsys/gsys_Smaa.h"

#include <cstring>

#include "engine/engine_System.h"
#include "nn/gfx/gfx_ResourceBackend.h"
#include "nn/gfx/gfx_Device.h"

// the game's two texture callbacks (the image's code: the networks' textures hold their pointers)
extern "C" void f_ndsr_texture_register_cb(struct GuestContext*);
extern "C" void f_ndsr_texture_release_cb(struct GuestContext*);

namespace gsys {

namespace {

constexpr nn::gfx::NvnMemoryPoolFlags kPoolFlags = nn::gfx::NvnMemoryPoolFlags::CpuCached |
                                                   nn::gfx::NvnMemoryPoolFlags::GpuCached |
                                                   nn::gfx::NvnMemoryPoolFlags::ShaderCode;
constexpr usize kBuilderSize = 0x80;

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

/// A program of one shader, as the library makes each (its builder zeroed first)
void InitializeProgram(NvnProgramObject* pProgram, NvnDeviceObject* pNvnDevice, const void* pControl, u64 code) {
    nn::gfx::ResourceBackend& gfx = nn::gfx::GetResourceBackend();
    NvnProgramBuilderObject builder = {};
    const NvnShaderData shader = {code, pControl};
    gfx.ProgramBuilderSetDefaults(&builder);
    gfx.ProgramBuilderSetDevice(&builder, pNvnDevice);
    gfx.ProgramBuilderSetShaders(&builder, 1, &shader);
    gfx.ProgramInitializeFromBuilder(pProgram, &builder);
}

/// The network's layers: the three parts of each (ndsr_layers_init, ndsr_networks_init)
void InitializeLayers(SmaaNetwork& network, NvnDeviceObject* pNvnDevice, const SmaaNetworkLayer::PartSource* pSources, u64 partCount) {
    network.layerCount = partCount / SmaaNetworkLayer::PartCount;
    for (u64 i = 0; i < network.layerCount; i++) {
        for (u32 j = 0; j < SmaaNetworkLayer::PartCount; j++) {
            const SmaaNetworkLayer::PartSource& source = pSources[i * SmaaNetworkLayer::PartCount + j];
            SmaaNetworkLayer::Part& part = network.layers[i].parts[j];
            InitializeProgram(&part.program, pNvnDevice, source.pControl, source.code);
            part.weights = source.weights;
            part.weightSize = static_cast<u32>(source.weightSize);
            part.parameter = *source.pParameter;
        }
    }
}

}  // namespace

void SmaaTextureSet::Initialize(s32 index, const SmaaTextureSource& source) {
    nn::gfx::ResourceBackend& gfx = nn::gfx::GetResourceBackend();
    const SmaaTextureDesc& desc = *source.pDesc;
    NvnDeviceObject* const pNvnDevice = const_cast<NvnDeviceObject*>(source.pDevice);
    NvnTextureBuilderObject builder;
    gfx.TextureBuilderSetDefaults(&builder);
    gfx.TextureBuilderSetDevice(&builder, pNvnDevice);
    gfx.TextureBuilderSetFormat(&builder, desc.format);
    gfx.TextureBuilderSetSize2D(&builder, static_cast<s32>(desc.width), static_cast<s32>(desc.height));
    gfx.TextureBuilderSetFlags(&builder, source.flags);
    gfx.TextureBuilderSetTarget(&builder, nn::util::ToUnderlying(nn::gfx::NvnTextureTarget::Target2d));
    gfx.TextureBuilderSetSwizzle(&builder, nn::util::ToUnderlying(desc.swizzle[0]), nn::util::ToUnderlying(desc.swizzle[1]),
                                 nn::util::ToUnderlying(desc.swizzle[2]), nn::util::ToUnderlying(desc.swizzle[3]));
    gfx.TextureBuilderSetLevels(&builder, 1);
    // the formats with stencil are read as stencil
    constexpr u64 kStencilFormats = (1ull << nn::util::ToUnderlying(nn::gfx::NvnFormat::Stencil8)) |
                                    (1ull << nn::util::ToUnderlying(nn::gfx::NvnFormat::Depth24Stencil8)) |
                                    (1ull << nn::util::ToUnderlying(nn::gfx::NvnFormat::Depth32fStencil8));
    const u32 format = nn::util::ToUnderlying(desc.format);
    if (format <= nn::util::ToUnderlying(nn::gfx::NvnFormat::Depth32fStencil8) && ((1ull << format) & kStencilFormats) != 0) {
        gfx.TextureBuilderSetDepthStencilMode(&builder, nn::util::ToUnderlying(nn::gfx::NvnTextureDepthStencilMode::Stencil));
    }
    gfx.TextureBuilderGetStorageSize(&builder);
    gfx.TextureBuilderGetStorageAlignment(&builder);
    gfx.TextureBuilderSetStorage(&builder, desc.pPool, static_cast<s64>(desc.offset));
    Texture& texture = textures[index];
    if (!gfx.TextureInitialize(&texture.object, &builder)) engine::Fatal("the game aborted: an NDSR network's texture was not made");
    // (the register callback: the user's +0x10)
    texture.id = static_cast<SmaaDescriptors*>(callbacks.pUser)->RegisterTexture(&texture.object, nullptr);
    const NvnDeviceObject* pDevice = source.pDevice;
    texture.handle = gfx.GetTextureHandle(nn::gfx::AsDevice(&pDevice), texture.id, source.samplerId);
}

void SmaaPrograms::Initialize(NvnDeviceObject* pNvnDevice, const SmaaTextureCallbacks& textureCallbacks, const Source& source) {
    NvnProgramObject* const pPrograms[] = {&edge, &weights, &blend, &blendFlagged, &blendFlaggedRgb9e5f};
    for (u32 i = 0; i < 5; i++) InitializeProgram(pPrograms[i], pNvnDevice, source.shaders[i].pControl, source.shaders[i].code);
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
    constexpr s32 kGraphicsSections = 24;
    constexpr s32 kLayerSections = 12;      // three parts of four: the parameter, the weights, the control, the code
    nn::gfx::ResourceBackend& gfx = nn::gfx::GetResourceBackend();
    // the pool (0x64, 0.5 MB): the programs and the weights the CPU writes here; the network program binds the weights as
    // a written storage buffer, so the pool is shared, not watched
    engine::BeginPoolRole(engine::PoolRole::Shared, "ndsr_network_setup");
    std::memset(pMemory, 0, NN_OFFSETOF(SmaaNetwork, pool));
    auto& network = *static_cast<SmaaNetwork*>(pMemory);
    network.kind = 7;
    network.programs.textures.textures[0].id = -1;
    network.programs.textures.textures[1].id = -1;
    // (the other kinds' two textures, at the same place in theirs)
    constexpr usize kGraphicsTextureIds[] = {0x3a8, 0x438};
    for (const usize offset : kGraphicsTextureIds) {
        const s32 none = -1;
        std::memcpy(network.graphicsPrograms + offset - NN_OFFSETOF(SmaaNetwork, graphicsPrograms), &none, sizeof none);
    }
    for (Sampler& sampler : network.samplers) sampler.id = -1;
    std::memset(&network.pool, 0, 0x118);

    // the pool of the pack's memory
    NvnObjectStorage<NvnMemoryPoolBuilderObject, kBuilderSize> builder = {};
    gfx.MemoryPoolBuilderSetDefaults(&builder.object);
    gfx.MemoryPoolBuilderSetDevice(&builder.object, source.pNvnDevice);
    gfx.MemoryPoolBuilderSetFlags(&builder.object, kPoolFlags);
    gfx.MemoryPoolBuilderSetStorage(&builder.object, source.pMemory, source.size);
    if (!gfx.MemoryPoolInitialize(&network.pool, &builder.object)) engine::Fatal("the game aborted: an NDSR network's pool was not made");
    const auto& header = *static_cast<const PackHeader*>(gfx.MemoryPoolMap(&network.pool));
    const u8 kind = header.kind;

    // the samplers: linear, nearest, then the same with the border
    for (u32 i = 0; i < SamplerCount; i++) {
        NvnObjectStorage<NvnSamplerBuilderObject, kBuilderSize> samplerStorage = {};
        NvnSamplerBuilderObject* const samplerBuilder = &samplerStorage.object;
        gfx.SamplerBuilderSetDefaults(samplerBuilder);
        gfx.SamplerBuilderSetDevice(samplerBuilder, source.pNvnDevice);
        const u32 filter = (i == 0 || i == 2) ? 1 : 0;
        gfx.SamplerBuilderSetMinMagFilter(samplerBuilder, filter, filter);
        if (i < 2) {
            gfx.SamplerBuilderSetWrapMode(samplerBuilder, 7, 7, 7);
        } else {
            gfx.SamplerBuilderSetWrapMode(samplerBuilder, 5, 5, 5);
            const f32 border[4] = {};
            gfx.SamplerBuilderSetBorderColor(samplerBuilder, border);
        }
        Sampler& sampler = network.samplers[i];
        if (!gfx.SamplerInitialize(&sampler.object, samplerBuilder)) engine::Fatal("the game aborted: an NDSR network's sampler was not made");
        sampler.id = source.pDescriptors->RegisterSampler(&sampler.object);
    }

    SmaaTextureCallbacks callbacks;
    callbacks.registerTexture = reinterpret_cast<u64>(&f_ndsr_texture_register_cb);
    callbacks.releaseTexture = reinterpret_cast<u64>(&f_ndsr_texture_release_cb);
    callbacks.pUser = source.pDescriptors;
    const auto address = [&](s32 section) { return gfx.MemoryPoolGetBufferAddress(&network.pool) + header.GetSection(section).offset; };
    const auto shader = [&](s32 control, s32 code) {
        SmaaPrograms::Source::Shader result;
        result.pControl = header.At(control);
        result.code = address(code);
        return result;
    };
    s32 next = 0;
    if (static_cast<u32>(kind - Kind_FirstCompute) < ComputeKinds) {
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
        next = kComputeSections;
    } else {
        // the other kinds: ten programs and two textures, made by the game
        struct GraphicsSource {
            SmaaPrograms::Source::Shader shaders[10];   // +0x00: sections 4 .. 23
            SmaaTextureDesc textures[2];                // +0xa0: sections 0, 1 and 2, 3
            s32 samplerId;                              // +0x110
            u32 reserved114;
        } graphics;
        static_assert(NN_OFFSETOF(GraphicsSource, textures) == 0xa0);
        static_assert(NN_OFFSETOF(GraphicsSource, samplerId) == 0x110);
        std::memset(reinterpret_cast<u8*>(&graphics) + 0xd0, 0, sizeof graphics - 0xd0);
        for (s32 t = 0; t < 2; t++) {
            SmaaTextureDesc& desc = graphics.textures[t];
            desc.offset = header.GetSection(2 * t + 1).offset;
            desc.size = header.GetSection(2 * t + 1).GetSize();
            ReadTextureDesc(&desc, header.At(2 * t));
            desc.pPool = &network.pool;
        }
        for (s32 i = 0; i < 10; i++) graphics.shaders[i] = shader(4 + 2 * i, 5 + 2 * i);
        graphics.samplerId = network.samplers[Sampler_Linear].id;
        InitializeGraphics(network.graphicsPrograms, source.pNvnDevice, callbacks, &graphics);
        next = kGraphicsSections;
    }

    // the layers: what sections are left, twelve each
    const s32 left = header.sectionCount - next;
    const s32 layerCount = left / kLayerSections;
    SmaaNetworkLayer::PartSource parts[LayerCount * SmaaNetworkLayer::PartCount] = {};
    if (left >= kLayerSections) {
        for (s32 i = 0; i < layerCount; i++) {
            for (u32 j = 0; j < SmaaNetworkLayer::PartCount; j++) {
                const s32 at = next + 4 * static_cast<s32>(j);
                SmaaNetworkLayer::PartSource& part = parts[i * SmaaNetworkLayer::PartCount + j];
                part.pParameter = reinterpret_cast<const u32*>(header.At(at));
                part.weights = address(at + 1);
                part.weightSize = header.GetSection(at + 1).GetSize();
                part.pControl = header.At(at + 2);
                part.code = address(at + 3);
            }
            next += kLayerSections;
        }
    }
    InitializeLayers(network, source.pNvnDevice, parts, static_cast<u64>(layerCount) * SmaaNetworkLayer::PartCount);
    gfx.MemoryPoolFlushMappedRange(&network.pool, 0, gfx.MemoryPoolGetSize(&network.pool));
    network.kind = kind;
    network.pDescriptors = source.pDescriptors;
    network.pDevice = source.pNvnDevice;
    engine::EndPoolRole();
    return &network;
}

}  // namespace gsys
