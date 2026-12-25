#include "nn/gfx/gfx_StateInfo.h"
#include "nn/util/util_MinMax.h"

#include <algorithm>
#include <iterator>

#include "nn/gfx/gfx_Shader.h"
#include "nn/gfx/gfx_State.h"

namespace nn::gfx {

void SamplerInfo::SetDefault() {
    *this = {};
    addressU = addressV = addressW = 2;   // clamp to the edge
    maxAnisotropy = 1;
    filterMode = 0x2a;                    // linear
    minLod = -1000.0f;
    maxLod = 1000.0f;
}

u64 VertexStateInfo::CalcMemorySize() const {
    s32 maxLocation = -1;
    for (s32 i = 0; i < attributeCount; ++i) {
        const VertexAttributeStateInfo& attribute = pAttributes[i];
        const bool isNamed = attribute.location < 0 || attribute.pName != nullptr;   // the shader knows the location
        maxLocation = isNamed ? MaxLocation : nn::util::Max<s32>(maxLocation, attribute.location);
    }
    return static_cast<u64>(maxLocation + 1) * 4 + bufferCount * 8u;
}

namespace {

// The infos' numbers as the states' (the engine's tables)
CompareFunc ToCompareFunc(u8 value) {   // f_812c33f0, f_812c3400
    using enum CompareFunc;
    static constexpr CompareFunc Table[] = {Never, Less, Equal, Lequal, Greater, Notequal, Gequal, Always};
    return Table[value];
}
StencilOp ToStencilOp(u8 value) {   // f_812c3410
    using enum StencilOp;
    static constexpr StencilOp Table[] = {Keep, Zero, Replace, Incr, Decr, Invert, IncrWrap, DecrWrap};
    return Table[value];
}
BlendEquation ToBlendEquation(BlendFunction value) {   // f_812c3420
    using enum BlendEquation;
    static constexpr BlendEquation Table[] = {Add, Sub, ReverseSub, Min, Max};
    return Table[static_cast<u8>(value)];
}
BlendFunc ToBlendFunc(BlendFactor value) {   // f_812c3430
    using enum BlendFunc;
    static constexpr BlendFunc Table[] = {Zero, One, SrcColor, OneMinusSrcColor, DstColor, OneMinusDstColor, SrcAlpha, OneMinusSrcAlpha,
                                          DstAlpha, OneMinusDstAlpha, ConstantColor, OneMinusConstantColor, ConstantAlpha,
                                          OneMinusConstantAlpha, SrcAlphaSaturate, Src1Color, OneMinusSrc1Color, Src1Alpha, OneMinusSrc1Alpha};
    return Table[static_cast<u8>(value)];
}
FrontFace ToFrontFace(u8 value) {   // f_812c3450
    static constexpr FrontFace Table[] = {FrontFace::Ccw, FrontFace::Cw};
    return Table[value];
}
Face ToFace(CullMode value) {   // f_812c3460
    static constexpr Face Table[] = {Face::None, Face::Front, Face::Back};
    return Table[static_cast<u8>(value)];
}
PolygonMode ToPolygonMode(u8 value) {   // f_812c34f0
    static constexpr PolygonMode Table[] = {PolygonMode::Point, PolygonMode::Line, PolygonMode::Fill};
    return Table[value];
}
StencilFaceState ToStencilFace(const StencilFaceInfo& info) {
    StencilFaceState state;
    state.func = ToCompareFunc(info.compareFunction);
    state.fail = ToStencilOp(info.failOperation);
    state.depthFail = ToStencilOp(info.depthFailOperation);
    state.depthPass = ToStencilOp(info.passOperation);
    return state;
}
// f_812c3380: an attribute format (nn::gfx's, sorted) as a vertex attribute's (nvn::Format); 0: none
u8 ToVertexFormat(s32 format) {
    static constexpr s32 Table[][2] = {
        {257, 0},    {513, 1},    {514, 2},    {515, 3},    {516, 4},    {520, 81},   {521, 82},   {2305, 13},
        {2306, 14},  {2307, 15},  {2308, 16},  {2312, 87},  {2313, 88},  {2561, 6},   {2562, 7},   {2563, 8},
        {2564, 9},   {2565, 5},   {2568, 83},  {2569, 84},  {2817, 37},  {2818, 38},  {2819, 39},  {2820, 40},
        {2824, 99},  {2825, 100}, {3585, 61},  {3586, 105}, {3587, 62},  {3588, 106}, {4609, 18},  {4610, 19},
        {4611, 20},  {4612, 21},  {4613, 17},  {4616, 89},  {4617, 90},  {5123, 11},  {5124, 12},  {5125, 10},
        {5377, 42},  {5378, 43},  {5379, 44},  {5380, 45},  {5381, 41},  {5384, 101}, {5385, 102}, {5891, 23},
        {5892, 24},  {5893, 22},  {6147, 35},  {6148, 36},  {6149, 34},  {6403, 47},  {6404, 48},  {6405, 46},
    };
    const auto* pEnd = std::end(Table);
    const auto* pFound = std::lower_bound(std::begin(Table), pEnd, format,
                                          [](const s32 (&entry)[2], s32 key) { return entry[0] < key; });
    if (pFound == pEnd || format < (*pFound)[0]) return 0;
    return static_cast<u8>((*pFound)[1]);
}

/// What lies `offset` bytes on: the game's offsets of the vertex state are 32-bit products
template <typename T, typename U>
T* AtWordOffset(U* pBase, u32 offset) {
    return reinterpret_cast<T*>(reinterpret_cast<u8*>(pBase) + offset);
}

}  // namespace

// f_808815d0
void InitializeState(DepthStencilState* pState, const Device*, const DepthStencilStateInfo& info) {
    pState->m_Flags = static_cast<DepthStencilStateFlag>(info.flags);
    DepthStencilTestState& state = pState->m_TestState;
    state.depthTest = (info.flags & 1) != 0;
    state.depthWrite = (info.flags >> 1 & 1) != 0;
    state.stencilTest = (info.flags >> 2 & 1) != 0;
    state.depthFunc = ToCompareFunc(static_cast<u8>(info.compareFunction));
    state.back = ToStencilFace(info.back);
    state.front = ToStencilFace(info.front);
    pState->m_StencilRefBack = info.back.reference;
    pState->m_StencilRefFront = info.front.reference;
    pState->m_StencilValueMask = info.stencilReadMask;
    pState->m_StencilMask = info.stencilWriteMask;
    pState->m_Reserved18[0] = 1;   // ready
}

// f_80881780
void InitializeState(BlendState* pState, const Device*, const BlendStateInfo& info) {
    auto* pTargets = const_cast<BlendTargetState*>(pState->m_pTargets);
    for (s32 i = 0; i < 4; ++i) pState->m_BlendConstant[i] = info.constant[i];
    ColorState color;
    u32 channels = ChannelMaskState{}.channels;
    pState->m_TargetCount = info.targetCount;
    constexpr u16 Flag_IndependentBlend = 1u << 2;
    constexpr u16 Flag_LogicOperation = 1u << 3;
    for (u32 i = 0; i < info.targetCount; ++i) {
        const BlendTargetStateInfo& target = info.pTargets[(info.flags & Flag_IndependentBlend) != 0 ? i : 0];
        BlendTargetState state;
        state.target = static_cast<u8>(i);
        state.srcColor = ToBlendFunc(target.sourceColor);
        state.dstColor = ToBlendFunc(target.destinationColor);
        state.srcAlpha = ToBlendFunc(target.sourceAlpha);
        state.dstAlpha = ToBlendFunc(target.destinationAlpha);
        state.colorEquation = ToBlendEquation(target.colorFunction);
        state.alphaEquation = ToBlendEquation(target.alphaFunction);
        pTargets[i] = state;
        if (i >= 8) continue;   // (the states have 8 targets)
        color.blendTargets |= static_cast<u8>((target.flags & 1u) << i);
        channels = (channels & ~(ChannelMaskState::AllChannels << (4 * i))) | (target.channelMask & ChannelMaskState::AllChannels) << (4 * i);
    }
    if ((info.flags & Flag_LogicOperation) != 0) color.logicOp = static_cast<LogicOp>(info.logicOperation);   // (f_812c3440: the same numbers)
    pState->m_ColorState = color;
    pState->m_ChannelMaskState.channels = channels;
    pState->m_IsReady = 1;
}

// f_80880530
void InitializeState(RasterizerState* pState, const Device*, const RasterizerStateInfo& info) {
    pState->m_DepthBias = static_cast<f32>(info.depthBias);
    pState->m_DepthBiasClamp = info.depthBiasClamp;
    pState->m_SlopeScaledDepthBias = info.slopeScaledDepthBias;
    const bool hasNoOffset = info.depthBias == 0 && info.slopeScaledDepthBias == 0.0f && info.depthBiasClamp == 0.0f;
    pState->m_PolygonState = {ToFace(info.cullMode), ToFrontFace(info.frontFace), ToPolygonMode(info.fillMode),
                              hasNoOffset ? PolygonOffset::None : PolygonOffset::All};
    pState->m_SampleMask = info.sampleMask;
    MultisampleState multisample;
    multisample.isEnabled = (info.flags >> 1 & 1) != 0;
    multisample.samples = info.sampleCount < 2 ? 0 : info.sampleCount;
    multisample.alphaToCoverage = (info.multisampleFlags & 1) != 0;
    pState->m_MultisampleState = multisample;
    u8 flags = static_cast<u8>(pState->m_Flags & 0xf0);
    flags |= static_cast<u8>(info.flags >> 1 & 1);
    flags |= (info.flags & 4) != 0 ? 0 : 2;
    flags |= (info.flags & 1) != 0 ? 0 : 4;
    flags |= info.conservativeMode == 1 ? 8 : 0;
    pState->m_Flags = flags;
    pState->m_Reserved2c = 1;   // ready
}

// gfx_vertex_state_init
void InitializeState(VertexState* pState, const Device*, const VertexStateInfo& info, const Shader* pShader) {
    pState->m_StreamCount = info.bufferCount;
    auto* pStreams = const_cast<VertexStreamState*>(pState->m_pStreams);
    // (the attributes follow the streams in the state's memory)
    auto* pAttribs = AtWordOffset<VertexAttribState>(pStreams, info.bufferCount * 8u);
    pState->m_pAttribs = pAttribs;
    for (u32 i = 0; i < info.bufferCount; ++i) {
        pStreams[i] = {static_cast<u32>(info.pBuffers[i].stride), static_cast<u32>(info.pBuffers[i].divisor)};
    }
    u64 placed[4] = {};
    s32 maxLocation = -1;
    s32 placedCount = 0;
    for (u32 i = 0; i < info.attributeCount; ++i) {
        const VertexAttributeStateInfo& attribute = info.pAttributes[i];
        s32 location = attribute.location;
        if (pShader != nullptr && attribute.pName != nullptr) {
            location = FindInterfaceSlot(pShader, ShaderStage_Vertex, 0, attribute.pName);
        }
        if (location < 0) continue;
        *AtWordOffset<VertexAttribState>(pAttribs, static_cast<u32>(location) * 4u) = {
            ToVertexFormat(attribute.format), static_cast<u8>(attribute.bufferIndex), static_cast<u16>(attribute.offset)};
        ++placedCount;
        maxLocation = nn::util::Max(maxLocation, location);
        placed[static_cast<u32>(location) >> 6] |= 1ull << (static_cast<u32>(location) & 63u);
    }
    pState->m_AttribCount = info.attributeCount != 0 ? maxLocation + 1 : 0;
    if (info.attributeCount != 0 && placedCount <= maxLocation) {
        for (s32 location = 0; location <= maxLocation; ++location) {
            if ((placed[location >> 6] >> (location & 63) & 1) == 0) {
                pAttribs[location] = {};
            }
        }
    }
    pState->m_Present = 1;
}

}  // namespace nn::gfx
