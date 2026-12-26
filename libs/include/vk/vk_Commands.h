// The commands that a list records (libs/src/gfx/gfx_CommandBuffer.cpp -> libs/src/vk/vk_Commands.cpp): one function a command,
// on the calling thread, into the open list it is given (vk_CommandList.h; null is counted as a bad call). What a command
// points at is read during the call: a texture object may change or go afterwards. A count or a mode that no list has stops
// the game.
#pragma once

#include "vk/vk_Program.h"
#include "nn/gfx/gfx_CommandEnum.h"
#include "nn/gfx/gfx_CommandList.h"
#include "nn/gfx/gfx_FixedState.h"
#include "nn/types.h"
#include "nn/gfx/gfx_Enum.h"
#include "vk_Queue.h"
#include "vk_TextureView.h"

namespace vk {

using nn::gfx::NativeCommandList;

// Events and barriers
/// The event set to the value once the work before it is done; the work after it waits until the event has the value
void SignalEvent(NativeCommandList* pList, EventState* pEvent, u32 value);
void WaitEvent(NativeCommandList* pList, EventState* pEvent, u32 value);
void Barrier(NativeCommandList* pList, u32 bits);

// Counters and conditional rendering
void ReportCounter(NativeCommandList* pList, nn::gfx::CounterType type, u64 address);
void ResetCounter(NativeCommandList* pList, nn::gfx::CounterType type);
void SetRenderEnable(NativeCommandList* pList, bool enable);
void SetRenderEnableConditional(NativeCommandList* pList, nn::gfx::ConditionalRenderMode mode, u64 address);

// Copies and clears
void ClearBuffer(NativeCommandList* pList, u64 address, u64 size, u32 value);
void UpdateUniformBuffer(NativeCommandList* pList, u64 address, u64 size, const void* pData);
void CopyBufferToTexture(NativeCommandList* pList, u64 from, const Texture* pTo, const TextureView* pToView, const nn::gfx::CopyRegion* pToRegion,
                         nvn::CopyFlags flags);
void CopyTextureToBuffer(NativeCommandList* pList, const Texture* pFrom, const TextureView* pFromView, const nn::gfx::CopyRegion* pFromRegion,
                         u64 to, nvn::CopyFlags flags);
void CopyTextureToTexture(NativeCommandList* pList, const Texture* pFrom, const TextureView* pFromView, const nn::gfx::CopyRegion* pFromRegion,
                          const Texture* pTo, const TextureView* pToView, const nn::gfx::CopyRegion* pToRegion, nvn::CopyFlags flags);
void ClearColor(NativeCommandList* pList, s32 index, const f32 rgba[4], s32 mask);
void ClearDepthStencil(NativeCommandList* pList, f32 depth, bool clearsDepth, s32 stencil, s32 stencilMask);
void ClearTexture(NativeCommandList* pList, const Texture* pTexture, const TextureView* pView, const nn::gfx::CopyRegion* pRegion,
                  const f32 rgba[4], s32 mask);

// Render targets, viewports, the scissor
void SetRenderTargets(NativeCommandList* pList, s32 count, const Texture* const* ppColors, const TextureView* const* ppColorViews,
                      const Texture* pDepth, const TextureView* pDepthView);
void SetViewports(NativeCommandList* pList, s32 first, s32 count, const f32 (*pRects)[4]);
void SetScissor(NativeCommandList* pList, s32 x, s32 y, s32 width, s32 height);
void SetDepthRange(NativeCommandList* pList, f32 nearValue, f32 farValue);

// Programs and fixed state
/// (null: none. The list holds the program)
void BindProgram(NativeCommandList* pList, Program* pProgram, nn::gfx::ProgramStageBit stages);
void BindBlendState(NativeCommandList* pList, const nn::gfx::BlendTargetState& state);
void BindColorState(NativeCommandList* pList, const nn::gfx::ColorState& state);
void BindChannelMaskState(NativeCommandList* pList, const nn::gfx::ChannelMaskState& state);
void BindMultisampleState(NativeCommandList* pList, const nn::gfx::MultisampleState& state);
void BindPolygonState(NativeCommandList* pList, const nn::gfx::PolygonState& state);
void BindDepthStencilState(NativeCommandList* pList, const nn::gfx::DepthStencilTestState& state);
void SetBlendColor(NativeCommandList* pList, const f32 rgba[4]);
void SetStencil(NativeCommandList* pList, nn::gfx::Face faces, nn::gfx::StencilValue which, s32 value);
void SetPolygonOffsetClamp(NativeCommandList* pList, f32 factor, f32 units, f32 clamp);
void SetDepthClamp(NativeCommandList* pList, bool enable);
void SetRasterizerDiscard(NativeCommandList* pList, bool enable);
void SetPrimitiveRestart(NativeCommandList* pList, bool enable, s32 index);

// Vertices and resources
void BindVertexAttribs(NativeCommandList* pList, s32 first, s32 count, const nn::gfx::VertexAttribState* pAttribs);
void BindVertexStreams(NativeCommandList* pList, s32 first, s32 count, const nn::gfx::VertexStreamState* pStreams);
void BindVertexBuffers(NativeCommandList* pList, s32 first, s32 count, const nn::gfx::BufferRange* pRanges);
void BindUniformBuffer(NativeCommandList* pList, nn::gfx::ProgramStage stage, s32 slot, u64 address, u64 size);
void BindStorageBuffer(NativeCommandList* pList, nn::gfx::ProgramStage stage, s32 slot, u64 address, u64 size);
/// pDeferred: null, or where the handles are read again when the list is submitted (they are pHandles then)
void BindTextures(NativeCommandList* pList, nn::gfx::ProgramStage stage, s32 first, s32 count, const nn::gfx::DescriptorHandle* pDeferred,
                  const nn::gfx::DescriptorHandle* pHandles);
void BindImages(NativeCommandList* pList, nn::gfx::ProgramStage stage, s32 first, s32 count, const nn::gfx::DescriptorHandle* pDeferred,
                const nn::gfx::DescriptorHandle* pHandles);
void PushConstants(NativeCommandList* pList, nn::gfx::ProgramStage stage, u32 offset, u32 size, const void* pData);

// Draws and dispatches
void DrawArrays(NativeCommandList* pList, nn::gfx::DrawPrimitive primitive, s32 first, s32 count, s32 baseInstance, s32 instanceCount);
void DrawElements(NativeCommandList* pList, nn::gfx::DrawPrimitive primitive, nn::gfx::IndexType indexType, s32 count, s32 baseVertex,
                  s32 baseInstance, s32 instanceCount, u64 indexAddress);
void DrawElementsIndirect(NativeCommandList* pList, nn::gfx::DrawPrimitive primitive, nn::gfx::IndexType indexType, u64 indexAddress,
                          u64 indirectAddress);
void DrawMeshTasks(NativeCommandList* pList, s32 first, s32 count);
void DrawMeshTasksIndirect(NativeCommandList* pList, u64 indirectAddress);
void DispatchCompute(NativeCommandList* pList, s32 x, s32 y, s32 z);
void DispatchComputeIndirect(NativeCommandList* pList, u64 indirectAddress);

}  // namespace vk
