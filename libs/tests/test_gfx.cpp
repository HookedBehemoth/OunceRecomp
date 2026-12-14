#include <cstring>
#include "test_resource_backend.h"

#include "nn/gfx/gfx_Buffer.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/gfx/gfx_GpuAddress.h"
#include "nn/gfx/gfx_MemoryPool.h"
#include "nn/gfx/gfx_Queue.h"
#include "nn/gfx/gfx_ResTextureFile.h"
#include "nn/gfx/gfx_ResourceBackend.h"
#include "nn/gfx/gfx_Shader.h"
#include "nn/gfx/gfx_State.h"
#include "nn/gfx/gfx_Texture.h"
#include "nn/gfx/gfx_VulkanShim.h"
#include "test_harness.h"

namespace {

class MockBackend final : public nn::gfx::CommandBufferBackend {
public:
    s32 blendBinds = 0;
    s32 depthBoundsCalls = 0;
    s32 sampleMaskCalls = 0;
    bool depthClamp = false;
    bool rasterDiscard = false;
    bool conservativeRaster = false;
    const void* boundProgram = nullptr;
    u32 boundStageBits = 0;
    u32 lastUboStage = 0;
    s32 lastUboSlot = -1;
    u64 lastUboAddr = 0;
    usize lastUboSize = 0;
    s32 drawCalls = 0;
    s32 beginRenderingCalls = 0;
    s32 endRenderingCalls = 0;
    s32 beginSecondaryCalls = 0;
    s32 viewportCalls = 0;
    s32 scissorCalls = 0;
    s32 indirectDrawCalls = 0;
    s32 meshDrawCalls = 0;
    s32 pushConstantCalls = 0;
    s32 deferredTexCalls = 0;
    s32 shadingRateCalls = 0;
    s32 barrierCalls = 0;
    s32 eventCalls = 0;
    s32 clearCalls = 0;
    s32 copyCalls = 0;
    u32 lastBarrierBits = 0;
    u32 lastRecordingMode = 0;
    const void* lastCmd = nullptr;
    s32 counterResets = 0;
    s32 instancedDraws = 0;
    s32 counterReports = 0;
    u32 lastCounterType = ~0u;
    u64 lastCounterAddress = 0;

    void BindBlendState(NvnCommandBufferObject*, const nn::gfx::BlendTargetState*) override { ++blendBinds; }
    void BindChannelMaskState(NvnCommandBufferObject*, const NvnChannelMaskStateObject*) override {}
    void CopyTextureToBuffer(NvnCommandBufferObject*, const NvnTextureObject*, const NvnTextureViewObject*, const nn::gfx::CopyRegion*, u64, u32) override {}
    void CopyBufferToTexture(NvnCommandBufferObject*, u64, const NvnTextureObject*, const NvnTextureViewObject*, const nn::gfx::CopyRegion*, u32) override {}
    void BindColorState(NvnCommandBufferObject*, const NvnColorStateObject*) override {}
    void SetBlendColor(NvnCommandBufferObject*, const f32*) override {}

    void BindDepthStencilState(NvnCommandBufferObject*, const NvnDepthStencilStateObject*) override {}
    void SetStencilValueMask(NvnCommandBufferObject*, u32, u32) override {}
    void SetStencilMask(NvnCommandBufferObject*, u32, u32) override {}
    void SetStencilRef(NvnCommandBufferObject*, u32, u32) override {}
    void SetDepthBounds(NvnCommandBufferObject*, bool, f32, f32) override { ++depthBoundsCalls; }

    void BindPolygonState(NvnCommandBufferObject*, const NvnPolygonStateObject*) override {}
    void SetPolygonOffsetClamp(NvnCommandBufferObject*, f32, f32, f32) override {}
    void BindMultisampleState(NvnCommandBufferObject*, const NvnMultisampleStateObject*) override {}
    void SetSampleMask(NvnCommandBufferObject*, u32) override { ++sampleMaskCalls; }
    void SetDepthClamp(NvnCommandBufferObject*, bool enable) override { depthClamp = enable; }
    void SetRasterizerDiscard(NvnCommandBufferObject*, bool enable) override { rasterDiscard = enable; }
    void SetConservativeRasterEnable(NvnCommandBufferObject*, bool enable) override { conservativeRaster = enable; }

