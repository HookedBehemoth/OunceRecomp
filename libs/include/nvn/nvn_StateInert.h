#pragma once

// Inert definitions of nvn_State.h's functions, for a program that has no such graphics API (nothing calls them there).
// Include it in exactly one source file of the program.

#include "nvn/nvn_State.h"

namespace nvn {
void BlendState::SetDefaults() {}
void BlendState::SetBlendTarget(s32) {}
void BlendState::SetBlendFunc(BlendFunc, BlendFunc, BlendFunc, BlendFunc) {}
void BlendState::SetBlendEquation(BlendEquation, BlendEquation) {}
void ColorState::SetDefaults() {}
void ColorState::SetBlendEnable(s32, bool) {}
void ColorState::SetLogicOp(LogicOp) {}
void ChannelMaskState::SetChannelMask(s32, bool, bool, bool, bool) {}
void DepthStencilState::SetDepthTestEnable(bool) {}
void DepthStencilState::SetDepthWriteEnable(bool) {}
void DepthStencilState::SetDepthFunc(DepthFunc) {}
void DepthStencilState::SetStencilTestEnable(bool) {}
void DepthStencilState::SetStencilFunc(Face, StencilFunc) {}
void DepthStencilState::SetStencilOp(Face, StencilOp, StencilOp, StencilOp) {}
void PolygonState::SetCullFace(Face) {}
void PolygonState::SetFrontFace(FrontFace) {}
void PolygonState::SetPolygonMode(PolygonMode) {}
void PolygonState::SetPolygonOffsetEnables(u32) {}
void CommandBuffer::BindBlendState(const BlendState*) {}
void CommandBuffer::BindColorState(const ColorState*) {}
void CommandBuffer::SetBlendColor(const f32[4]) {}
void CommandBuffer::BindChannelMaskState(const ChannelMaskState*) {}
void CommandBuffer::BindDepthStencilState(const DepthStencilState*) {}
void CommandBuffer::SetStencilValueMask(Face, u32) {}
void CommandBuffer::SetStencilMask(Face, u32) {}
void CommandBuffer::SetStencilRef(Face, u32) {}
void CommandBuffer::BindPolygonState(const PolygonState*) {}
void CommandBuffer::SetPolygonOffsetClamp(f32, f32, f32) {}
void CommandBuffer::SetDepthClamp(bool) {}
}  // namespace nvn
