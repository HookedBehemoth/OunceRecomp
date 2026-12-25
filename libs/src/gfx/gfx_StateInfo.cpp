#include "nn/gfx/gfx_StateInfo.h"
#include "nn/util/util_MinMax.h"

#include <algorithm>
#include <iterator>

#include "nn/gfx/gfx_ResourceBackend.h"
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

// nn::gfx's numbers as NVN's (the engine's tables)
u32 ToNvnCompare(u8 value) {   // f_812c33f0, f_812c3400, f_812c3410: compare functions and stencil operations
    static constexpr u32 Table[] = {1, 2, 3, 4, 5, 6, 7, 8};
    return Table[value];
}
u32 ToNvnBlendEquation(u8 value) {   // f_812c3420
    static constexpr u32 Table[] = {1, 2, 3, 4, 5};
    return Table[value];
}
u32 ToNvnBlendFunc(u8 value) {   // f_812c3430
    static constexpr u32 Table[] = {1, 2, 3, 4, 9, 10, 5, 6, 7, 8, 97, 98, 99, 100, 11, 16, 17, 18, 19};
    return Table[value];
}
u32 ToNvnLogicOp(u8 value) { return value; }   // f_812c3440: the same numbers
u32 ToNvnFrontFace(u8 value) {   // f_812c3450
    static constexpr u32 Table[] = {1, 0};
    return Table[value];
}
u32 ToNvnFace(u8 value) {   // f_812c3460, f_812c34f0: cull faces and polygon modes
    static constexpr u32 Table[] = {0, 1, 2};
    return Table[value];
}
// f_812c3380: an attribute format (nn::gfx's, sorted) as NVN's; 0: none
u32 ToNvnAttributeFormat(s32 format) {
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
    return static_cast<u32>((*pFound)[1]);
}

/// What lies `offset` bytes on: the game's offsets of the vertex state are 32-bit products
template <typename T, typename U>
T* AtWordOffset(U* pBase, u32 offset) {
    return reinterpret_cast<T*>(reinterpret_cast<u8*>(pBase) + offset);
}

}  // namespace

// f_808815d0
void InitializeState(DepthStencilState* pState, const Device*, const DepthStencilStateInfo& info) {
    ResourceBackend& backend = GetResourceBackend();
    pState->m_Flags = static_cast<DepthStencilStateFlag>(info.flags);
    NvnDepthStencilStateObject* pNvn = &pState->m_DepthStencilState;
    backend.DepthStencilStateSetDefaults(pNvn);
    backend.DepthStencilStateSetDepthTestEnable(pNvn, info.flags & 1);
    backend.DepthStencilStateSetDepthWriteEnable(pNvn, info.flags >> 1 & 1);
    backend.DepthStencilStateSetStencilTestEnable(pNvn, info.flags >> 2 & 1);
    backend.DepthStencilStateSetDepthFunc(pNvn, ToNvnCompare(static_cast<u8>(info.compareFunction)));
    constexpr u32 FaceFront = 1;
    constexpr u32 FaceBack = 2;
    backend.DepthStencilStateSetStencilFunc(pNvn, FaceBack, ToNvnCompare(info.back.compareFunction));
    backend.DepthStencilStateSetStencilOp(pNvn, FaceBack, ToNvnCompare(info.back.failOperation),
                                       ToNvnCompare(info.back.depthFailOperation), ToNvnCompare(info.back.passOperation));
    backend.DepthStencilStateSetStencilFunc(pNvn, FaceFront, ToNvnCompare(info.front.compareFunction));
    backend.DepthStencilStateSetStencilOp(pNvn, FaceFront, ToNvnCompare(info.front.failOperation),
                                       ToNvnCompare(info.front.depthFailOperation),
                                       ToNvnCompare(info.front.passOperation));
    pState->m_StencilRefBack = info.back.reference;
    pState->m_StencilRefFront = info.front.reference;
    pState->m_StencilValueMask = info.stencilReadMask;
    pState->m_StencilMask = info.stencilWriteMask;
    pState->m_Reserved18[0] = 1;   // ready
}

