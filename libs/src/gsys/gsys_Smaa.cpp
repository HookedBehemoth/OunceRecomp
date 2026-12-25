#include "gsys/gsys_Smaa.h"
#include "nn/util/util_MinMax.h"

#include "agl/agl_LocalTargets.h"
#include "agl/agl_RecordSampler.h"
#include "agl/agl_RecordTexture.h"
#include "engine/engine_Calls.h"
#include "engine/engine_System.h"
#include "gsys/gsys_PostStage.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_Device.h"
#include "nn/gfx/gfx_Texture.h"
#include "nn/util/util_Math.h"

namespace gsys {

namespace {

using engine::TexturePlace;

constexpr u32 kStageCompute = 5;
constexpr u32 kStageBitCompute = 0x20;
constexpr u32 kBarrierToIndirect = nn::gfx::BarrierBit_OrderPrimitives | nn::gfx::BarrierBit_OrderIndirectData;
constexpr u32 kBarrierShader = nn::gfx::BarrierBit_OrderPrimitives;
constexpr u32 kListWidth = 0x800;
constexpr s32 kListPixelsPerWord = 8;
constexpr u64 kListRowSize = 0x2000;
constexpr s32 kEdgeBlock = 4;               // the edge texture has a texel for 4x4 pixels

/// A texture with the id it is registered under
struct Texture {
    const NvnTextureObject* pNvn = nullptr;
    s32 id = 0;
};

Texture GetTexture(const agl::DynamicTexture& texture) {
    return {agl::GetRenderManager().GetTexture(texture.textureId).pNvnTexture, texture.textureId};
}

/// An NVNtextureView
/// The room the passes give a view on their stack
using TextureViewStorage = NvnObjectStorage<NvnTextureViewObject, 0x80>;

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

void SetSize(f32 (&texel)[2], f32 (&size)[2], const NvnTextureObject* pNvnTexture) {
    size[0] = static_cast<f32>(nn::gfx::Texture::GetWidth(pNvnTexture));
    size[1] = static_cast<f32>(nn::gfx::Texture::GetHeight(pNvnTexture));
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
    const NvnProgramObject* pProgram = &programs.blend;
    const SmaaPrograms::GroupSize* pGroup = &programs.blendGroup;
    if (arguments.isFlagged) {
        const bool isFloat = outputFormat == nn::gfx::NvnFormat::Rgb9e5f || outputFormat == nn::gfx::NvnFormat::R32ui;
        pProgram = isFloat ? &programs.blendFlaggedRgb9e5f : &programs.blendFlagged;
        pGroup = isFloat ? &programs.blendFlaggedRgb9e5fGroup : &programs.blendFlaggedGroup;
    }
    nn::gfx::CommandBuffer(pCmd).BindProgram(pProgram, kStageBitCompute);
    Dispatch(pCmd, arguments, *pGroup);
}

void RunCompute(NvnCommandBufferObject* pCmd, const ComputeArguments& arguments, const SmaaNetwork& network) {
    nn::gfx::CommandBuffer cmd(pCmd);
    const SmaaPrograms& programs = network.programs;
    const u64 colorTexture = nn::gfx::GetTextureHandle(nn::gfx::AsDevice(&network.pDevice), arguments.color.id, network.samplers[SmaaNetwork::Sampler_Linear].id);
    const u64 edgeImage = nn::gfx::GetImageHandle(nn::gfx::AsDevice(&network.pDevice), arguments.edge.id);
    const u64 edgeTexture = nn::gfx::GetTextureHandle(nn::gfx::AsDevice(&network.pDevice), arguments.edge.id, network.samplers[SmaaNetwork::Sampler_NearestBorder].id);
    const u64 weightsImage = nn::gfx::GetImageHandle(nn::gfx::AsDevice(&network.pDevice), arguments.weightsImage);
    const u64 weightsTexture = nn::gfx::GetTextureHandle(nn::gfx::AsDevice(&network.pDevice), arguments.weights.id, network.samplers[SmaaNetwork::Sampler_NearestBorder].id);
    const u64 outputImage = nn::gfx::GetImageHandle(nn::gfx::AsDevice(&network.pDevice), arguments.outputImage);

    ClearTextures(pCmd, arguments);
    const nn::gfx::NvnFormat outputFormat = nn::gfx::Texture::GetFormat(arguments.output.pNvn);
    const Constants constants = MakeConstants(arguments, outputFormat);
    cmd.PushComputeConstants(0, sizeof(constants), &constants);
    const u64 images[] = {edgeImage, weightsImage, outputImage};
    cmd.BindImages(kStageCompute, 0, 3, images);
    constexpr s32 kFirstTexture = 3;
    const u64 textures[] = {colorTexture, edgeTexture, weightsTexture, programs.GetLookupTexture(), 0};
    cmd.BindTextures(kStageCompute, kFirstTexture, 5, textures);
    constexpr s32 kFirstBlock = 8;
    constexpr s32 kArgumentBlock = 10;
    const nn::gfx::BufferRange blocks[] = {arguments.list, {programs.argumentAddress, programs.argumentSize}};
    cmd.BindStorageBuffers(kStageCompute, kFirstBlock, 2, blocks);
    cmd.SetConstantBuffer(kArgumentBlock, nn::gfx::ShaderStage_Compute, nn::gfx::GpuAddress(programs.argumentAddress),
                          programs.argumentSize);

    cmd.BindProgram(&programs.edge, kStageBitCompute);
    Dispatch(pCmd, arguments, programs.edgeGroup);
    cmd.Barrier(kBarrierToIndirect);
    cmd.BindProgram(&programs.weights, kStageBitCompute);
    constexpr u64 kDispatchOffset = 4;   // (after the count)
    cmd.DispatchIndirect(programs.argumentAddress + kDispatchOffset);
    cmd.Barrier(kBarrierShader);
    Blend(pCmd, arguments, programs, outputFormat);
    constexpr u64 kClearedSize = 8;      // (the count and the first group count)
    cmd.ClearBuffer(programs.argumentAddress, kClearedSize, 0);
}

agl::DynamicTexture& Allocate(agl::DrawHolder& holder, const char* pName, TexturePlace place, agl::TextureFormat format,
                              SmaaRenderer::Size size, agl::DynamicTextureDescFlag flags = agl::DynamicTextureDescFlag::None) {
    agl::DynamicTextureDesc desc;
    desc.pName = pName;
    desc.format = format;
    desc.width = static_cast<u32>(size.width);
    desc.height = static_cast<u32>(size.height);
    desc.flags = flags;
    return agl::record::AllocateTexture(holder, desc, place);
}

void Free(agl::DynamicTexture& texture) {
    void* pTexture = &texture;
    agl::record::FreeTexture(pTexture);
}

/// The texture registered again, as 32-bit words
s32 RegisterWords(const NvnTextureObject* pNvnTexture, SmaaTextureIds& ids) {
    const s32 id = ids.Take();
    TextureViewStorage view = {};
    nn::gfx::TextureView::SetDefaults(&view.object);
    nn::gfx::TextureView::SetFormat(&view.object, nn::gfx::NvnFormat::R32ui);
    nn::gfx::RegisterTexture(&agl::GetGraphicsDevice().texturePool, id, pNvnTexture, &view.object);
    return id;
}

}  // namespace

/// The arguments of the version with draws, as the game's function takes them
struct SmaaGraphicsArguments {
    u64 unk00 = 0;
    SmaaRenderer::Size size{};
    SmaaRenderer::Size offset{};
    const void* pColor = nullptr;     // +0x18
    s32 colorId = 0;
    u32 unk24 = 0;
    const void* pEdge = nullptr;      // +0x28
    s32 edgeId = 0;
    u32 unk34 = 0;
    const void* pWeights = nullptr;   // +0x38
    s32 weightsId = 0;
    u32 unk44 = 0;
    const void* pStencil = nullptr;   // +0x48
    const void* pOutput = nullptr;    // +0x50
    u8 isFlagged = 0;                 // +0x58
};
static_assert(NN_OFFSETOF(SmaaGraphicsArguments, pColor) == 0x18);
static_assert(NN_OFFSETOF(SmaaGraphicsArguments, pStencil) == 0x48);
static_assert(NN_OFFSETOF(SmaaGraphicsArguments, isFlagged) == 0x58);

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
constexpr char kListName[] = "ndsr::smaa_edge_list";
constexpr char kStencilName[] = "ndsr::smaa_stencil";

}  // namespace

