#include "agl/agl_CubeMap.h"
#include "test_resource_backend.h"
#include "agl/agl_DisplayFrame.h"
#include "agl/agl_Draw.h"
#include "agl/agl_DrawContext.h"
#include "agl/agl_TexNameLock.h"
#include "agl/agl_OcclusionDepth.h"
#include "agl/agl_Parameter.h"
#include "agl/agl_PrimitiveShape.h"
#include "agl/agl_ViewFrustumCluster.h"
#include "engine/engine_Calls.h"
#include "engine/engine_System.h"
#include "nn/gfx/gfx_ResourceBackend.h"
#include "nn/gfx/gfx_Device.h"
#include "nn/gfx/gfx_VulkanShim.h"
#include "nn/os/os_Tick.h"
#include "test_harness.h"

void engine::NameGateList() {}
void engine::NameHeadList() {}
void engine::NameImmediateList() {}

// The engine functions the tested units declare (not called here)
void agl::ShaderProgram::Activate(JobHolder&) const {}
agl::TextureData* agl::AllocDynamicTexture(DynamicTextureAllocator*, JobHolder&, const DynamicTextureDesc&, u32) {
    return nullptr;
}
void agl::FreeDynamicTexture(DynamicTextureAllocator*, TextureData*) {}
void agl::RenderTargetDepth::ApplyTextureData(const TextureData*, u32, u32) {}
void agl::RenderTargetColor::ApplyTextureData(const TextureData*, u32, u32) {}
void agl::ApplyViewportScissor(const Viewport&, JobHolder&, const RenderBuffer&) {}
void agl::SetupRenderBuffer(const RenderBuffer&, JobHolder&, const Viewport&, u32, u32, const RenderBufferClearValues&) {}
void agl::RenderBuffer::End(JobHolder&) const {}
void agl::DrawState::Apply(JobHolder&) const {}
void agl::VertexArray::Bind(JobHolder&) const {}
void agl::IndexStream::Draw(JobHolder&) const {}
void agl::IndexStream::DrawInstanced(JobHolder&, s32, s32, u32) const {}