    void BindProgram(NvnCommandBufferObject*, const NvnProgramObject* pProgram, u32 nvnStageBits) override {
        boundProgram = pProgram;
        boundStageBits = nvnStageBits;
    }
    void BindVertexAttribState(NvnCommandBufferObject*, s32, const NvnVertexAttribStateObject*) override {}
    void BindVertexStreamState(NvnCommandBufferObject*, s32, const NvnVertexStreamStateObject*) override {}
    void BindVertexBuffer(NvnCommandBufferObject*, s32, u64, usize) override {}
    void BindUniformBuffer(NvnCommandBufferObject*, u32 nvnStage, s32 slot, u64 address, usize size) override {
        lastUboStage = nvnStage;
        lastUboSlot = slot;
        lastUboAddr = address;
        lastUboSize = size;
    }
    void BindStorageBuffer(NvnCommandBufferObject*, u32, s32, u64, usize) override {}
    u64 GetTextureHandle(const nn::gfx::Device*, u32 texId, u32 sampId) override {
        return (static_cast<u64>(sampId) << 32) | texId;
    }
    void BindTexture(NvnCommandBufferObject*, u32, s32, u64) override {}
    void DrawElementsInstanced(NvnCommandBufferObject*, u32, u32, u64, s32, s32, s32, s32) override { ++drawCalls; }
    void DrawArraysInstanced(NvnCommandBufferObject*, u32, s32, s32, s32, s32) override { ++instancedDraws; }

    void BeginRendering(NvnCommandBufferObject*, const nn::gfx::RenderingInfo&) override { ++beginRenderingCalls; }
    void EndRendering(NvnCommandBufferObject*) override { ++endRenderingCalls; }
    void BeginSecondary(NvnCommandBufferObject*, const nn::gfx::SecondaryInheritanceInfo& info) override {
        ++beginSecondaryCalls;
        lastRecordingMode = info.recordingMode;
    }
    void EndSecondary(NvnCommandBufferObject*) override {}
    void SetViewport(NvnCommandBufferObject*, s32, s32, s32, s32) override { ++viewportCalls; }
    void SetScissor(NvnCommandBufferObject*, s32, s32, s32, s32) override { ++scissorCalls; }
    void DrawElementsIndirect(NvnCommandBufferObject*, u32, u32, u64, u64) override { ++indirectDrawCalls; }
    void DrawMeshTasks(NvnCommandBufferObject*, u32, u32) override { ++meshDrawCalls; }
    void DrawMeshTasksIndirect(NvnCommandBufferObject*, u64) override { ++meshDrawCalls; }
    void CopyTextureToTexture(NvnCommandBufferObject*, const NvnTextureObject*, const NvnTextureViewObject*, const nn::gfx::CopyRegion*,
                              const NvnTextureObject*, const NvnTextureViewObject*, const nn::gfx::CopyRegion*, u32) override {
        ++copyCalls;
    }
    void ClearColor(NvnCommandBufferObject*, s32, const f32*, u32) override { ++clearCalls; }
    void ClearBuffer(NvnCommandBufferObject*, u64, u64, u32) override { ++clearCalls; }
    void PushComputeConstants(NvnCommandBufferObject*, u32, s32, u32, const void*) override { ++pushConstantCalls; }
    void BindTexturesDeferred(NvnCommandBufferObject*, u32, s32, s32, const u64*) override { ++deferredTexCalls; }
    void BindShadingRateImage(NvnCommandBufferObject*, const NvnTextureObject*, u32) override { ++shadingRateCalls; }
    void ShadingRateImagePalette(NvnCommandBufferObject*, u32, u32, const void*) override { ++shadingRateCalls; }
    void Barrier(NvnCommandBufferObject*, u32 bits) override {
        ++barrierCalls;
        lastBarrierBits = bits;
    }
    void SignalEvent(NvnCommandBufferObject*, NvnEventObject*, u32, u32, u32, u32) override { ++eventCalls; }
    void WaitEvent(NvnCommandBufferObject*, NvnEventObject*, u32, u32) override { ++eventCalls; }
    void ResetCounter(NvnCommandBufferObject* pCmd) override { ResetCounter(pCmd, 1); }
    void ResetCounter(NvnCommandBufferObject* pCmd, u32 type) override {
        lastCmd = pCmd;
        ++counterResets;
        lastCounterType = type;
    }
    void ReportCounter(NvnCommandBufferObject* pCmd, u64 address) override { ReportCounter(pCmd, 1, address); }
    void ReportCounter(NvnCommandBufferObject* pCmd, u32 type, u64 address) override {
        lastCmd = pCmd;
        ++counterReports;
        lastCounterType = type;
        lastCounterAddress = address;
    }
};

class MockResourceBackend final : public nn::gfx::ResourceBackend {
public:
        TEST_RESOURCE_BACKEND_NVN_PROCS
public:
    s32 queueSubmits = 0;
    s32 syncWaits = 0;
    s32 texRegistrations = 0;

