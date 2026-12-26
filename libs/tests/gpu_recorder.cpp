#include "gpu_recorder.h"

#include <type_traits>

#include "ounce/ounce_Presents.h"
#include "vk/vk_Program.h"
#include "vk_Commands.h"
#include "vk_Descriptors.h"
#include "vk_MemoryPool.h"
#include "vk_CommandList.h"

namespace nn::test::gpu {
namespace {

constexpr s32 kMaxCalls = 256;
Call s_Calls[kMaxCalls];
s32 s_CallCount = 0;
s32 s_TextureRegistrations = 0;
TextureCounts s_Textures;
const char* s_pTextureMaker = nullptr;
constexpr s32 kDescriptors = 64;
Descriptor s_Descriptors[kDescriptors];
s32 s_Programs = 0;
PreparedProgram s_Prepared;
constexpr Call s_None = {};
struct {
    const void* pTexels = nullptr;
    u64 size = 0;
    u64 to = 0;   // (the buffer's address, the test's memory: 0 before the copy)
} s_TexelCopy;

template <typename T>
u64 ToArg(T value) {
    if constexpr (std::is_pointer_v<T>) {
        return reinterpret_cast<u64>(value);
    } else if constexpr (std::is_same_v<T, float>) {
        u64 bits = 0;
        std::memcpy(&bits, &value, sizeof(value));
        return bits;
    } else {
        return static_cast<u64>(static_cast<s64>(value));
    }
}

template <typename... Args>
void Keep(const char* pName, const void* pList, Args... args) {
    static_assert(sizeof...(Args) <= Call::MaxArgs);
    if (s_CallCount < kMaxCalls) s_Calls[s_CallCount++] = {pName, pList, {ToArg(args)...}};
}

}  // namespace

s32 GetProgramCount() { return s_Programs; }
s32 GetTextureRegistrations() { return s_TextureRegistrations; }
const PreparedProgram& GetPreparedProgram() { return s_Prepared; }
const TextureCounts& GetTextureCounts() { return s_Textures; }
const char* GetTextureMaker() { return s_pTextureMaker; }
const Descriptor& GetDescriptor(s32 id) { return s_Descriptors[id]; }

void Reset() {
    s_CallCount = 0;
}

void SetTexelsToCopy(const void* pTexels, u64 size) { s_TexelCopy = {pTexels, size, 0}; }

s32 Count(const char* pName) {
    s32 count = 0;
    for (s32 i = 0; i < s_CallCount; ++i) count += std::strcmp(s_Calls[i].pName, pName) == 0;
    return count;
}

const Call& Last(const char* pName) {
    for (s32 i = s_CallCount; i-- > 0;) {
        if (std::strcmp(s_Calls[i].pName, pName) == 0) return s_Calls[i];
    }
    return s_None;
}

}  // namespace nn::test::gpu

using nn::test::gpu::Keep;

extern "C" {

// (runtime/hos.h: what a command says once; weak, for the tests that link libs/src/ounce/ounce_Log.cpp)
__attribute__((weak)) void hos_log(const char*, ...) {}

}  // extern "C"

namespace ounce {
void WaitForWindowTexture(int active) { Keep("window_acquire", nullptr, active); }
void SetPresentInterval(int vsyncs) { Keep("window_interval", nullptr, vsyncs); }
void FinishPresent() { Keep("window_presented", nullptr); }
}  // namespace ounce