namespace {

s32 g_VkUboBinds = 0;

void MockVkBindUniform(nn::gfx::vk::VkCommandBuffer, u32, s32, u64, usize) {
    ++g_VkUboBinds;
}

void TestTextureHashAndUbo() {
    NN_TEST_CHECK(agl::CalcTextureNameHash("albedo") != 0u);
    NN_TEST_CHECK(agl::CalcTextureNameHash("albedo") == agl::CalcTextureNameHash("albedo"));
    NN_TEST_CHECK(agl::CalcTextureNameHash("albedo") != agl::CalcTextureNameHash("normal"));

    nn::gfx::vk::VulkanDispatch dispatch;
    dispatch.cmdBindUniformBuffer = &MockVkBindUniform;
    nn::gfx::vk::VulkanCommandBufferBackend vkBackend(&dispatch);

    nn::gfx::CommandBuffer cmd;
    cmd.SetBackend(&vkBackend);
    cmd.SetConstantBuffer(0, nn::gfx::ShaderStage_Vertex, nn::gfx::GpuAddress(0x1000u), 0x100);
    NN_TEST_CHECK(g_VkUboBinds == 1);
}

void TestPrimitiveShapes() {

    agl::PrimitiveVertex boxVerts[agl::PrimitiveBoxVertexCount] = {};
    agl::PrimitiveVertexBufferDesc boxDesc{};
    agl::BuildPrimitiveBoxVertices(boxVerts, &boxDesc);
    NN_TEST_CHECK(boxDesc.stride == agl::PrimitiveVertexStride);
    NN_TEST_CHECK(boxDesc.count == agl::PrimitiveBoxVertexCount);
    NN_TEST_CHECK(boxDesc.size == agl::PrimitiveBoxVertexBytes);
    NN_TEST_CHECK(boxVerts[0].normal[0].GetBits() == 0xbc00u);  // -1.0f

    u8 boxTris[agl::PrimitiveBoxTriangleIndexCount] = {};
    agl::PrimitiveIndexMeshDesc triDesc{};
    agl::BuildPrimitiveBoxTriangles(boxTris, &triDesc);
    NN_TEST_CHECK(triDesc.count == 36u && triDesc.indexSize == 1u && triDesc.primitive == agl::PrimitiveTopology::kTriangles);

    agl::PrimitiveVertex quadVerts[agl::PrimitiveQuadVertexCount] = {};
    agl::PrimitiveVertexBufferDesc quadDesc{};
    agl::BuildPrimitiveQuadVertices(quadVerts, &quadDesc);
    NN_TEST_CHECK(quadDesc.count == agl::PrimitiveQuadVertexCount && quadDesc.size == agl::PrimitiveQuadVertexBytes);
    NN_TEST_CHECK(quadVerts[3].position[0].GetBits() == 0x3800u && quadVerts[3].normal[2].GetBits() == 0x3c00u);
    u8 quadTris[agl::PrimitiveQuadTriangleIndexCount] = {};
    agl::PrimitiveIndexMeshDesc quadDescIdx{};
    agl::BuildPrimitiveQuadTriangles(quadTris, &quadDescIdx);
    NN_TEST_CHECK(quadDescIdx.count == 6u && quadTris[1] == 2u && quadTris[5] == 3u);

    u8 boxLines[agl::PrimitiveBoxLineIndexCount] = {};
    agl::PrimitiveIndexMeshDesc lineDesc{};
    agl::BuildPrimitiveBoxLines(boxLines, &lineDesc);
    NN_TEST_CHECK(lineDesc.count == 48u && lineDesc.primitive == agl::PrimitiveTopology::kLines);

    agl::PrimitiveVertex cylVerts[agl::PrimitiveCylinderVertexCount] = {};
    agl::PrimitiveVertexBufferDesc cylDesc{};
    agl::BuildPrimitiveCylinderVertices(cylVerts, &cylDesc);
    NN_TEST_CHECK(cylDesc.count == agl::PrimitiveCylinderVertexCount);
    NN_TEST_CHECK(cylVerts[0].position[1].GetBits() == 0x3800u && cylVerts[0].normal[1].GetBits() == 0x3c00u);

    u16 cylIdx[agl::PrimitiveCylinderMaxIndexCount] = {};
    agl::PrimitiveIndexMeshDesc cylTriDesc{};
    const u32 cylTriCount = agl::BuildPrimitiveCylinderIndices(false, 2u, cylIdx, agl::PrimitiveCylinderMaxIndexCount, &cylTriDesc);
    NN_TEST_CHECK(cylTriCount == cylTriDesc.count && cylTriCount == 96u);  // step 4 -> 8 sectors * (3 + 6 + 3)

    const agl::PrimitiveVertexArrayDesc vaBox = agl::BuildPrimitiveBoxVertexArray(boxDesc);
    NN_TEST_CHECK(vaBox.attribs[0].format == agl::PrimitiveFormat::kRGBA16F);
    NN_TEST_CHECK(vaBox.streams[0].stride == agl::PrimitiveVertexStride);

    const agl::PrimitiveVertexArrayDesc vaCyl = agl::BuildPrimitiveCylinderVertexArray(cylDesc);
    NN_TEST_CHECK(vaCyl.attribs[0].offset == 0u && vaCyl.attribs[1].offset == 6u);
    NN_TEST_CHECK(vaCyl.streams[0].stride == agl::PrimitiveVertexStride);
}

void TestViewFrustumCluster() {
    u32 lanes[16] = {};
    const u32 counters[3] = {0u, 5u, 0u};
    NN_TEST_CHECK(agl::GatherViewFrustumClusterCounters(counters, 3, lanes));
    NN_TEST_CHECK(lanes[1] == 5u);

    agl::ViewFrustumClusterParams in{};
    in.flags = agl::ViewFrustumClusterFlag::kGridEnabled | agl::ViewFrustumClusterFlag::kFixedDepthRange;
    in.maxZ = 24;
    in.sizeX = 16;
    in.sizeY = 9;
    in.types = 4u;
    in.nearLimit = 0.1f;
    in.farLimit = 100.0f;
    in.nearZ = 0.5f;
    in.farZ = 50.0f;
    in.tanHalfFovy = 0.5f;
    in.projScaleX = 2.0f;
    in.projScaleY = 4.0f;

    agl::ViewFrustumClusterHeader header{};
    const s32 z = agl::BuildViewFrustumClusterHeader(in, true, header);
    NN_TEST_CHECK(z >= 1 && z <= in.maxZ);
    NN_TEST_CHECK(header.sizeY == 9u);
    NN_TEST_CHECK(header.sizeX == 16u);
    NN_TEST_CHECK(header.sizeZ == static_cast<u32>(z));
    NN_TEST_CHECK(header.sizeXY == 144u);
    NN_TEST_NEAR(header.invSizeX, 1.0f / 16.0f, 1e-6f);
    NN_TEST_NEAR(header.invProjX, 0.5f, 1e-6f);
    NN_TEST_NEAR(header.invProjY, 0.25f, 1e-6f);

    // No lights -> collapses to 1x1x1
    agl::ViewFrustumClusterHeader emptyHeader{};
    const s32 zEmpty = agl::BuildViewFrustumClusterHeader(in, false, emptyHeader);
    NN_TEST_CHECK(zEmpty == 1);
    NN_TEST_CHECK(emptyHeader.sizeY == 1u && emptyHeader.sizeX == 1u);

    nn::util::MatrixRowMajor4x3f viewMtx{};
    viewMtx.m[0][0] = 1.0f;
    viewMtx.m[1][1] = 1.0f;
    viewMtx.m[2][2] = 1.0f;
    agl::ViewFrustumClusterUbo ubo{};
    agl::WriteViewFrustumClusterUbo(header, viewMtx, lanes, in.types, ubo);
    NN_TEST_NEAR(ubo.viewMatrix.m[0][0], 1.0f, 1e-6f);
    NN_TEST_CHECK(ubo.envObjNumArray[1] == 5u);

}

void TestDisplayFrameAndWindow() {
    static struct {
        u32 eventSignals = 0;
        u32 waitEvents = 0;
        u32 acquires = 0;
        u32 presents = 0;
        u32 crops = 0;
        u32 intervals = 0;
        u32 activeTexs = 0;
        u32 timestamps = 0;
        u32 windowInits = 0;
    } s_Log;

    struct MockCmdBackend final : nn::gfx::CommandBufferBackend {
        void BindBlendState(NvnCommandBufferObject*, const nn::gfx::BlendTargetState*) override {}
        void BindChannelMaskState(NvnCommandBufferObject*, const NvnChannelMaskStateObject*) override {}
        void CopyTextureToBuffer(NvnCommandBufferObject*, const NvnTextureObject*, const NvnTextureViewObject*, const nn::gfx::CopyRegion*, u64, u32) override {}
    void CopyBufferToTexture(NvnCommandBufferObject*, u64, const NvnTextureObject*, const NvnTextureViewObject*, const nn::gfx::CopyRegion*, u32) override {}
        void BindColorState(NvnCommandBufferObject*, const NvnColorStateObject*) override {}
        void SetBlendColor(NvnCommandBufferObject*, const f32*) override {}
        void BindDepthStencilState(NvnCommandBufferObject*, const NvnDepthStencilStateObject*) override {}
        void SetStencilValueMask(NvnCommandBufferObject*, u32, u32) override {}
        void SetStencilMask(NvnCommandBufferObject*, u32, u32) override {}
        void SetStencilRef(NvnCommandBufferObject*, u32, u32) override {}
        void SetDepthBounds(NvnCommandBufferObject*, bool, f32, f32) override {}
        void BindPolygonState(NvnCommandBufferObject*, const NvnPolygonStateObject*) override {}
        void SetPolygonOffsetClamp(NvnCommandBufferObject*, f32, f32, f32) override {}
        void BindMultisampleState(NvnCommandBufferObject*, const NvnMultisampleStateObject*) override {}
        void SetSampleMask(NvnCommandBufferObject*, u32) override {}
        void SetDepthClamp(NvnCommandBufferObject*, bool) override {}
        void SetRasterizerDiscard(NvnCommandBufferObject*, bool) override {}
        void SetConservativeRasterEnable(NvnCommandBufferObject*, bool) override {}
        void BindProgram(NvnCommandBufferObject*, const NvnProgramObject*, u32) override {}
        void BindVertexAttribState(NvnCommandBufferObject*, s32, const NvnVertexAttribStateObject*) override {}
        void BindVertexStreamState(NvnCommandBufferObject*, s32, const NvnVertexStreamStateObject*) override {}
        void BindVertexBuffer(NvnCommandBufferObject*, s32, u64, usize) override {}
        void BindUniformBuffer(NvnCommandBufferObject*, u32, s32, u64, usize) override {}
        void BindStorageBuffer(NvnCommandBufferObject*, u32, s32, u64, usize) override {}
        u64 GetTextureHandle(const nn::gfx::Device*, u32, u32) override { return 0; }
        void BindTexture(NvnCommandBufferObject*, u32, s32, u64) override {}
        void DrawElementsInstanced(NvnCommandBufferObject*, u32, u32, u64, s32, s32, s32, s32) override {}
        void WaitEvent(NvnCommandBufferObject*, NvnEventObject*, u32, u32) override { ++s_Log.waitEvents; }
    };
    struct MockResBackend final : nn::gfx::ResourceBackend {
        TEST_RESOURCE_BACKEND_NVN_PROCS
        u32 GetDeviceInteger(const nn::gfx::Device*, u32) override { return 0; }
        u64 GetTextureHandle(const nn::gfx::Device*, s32, s32) override { return 0; }
        u64 GetImageHandle(const nn::gfx::Device*, s32) override { return 0; }
        void MemoryPoolFinalize(NvnMemoryPoolObject*) override {}
        nn::gfx::NvnMemoryPoolFlags MemoryPoolGetFlags(NvnMemoryPoolObject*) override { return nn::gfx::NvnMemoryPoolFlags::None; }
        void MemoryPoolFlushMappedRange(NvnMemoryPoolObject*, s64, u64) override {}
        void MemoryPoolInvalidateMappedRange(NvnMemoryPoolObject*, s64, u64) override {}
        void BufferInit(NvnBufferObject*, const nn::gfx::Device*, NvnMemoryPoolObject*, s64, u64) override {}
        void BufferFinalize(NvnBufferObject*) override {}
        u64 BufferGetAddress(const NvnBufferObject*) override { return 0x8000; }
        void* BufferMap(const NvnBufferObject*) override { return nullptr; }
        void BufferFlushMappedRange(const NvnBufferObject*, s64, u64) override {}
        void BufferInvalidateMappedRange(const NvnBufferObject*, s64, u64) override {}
        void TextureCalcSizes(const nn::gfx::Device*, const nn::gfx::TextureDesc&, u64* pSize, u64* pAlign, u64*, u32*) override {
            if (pSize) *pSize = 0x1000;
            if (pAlign) *pAlign = 0x100;
        }
        bool TextureInit(NvnTextureObject*, const nn::gfx::Device*, const nn::gfx::TextureDesc&, NvnMemoryPoolObject*, s64) override { return true; }
        void TextureFinalize(NvnTextureObject*) override {}
        void TextureBuilderFill(NvnTextureBuilderObject*, const nn::gfx::Device*, const nn::gfx::TextureDesc&) override {}
        nn::gfx::NvnTextureTarget TextureGetTarget(const NvnTextureObject*) override { return nn::gfx::NvnTextureTarget::Target1d; }
        s32 TextureGetWidth(const NvnTextureObject*) override { return 0; }
        s32 TextureGetHeight(const NvnTextureObject*) override { return 0; }
        s32 TextureGetDepth(const NvnTextureObject*) override { return 0; }
        nn::gfx::NvnFormat TextureGetFormat(const NvnTextureObject*) override { return nn::gfx::NvnFormat::None; }
        nn::gfx::NvnTextureFlags TextureGetFlags(const NvnTextureObject*) override { return nn::gfx::NvnTextureFlags::None; }
        u64 TextureGetAddress(const NvnTextureObject*) override { return 0; }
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
        bool TextureViewGetLevels(const NvnTextureViewObject*, s32*, s32*) override { return false; }
        bool TextureViewGetLayers(const NvnTextureViewObject*, s32*, s32*) override { return false; }
        bool TextureViewGetTarget(const NvnTextureViewObject*, nn::gfx::NvnTextureTarget*) override { return false; }
        bool SamplerInit(NvnSamplerObject*, const nn::gfx::Device*, const nn::gfx::SamplerDesc&) override { return true; }
        void SamplerFinalize(NvnSamplerObject*) override {}
        void RegisterTexture(NvnTexturePoolObject*, s32, const NvnTextureObject*, const NvnTextureViewObject*) override {}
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
        void QueueSubmitCommands(NvnQueueObject*, s32, const u64*) override {}
        void QueueFlush(NvnQueueObject*) override {}
        void QueueFinish(NvnQueueObject*) override {}
        void QueueFenceSync(NvnQueueObject*, NvnSyncObject*, u32, u32) override {}
        void QueuePresentTexture(NvnQueueObject*, NvnWindowObject*, s32) override { ++s_Log.presents; }
        u32 SyncWait(const NvnSyncObject*, u64) override { return 1; }
        void EventSignal(NvnEventObject*, u32, u32) override { ++s_Log.eventSignals; }
        u64 DeviceGetTimestampInNanoseconds(const nn::gfx::Device*, const void*) override {
            ++s_Log.timestamps;
            return 1000000;
        }
        bool WindowInit(NvnWindowObject*, const nn::gfx::Device*, const nn::gfx::WindowDesc&) override {
            ++s_Log.windowInits;
            return true;
        }
        u32 WindowAcquireTexture(NvnWindowObject*, NvnSyncObject*, s32* pIdx) override {
            ++s_Log.acquires;
            *pIdx = 2;
            return 0;
        }
        void WindowSetCrop(NvnWindowObject*, s32, s32, s32, s32) override { ++s_Log.crops; }
        void WindowSetNumActiveTextures(NvnWindowObject*, s32) override { ++s_Log.activeTexs; }
        void WindowSetPresentInterval(NvnWindowObject*, s32) override { ++s_Log.intervals; }
    };

    MockCmdBackend cmdBackend;
    MockResBackend resBackend;
    nn::gfx::SetDefaultCommandBackend(&cmdBackend);
    nn::gfx::SetResourceBackend(&resBackend);

    agl::GraphicsDevice device{};
    agl::s_pGraphicsDevice = &device;

    u8 ctrlMem = 0, nvnDev = 0;
    NvnCommandBufferObject cmdMem{};
    NvnMemoryPoolObject poolMem{};
    NvnQueueObject queueMem{};
    NvnBufferObject counterBuf{};
    u8 counterData[0x20] = {};
    NvnDeviceObject* pNvnDev = reinterpret_cast<NvnDeviceObject*>(&nvnDev);
    NvnDeviceObject* pGfxDev = pNvnDev;
    device.pPrimaryCommandPool = &poolMem;
    device.pPrimaryControlMemory = &ctrlMem;
    device.pImmediateCommands = &cmdMem;
    device.primaryCommandSize = 0x1000;
    device.primaryControlSize = 0x400;
    device.pQueue = &queueMem;
    device.pNvnDevice = pNvnDev;
    device.pGfxDevice = nn::gfx::AsDevice(&pGfxDev);
    device.pCounterBuffers[0] = &counterBuf;
    device.pCounterData[0] = counterData;
    device.ringCount = 2;

    device.BeginPrimaryGate();
    device.SignalPrimaryEvent();
    NN_TEST_CHECK(s_Log.eventSignals == 2 && s_Log.waitEvents == 1);

    NvnWindowObject winObj{};
    NvnSyncObject syncObj{};
    NvnTextureObject tex0{}, tex1{};
    agl::BlitWindow window{};
    window.width = 1920.0f;
    window.height = 1080.0f;
    window.isDrawn = 1;
    window.pNvnWindow = &winObj;
    window.pAcquireSync = &syncObj;
    window.pTextures[0] = &tex0;
    window.pTextures[1] = &tex1;
    window.numTextures = 2;
    window.numActiveTextures = 2;
    window.cropDirty = 1;
    window.formatDirty = 1;

    window.SetPresentInterval(1);
    window.SetPresentInterval(1);
    NN_TEST_CHECK(s_Log.intervals == 1);
    window.SetNumActiveTextures(2);
    window.AcquireTexture(device.waitIndex, device.recordIndex, device.ringCount);
    NN_TEST_CHECK(window.texture == 2 && device.waitIndex == 0 && device.recordIndex == 1 && s_Log.acquires == 1);
    window.ApplyCropIfDirty();
    NN_TEST_CHECK(window.cropDirty == 0 && s_Log.crops == 1);

    agl::DisplayFrame frame{};
    frame.presentMode = agl::DisplayFrame::PresentMode::Window;
    frame.pWindow = &window;
    frame.Present();
    NN_TEST_CHECK(s_Log.presents == 1 && window.lastPresentedTexture == 2 && window.formatDirty == 0 && s_Log.windowInits == 1);

    frame.ReadGpuTimestamps();
    NN_TEST_CHECK(s_Log.timestamps == 2);

    nn::gfx::SetDefaultCommandBackend(nullptr);
    nn::gfx::SetResourceBackend(nullptr);
}

}  // namespace

int main() {
    TestTextureHashAndUbo();
    TestPrimitiveShapes();
    TestViewFrustumCluster();
    TestDisplayFrameAndWindow();
    return nn::test::g_Failures == 0 ? 0 : 1;
}
