#pragma once

#include "nn/types.h"
#include "nvn/nvn_Enum.h"

// NVN's state objects and the command buffer calls that bind them, as the engine's own state writes use them (the
// graphics API; not ported). The objects are opaque.

namespace nvn {

class BlendState {
public:
    void SetDefaults();
    void SetBlendTarget(s32 target);
    void SetBlendFunc(BlendFunc srcColor, BlendFunc dstColor, BlendFunc srcAlpha, BlendFunc dstAlpha);
    void SetBlendEquation(BlendEquation color, BlendEquation alpha);

private:
    [[maybe_unused]] u64 m_Reserved = 0;
};

class ColorState {
public:
    void SetDefaults();
    void SetBlendEnable(s32 target, bool enable);
    void SetLogicOp(LogicOp op);

private:
    [[maybe_unused]] u32 m_Reserved = 0;
};

class ChannelMaskState {
public:
    void SetChannelMask(s32 target, bool r, bool g, bool b, bool a);

private:
    [[maybe_unused]] u32 m_Reserved = 0;
};

class DepthStencilState {
public:
    void SetDepthTestEnable(bool enable);
    void SetDepthWriteEnable(bool enable);
    void SetDepthFunc(DepthFunc func);
    void SetStencilTestEnable(bool enable);
    void SetStencilFunc(Face faces, StencilFunc func);
    void SetStencilOp(Face faces, StencilOp fail, StencilOp depthFail, StencilOp depthPass);

private:
    [[maybe_unused]] u64 m_Reserved = 0;
};

class PolygonState {
public:
    static constexpr u32 PolygonOffsetEnable_All = 7;   // points, lines and fills

    void SetCullFace(Face face);
    void SetFrontFace(FrontFace face);
    void SetPolygonMode(PolygonMode mode);
    void SetPolygonOffsetEnables(u32 enables);

private:
    [[maybe_unused]] u32 m_Reserved = 0;
};

class CommandBuffer {
public:
    void BindBlendState(const BlendState* pState);
    void BindColorState(const ColorState* pState);
    void SetBlendColor(const f32 color[4]);
    void BindChannelMaskState(const ChannelMaskState* pState);
    void BindDepthStencilState(const DepthStencilState* pState);
    void SetStencilValueMask(Face faces, u32 mask);
    void SetStencilMask(Face faces, u32 mask);
    void SetStencilRef(Face faces, u32 ref);
    void BindPolygonState(const PolygonState* pState);
    void SetPolygonOffsetClamp(f32 factor, f32 units, f32 clamp);
    void SetDepthClamp(bool enable);
};

}  // namespace nvn