namespace vk {

static NativeCommandList s_OpenList;   // (the one begun last)
NativeCommandList* BeginList(const nn::gfx::CommandListInfo& info) {
    Keep("list_begin", nullptr, info.kind, info.loadKind, info.pPassKey);
    s_OpenList.holders = 1;
    return &s_OpenList;
}
void EndList(NativeCommandList* pList) { Keep("list_end", pList); }
void CallLists(NativeCommandList* pList, s32 count, NativeCommandList* const* ppLists) { Keep("list_call", pList, count, ppLists); }
void HoldList(NativeCommandList* pList) { ++pList->holders; }
void ReleaseList(NativeCommandList* pList) { --pList->holders; }

NativeQueue* CreateQueue() { return new NativeQueue; }
void Submit(NativeQueue* pQueue, s32 count, NativeCommandList* const*) {
    Keep("queue_submit", nullptr, count);
    ++pQueue->submissions;
}
u64 GetFence(NativeQueue* pQueue) { return pQueue->submissions; }
bool WaitFence(u64 fence, u64) {
    Keep("fence_wait", nullptr, fence);
    return true;
}
void MarkWork() {}
void WaitMarkedWork() {}
void Finish() {
    using nn::test::gpu::s_TexelCopy;
    Keep("finish", nullptr);
    if (s_TexelCopy.to == 0) return;
    std::memcpy(reinterpret_cast<void*>(s_TexelCopy.to), s_TexelCopy.pTexels, s_TexelCopy.size);
    s_TexelCopy = {};
}
void SetEvent(EventState& event, u32 value) {
    Keep("event_signal", nullptr, value);
    event.value = value;
}
u32 GetEventValue(const EventState& event) { return event.value; }

// (a pool is its storage: the CPU's address is that, and the GPU's too)
void MemoryPool::Initialize(u8* pStorage, u64 size, nn::gfx::NvnMemoryPoolFlags flags, const nn::gfx::PoolMaker& maker) {
    Keep("PoolInitialize", this, pStorage, size, nn::util::ToUnderlying(flags), maker.role);
    *this = {};
    m_Magic = kMagic;
    m_Flags = nn::util::ToUnderlying(flags);
    m_pStorage = m_Memory.pCpu = pStorage;
    m_Size = size;
    m_Memory.address = reinterpret_cast<u64>(pStorage);
}
void MemoryPool::InitializeVirtual(u64 size, nn::gfx::NvnMemoryPoolFlags flags, const nn::gfx::PoolMaker& maker) {
    Initialize(nullptr, size, flags | nn::gfx::NvnMemoryPoolFlags::Virtual, maker);
}
void MemoryPool::Finalize() {
    Keep("PoolFinalize", this);
    *this = {};
}

void SignalEvent(NativeCommandList* pList, EventState* pEvent, u32 value) { Keep("SignalEvent", pList, pEvent, value); }
void WaitEvent(NativeCommandList* pList, EventState* pEvent, u32 value) { Keep("WaitEvent", pList, pEvent, value); }
void Barrier(NativeCommandList* pList, u32 bits) { Keep("Barrier", pList, bits); }
void ReportCounter(NativeCommandList* pList, nn::gfx::CounterType type, u64 address) { Keep("ReportCounter", pList, type, address); }
void ResetCounter(NativeCommandList* pList, nn::gfx::CounterType type) { Keep("ResetCounter", pList, type); }
void SetRenderEnable(NativeCommandList* pList, bool enable) { Keep("SetRenderEnable", pList, enable); }
void SetRenderEnableConditional(NativeCommandList* pList, nn::gfx::ConditionalRenderMode mode, u64 address) {
    Keep("SetRenderEnableConditional", pList, mode, address);
}
void ClearBuffer(NativeCommandList* pList, u64 address, u64 size, u32 value) { Keep("ClearBuffer", pList, address, size, value); }
void UpdateUniformBuffer(NativeCommandList* pList, u64 address, u64 size, const void* pData) {
    Keep("UpdateUniformBuffer", pList, address, size, pData);
}
void CopyBufferToTexture(NativeCommandList* pList, u64 from, const Texture* pTo, const TextureView* pToView, const nn::gfx::CopyRegion* pToRegion,
                         nvn::CopyFlags flags) {
    Keep("CopyBufferToTexture", pList, from, pTo, pToView, pToRegion, flags);
}
void CopyTextureToBuffer(NativeCommandList* pList, const Texture* pFrom, const TextureView* pFromView, const nn::gfx::CopyRegion* pFromRegion,
                         u64 to, nvn::CopyFlags flags) {
    Keep("CopyTextureToBuffer", pList, pFrom, pFromView, pFromRegion, to, flags);
    if (nn::test::gpu::s_TexelCopy.pTexels != nullptr) nn::test::gpu::s_TexelCopy.to = to;
}
void CopyTextureToTexture(NativeCommandList* pList, const Texture* pFrom, const TextureView* pFromView, const nn::gfx::CopyRegion* pFromRegion,
                          const Texture* pTo, const TextureView* pToView, const nn::gfx::CopyRegion* pToRegion, nvn::CopyFlags flags) {
    Keep("CopyTextureToTexture", pList, pFrom, pFromView, pFromRegion, pTo, pToView, pToRegion, flags);
}
void ClearColor(NativeCommandList* pList, s32 index, const f32 rgba[4], s32 mask) { Keep("ClearColor", pList, index, rgba, mask); }
void ClearDepthStencil(NativeCommandList* pList, f32 depth, bool clearsDepth, s32 stencil, s32 stencilMask) {
    Keep("ClearDepthStencil", pList, depth, clearsDepth, stencil, stencilMask);
}
void ClearTexture(NativeCommandList* pList, const Texture* pTexture, const TextureView* pView, const nn::gfx::CopyRegion* pRegion,
                  const f32 rgba[4], s32 mask) {
    Keep("ClearTexture", pList, pTexture, pView, pRegion, rgba, mask);
}
void SetRenderTargets(NativeCommandList* pList, s32 count, const Texture* const* ppColors, const TextureView* const* ppColorViews,
                      const Texture* pDepth, const TextureView* pDepthView) {
    Keep("SetRenderTargets", pList, count, ppColors, ppColorViews, pDepth, pDepthView);
}
void SetViewports(NativeCommandList* pList, s32 first, s32 count, const f32 (*pRects)[4]) {
    Keep("SetViewports", pList, first, count, pRects);
}
void SetScissor(NativeCommandList* pList, s32 x, s32 y, s32 width, s32 height) { Keep("SetScissor", pList, x, y, width, height); }
void SetDepthRange(NativeCommandList* pList, f32 nearValue, f32 farValue) { Keep("SetDepthRange", pList, nearValue, farValue); }
void BindProgram(NativeCommandList* pList, Program* pProgram, nn::gfx::ProgramStageBit stages) {
    Keep("BindProgram", pList, pProgram, stages);
}
void BindBlendState(NativeCommandList* pList, const nn::gfx::BlendTargetState& state) { Keep("BindBlendState", pList, &state); }
void BindColorState(NativeCommandList* pList, const nn::gfx::ColorState& state) { Keep("BindColorState", pList, &state); }
void BindChannelMaskState(NativeCommandList* pList, const nn::gfx::ChannelMaskState& state) { Keep("BindChannelMaskState", pList, &state); }
void BindMultisampleState(NativeCommandList* pList, const nn::gfx::MultisampleState& state) { Keep("BindMultisampleState", pList, &state); }
void BindPolygonState(NativeCommandList* pList, const nn::gfx::PolygonState& state) { Keep("BindPolygonState", pList, &state); }
void BindDepthStencilState(NativeCommandList* pList, const nn::gfx::DepthStencilTestState& state) {
    Keep("BindDepthStencilState", pList, &state);
}
void SetBlendColor(NativeCommandList* pList, const f32 rgba[4]) { Keep("SetBlendColor", pList, rgba); }
void SetStencil(NativeCommandList* pList, nn::gfx::Face faces, nn::gfx::StencilValue which, s32 value) {
    Keep("SetStencil", pList, faces, which, value);
}
void SetPolygonOffsetClamp(NativeCommandList* pList, f32 factor, f32 units, f32 clamp) {
    Keep("SetPolygonOffsetClamp", pList, factor, units, clamp);
}
void SetDepthClamp(NativeCommandList* pList, bool enable) { Keep("SetDepthClamp", pList, enable); }
void SetRasterizerDiscard(NativeCommandList* pList, bool enable) { Keep("SetRasterizerDiscard", pList, enable); }
void SetPrimitiveRestart(NativeCommandList* pList, bool enable, s32 index) { Keep("SetPrimitiveRestart", pList, enable, index); }
void BindVertexAttribs(NativeCommandList* pList, s32 first, s32 count, const nn::gfx::VertexAttribState* pAttribs) {
    Keep("BindVertexAttribs", pList, first, count, pAttribs);
}
void BindVertexStreams(NativeCommandList* pList, s32 first, s32 count, const nn::gfx::VertexStreamState* pStreams) {
    Keep("BindVertexStreams", pList, first, count, pStreams);
}
void BindVertexBuffers(NativeCommandList* pList, s32 first, s32 count, const nn::gfx::BufferRange* pRanges) {
    Keep("BindVertexBuffers", pList, first, count, pRanges[0].address, pRanges[0].size);  // (the first's: the array is the caller's local)
}
void BindUniformBuffer(NativeCommandList* pList, nn::gfx::ProgramStage stage, s32 slot, u64 address, u64 size) {
    Keep("BindUniformBuffer", pList, stage, slot, address, size);
}
void BindStorageBuffer(NativeCommandList* pList, nn::gfx::ProgramStage stage, s32 slot, u64 address, u64 size) {
    Keep("BindStorageBuffer", pList, stage, slot, address, size);
}
void BindTextures(NativeCommandList* pList, nn::gfx::ProgramStage stage, s32 first, s32 count,
                  const nn::gfx::DescriptorHandle* pDeferred, const nn::gfx::DescriptorHandle* pHandles) {
    Keep("BindTextures", pList, stage, first, count, pDeferred, pHandles);
}
void BindImages(NativeCommandList* pList, nn::gfx::ProgramStage stage, s32 first, s32 count, const nn::gfx::DescriptorHandle* pDeferred,
                const nn::gfx::DescriptorHandle* pHandles) {
    Keep("BindImages", pList, stage, first, count, pDeferred, pHandles);
}
void PushConstants(NativeCommandList* pList, nn::gfx::ProgramStage stage, u32 offset, u32 size, const void* pData) {
    Keep("PushConstants", pList, stage, offset, size, pData);
}
void DrawArrays(NativeCommandList* pList, nn::gfx::DrawPrimitive primitive, s32 first, s32 count, s32 baseInstance, s32 instanceCount) {
    Keep("DrawArrays", pList, primitive, first, count, baseInstance, instanceCount);
}
void DrawElements(NativeCommandList* pList, nn::gfx::DrawPrimitive primitive, nn::gfx::IndexType indexType, s32 count, s32 baseVertex,
                  s32 baseInstance, s32 instanceCount, u64 indexAddress) {
    Keep("DrawElements", pList, primitive, indexType, count, baseVertex, baseInstance, instanceCount, indexAddress);
}
void DrawElementsIndirect(NativeCommandList* pList, nn::gfx::DrawPrimitive primitive, nn::gfx::IndexType indexType, u64 indexAddress,
                          u64 indirectAddress) {
    Keep("DrawElementsIndirect", pList, primitive, indexType, indexAddress, indirectAddress);
}
void DrawMeshTasks(NativeCommandList* pList, s32 first, s32 count) { Keep("DrawMeshTasks", pList, first, count); }
void DrawMeshTasksIndirect(NativeCommandList* pList, u64 indirectAddress) { Keep("DrawMeshTasksIndirect", pList, indirectAddress); }
void DispatchCompute(NativeCommandList* pList, s32 x, s32 y, s32 z) { Keep("DispatchCompute", pList, x, y, z); }
void DispatchComputeIndirect(NativeCommandList* pList, u64 indirectAddress) { Keep("DispatchComputeIndirect", pList, indirectAddress); }

void RegisterTexture(s32 id, const Texture* pTexture, const TextureView* pView) {
    using namespace nn::test::gpu;
    s_TextureRegistrations++;
    if (id < 0 || id >= kDescriptors || pTexture == nullptr) return;
    s_Descriptors[id] = {pTexture->GetSerial(), pTexture->GetGpuAddress(), pView != nullptr, pView != nullptr ? *pView : TextureView{}};
}
vk::Image* TextureMade(const Texture& texture, const char* pMaker, const TextureContent&) {
    nn::test::gpu::s_Textures.made++;
    nn::test::gpu::s_pTextureMaker = pMaker;
    return reinterpret_cast<vk::Image*>(texture.GetSerial() << 4);   // (only told apart)
}
void Present(NativeQueue*, const Texture& texture, const s32 (&)[4]) { Keep("Present", nullptr, &texture); }
bool ShowsImageOf(const Texture&, const Texture&) { return true; }
void TextureEnded(const Texture& texture) {
    nn::test::gpu::s_Textures.ended++;
    nn::test::gpu::s_Textures.pEndedImage = texture.GetImage();
}
void RegisterSampler(s32, const nn::gfx::SamplerState&) {}
void WriteTexels(const Texture*, const TextureView*, const nn::gfx::CopyRegion&, const u8*) {}
void ReadTexels(const Texture*, const TextureView*, const nn::gfx::CopyRegion&, u8*) {}
Program* CreateProgram(s32 count, const nn::gfx::ShaderStageCode*) {
    if (count < 0 || count > 6) return nullptr;
    nn::test::gpu::s_Programs++;
    return reinterpret_cast<Program*>(static_cast<uptr>(0x1000 + count));
}
void PrepareProgram(Program* pProgram, s32 count, const nn::gfx::VertexAttribState* pAttributes) {
    nn::test::gpu::s_Prepared = {.count = nn::test::gpu::s_Prepared.count + 1, .pProgram = pProgram};
    for (s32 i = 0; i < count && i < 16; ++i) nn::test::gpu::s_Prepared.formats[i] = pAttributes[i].format;
}
void ReleaseProgram(Program* pProgram) { nn::test::gpu::s_Programs -= pProgram != nullptr; }

}  // namespace vk
