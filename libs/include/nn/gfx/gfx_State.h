#pragma once

#include "engine/engine_Boundary.h"
#include "nn/types.h"
#include "nvn/nvn_Object.h"
#include "nn/util/util_BitUtil.h"
#include "nn/util/util_EnumFlags.h"

namespace nn::gfx {

class BlendState;
class DepthStencilState;
class Device;
class RasterizerState;
class Shader;
struct BlendStateInfo;
struct DepthStencilStateInfo;
struct RasterizerStateInfo;
struct VertexStateInfo;

/// The states made from their infos (gfx_StateInfo.cpp), declared before the classes that befriend them
GUEST_REPLACE(gfx_depth_stencil_state_init) void InitializeState(DepthStencilState* pState, const Device* pDevice,
                                                                const DepthStencilStateInfo& info);
GUEST_REPLACE(gfx_blend_state_init) void InitializeState(BlendState* pState, const Device* pDevice, const BlendStateInfo& info);
GUEST_REPLACE(gfx_rasterizer_state_init) void InitializeState(RasterizerState* pState, const Device* pDevice,
                                                             const RasterizerStateInfo& info);

struct BlendTargetState {
    NvnBlendStateObject nvn;   // the NVNblendState
};
static_assert(sizeof(BlendTargetState) == 0x8);

class BlendState {
public:
    nn::util::ArrayView<const BlendTargetState> GetTargetStates() const {
        return nn::util::ArrayView<const BlendTargetState>(m_pTargets, m_TargetCount);
    }
    const BlendTargetState*& TargetsRef() { return m_pTargets; }
    void SetMemory(void* pMemory, u64 size) {
        m_pTargets = static_cast<const BlendTargetState*>(pMemory);
        m_MemorySize = static_cast<u32>(size);
    }
    u8 GetTargetCount() const { return m_TargetCount; }

    const NvnColorStateObject* GetColorState() const { return &m_ColorState; }
    const NvnChannelMaskStateObject* GetChannelMaskState() const { return &m_ChannelMaskState; }
    const f32* GetBlendConstant() const { return m_BlendConstant; }

    void SetTargets(const BlendTargetState* pTargets, u8 count) {
        m_pTargets = pTargets;
        m_TargetCount = count;
    }

    void SetBlendConstant(f32 r, f32 g, f32 b, f32 a) {
        m_BlendConstant[0] = r;
        m_BlendConstant[1] = g;
        m_BlendConstant[2] = b;
        m_BlendConstant[3] = a;
    }

private:
    const BlendTargetState* m_pTargets = nullptr;  // +0x00
    NvnColorStateObject m_ColorState = {};         // +0x08
    NvnChannelMaskStateObject m_ChannelMaskState = {};   // +0x0c
    f32 m_BlendConstant[4] = {};                   // +0x10
    [[maybe_unused]] u32 m_MemorySize = 0;         // +0x20
    [[maybe_unused]] u8 m_IsReady = 0;             // +0x24
    u8 m_TargetCount = 0;                          // +0x25
    [[maybe_unused]] u8 m_Pad26[2] = {};           // +0x26

    friend void InitializeState(BlendState*, const Device*, const BlendStateInfo&);
    friend struct StateLayoutAssert;
};
static_assert(sizeof(BlendState) == 0x28);

/// DepthStencilState::m_Flags
enum class DepthStencilStateFlag : u16 {
    None = 0,
    KeepDepthBounds = 1u << 3,
};
NN_UTIL_ENUM_FLAGS(DepthStencilStateFlag)

class DepthStencilState {
public:

    const NvnDepthStencilStateObject* GetDepthStencilState() const { return &m_DepthStencilState; }
    u32 GetStencilValueMask() const { return m_StencilValueMask; }
    u32 GetStencilMask() const { return m_StencilMask; }
    u32 GetStencilRefBack() const { return m_StencilRefBack; }
    u32 GetStencilRefFront() const { return m_StencilRefFront; }
    bool IsDepthBoundsTestEnabled() const { return NN_UTIL_HAS_ANY(m_Flags, DepthStencilStateFlag::KeepDepthBounds); }

private:
    NvnDepthStencilStateObject m_DepthStencilState = {};   // +0x00
    u32 m_StencilValueMask = 0;                // +0x08
    u32 m_StencilMask = 0;                     // +0x0c
    u32 m_StencilRefBack = 0;                  // +0x10
    u32 m_StencilRefFront = 0;                 // +0x14
    [[maybe_unused]] u8 m_Reserved18[2] = {};  // +0x18
    DepthStencilStateFlag m_Flags = DepthStencilStateFlag::None;                           // +0x1a