    u32 GetDeviceInteger(const nn::gfx::Device*, u32) override { return 256; }
    u64 GetTextureHandle(const nn::gfx::Device*, s32 tex, s32 samp) override {
        return (static_cast<u64>(samp) << 32) | static_cast<u32>(tex);
    }
    u64 GetImageHandle(const nn::gfx::Device*, s32 tex) override { return static_cast<u64>(tex); }

    void MemoryPoolFinalize(NvnMemoryPoolObject*) override {}
    nn::gfx::NvnMemoryPoolFlags MemoryPoolGetFlags(NvnMemoryPoolObject*) override { return nn::gfx::NvnMemoryPoolFlags::None; }
    void MemoryPoolFlushMappedRange(NvnMemoryPoolObject*, s64, u64) override {}
    void MemoryPoolInvalidateMappedRange(NvnMemoryPoolObject*, s64, u64) override {}

    void BufferInit(NvnBufferObject*, const nn::gfx::Device*, NvnMemoryPoolObject*, s64, u64) override {}
    void BufferFinalize(NvnBufferObject*) override {}
    u64 BufferGetAddress(const NvnBufferObject*) override { return 0x20000; }
    void* BufferMap(const NvnBufferObject*) override { return nullptr; }
    void BufferFlushMappedRange(const NvnBufferObject*, s64, u64) override {}
    void BufferInvalidateMappedRange(const NvnBufferObject*, s64, u64) override {}