s32 SmaaTextureIds::Take() {
    const s32 id = ids[next < static_cast<u32>(Count) ? next : 0u];
    next = static_cast<u32>(static_cast<s32>(next + 1) % Count);
    return id;
}

void SmaaRenderer::DrawCompute(agl::DrawHolder& holder, agl::DynamicTexture& color, Size size, agl::DynamicTexture& output,
                               Size offset, u32 drawFlags) {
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
    arguments.weightsImage = RegisterWords(arguments.weights.pNvn, *pTable->pTextureIds);
    arguments.outputImage = output.format == agl::TextureFormat::R9_G9_B9_E5_SharedExp
                                ? RegisterWords(arguments.output.pNvn, *pTable->pTextureIds)
                                : arguments.output.id;

    arguments.list.size = static_cast<u64>(static_cast<s64>(size.width * size.height / kListPixelsPerWord) * 4);
    const Size listSize = {static_cast<s32>(kListWidth), static_cast<s32>((arguments.list.size + kListRowSize - 1) / kListRowSize)};
    agl::DynamicTexture& list = Allocate(holder, kListName, TexturePlace::SmaaComputeList, agl::TextureFormat::R8_G8_B8_A8_Unorm, listSize,
                                         agl::DynamicTextureDescFlag::NotVirtual);
    arguments.list.address = nn::gfx::Texture::GetAddress(GetTexture(list).pNvn);

    RunCompute(holder.pCommands, arguments, GetNetwork());
    Free(list);
    Free(weights);
    Free(edge);
    if ((drawFlags & DrawFlag_Barrier) != 0) nn::gfx::CommandBuffer(holder.pCommands).Barrier(kBarrierShader);
}