// f_80881780
void InitializeState(BlendState* pState, const Device*, const BlendStateInfo& info) {
    ResourceBackend& backend = GetResourceBackend();
    auto* pTargets = const_cast<BlendTargetState*>(pState->m_pTargets);
    for (s32 i = 0; i < 4; ++i) pState->m_BlendConstant[i] = info.constant[i];
    backend.ColorStateSetDefaults(&pState->m_ColorState);
    backend.ChannelMaskStateSetDefaults(&pState->m_ChannelMaskState);
    pState->m_TargetCount = info.targetCount;
    constexpr u16 Flag_IndependentBlend = 1u << 2;
    constexpr u16 Flag_LogicOperation = 1u << 3;
    for (u32 i = 0; i < info.targetCount; ++i) {
        const BlendTargetStateInfo& target = info.pTargets[(info.flags & Flag_IndependentBlend) != 0 ? i : 0];
        NvnBlendStateObject* pBlend = &pTargets[i].nvn;
        backend.ColorStateSetBlendEnable(&pState->m_ColorState, static_cast<s32>(i), target.flags & 1);
        backend.BlendStateSetDefaults(pBlend);
        backend.BlendStateSetBlendTarget(pBlend, static_cast<s32>(i));
        backend.BlendStateSetBlendFunc(pBlend, ToNvnBlendFunc(static_cast<u8>(target.sourceColor)),
                                    ToNvnBlendFunc(static_cast<u8>(target.destinationColor)),
                                    ToNvnBlendFunc(static_cast<u8>(target.sourceAlpha)),
                                    ToNvnBlendFunc(static_cast<u8>(target.destinationAlpha)));
        backend.BlendStateSetBlendEquation(pBlend, ToNvnBlendEquation(static_cast<u8>(target.colorFunction)),
                                        ToNvnBlendEquation(static_cast<u8>(target.alphaFunction)));
        const u8 mask = target.channelMask;
        backend.ChannelMaskStateSetChannelMask(&pState->m_ChannelMaskState, static_cast<s32>(i), mask & 1, mask >> 1 & 1,
                                            mask >> 2 & 1, mask >> 3 & 1);
    }
    if ((info.flags & Flag_LogicOperation) != 0) {
        backend.ColorStateSetLogicOp(&pState->m_ColorState, ToNvnLogicOp(info.logicOperation));
    }
    pState->m_IsReady = 1;
}

// f_80880530
void InitializeState(RasterizerState* pState, const Device*, const RasterizerStateInfo& info) {
    ResourceBackend& backend = GetResourceBackend();
    NvnPolygonStateObject* pPolygon = &pState->m_PolygonState;
    backend.PolygonStateSetDefaults(pPolygon);
    backend.PolygonStateSetCullFace(pPolygon, ToNvnFace(static_cast<u8>(info.cullMode)));
    backend.PolygonStateSetFrontFace(pPolygon, ToNvnFrontFace(info.frontFace));
    backend.PolygonStateSetPolygonMode(pPolygon, ToNvnFace(info.fillMode));
    pState->m_DepthBias = static_cast<f32>(info.depthBias);
    pState->m_DepthBiasClamp = info.depthBiasClamp;
    pState->m_SlopeScaledDepthBias = info.slopeScaledDepthBias;
    const bool hasNoOffset = info.depthBias == 0 && info.slopeScaledDepthBias == 0.0f && info.depthBiasClamp == 0.0f;
    backend.PolygonStateSetPolygonOffsetEnables(pPolygon, hasNoOffset ? 0 : 7);
    pState->m_SampleMask = info.sampleMask;
    NvnMultisampleStateObject* pMultisample = &pState->m_MultisampleState;
    backend.MultisampleStateSetDefaults(pMultisample);
    backend.MultisampleStateSetMultisampleEnable(pMultisample, info.flags >> 1 & 1);
    backend.MultisampleStateSetSamples(pMultisample, info.sampleCount < 2 ? 0 : info.sampleCount);
    backend.MultisampleStateSetAlphaToCoverageEnable(pMultisample, info.multisampleFlags & 1);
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
    ResourceBackend& backend = GetResourceBackend();
    pState->m_StreamCount = info.bufferCount;
    auto* pStreams = const_cast<NvnVertexStreamStateObject*>(pState->m_pStreams);
    // (the attributes follow the streams in the state's memory)
    auto* pAttribs = AtWordOffset<NvnVertexAttribStateObject>(pStreams, info.bufferCount * 8u);
    pState->m_pAttribs = pAttribs;
    for (u32 i = 0; i < info.bufferCount; ++i) {
        NvnVertexStreamStateObject* pStream = &pStreams[i];
        backend.VertexStreamStateSetDefaults(pStream);
        backend.VertexStreamStateSetStride(pStream, info.pBuffers[i].stride);
        backend.VertexStreamStateSetDivisor(pStream, info.pBuffers[i].divisor);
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
        auto* pAttrib = AtWordOffset<NvnVertexAttribStateObject>(pAttribs, static_cast<u32>(location) * 4u);
        backend.VertexAttribStateSetDefaults(pAttrib);
        // (the offset as an unsigned word)
        backend.VertexAttribStateSetFormat(pAttrib, ToNvnAttributeFormat(attribute.format),
                                           static_cast<s64>(static_cast<u32>(attribute.offset)));
        backend.VertexAttribStateSetStreamIndex(pAttrib, attribute.bufferIndex);
        ++placedCount;
        maxLocation = nn::util::Max(maxLocation, location);
        placed[static_cast<u32>(location) >> 6] |= 1ull << (static_cast<u32>(location) & 63u);
    }
    pState->m_AttribCount = info.attributeCount != 0 ? maxLocation + 1 : 0;
    if (info.attributeCount != 0 && placedCount <= maxLocation) {
        for (s32 location = 0; location <= maxLocation; ++location) {
            if ((placed[location >> 6] >> (location & 63) & 1) == 0) {
                backend.VertexAttribStateSetDefaults(&pAttribs[location]);
            }
        }
    }
    pState->m_Present = 1;
}

}  // namespace nn::gfx