    void TextureCalcSizes(const nn::gfx::Device*, const nn::gfx::TextureDesc&, u64* pSize, u64* pAlign, u64*, u32*) override {
        if (pSize) *pSize = 4096;
        if (pAlign) *pAlign = 256;
    }
    bool TextureInit(NvnTextureObject*, const nn::gfx::Device*, const nn::gfx::TextureDesc&, NvnMemoryPoolObject*, s64) override { return true; }
    void TextureFinalize(NvnTextureObject*) override {}
    void TextureBuilderFill(NvnTextureBuilderObject*, const nn::gfx::Device*, const nn::gfx::TextureDesc&) override {}
    nn::gfx::NvnTextureTarget TextureGetTarget(const NvnTextureObject*) override { return nn::gfx::NvnTextureTarget::Target2d; }
    s32 TextureGetWidth(const NvnTextureObject*) override { return 64; }
    s32 TextureGetHeight(const NvnTextureObject*) override { return 64; }
    s32 TextureGetDepth(const NvnTextureObject*) override { return 1; }
    nn::gfx::NvnFormat TextureGetFormat(const NvnTextureObject*) override { return nn::gfx::NvnFormat::Rgba8; }
    nn::gfx::NvnTextureFlags TextureGetFlags(const NvnTextureObject*) override { return nn::gfx::NvnTextureFlags::None; }
    u64 TextureGetAddress(const NvnTextureObject*) override { return 0x30000; }
    void TextureWriteTexels(const NvnTextureObject*, const NvnTextureViewObject*, const nn::gfx::CopyRegion*, const void*) override {}
    void TextureReadTexels(const NvnTextureObject*, const NvnTextureViewObject*, const nn::gfx::CopyRegion*, void*) override {}
    void TextureFlushTexels(const NvnTextureObject*, const NvnTextureViewObject*, const nn::gfx::CopyRegion*) override {}
    void TextureInvalidateTexels(const NvnTextureObject*, const NvnTextureViewObject*, const nn::gfx::CopyRegion*) override {}
    void MemoryPoolBuilderFill(NvnMemoryPoolBuilderObject*, NvnDeviceObject*, void*, u64,
                               nn::gfx::NvnMemoryPoolFlags) override {}
    void MemoryPoolBuilderSet(NvnMemoryPoolBuilderObject*, NvnDeviceObject*, nn::gfx::NvnMemoryPoolFlags, void*, u64) override {}
    void* MemoryPoolMap(NvnMemoryPoolObject*) override { return nullptr; }
    bool MemoryPoolInitialize(NvnMemoryPoolObject*, const NvnMemoryPoolBuilderObject*) override { return true; }
    void BufferBuilderFill(NvnBufferBuilderObject*, NvnDeviceObject*, NvnMemoryPoolObject*, s64, u64) override {}
    bool BufferInitialize(NvnBufferObject*, const NvnBufferBuilderObject*) override { return true; }

    void TextureViewSetDefaults(NvnTextureViewObject*) override {}
    void TextureViewSetTarget(NvnTextureViewObject*, u32) override {}
    void TextureViewSetFormat(NvnTextureViewObject*, nn::gfx::NvnFormat) override {}
    void TextureViewSetLevels(NvnTextureViewObject*, s32, s32) override {}
    void TextureViewSetLayers(NvnTextureViewObject*, s32, s32) override {}
    void TextureViewSetSwizzle(NvnTextureViewObject*, u32, u32, u32, u32) override {}
    void TextureViewSetDepthStencilMode(NvnTextureViewObject*, u32) override {}
    bool TextureViewGetLevels(const NvnTextureViewObject*, s32*, s32*) override { return true; }
    bool TextureViewGetLayers(const NvnTextureViewObject*, s32*, s32*) override { return true; }
    bool TextureViewGetTarget(const NvnTextureViewObject*, nn::gfx::NvnTextureTarget*) override { return true; }

    bool SamplerInit(NvnSamplerObject*, const nn::gfx::Device*, const nn::gfx::SamplerDesc&) override { return true; }
    void SamplerFinalize(NvnSamplerObject*) override {}
    void RegisterTexture(NvnTexturePoolObject*, s32, const NvnTextureObject*, const NvnTextureViewObject*) override { ++texRegistrations; }
    void RegisterSampler(NvnSamplerPoolObject*, s32, const NvnSamplerObject*) override {}

    bool ProgramInit(NvnProgramObject*, const nn::gfx::Device*) override { return true; }
    void ProgramFinalize(NvnProgramObject*) override {}
    bool ProgramSetShaders(NvnProgramObject*, s32, const NvnShaderData*) override { return true; }
    bool ProgramSetShadersExt(NvnProgramObject*, s32, const void*) override { return true; }
    void ProgramBuilderSetDefaults(NvnProgramBuilderObject*) override {}
    void ProgramBuilderSetDevice(NvnProgramBuilderObject*, NvnDeviceObject*) override {}
    void ProgramBuilderSetShaders(NvnProgramBuilderObject*, s32, const NvnShaderData*) override {}
    u8 ProgramInitializeFromBuilder(NvnProgramObject*, const NvnProgramBuilderObject*) override { return 1; }
    void MemoryPoolBuilderSetDevice(NvnMemoryPoolBuilderObject*, NvnDeviceObject*) override {}
    void MemoryPoolBuilderSetDefaults(NvnMemoryPoolBuilderObject*) override {}
    void MemoryPoolBuilderSetFlags(NvnMemoryPoolBuilderObject*, nn::gfx::NvnMemoryPoolFlags) override {}
    void MemoryPoolBuilderSetStorage(NvnMemoryPoolBuilderObject*, void*, u64) override {}