void SmaaRenderer::DrawGraphics(agl::DrawHolder& holder, agl::DynamicTexture& color, Size size, agl::DynamicTexture& output,
                                Size offset, u32 drawFlags) {
    agl::DynamicTexture& edge = Allocate(holder, kEdgeName, TexturePlace::SmaaEdge, agl::TextureFormat::R8_G8_B8_A8_Unorm, size);
    agl::DynamicTexture& weights = Allocate(holder, kWeightsName, TexturePlace::SmaaWeights, agl::TextureFormat::R8_G8_B8_A8_Unorm, size);
    agl::DynamicTexture& stencil = Allocate(holder, kStencilName, TexturePlace::SmaaStencil, agl::TextureFormat::D24_Unorm_S8_Uint, size,
                                            agl::DynamicTextureDescFlag::ZcullSupportStencil);
    SmaaGraphicsArguments arguments;
    arguments.size = size;
    arguments.offset = offset;
    arguments.pColor = GetTexture(color).pNvn;
    arguments.colorId = color.textureId;
    arguments.pEdge = GetTexture(edge).pNvn;
    arguments.edgeId = edge.textureId;
    arguments.pWeights = GetTexture(weights).pNvn;
    arguments.weightsId = weights.textureId;
    arguments.pStencil = GetTexture(stencil).pNvn;
    arguments.pOutput = GetTexture(output).pNvn;
    arguments.isFlagged = (drawFlags & DrawFlag_Flagged) != 0 ? 1 : 0;
    GetNetwork().DrawGraphics(holder.pCommands, arguments);
    Free(stencil);
    Free(weights);
    Free(edge);
}

void SmaaRenderer::Draw(agl::DrawHolder& holder, agl::DynamicTexture& color, Size size, agl::DynamicTexture& output, Size offset,
                        u32 drawFlags) {
    if (GetNetwork().HasCompute()) {
        DrawCompute(holder, color, size, output, offset, drawFlags);
    } else {
        DrawGraphics(holder, color, size, output, offset, drawFlags);
    }
}

UpscaleNetwork::Kind UpscaleNetwork::GetKind() const {
    constexpr Kind kKinds[KindCount] = {Kind_Fixed, Kind_VariableLight, Kind_Variable};
    constexpr u32 kShift = 4;
    const u32 index = kindBits >> kShift;
    if (index >= KindCount) engine::Fatal("an upscaling network of an unknown kind");   // DEVIATION(engine-classes-known-only)
    return kKinds[index < KindCount ? index : 0u];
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
    // (the game's entry says whether the network runs; here the sizes do: games/oot/patches/ndsr.c)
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
