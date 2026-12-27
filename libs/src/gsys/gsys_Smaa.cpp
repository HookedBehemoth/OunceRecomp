#include "gsys/gsys_Smaa.h"
#include "nn/util/util_MinMax.h"

#include "agl/agl_LocalTargets.h"
#include "engine/engine_Deviation.h"
#include "agl/agl_RecordSampler.h"
#include "agl/agl_RecordTexture.h"
#include "engine/engine_Calls.h"
#include "engine/engine_System.h"
#include "gsys/gsys_PostStage.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_Device.h"
#include "nn/gfx/gfx_Texture.h"
#include "nn/util/util_Math.h"
#include "ounce/ounce_Picture.h"
#include "ounce/ounce_RenderScale.h"
#include "ounce/ounce_Upscale.h"

namespace gsys {

namespace {

using engine::TexturePlace;

constexpr u32 kBarrierToIndirect = nn::gfx::BarrierBit_OrderPrimitives | nn::gfx::BarrierBit_OrderIndirectData;
constexpr u32 kBarrierShader = nn::gfx::BarrierBit_OrderPrimitives;
constexpr s32 kListPixelsPerWord = 8;
constexpr s32 kEdgeBlock = 4;               // the edge texture has a texel for 4x4 pixels

/// A texture with the id it is registered under
struct Texture {
    const vk::Texture* pNvn = nullptr;
    s32 id = 0;
};

Texture GetTexture(const agl::DynamicTexture& texture) {
    return {agl::GetRenderManager().GetTexture(texture.textureId).pNvnTexture, texture.textureId};
}

/// What the compute passes are given
struct ComputeArguments {
    SmaaRenderer::Size size{};
    SmaaRenderer::Size offset{};
    Texture color;
    Texture edge;
    Texture weights;
    Texture output;
    s32 weightsImage = 0;   // the ids of the views the passes write through
    s32 outputImage = 0;
    nn::gfx::BufferRange list;
    bool isFlagged = false;
};

/// The blending's constants
struct Constants {
    f32 colorTexel[2];
    f32 colorSize[2];
    f32 edgeTexel[2];
    f32 edgeSize[2];
    f32 weightsTexel[2];
    f32 weightsSize[2];
    f32 first[2];             // the area's first and last texel centre
    f32 last[2];
    u32 quantization[3];
    u32 unused4c = 0;
    s32 origin[2];
    s32 lastPixel[2];
    s32 outputOffset[2];
    u32 listWords = 0;
    u32 unused6c[2] = {};
};
static_assert(sizeof(Constants) == 0x74);

void SetSize(f32 (&texel)[2], f32 (&size)[2], const vk::Texture* pNvnTexture) {
    size[0] = static_cast<f32>(pNvnTexture->GetWidth());
    size[1] = static_cast<f32>(pNvnTexture->GetHeight());
    texel[0] = 1.0f / size[0];
    texel[1] = 1.0f / size[1];
}

/// (the output formats the blending quantizes for, or has a program for)
Constants MakeConstants(const ComputeArguments& arguments, nn::gfx::NvnFormat outputFormat) {
    Constants constants{};
    SetSize(constants.colorTexel, constants.colorSize, arguments.color.pNvn);
    SetSize(constants.edgeTexel, constants.edgeSize, arguments.edge.pNvn);
    SetSize(constants.weightsTexel, constants.weightsSize, arguments.weights.pNvn);
    const s32 size[2] = {arguments.size.width, arguments.size.height};
    for (s32 i = 0; i < 2; ++i) {
        constants.first[i] = 0.5f / constants.colorSize[i];
        constants.last[i] = (static_cast<f32>(size[i]) - 0.5f) / constants.colorSize[i];
        constants.lastPixel[i] = size[i] - 1;
    }
    if (outputFormat == nn::gfx::NvnFormat::R11g11b10f) {
        constants.quantization[0] = constants.quantization[1] = 0xffff;
        constants.quantization[2] = 0x1ffff;
    } else if (outputFormat == nn::gfx::NvnFormat::Rgba16f) {
        constants.quantization[0] = constants.quantization[1] = constants.quantization[2] = 0xfff;
    }
    constants.outputOffset[0] = arguments.offset.width;
    constants.outputOffset[1] = arguments.offset.height;
    constants.listWords = static_cast<u32>(arguments.list.size >> 2);
    return constants;
}

void ClearTextures(NvnCommandBufferObject* pCmd, const ComputeArguments& arguments) {
    constexpr f32 kColor[4] = {};
    nn::gfx::CommandBuffer cmd(pCmd);
    nn::gfx::CopyRegion region;
    region.depth = 1;
    region.width = (arguments.size.width + kEdgeBlock - 1) / kEdgeBlock;
    region.height = (arguments.size.height + kEdgeBlock - 1) / kEdgeBlock;
    cmd.ClearTexture(arguments.edge.pNvn, nullptr, &region, kColor, nn::gfx::ClearColorMask_Rgba);
    region.width = arguments.size.width;
    region.height = arguments.size.height;
    cmd.ClearTexture(arguments.weights.pNvn, nullptr, &region, kColor, nn::gfx::ClearColorMask_Rgba);
}

void Dispatch(NvnCommandBufferObject* pCmd, const ComputeArguments& arguments, const SmaaPrograms::GroupSize& group) {
    nn::gfx::CommandBuffer(pCmd).Dispatch((arguments.size.width - 1) / group.x + 1,
                                             (arguments.size.height - 1) / group.y + 1, 1);
}

void Blend(NvnCommandBufferObject* pCmd, const ComputeArguments& arguments, const SmaaPrograms& programs,
           nn::gfx::NvnFormat outputFormat) {
    const nn::gfx::Program* pProgram = &programs.blend;
    const SmaaPrograms::GroupSize* pGroup = &programs.blendGroup;
    if (arguments.isFlagged) {
        const bool isFloat = outputFormat == nn::gfx::NvnFormat::Rgb9e5f || outputFormat == nn::gfx::NvnFormat::R32ui;
        pProgram = isFloat ? &programs.blendFlaggedRgb9e5f : &programs.blendFlagged;
        pGroup = isFloat ? &programs.blendFlaggedRgb9e5fGroup : &programs.blendFlaggedGroup;
    }
    nn::gfx::CommandBuffer(pCmd).BindProgram(pProgram, nn::gfx::ProgramStageBit::Compute);
    Dispatch(pCmd, arguments, *pGroup);
}

void RunCompute(NvnCommandBufferObject* pCmd, const ComputeArguments& arguments, const SmaaNetwork& network) {
    nn::gfx::CommandBuffer cmd(pCmd);
    const SmaaPrograms& programs = network.programs;
    const nn::gfx::DescriptorHandle colorTexture = nn::gfx::GetTextureHandle(arguments.color.id, network.samplers[SmaaNetwork::Sampler_Linear].id);
    const nn::gfx::DescriptorHandle edgeImage = nn::gfx::GetImageHandle(arguments.edge.id);
    const nn::gfx::DescriptorHandle edgeTexture = nn::gfx::GetTextureHandle(arguments.edge.id, network.samplers[SmaaNetwork::Sampler_NearestBorder].id);
    const nn::gfx::DescriptorHandle weightsImage = nn::gfx::GetImageHandle(arguments.weightsImage);
    const nn::gfx::DescriptorHandle weightsTexture = nn::gfx::GetTextureHandle(arguments.weights.id, network.samplers[SmaaNetwork::Sampler_NearestBorder].id);
    const nn::gfx::DescriptorHandle outputImage = nn::gfx::GetImageHandle(arguments.outputImage);

    ClearTextures(pCmd, arguments);
    const nn::gfx::NvnFormat outputFormat = arguments.output.pNvn->GetFormat();
    const Constants constants = MakeConstants(arguments, outputFormat);
    cmd.PushComputeConstants(0, sizeof(constants), &constants);
    const nn::gfx::DescriptorHandle images[] = {edgeImage, weightsImage, outputImage};
    cmd.BindImages(nn::gfx::ProgramStage::Compute, 0, 3, images);
    constexpr s32 kFirstTexture = 3;
    const nn::gfx::DescriptorHandle textures[] = {colorTexture, edgeTexture, weightsTexture, programs.GetLookupTexture(), {}};
    cmd.BindTextures(nn::gfx::ProgramStage::Compute, kFirstTexture, 5, textures);
    constexpr s32 kFirstBlock = 8;
    constexpr s32 kArgumentBlock = 10;
    const nn::gfx::BufferRange blocks[] = {arguments.list, {programs.argumentAddress, programs.argumentSize}};
    cmd.BindStorageBuffers(nn::gfx::ProgramStage::Compute, kFirstBlock, 2, blocks);
    cmd.SetConstantBuffer(kArgumentBlock, nn::gfx::ShaderStage_Compute, nn::gfx::GpuAddress(programs.argumentAddress),
                          programs.argumentSize);

    cmd.BindProgram(&programs.edge, nn::gfx::ProgramStageBit::Compute);
    Dispatch(pCmd, arguments, programs.edgeGroup);
    cmd.Barrier(kBarrierToIndirect);
    cmd.BindProgram(&programs.weights, nn::gfx::ProgramStageBit::Compute);
    constexpr u64 kDispatchOffset = 4;   // (after the count)
    cmd.DispatchIndirect(programs.argumentAddress + kDispatchOffset);
    cmd.Barrier(kBarrierShader);
    Blend(pCmd, arguments, programs, outputFormat);
    constexpr u64 kClearedSize = 8;      // (the count and the first group count)
    cmd.ClearBuffer(programs.argumentAddress, kClearedSize, 0);
}

agl::DynamicTexture& Allocate(agl::DrawHolder& holder, const char* pName, TexturePlace place, agl::TextureFormat format,
                              SmaaRenderer::Size size) {
    agl::DynamicTextureDesc desc;
    desc.pName = pName;
    desc.format = format;
    desc.width = static_cast<u32>(size.width);
    desc.height = static_cast<u32>(size.height);
    desc.flags = agl::DynamicTextureDescFlag::Image;   // (the game leaves it out, though its compute writes them all)
    return agl::record::AllocateTexture(holder, desc, place);
}

void Free(agl::DynamicTexture& texture) {
    void* pTexture = &texture;
    agl::record::FreeTexture(pTexture);
}

/// The size of the largest picture's list: the 3D of the console's largest picture or of the boot's, with the 3D scale above it
u64 GetEdgeListSize() {
    const ounce::PixelSize picture = ounce::GetBootPictureSize();
    const f32 scale = nn::util::Max(ounce::GetBootRenderScale(), 1.0f);
    const auto scaled = [&](u32 size) { return static_cast<u64>(static_cast<f32>(size) * scale) + 1; };   // (UpdateScale rounds)
    return nn::util::Max(u64{3840} * 2160, scaled(picture.width) * scaled(picture.height)) / kListPixelsPerWord * sizeof(u32);
}
/// The edges' list of a picture, from its first pass to its second: the GPU's alone, and every picture's in turn
u64 GetEdgeList(u64 size) {
    static const u64 s_Size = GetEdgeListSize();
    static const u64 s_Address = [] {
        static vk::MemoryPool s_Pool{};
        s_Pool.InitializeGpuOnly(s_Size, {nn::gfx::PoolRole::Heap, "gsys::SmaaRenderer's edge list"});
        return s_Pool.GetGpuAddress();
    }();
    if (size > s_Size) engine::Fatal("an anti-aliased picture larger than the boot's settings make it");
    return s_Address;
}

/// The texture registered again, as 32-bit words
s32 RegisterWords(const vk::Texture* pNvnTexture, SmaaShared& ids) {
    const s32 id = ids.Take();
    vk::TextureView view = {};
    view.SetFormat(nn::gfx::NvnFormat::R32ui);
    nn::gfx::RegisterTexture(id, pNvnTexture, &view);
    return id;
}

}  // namespace

/// What a network's call is given
struct UpscaleArguments {
    u64 unk00 = 0;
    SmaaRenderer::Size size{};         // +0x08
    SmaaRenderer::Size viewSize{};     // +0x10
    SmaaRenderer::Size outputSize{};   // +0x18
    u32 words[2] = {};                 // +0x20: the output's format and the configuration; which is first differs by kind
    const void* pColor = nullptr;      // +0x28
    s32 colorId = 0;
    u32 unk34 = 0;
    const void* pOutput = nullptr;     // +0x38
    s32 outputId = 0;
    u32 unk44 = 0;
    union {
        f32 sharpening = 0.0f;         // +0x48: of the light kind
        u8 isDithered;                 // of the variable kind
    };
    f32 variableSharpening = 0.0f;     // +0x4c
};
static_assert(NN_OFFSETOF(UpscaleArguments, pColor) == 0x28);
static_assert(NN_OFFSETOF(UpscaleArguments, pOutput) == 0x38);
static_assert(NN_OFFSETOF(UpscaleArguments, sharpening) == 0x48);
static_assert(sizeof(UpscaleArguments) == 0x50);

void UpscaleNetwork::RunVariableLight(NvnCommandBufferObject* pCommands, const UpscaleArguments& arguments) {
    if (ounce::GetUpscaler() == ounce::Upscaler::Game) return RunLight(pCommands, arguments);
    const auto word = [](auto value) { return static_cast<u32>(value); };
    ounce::RecordUpscale(pCommands, {
        .colorId = word(arguments.colorId), .width = word(arguments.size.width), .height = word(arguments.size.height),
        .outputId = word(arguments.outputId), .outputWidth = word(arguments.outputSize.width), .outputHeight = word(arguments.outputSize.height),
        .sharpness = arguments.sharpening,
    });
}

namespace {

/// The format of the picture before the network, for an output format
agl::TextureFormat GetInputFormat(agl::TextureFormat output) {
    switch (output) {
        case agl::TextureFormat::R11_G11_B10_Float: return agl::TextureFormat::R9_G9_B9_E5_SharedExp;
        case agl::TextureFormat::R8_G8_B8_A8_Unorm:
        case agl::TextureFormat::R8_G8_B8_A8_UnormSrgb:
        case agl::TextureFormat::R10_G10_B10_A2_Unorm: return agl::TextureFormat::R10_G10_B10_A2_Unorm;
        case agl::TextureFormat::R16_G16_B16_A16_Unorm:
        case agl::TextureFormat::R16_G16_B16_A16_Float: return output;
        default: return agl::TextureFormat::Invalid;
    }
}

/// The network's number for an output format
u32 GetOutputType(agl::TextureFormat output) {
    switch (output) {
        case agl::TextureFormat::R8_G8_B8_A8_UnormSrgb: return 0;
        case agl::TextureFormat::R8_G8_B8_A8_Unorm:
        case agl::TextureFormat::R10_G10_B10_A2_Unorm:
        case agl::TextureFormat::R16_G16_B16_A16_Unorm: return 1;
        case agl::TextureFormat::R11_G11_B10_Float:
        case agl::TextureFormat::R16_G16_B16_A16_Float: return 2;
        default: return 3;
    }
}

constexpr char kTwoStepName[] = "ndsr::two_step_upscale_input";
constexpr char kOutputName[] = "ndsr::smaa_output";
constexpr char kEdgeName[] = "ndsr::smaa_edge";
constexpr char kWeightsName[] = "ndsr::smaa_blendweights";

}  // namespace

s32 SmaaShared::Take() {
    const s32 id = ids[next < static_cast<u32>(Count) ? next : 0u];
    next = static_cast<u32>(static_cast<s32>(next + 1) % Count);
    return id;
}

void SmaaRenderer::Draw(agl::DrawHolder& holder, agl::DynamicTexture& color, Size size, agl::DynamicTexture& output, Size offset,
                        u32 drawFlags) {
    const Size edgeSize = {(size.width + kEdgeBlock - 1) / kEdgeBlock, (size.height + kEdgeBlock - 1) / kEdgeBlock};
    agl::DynamicTexture& edge = Allocate(holder, kEdgeName, TexturePlace::SmaaComputeEdge, agl::TextureFormat::R16_G16_Snorm, edgeSize);
    agl::DynamicTexture& weights = Allocate(holder, kWeightsName, TexturePlace::SmaaComputeWeights, agl::TextureFormat::R8_G8_B8_A8_Unorm, size);

    ComputeArguments arguments;
    arguments.size = size;
    arguments.offset = offset;
    arguments.isFlagged = (drawFlags & DrawFlag_Flagged) != 0;
    arguments.color = GetTexture(color);
    arguments.edge = GetTexture(edge);
    arguments.weights = GetTexture(weights);
    arguments.output = GetTexture(output);
    arguments.weightsImage = RegisterWords(arguments.weights.pNvn, *pTable->pShared);
    arguments.outputImage = output.format == agl::TextureFormat::R9_G9_B9_E5_SharedExp
                                ? RegisterWords(arguments.output.pNvn, *pTable->pShared)
                                : arguments.output.id;

    arguments.list.size = static_cast<u64>(static_cast<s64>(size.width * size.height / kListPixelsPerWord) * 4);
    arguments.list.address = GetEdgeList(arguments.list.size);   // DEVIATION(smaa-edge-list-buffer)

    RunCompute(holder.pCommands, arguments, GetNetwork());
    Free(weights);
    Free(edge);
    if ((drawFlags & DrawFlag_Barrier) != 0) nn::gfx::CommandBuffer(holder.pCommands).Barrier(kBarrierShader);
}

UpscaleNetwork::Kind UpscaleNetwork::GetKind() const {
    constexpr Kind kKinds[KindCount] = {Kind_Fixed, Kind_VariableLight, Kind_Variable};
    constexpr u32 kShift = 4;
    const u32 index = kindBits >> kShift;
    if (index >= KindCount) engine::Fatal("an upscaling network of an unknown kind");   // DEVIATION(engine-classes-known-only)
    return kKinds[index < KindCount ? index : 0u];
}

SmaaSize SmaaNetwork::GetPictureSize(SmaaSize output, f32 ratio) const {
    /// A layer's blocks along a side: the output lines made of each at the layer's own ratio, and how many less a step makes
    struct Blocks {
        u32 size, full, step;

        Blocks(u32 blockSize, const SmaaNetworkLayer::Part::Parameter& parameter)
            : size(blockSize), full(size / parameter.GetInputTerm() * parameter.GetOutputTerm()), step(size / parameter.GetInputTerm() >> 2) {}
        u32 GetPictureLines(u32 lines, u32 steps) const {
            const u32 made = full - steps * step;
            return (size * lines - 1 + made) / made;
        }
    };
    const auto width = static_cast<u32>(output.width), height = static_cast<u32>(output.height);
    const auto blocksOf = [&](u64 layer) {
        const SmaaNetworkLayer::Part::Parameter& parameter = layers[layer].parts[0].parameter;
        return Blocks(parameter.blockHeight, parameter);
    };
    const u32 wanted = nn::util::Min(static_cast<u32>(nn::util::math::nearbyint(static_cast<f32>(static_cast<s32>(height)) / ratio)), height);

    // From the largest ratio on: the first layer that reaches the height before the next one's own ratio does
    u64 layer = layerCount - 1;
    u32 step = 0;
    for (;; --layer) {
        const Blocks blocks = blocksOf(layer);
        const u32 limit = layer != 0 ? blocksOf(layer - 1).GetPictureLines(height, 0) : ~0u;
        u32 lines;
        step = 0;
        while ((lines = blocks.GetPictureLines(height, step)) < limit && lines < wanted) ++step;
        if (lines < limit) break;
    }
    const SmaaNetworkLayer::Part::Parameter& parameter = layers[layer].parts[0].parameter;
    const Blocks columns(parameter.blockWidth, parameter), rows(parameter.blockHeight, parameter);
    return {static_cast<s32>(columns.GetPictureLines(width, step)), static_cast<s32>(rows.GetPictureLines(height, step))};
}

f32 UpscaleRatios::GetNearest(f32 wanted) const {
    const auto get = [&](u32 index) { return ratios[index < MaxCount ? index : 0u]; };
    u32 index = 0;
    while (static_cast<s32>(index) < static_cast<s32>(count) - 1 && wanted >= get(index + 1)) ++index;
    return get(index);
}

void SmaaRenderer::PickNetwork(UpscaleRequest request) {
    UpscaleNetwork::Kind wanted = UpscaleNetwork::Kind_Fixed;
    if (request == UpscaleRequest::Variable) wanted = UpscaleNetwork::Kind_Variable;
    if (request == UpscaleRequest::VariableLight) wanted = UpscaleNetwork::Kind_VariableLight;
    const auto isWanted = [&](u32 index) {
        const auto* pNetwork = reinterpret_cast<const UpscaleNetwork*>(pTable->pNetworks[index]);
        return pNetwork != nullptr && pNetwork->GetKind() == wanted;
    };
    u32 index = 0;
    while (index < NetworkCount && !isWanted(index)) ++index;
    networkIndex = index < NetworkCount ? index : NoNetwork;
}

void SmaaRenderer::SetRatio(f32 ratio) {
    const UpscaleRatios& ratios = pTable->pShared->ratios[networkIndex < NetworkCount ? networkIndex : 0u];
    Entry& entry = GetEntry();
    entry.wantedRatio = ratio;
    // (the game takes the nearest of the nearest, which is itself)
    entry.ratio = ratios.GetNearest(ratio);
}

SmaaRenderer::Size SmaaRenderer::UpdateScale(Size output, u32, f32 scaleX, f32 scaleY) {
    Entry& entry = GetEntry();
    entry.config = -1;
    entry.scale = 1.0f;
    entry.isUpscaled = 1;
    if (scaleX > 1.0f || scaleY > 1.0f) {   // DEVIATION(render-scale-above-output)
        OUNCE_DEVIATION(render-scale-above-output);
        const auto scaled = [](s32 size, f32 scale) { return static_cast<s32>(static_cast<f32>(size) * scale + 0.5f); };
        return {scaled(output.width, scaleX), scaled(output.height, scaleY)};
    }
    return GetNetwork().GetPictureSize(output, 1.0f / (scaleY < scaleX ? scaleY : scaleX));
}

void SmaaRenderer::DrawUpscaled(agl::DrawHolder& holder, agl::DynamicTexture& color, Size size, agl::DynamicTexture& output,
                                Size outputSize, Size viewSize) {
    agl::DynamicTexture& picture = Allocate(holder, kOutputName, TexturePlace::SmaaOutput, GetInputFormat(output.format), size);
    Draw(holder, color, size, picture, {0, 0}, DrawFlag_Flagged);

    const Entry& entry = GetEntry();
    SmaaNetwork* pNetwork = &GetNetwork();
    const u32 type = GetOutputType(output.format);
    const auto config = static_cast<u32>(entry.config);
    UpscaleArguments arguments;
    arguments.size = size;
    arguments.viewSize = viewSize;
    arguments.outputSize = outputSize;
    arguments.pColor = GetTexture(picture).pNvn;
    arguments.colorId = picture.textureId;
    arguments.pOutput = GetTexture(output).pNvn;
    arguments.outputId = output.textureId;
    auto& network = reinterpret_cast<UpscaleNetwork&>(*pNetwork);
    switch (network.GetKind()) {
        case UpscaleNetwork::Kind_VariableLight:
            arguments.words[0] = type;
            arguments.sharpening = entry.sharpening;
            network.RunVariableLight(holder.pCommands, arguments);
            break;
        case UpscaleNetwork::Kind_Variable:
            arguments.words[0] = config;
            arguments.words[1] = type;
            arguments.isDithered = entry.isDithered;
            arguments.variableSharpening = entry.sharpening;
            network.RunVariable(holder.pCommands, arguments);
            break;
        default:
            arguments.words[0] = type;
            arguments.words[1] = config - 1u;
            network.RunFixed(holder.pCommands, arguments);
            break;
    }
    Free(picture);
}

namespace {

SmaaRenderer::Size GetSize(const agl::DynamicTexture& texture) {
    const agl::DynamicTextureShape& shape = texture.shape;
    constexpr u16 k2dArray = 3;
    const u32 least = shape.type == k2dArray ? shape.height : 1u;
    return {static_cast<s32>(nn::util::Max<u32>(shape.width, 1)), static_cast<s32>(nn::util::Max<u32>(shape.height, least))};
}

/// The texture on the output's rectangle, smoothed (f_83518b00)
void Stretch(agl::DrawHolder& holder, agl::DynamicTexture& texture, agl::DynamicTexture& output, SmaaRenderer::Size size,
             SmaaRenderer::Size offset) {
    constexpr u8 kNearestLevel = 1;
    const SmaaRenderer::Size whole = GetSize(output);
    agl::record::LocalColorTarget target;
    target.SetTexture(&output);
    agl::record::LocalBuffer local;
    local.SetSize({static_cast<f32>(whole.width), static_cast<f32>(whole.height)});
    local.buffer.SetRenderTargetColor(0, &target.Get());
    agl::ViewportBounds& bounds = local.viewport.bounds;
    const f32 x = static_cast<f32>(offset.width);
    const f32 y = static_cast<f32>(whole.height) - static_cast<f32>(size.height) - static_cast<f32>(offset.height);
    const f32 right = x + static_cast<f32>(size.width);
    const f32 bottom = y + static_cast<f32>(size.height);
    bounds.x0 = nn::util::Min(x, right);
    bounds.y0 = nn::util::Min(y, bottom);
    bounds.x1 = nn::util::Max(x, right);
    bounds.y1 = nn::util::Max(y, bottom);
    agl::record::BeginTargets(local.buffer, holder, 1);
    agl::record::SetViewport(local.viewport, holder, local.buffer);
    agl::record::Sampler sampler(true);
    sampler.Get().desc.mipFilter = kNearestLevel;
    sampler.Set(&texture);
    DrawFullTexture(holder, sampler.Get(), {});
    agl::record::PopTarget(holder);
}

}  // namespace

void SmaaRenderer::DrawTo(agl::DrawHolder& holder, agl::DynamicTexture& color, Size size, agl::DynamicTexture& output,
                          Size outputSize, Size offset) {
    // (the game's entry says whether the network runs; here the sizes do)
    const bool isUpscaled = size.width != outputSize.width || size.height != outputSize.height;
    if (isUpscaled) {
        DrawUpscaled(holder, color, size, output, outputSize, offset);
    } else {
        Draw(holder, color, size, output, offset, 0);
    }
}

void SmaaRenderer::DrawScaled(agl::DrawHolder& holder, agl::DynamicTexture& color, Size size, agl::DynamicTexture& output,
                              Size outputSize, Size offset) {
    const f32 scale = GetEntry().scale;
    if (scale == 1.0f) {
        DrawTo(holder, color, size, output, outputSize, offset);
        return;
    }
    const Size scaled = {static_cast<s32>(nn::util::math::floor(scale * static_cast<f32>(outputSize.width))),
                         static_cast<s32>(nn::util::math::floor(scale * static_cast<f32>(outputSize.height)))};
    agl::DynamicTexture& picture = Allocate(holder, kTwoStepName, TexturePlace::SmaaTwoStep, output.format, scaled);
    DrawTo(holder, color, size, picture, scaled, {0, 0});
    Stretch(holder, picture, output, outputSize, offset);
    Free(picture);
}

void SmaaLayer::Draw(agl::DrawHolder& holder, const Target& target) {
    const agl::RenderBuffer& buffer = *target.pBuffer;
    const agl::ViewportBounds& bounds = target.pViewport->bounds;
    const f32* pArea = buffer.GetPhysicalArea();
    const f32 areaWidth = pArea[2] - pArea[0];
    const f32 areaHeight = pArea[3] - pArea[1];
    const f32 virtualWidth = buffer.GetVirtualWidth();
    const f32 virtualHeight = buffer.GetVirtualHeight();
    const auto [left, top] = agl::record::CalcTurnedCorner(*target.pViewport, buffer);
    const f32 x = pArea[0] + areaWidth * (left / virtualWidth);
    const f32 y = pArea[1] + areaHeight * (top / virtualHeight);
    const bool isTurned = agl::record::IsTurned(*target.pViewport);
    const f32 sizeX = bounds.x1 - bounds.x0;
    const f32 sizeY = bounds.y1 - bounds.y0;
    const f32 width = areaWidth * (isTurned ? sizeY : sizeX) / virtualWidth;
    const f32 height = areaHeight * (isTurned ? sizeX : sizeY) / virtualHeight;
    auto& output = *static_cast<agl::DynamicTexture*>(const_cast<void*>(static_cast<const void*>(buffer.GetRenderTargetColor(0)->GetTexture())));
    pRenderer->DrawScaled(holder, *target.pColor, GetSize(*target.pColor), output, {static_cast<s32>(width), static_cast<s32>(height)},
                          {static_cast<s32>(x), static_cast<s32>(areaHeight - height - y)});
}

}  // namespace gsys
