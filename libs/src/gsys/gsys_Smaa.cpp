#include "gsys/gsys_Smaa.h"

#include <algorithm>
#include <cmath>

#include "agl/agl_LocalTargets.h"
#include "agl/agl_RecordSampler.h"
#include "agl/agl_RecordTexture.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_PostStage.h"
#include "nvn/nvn_Procs.h"

namespace gsys {

namespace {

using engine::TexturePlace;

constexpr u32 kStageCompute = 5;
constexpr u32 kStageBitCompute = 0x20;
constexpr u32 kBarrierToIndirect = 9;
constexpr u32 kBarrierShader = 1;
constexpr u32 kNvnFormatR32ui = 0xb;
constexpr u8 kFormatRgb9e5f = 0x1b;         // agl's: cannot be written as it is
constexpr u32 kFormatEdge = 0x16;           // agl's
constexpr u32 kFormatWeights = 0x1e;
constexpr u32 kFormatStencil = 0x5d;
constexpr u32 kDescBuffer = 0x10;           // DynamicTextureDesc::unk30: memory for a buffer
constexpr u32 kDescStencil = 8;
constexpr u32 kListWidth = 0x800;
constexpr s32 kListPixelsPerWord = 8;
constexpr u64 kListRowSize = 0x2000;
constexpr s32 kEdgeBlock = 4;               // the edge texture has a texel for 4x4 pixels

// The output's NVN formats the blending quantizes for, or has a program for
constexpr u32 kNvnFormatR11g11b10f = 0x3f;
constexpr u32 kNvnFormatRgba16f = 0x29;
constexpr u32 kNvnFormatRgb9e5f = 0x40;

const nvn::Procs& Nvn() { return nvn::GetProcs(); }

/// A texture with the id it is registered under
struct Texture {
    const void* pNvn = nullptr;
    s32 id = 0;
};

Texture GetTexture(const agl::DynamicTexture& texture) {
    return {agl::GetRenderManager().GetTexture(texture.textureId).pNvnTexture, texture.textureId};
}

/// An NVNcopyRegion
struct Region {
    s32 x = 0;
    s32 y = 0;
    s32 z = 0;
    s32 width = 0;
    s32 height = 0;
    s32 depth = 1;
};

struct BufferRange {
    u64 address = 0;
    u64 size = 0;
};

/// An NVNtextureView
struct TextureView {
    u8 storage[0x80] = {};
};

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
    BufferRange list;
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

void SetSize(f32 (&texel)[2], f32 (&size)[2], const void* pNvnTexture) {
    size[0] = static_cast<f32>(Nvn().TextureGetWidth(pNvnTexture));
    size[1] = static_cast<f32>(Nvn().TextureGetHeight(pNvnTexture));
    texel[0] = 1.0f / size[0];
    texel[1] = 1.0f / size[1];
}

Constants MakeConstants(const ComputeArguments& arguments, u32 outputFormat) {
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
    if (outputFormat == kNvnFormatR11g11b10f) {
        constants.quantization[0] = constants.quantization[1] = 0xffff;
        constants.quantization[2] = 0x1ffff;
    } else if (outputFormat == kNvnFormatRgba16f) {
        constants.quantization[0] = constants.quantization[1] = constants.quantization[2] = 0xfff;
    }
    constants.outputOffset[0] = arguments.offset.width;
    constants.outputOffset[1] = arguments.offset.height;
    constants.listWords = static_cast<u32>(arguments.list.size >> 2);
    return constants;
}

void ClearTextures(void* pCmd, const ComputeArguments& arguments) {
    constexpr f32 kColor[4] = {};
    constexpr u32 kAllChannels = 0xf;
    Region region;
    region.width = (arguments.size.width + kEdgeBlock - 1) / kEdgeBlock;
    region.height = (arguments.size.height + kEdgeBlock - 1) / kEdgeBlock;
    Nvn().CommandBufferClearTexture(pCmd, arguments.edge.pNvn, nullptr, &region, kColor, kAllChannels);
    region.width = arguments.size.width;
    region.height = arguments.size.height;
    Nvn().CommandBufferClearTexture(pCmd, arguments.weights.pNvn, nullptr, &region, kColor, kAllChannels);
}

void Dispatch(void* pCmd, const ComputeArguments& arguments, const SmaaPrograms::GroupSize& group) {
    Nvn().CommandBufferDispatchCompute(pCmd, (arguments.size.width - 1) / group.x + 1, (arguments.size.height - 1) / group.y + 1, 1);
}

void Blend(void* pCmd, const ComputeArguments& arguments, const SmaaPrograms& programs, u32 outputFormat) {
    const u8* pProgram = programs.blend;
    const SmaaPrograms::GroupSize* pGroup = &programs.blendGroup;
    if (arguments.isFlagged) {
        const bool isFloat = outputFormat == kNvnFormatRgb9e5f || outputFormat == kNvnFormatR32ui;
        pProgram = isFloat ? programs.blendFlaggedRgb9e5f : programs.blendFlagged;
        pGroup = isFloat ? &programs.blendFlaggedRgb9e5fGroup : &programs.blendFlaggedGroup;
    }
    Nvn().CommandBufferBindProgram(pCmd, pProgram, kStageBitCompute);
    Dispatch(pCmd, arguments, *pGroup);
}

void RunCompute(void* pCmd, const ComputeArguments& arguments, const SmaaNetwork& network) {
    const nvn::Procs& nvn = Nvn();
    const SmaaPrograms& programs = network.programs;
    const u64 colorTexture = nvn.DeviceGetTextureHandle(network.pDevice, arguments.color.id, network.colorSampler);
    const u64 edgeImage = nvn.DeviceGetImageHandle(network.pDevice, arguments.edge.id);
    const u64 edgeTexture = nvn.DeviceGetTextureHandle(network.pDevice, arguments.edge.id, network.linearSampler);
    const u64 weightsImage = nvn.DeviceGetImageHandle(network.pDevice, arguments.weightsImage);
    const u64 weightsTexture = nvn.DeviceGetTextureHandle(network.pDevice, arguments.weights.id, network.linearSampler);
    const u64 outputImage = nvn.DeviceGetImageHandle(network.pDevice, arguments.outputImage);

    ClearTextures(pCmd, arguments);
    const u32 outputFormat = nvn.TextureGetFormat(arguments.output.pNvn);
    const Constants constants = MakeConstants(arguments, outputFormat);
    nvn.CommandBufferPushComputeConstants(pCmd, 0, 0, sizeof(constants), &constants);
    const u64 images[] = {edgeImage, weightsImage, outputImage};
    nvn.CommandBufferBindImages(pCmd, kStageCompute, 0, 3, images);
    constexpr s32 kFirstTexture = 3;
    const u64 textures[] = {colorTexture, edgeTexture, weightsTexture, programs.lookupTexture, 0};
    nvn.CommandBufferBindTextures(pCmd, kStageCompute, kFirstTexture, 5, textures);
    constexpr s32 kFirstBlock = 8;
    constexpr s32 kArgumentBlock = 10;
    const BufferRange blocks[] = {arguments.list, {programs.argumentAddress, programs.argumentSize}};
    nvn.CommandBufferBindStorageBuffers(pCmd, kStageCompute, kFirstBlock, 2, blocks);
    nvn.CommandBufferBindUniformBuffer(pCmd, kStageCompute, kArgumentBlock, programs.argumentAddress, programs.argumentSize);

    nvn.CommandBufferBindProgram(pCmd, programs.edge, kStageBitCompute);
    Dispatch(pCmd, arguments, programs.edgeGroup);
    nvn.CommandBufferBarrier(pCmd, kBarrierToIndirect);
    nvn.CommandBufferBindProgram(pCmd, programs.weights, kStageBitCompute);
    constexpr u64 kDispatchOffset = 4;   // (after the count)
    nvn.CommandBufferDispatchComputeIndirect(pCmd, programs.argumentAddress + kDispatchOffset);
    nvn.CommandBufferBarrier(pCmd, kBarrierShader);
    Blend(pCmd, arguments, programs, outputFormat);
    constexpr u64 kClearedSize = 8;      // (the count and the first group count)
    nvn.CommandBufferClearBuffer(pCmd, programs.argumentAddress, kClearedSize, 0);
}

agl::DynamicTexture& Allocate(agl::DrawHolder& holder, const char* pName, TexturePlace place, u32 format, SmaaRenderer::Size size,
                              u32 unk30 = 0) {
    agl::DynamicTextureDesc desc;
    desc.pName = pName;
    desc.format = format;
    desc.width = static_cast<u32>(size.width);
    desc.height = static_cast<u32>(size.height);
    desc.unk30 = unk30;
    return agl::record::AllocateTexture(holder, desc, place);
}

void Free(agl::DynamicTexture& texture) {
    void* pTexture = &texture;
    agl::record::FreeTexture(pTexture);
}

/// The texture registered again, as 32-bit words
s32 RegisterWords(const void* pNvnTexture, SmaaTextureIds& ids) {
    const s32 id = ids.Take();
    TextureView view;
    Nvn().TextureViewSetDefaults(&view);
    Nvn().TextureViewSetFormat(&view, kNvnFormatR32ui);
    Nvn().TexturePoolRegisterTexture(agl::GetGraphicsDevice().texturePool, id, pNvnTexture, &view);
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

constexpr u8 kOutput1a = 0x1a;
constexpr u8 kOutput1e = 0x1e;
constexpr u8 kOutput22 = 0x22;
constexpr u8 kOutput23 = 0x23;
constexpr u8 kOutput28 = 0x28;
constexpr u8 kOutput2c = 0x2c;

/// The format of the picture before the network, for an output format
u32 GetInputFormat(u8 output) {
    constexpr u32 kInput1b = 0x1b;
    switch (output) {
        case kOutput1a: return kInput1b;
        case kOutput1e:
        case kOutput22:
        case kOutput23: return kOutput23;
        case kOutput28: return kOutput28;
        case kOutput2c: return kOutput2c;
        default: return 0;
    }
}

/// The network's number for an output format
u32 GetOutputType(u8 output) {
    switch (output) {
        case kOutput22: return 0;
        case kOutput1e:
        case kOutput23:
        case kOutput28: return 1;
        case kOutput1a:
        case kOutput2c: return 2;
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
    agl::DynamicTexture& edge = Allocate(holder, kEdgeName, TexturePlace::SmaaComputeEdge, kFormatEdge, edgeSize);
    agl::DynamicTexture& weights = Allocate(holder, kWeightsName, TexturePlace::SmaaComputeWeights, kFormatWeights, size);

    ComputeArguments arguments;
    arguments.size = size;
    arguments.offset = offset;
    arguments.isFlagged = (drawFlags & DrawFlag_Flagged) != 0;
    arguments.color = GetTexture(color);
    arguments.edge = GetTexture(edge);
    arguments.weights = GetTexture(weights);
    arguments.output = GetTexture(output);
    arguments.weightsImage = RegisterWords(arguments.weights.pNvn, *pTable->pTextureIds);
    arguments.outputImage =
        output.format == kFormatRgb9e5f ? RegisterWords(arguments.output.pNvn, *pTable->pTextureIds) : arguments.output.id;

    arguments.list.size = static_cast<u64>(static_cast<s64>(size.width * size.height / kListPixelsPerWord) * 4);
    const Size listSize = {static_cast<s32>(kListWidth), static_cast<s32>((arguments.list.size + kListRowSize - 1) / kListRowSize)};
    agl::DynamicTexture& list = Allocate(holder, kListName, TexturePlace::SmaaComputeList, kFormatWeights, listSize, kDescBuffer);
    arguments.list.address = Nvn().TextureGetTextureAddress(GetTexture(list).pNvn);

    RunCompute(holder.pCommands, arguments, GetNetwork());
    Free(list);
    Free(weights);
    Free(edge);
    if ((drawFlags & DrawFlag_Barrier) != 0) Nvn().CommandBufferBarrier(holder.pCommands, kBarrierShader);
}

void SmaaRenderer::DrawGraphics(agl::DrawHolder& holder, agl::DynamicTexture& color, Size size, agl::DynamicTexture& output,
                                Size offset, u32 drawFlags) {
    agl::DynamicTexture& edge = Allocate(holder, kEdgeName, TexturePlace::SmaaEdge, kFormatWeights, size);
    agl::DynamicTexture& weights = Allocate(holder, kWeightsName, TexturePlace::SmaaWeights, kFormatWeights, size);
    agl::DynamicTexture& stencil = Allocate(holder, kStencilName, TexturePlace::SmaaStencil, kFormatStencil, size, kDescStencil);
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
    if (index >= KindCount) engine::GetCalls().fatal("an upscaling network of an unknown kind");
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
    const engine::Calls& calls = engine::GetCalls();
    auto& network = reinterpret_cast<UpscaleNetwork&>(*pNetwork);
    switch (network.GetKind()) {
        case UpscaleNetwork::Kind_VariableLight:
            arguments.words[0] = type;
            arguments.sharpening = entry.sharpening;
            calls.upscale(pNetwork, holder.pCommands, &arguments);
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
    return {static_cast<s32>(std::max<u32>(shape.width, 1)), static_cast<s32>(std::max<u32>(shape.height, least))};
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
    bounds.x0 = std::min(x, right);
    bounds.y0 = std::min(y, bottom);
    bounds.x1 = std::max(x, right);
    bounds.y1 = std::max(y, bottom);
    agl::record::BeginTargets(holder, local.buffer, 1);
    agl::record::SetViewport(holder, local.viewport, local.buffer);
    agl::record::Sampler sampler(true);
    reinterpret_cast<agl::TextureSamplerData&>(sampler.Get()).desc.mipFilter = kNearestLevel;
    sampler.Set(&texture);
    DrawFullTexture(holder, reinterpret_cast<ShadowTextureSampler&>(sampler.Get()), {});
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
    const Size scaled = {static_cast<s32>(std::floor(scale * static_cast<f32>(outputSize.width))),
                         static_cast<s32>(std::floor(scale * static_cast<f32>(outputSize.height)))};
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