    void QueueSubmitCommands(NvnQueueObject*, s32, const u64*) override { ++queueSubmits; }
    void QueueFlush(NvnQueueObject*) override {}
    void QueueFinish(NvnQueueObject*) override {}
    void QueueFenceSync(NvnQueueObject*, NvnSyncObject*, u32, u32) override {}
    u32 SyncWait(const NvnSyncObject*, u64) override {
        ++syncWaits;
        return 1;
    }
};

void TestEnumConversions() {
    NN_TEST_CHECK(nn::gfx::ToNvnPrimitive(nn::gfx::PrimitiveTopology_TriangleList) == 4u);
    NN_TEST_CHECK(nn::gfx::ToNvnIndexType(nn::gfx::IndexFormat_Uint32) == 2u);
    NN_TEST_CHECK(nn::gfx::ToNvnShaderStage(nn::gfx::ShaderStage_Vertex) == 0u);
    NN_TEST_CHECK(nn::gfx::ToNvnShaderStage(nn::gfx::ShaderStage_Pixel) == 1u);
    NN_TEST_CHECK(nn::gfx::ToNvnShaderStage(nn::gfx::ShaderStage_Compute) == 5u);
    NN_TEST_CHECK(nn::gfx::ToNvnShaderStageBits(nn::gfx::ShaderStageBit_Vertex | nn::gfx::ShaderStageBit_Pixel) == 0x3u);
}

void TestCommandBuffer() {
    MockBackend backend;
    nn::gfx::CommandBuffer cmd;
    cmd.SetBackend(&backend);

    nn::gfx::BlendTargetState targets[2] = {{1}, {2}};
    nn::gfx::BlendState blend;
    blend.SetTargets(targets, 2);
    cmd.SetBlendState(&blend);
    NN_TEST_CHECK(backend.blendBinds == 2);

    nn::gfx::DepthStencilState depth;
    cmd.SetDepthStencilState(&depth);
    NN_TEST_CHECK(backend.depthBoundsCalls == 1);

    nn::gfx::RasterizerState raster;
    cmd.SetRasterizerState(&raster);
    NN_TEST_CHECK(backend.depthClamp);
    NN_TEST_CHECK(backend.rasterDiscard);
    NN_TEST_CHECK(!backend.conservativeRaster);

    NvnProgramObject dummyProgram{};
    nn::gfx::Shader shader;
    shader.SetProgram(&dummyProgram, 0x13u, false);
    cmd.SetShader(&shader, nn::gfx::ShaderStageBit_Vertex);
    NN_TEST_CHECK(backend.boundProgram == &dummyProgram);
    NN_TEST_CHECK(backend.boundStageBits == 0x13u);

    shader.SetProgram(&dummyProgram, 0x13u, true);
    cmd.SetShader(&shader, nn::gfx::ShaderStageBit_Pixel);
    NN_TEST_CHECK(backend.boundStageBits == (1u << 1));

    nn::gfx::GpuAddress addr(0x1000u);
    addr.Offset(0x40);
    cmd.SetConstantBuffer(3, nn::gfx::ShaderStage_Pixel, addr, 0x200);
    NN_TEST_CHECK(backend.lastUboStage == 1u);
    NN_TEST_CHECK(backend.lastUboSlot == 3);
    NN_TEST_CHECK(backend.lastUboAddr == 0x1040u);
    NN_TEST_CHECK(backend.lastUboSize == 0x200u);

    cmd.DrawIndexed(nn::gfx::PrimitiveTopology_TriangleList, nn::gfx::IndexFormat_Uint32, addr, 36, 4, 0, 0);
    NN_TEST_CHECK(backend.drawCalls == 1);

    // Pass scoping, secondary inheritance, and new command ops
    nn::gfx::RenderingInfo rendering;
    rendering.colorAttachmentCount = 1;
    rendering.colorAttachments[0].loadOp = nn::gfx::LoadOp_Clear;
    cmd.BeginRendering(rendering);
    cmd.SetViewport(0, 0, 1280, 720);
    cmd.SetScissor(0, 0, 1280, 720);
    cmd.DrawElementsIndirect(nn::gfx::PrimitiveTopology_TriangleList, nn::gfx::IndexFormat_Uint32, addr, addr);
    cmd.DrawMeshTasks(0, 4);
    cmd.DrawMeshTasksIndirect(addr.GetValue());
    cmd.EndRendering();
    NN_TEST_CHECK(backend.beginRenderingCalls == 1);
    NN_TEST_CHECK(backend.endRenderingCalls == 1);
    NN_TEST_CHECK(backend.viewportCalls == 1);
    NN_TEST_CHECK(backend.scissorCalls == 1);
    NN_TEST_CHECK(backend.indirectDrawCalls == 1);
    NN_TEST_CHECK(backend.meshDrawCalls == 2);

    nn::gfx::SecondaryInheritanceInfo sec;
    sec.recordingMode = 2;
    cmd.BeginSecondary(sec);
    cmd.EndSecondary();
    NN_TEST_CHECK(backend.beginSecondaryCalls == 1);
    NN_TEST_CHECK(backend.lastRecordingMode == 2u);

    const u64 texHandle = 42;
    const u32 pushData = 1;
    const f32 clearColor[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    const nn::gfx::CopyRegion region{0, 0, 0, 16, 16, 1};
    cmd.PushComputeConstants(0, 0, sizeof(pushData), &pushData);
    cmd.BindTexturesDeferred(4, 0, 1, &texHandle);
    cmd.BindShadingRateImage(nullptr, 0);
    cmd.ShadingRateImagePalette(0, 0, nullptr);
    cmd.ClearColor(0, clearColor, nn::gfx::ClearColorMask_Rgba);
    cmd.ClearBuffer(addr.GetValue(), 64, 0);
    cmd.CopyTextureToTexture(nullptr, nullptr, &region, nullptr, nullptr, &region, 0);
    cmd.Barrier(nn::gfx::BarrierBit_OrderFragments | nn::gfx::BarrierBit_InvalidateTexture);
    cmd.SignalEvent(nullptr, 0, 2, 0, 1);
    cmd.WaitEvent(nullptr, 0, 1);
    NN_TEST_CHECK(backend.pushConstantCalls == 1);
    NN_TEST_CHECK(backend.deferredTexCalls == 1);
    NN_TEST_CHECK(backend.shadingRateCalls == 2);
    NN_TEST_CHECK(backend.clearCalls == 2);
    NN_TEST_CHECK(backend.copyCalls == 1);
    NN_TEST_CHECK(backend.barrierCalls == 1);
    NN_TEST_CHECK(backend.lastBarrierBits == (nn::gfx::BarrierBit_OrderFragments | nn::gfx::BarrierBit_InvalidateTexture));
    NN_TEST_CHECK(backend.eventCalls == 2);
}

// The game's own command buffer holds no backend of libs': its calls go through the default one, to its NVN object
void TestGameCommandBuffer() {
    MockBackend backend;
    nn::gfx::SetDefaultCommandBackend(&backend);
    NvnCommandBufferObject nvnCommandBuffer{};
    nn::gfx::CommandBuffer cmd;
    cmd.SetNativeCommandBuffer(&nvnCommandBuffer);

    nn::gfx::RasterizerState raster;
    cmd.SetRasterizerStateOfGame(&raster);
    NN_TEST_CHECK(backend.depthClamp && backend.rasterDiscard && !backend.conservativeRaster);
    NN_TEST_CHECK(backend.sampleMaskCalls == 0);

    NvnProgramObject program{};
    nn::gfx::Shader shader;
    shader.SetProgram(&program, 0x13u, true);
    cmd.SetShaderOfGame(&shader, 0x1ffu);   // nvn_stage_bits_from_g3d: every stage
    NN_TEST_CHECK(backend.boundProgram == &program && backend.boundStageBits == 0x1ffu);
    cmd.SetShaderOfGame(nullptr, nn::gfx::ShaderStageBit_Pixel | (1u << 1) | (1u << 7));
    NN_TEST_CHECK(backend.boundProgram == nullptr && backend.boundStageBits == ((1u << 1) | (1u << 3) | (1u << 6)));

    const nn::gfx::GpuAddress address(0x2000u, 7u);
    cmd.BeginQuery(nn::gfx::QueryTarget::SamplesPassed);
    NN_TEST_CHECK(backend.counterResets == 1 && backend.lastCounterType == 1u && backend.lastCmd == &nvnCommandBuffer);
    cmd.BeginQuery(nn::gfx::QueryTarget::PixelShaderInvocations);
    NN_TEST_CHECK(backend.counterResets == 2 && backend.lastCounterType == 8u);
    cmd.BeginQuery(nn::gfx::QueryTarget::ComputeShaderInvocations);   // NVN has no such counter: nothing
    NN_TEST_CHECK(backend.counterResets == 2);
    cmd.EndQuery(address, nn::gfx::QueryTarget::GeometryShaderPrimitives);
    NN_TEST_CHECK(backend.counterReports == 1 && backend.lastCounterType == 10u && backend.lastCounterAddress == 0x2000u);
    cmd.EndQuery(address, nn::gfx::QueryTarget::ComputeShaderInvocations);
    NN_TEST_CHECK(backend.counterReports == 1);
    cmd.WriteTimestamp(nn::gfx::GpuAddress(0x3010u));
    NN_TEST_CHECK(backend.counterReports == 2 && backend.lastCounterType == 0u && backend.lastCounterAddress == 0x3010u);

    cmd.SetConstantBufferOfGame(2, nn::gfx::ShaderStage_Pixel, nn::gfx::GpuAddress(0x4000u), 0x90);
    NN_TEST_CHECK(backend.lastUboStage == 1u && backend.lastUboSlot == 2 && backend.lastUboAddr == 0x4000u &&
                  backend.lastUboSize == 0x90u);
    nn::gfx::DepthStencilState depth;
    cmd.SetDepthStencilStateOfGame(&depth);   // depth bounds off: the state does not keep them
    NN_TEST_CHECK(backend.depthBoundsCalls == 1);
    cmd.DrawOfGame(nn::gfx::PrimitiveTopology_TriangleStrip, 4, 0, 3, 0);
    NN_TEST_CHECK(backend.instancedDraws == 1);

    nn::gfx::SetDefaultCommandBackend(nullptr);
}

void TestResourceBackendAndQueue() {
    MockResourceBackend res;
    nn::gfx::SetResourceBackend(&res);

    u64 size = 0;
    u64 align = 0;
    nn::gfx::Texture::CalcSizes(nullptr, nn::gfx::TextureDesc{}, &size, &align);
    NN_TEST_CHECK(size == 4096u);
    NN_TEST_CHECK(align == 256u);

    nn::gfx::RegisterTexture(nullptr, 7, nullptr, nullptr);
    NN_TEST_CHECK(res.texRegistrations == 1);
    NN_TEST_CHECK(nn::gfx::GetTextureHandle(nullptr, 7, 3) == ((3ull << 32) | 7ull));
    NN_TEST_CHECK(nn::gfx::Buffer::GetAddress(nullptr) == 0x20000u);

    const u64 cmdHandle = 0x1234;
    nn::gfx::Queue queue(nullptr);
    queue.SubmitCommands(1, &cmdHandle);
    NN_TEST_CHECK(res.queueSubmits == 1);
    NN_TEST_CHECK(nn::gfx::Sync::Wait(nullptr, ~0ull) == 1u);
    NN_TEST_CHECK(res.syncWaits == 1);

    nn::gfx::SetResourceBackend(nullptr);
}

// A texture file's relocation (ResTextureFile::ResCast): the table's two sections, the first based on the file, the
// second on its own pointer; null offsets and padding stay; a second cast changes nothing
void TestResTextureFileRelocation() {
    alignas(8) static u8 file[0x200] = {};
    alignas(8) static u8 other[0x40] = {};
    auto put32 = [](u32 at, u32 v) { std::memcpy(file + at, &v, sizeof v); };
    auto put64 = [](u32 at, u64 v) { std::memcpy(file + at, &v, sizeof v); };
    auto get64 = [](u32 at) { u64 v; std::memcpy(&v, file + at, sizeof v); return v; };
    put32(0x18, 0x100);         // the relocation table
    put32(0x20, 0x2020584e);    // 'NX  '
    put32(0x24, 1);
    put64(0x28, 0x40);          // the textures' table
    put64(0x40, 0x60);          // texture 0
    put64(0x48, 0x1234);        // (padding: kept)
    put64(0x50, 0);             // null: kept
    put64(0x58, 0x8);           // in the second section's space
    put32(0x100, 0x544c4552);   // 'RELT'
    put32(0x104, 0x100);
    put32(0x108, 2);
    const u64 otherBase = reinterpret_cast<u64>(other);
    // sections (+0x110, 0x18 each): {base, position, size, first entry, entries}
    put64(0x110, 0);
    put32(0x118, 0);
    put32(0x11c, 0x100);
    put32(0x120, 0);
    put32(0x124, 2);
    put64(0x128, otherBase + 0x10);
    put32(0x130, 0x10);
    put32(0x134, 0x30);
    put32(0x138, 2);
    put32(0x13c, 1);
    // entries (+0x140, 8 each): {position, structs, offsets, padding}
    const u8 entries[3][8] = {{0x28, 0, 0, 0, 1, 0, 1, 0}, {0x40, 0, 0, 0, 2, 0, 1, 1}, {0x58, 0, 0, 0, 1, 0, 1, 0}};
    std::memcpy(file + 0x140, entries, sizeof entries);

    const u64 base = reinterpret_cast<u64>(file);
    nn::gfx::ResTextureFile* pFile = nn::gfx::ResTextureFile::ResCast(file);
    NN_TEST_CHECK(reinterpret_cast<u64>(pFile) == base);
    NN_TEST_CHECK(pFile->fileHeader.IsRelocated());
    NN_TEST_CHECK(get64(0x28) == base + 0x40);
    NN_TEST_CHECK(get64(0x40) == base + 0x60);
    NN_TEST_CHECK(get64(0x48) == 0x1234);
    NN_TEST_CHECK(get64(0x50) == 0);
    NN_TEST_CHECK(get64(0x58) == otherBase + 0x8);
    NN_TEST_CHECK(pFile->textureCount == 1);
    NN_TEST_CHECK(reinterpret_cast<u64>(pFile->GetTextureInfo(0)) == base + 0x60);

    nn::gfx::ResTextureFile::ResCast(file);
    NN_TEST_CHECK(get64(0x40) == base + 0x60);
    NN_TEST_CHECK(get64(0x58) == otherBase + 0x8);
}

}  // namespace

int main() {
    TestEnumConversions();
    TestCommandBuffer();
    TestGameCommandBuffer();
    TestResourceBackendAndQueue();
    TestResTextureFileRelocation();
    return nn::test::g_Failures == 0 ? 0 : 1;
}