    friend void InitializeState(DepthStencilState*, const Device*, const DepthStencilStateInfo&);
    friend struct StateLayoutAssert;
};
static_assert(sizeof(DepthStencilState) == 0x1c);

class RasterizerState {
public:
    static constexpr u8 Flag_SampleMask = 1u << 0;
    static constexpr u8 Flag_DepthClip = 1u << 1;
    static constexpr u8 Flag_RasterEnable = 1u << 2;
    static constexpr u8 Flag_ConservativeRaster = 1u << 3;

    const NvnPolygonStateObject* GetPolygonState() const { return &m_PolygonState; }
    const NvnMultisampleStateObject* GetMultisampleState() const { return &m_MultisampleState; }

    f32 GetSlopeScaledDepthBias() const { return m_SlopeScaledDepthBias; }
    f32 GetDepthBias() const { return m_DepthBias; }
    f32 GetDepthBiasClamp() const { return m_DepthBiasClamp; }

    bool IsSampleMaskEnabled() const { return (m_Flags & Flag_SampleMask) != 0; }
    u32 GetSampleMask() const { return m_SampleMask; }
    bool IsDepthClipEnabled() const { return (m_Flags & Flag_DepthClip) != 0; }
    bool IsRasterEnabled() const { return (m_Flags & Flag_RasterEnable) != 0; }
    bool IsConservativeRasterEnabled() const { return (m_Flags & Flag_ConservativeRaster) != 0; }

private:
    NvnPolygonStateObject m_PolygonState = {};           // +0x00
    NvnMultisampleStateObject m_MultisampleState = {};   // +0x04
    u32 m_SampleMask = 0xffffffffu;          // +0x1c
    f32 m_DepthBias = 0.0f;                  // +0x20
    f32 m_DepthBiasClamp = 0.0f;             // +0x24
    f32 m_SlopeScaledDepthBias = 0.0f;       // +0x28
    [[maybe_unused]] u8 m_Reserved2c = 0;    // +0x2c
    u8 m_Flags = 0;                          // +0x2d
    [[maybe_unused]] u8 m_Pad2e[2] = {};     // +0x2e

    friend void InitializeState(RasterizerState*, const Device*, const RasterizerStateInfo&);
    friend struct StateLayoutAssert;
};
static_assert(sizeof(RasterizerState) == 0x30);

class VertexState {
public:
    bool IsPresent() const { return m_Present != 0; }
    s32 GetStreamCount() const { return m_StreamCount; }
    s32 GetAttribCount() const { return m_AttribCount; }
    const NvnVertexStreamStateObject* GetStreams() const { return m_pStreams; }
    const NvnVertexAttribStateObject* GetAttribs() const { return m_pAttribs; }
    void SetMemory(void* pMemory, u64 size) {
        m_pStreams = static_cast<const NvnVertexStreamStateObject*>(pMemory);
        m_MemorySize = static_cast<u32>(size);
    }

private:
    u8 m_Present = 0;                    // +0x00
    [[maybe_unused]] u8 m_Pad01[3] = {}; // +0x01
    s32 m_StreamCount = 0;               // +0x04
    s32 m_AttribCount = 0;               // +0x08
    [[maybe_unused]] u32 m_MemorySize = 0;  // +0x0c
    const NvnVertexStreamStateObject* m_pStreams = nullptr;   // +0x10
    const NvnVertexAttribStateObject* m_pAttribs = nullptr;   // +0x18

    friend void InitializeState(VertexState*, const Device*, const VertexStateInfo&, const Shader*);
    friend struct StateLayoutAssert;
};
static_assert(sizeof(VertexState) == 0x20);

struct StateLayoutAssert {
    static_assert(NN_OFFSETOF(BlendState, m_ColorState) == 0x08);
    static_assert(NN_OFFSETOF(BlendState, m_BlendConstant) == 0x10);
    static_assert(NN_OFFSETOF(BlendState, m_TargetCount) == 0x25);

    static_assert(NN_OFFSETOF(DepthStencilState, m_StencilRefFront) == 0x14);
    static_assert(NN_OFFSETOF(DepthStencilState, m_Flags) == 0x1a);

    static_assert(NN_OFFSETOF(RasterizerState, m_SampleMask) == 0x1c);
    static_assert(NN_OFFSETOF(RasterizerState, m_SlopeScaledDepthBias) == 0x28);
    static_assert(NN_OFFSETOF(RasterizerState, m_Flags) == 0x2d);

    static_assert(NN_OFFSETOF(VertexState, m_pStreams) == 0x10);
    static_assert(NN_OFFSETOF(VertexState, m_pAttribs) == 0x18);
};

}  // namespace nn::gfx
