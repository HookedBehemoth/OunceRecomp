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
        void BindBlendState(void*, const nn::gfx::BlendTargetState*) override {}
        void BindChannelMaskState(void*, const void*) override {}
        void CopyTextureToBuffer(void*, const void*, const void*, const nn::gfx::CopyRegion*, u64, u32) override {}
    void CopyBufferToTexture(void*, u64, const void*, const void*, const nn::gfx::CopyRegion*, u32) override {}
        void BindColorState(void*, const void*) override {}
        void SetBlendColor(void*, const f32[4]) override {}
        void BindDepthStencilState(void*, const void*) override {}
        void SetStencilValueMask(void*, u32, u32) override {}
        void SetStencilMask(void*, u32, u32) override {}
        void SetStencilRef(void*, u32, u32) override {}
        void SetDepthBounds(void*, bool, f32, f32) override {}
        void BindPolygonState(void*, const void*) override {}
        void SetPolygonOffsetClamp(void*, f32, f32, f32) override {}
        void BindMultisampleState(void*, const void*) override {}
        void SetSampleMask(void*, u32) override {}
        void SetDepthClamp(void*, bool) override {}
        void SetRasterizerDiscard(void*, bool) override {}
        void SetConservativeRasterEnable(void*, bool) override {}
        void BindProgram(void*, const void*, u32) override {}
        void BindVertexAttribState(void*, s32, const void*) override {}
        void BindVertexStreamState(void*, s32, const void*) override {}
        void BindVertexBuffer(void*, s32, u64, usize) override {}
        void BindUniformBuffer(void*, u32, s32, u64, usize) override {}
        void BindStorageBuffer(void*, u32, s32, u64, usize) override {}
        u64 GetTextureHandle(void*, u32, u32) override { return 0; }
        void BindTexture(void*, u32, s32, u64) override {}
        void DrawElementsInstanced(void*, u32, u32, u64, s32, s32, s32, s32) override {}
        void WaitEvent(void*, void*, u32, u32) override { ++s_Log.waitEvents; }
    };
    struct MockResBackend final : nn::gfx::ResourceBackend {
        TEST_RESOURCE_BACKEND_NVN_PROCS
        u32 GetDeviceInteger(const void*, u32) override { return 0; }
        u64 GetTextureHandle(const void*, s32, s32) override { return 0; }
        u64 GetImageHandle(const void*, s32) override { return 0; }
        void MemoryPoolInit(void*, const void*, u32, void*, u64) override {}
        void MemoryPoolFinalize(void*) override {}
        u32 MemoryPoolGetFlags(void*) override { return 0; }
        void MemoryPoolFlushMappedRange(void*, s64, u64) override {}
        void MemoryPoolInvalidateMappedRange(void*, s64, u64) override {}
        void BufferInit(void*, const void*, void*, s64, u64) override {}
        void BufferFinalize(void*) override {}
        u64 BufferGetAddress(const void*) override { return 0x8000; }
        void* BufferMap(const void*) override { return nullptr; }
        void BufferFlushMappedRange(const void*, s64, u64) override {}
        void BufferInvalidateMappedRange(const void*, s64, u64) override {}
        void TextureCalcSizes(const void*, const nn::gfx::TextureDesc&, u64* pSize, u64* pAlign, u64*, u32*) override {
            if (pSize) *pSize = 0x1000;
            if (pAlign) *pAlign = 0x100;
        }
        bool TextureInit(void*, const void*, const nn::gfx::TextureDesc&, void*, s64) override { return true; }
        void TextureFinalize(void*) override {}
        void TextureBuilderFill(void*, const void*, const nn::gfx::TextureDesc&) override {}
        u32 TextureGetTarget(const void*) override { return 0; }
        s32 TextureGetWidth(const void*) override { return 0; }
        s32 TextureGetHeight(const void*) override { return 0; }
        s32 TextureGetDepth(const void*) override { return 0; }
        u32 TextureGetFormat(const void*) override { return 0; }
        u32 TextureGetFlags(const void*) override { return 0; }
        u64 TextureGetAddress(const void*) override { return 0; }
        void TextureWriteTexels(const void*, const void*, const nn::gfx::CopyRegion*, const void*) override {}
        void TextureReadTexels(const void*, const void*, const nn::gfx::CopyRegion*, void*) override {}
        void TextureFlushTexels(const void*, const void*, const nn::gfx::CopyRegion*) override {}
        void TextureInvalidateTexels(const void*, const void*, const nn::gfx::CopyRegion*) override {}
        void MemoryPoolBuilderFill(void*, void*, void*, u64, u32) override {}
        void MemoryPoolBuilderSet(void*, void*, u32, void*, u64) override {}
        void* MemoryPoolMap(void*) override { return nullptr; }
        bool MemoryPoolInitialize(void*, const void*) override { return true; }
        void BufferBuilderFill(void*, void*, void*, s64, u64) override {}
        bool BufferInitialize(void*, const void*) override { return true; }
        void TextureViewSetDefaults(void*) override {}
        void TextureViewSetTarget(void*, u32) override {}
        void TextureViewSetFormat(void*, u32) override {}
        void TextureViewSetLevels(void*, s32, s32) override {}
        void TextureViewSetLayers(void*, s32, s32) override {}
        void TextureViewSetSwizzle(void*, u32, u32, u32, u32) override {}
        void TextureViewSetDepthStencilMode(void*, u32) override {}
        bool TextureViewGetLevels(const void*, s32*, s32*) override { return false; }
        bool TextureViewGetLayers(const void*, s32*, s32*) override { return false; }
        bool TextureViewGetTarget(const void*, u32*) override { return false; }
        bool SamplerInit(void*, const void*, const nn::gfx::SamplerDesc&) override { return true; }
        void SamplerFinalize(void*) override {}
        void RegisterTexture(void*, s32, const void*, const void*) override {}
        void RegisterSampler(void*, s32, const void*) override {}
        bool ProgramInit(void*, const void*) override { return true; }
        void ProgramFinalize(void*) override {}
        bool ProgramSetShaders(void*, s32, const void*) override { return true; }
        bool ProgramSetShadersExt(void*, s32, const void*) override { return true; }
        void ProgramBuilderSetDefaults(void*) override {}
        void ProgramBuilderSetDevice(void*, void*) override {}
        void ProgramBuilderSetShaders(void*, s32, const void*) override {}
        u8 ProgramInitializeFromBuilder(void*, const void*) override { return 1; }
        void MemoryPoolBuilderSetDevice(void*, void*) override {}
        void MemoryPoolBuilderSetDefaults(void*) override {}
        void MemoryPoolBuilderSetFlags(void*, u32) override {}
        void MemoryPoolBuilderSetStorage(void*, void*, u64) override {}
        void QueueSubmitCommands(void*, s32, const u64*) override {}
        void QueueFlush(void*) override {}
        void QueueFinish(void*) override {}
        void QueueFenceSync(void*, void*, u32, u32) override {}
        void QueuePresentTexture(void*, void*, s32) override { ++s_Log.presents; }
        u32 SyncWait(const void*, u64) override { return 1; }
        void EventSignal(void*, u32, u32) override { ++s_Log.eventSignals; }
        u64 DeviceGetTimestampInNanoseconds(const void*, const void*) override {
            ++s_Log.timestamps;
            return 1000000;
        }
        bool WindowInit(void*, const void*, const nn::gfx::WindowDesc&) override {
            ++s_Log.windowInits;
            return true;
        }
        u32 WindowAcquireTexture(void*, void*, s32* pIdx) override {
            ++s_Log.acquires;
            *pIdx = 2;
            return 0;
        }
        void WindowSetCrop(void*, s32, s32, s32, s32) override { ++s_Log.crops; }
        void WindowSetNumActiveTextures(void*, s32) override { ++s_Log.activeTexs; }
        void WindowSetPresentInterval(void*, s32) override { ++s_Log.intervals; }
    };

    MockCmdBackend cmdBackend;
    MockResBackend resBackend;
    nn::gfx::SetDefaultCommandBackend(&cmdBackend);
    nn::gfx::SetResourceBackend(&resBackend);

    agl::GraphicsDevice device{};
    hr_pGraphicsDevice = &device;

    u8 cmdMem = 0, ctrlMem = 0, poolMem = 0, queueMem = 0, nvnDev = 0, counterBuf = 0;
    u8 counterData[0x20] = {};
    void* pGfxDev = &nvnDev;
    device.pPrimaryCommandPool = &poolMem;
    device.pPrimaryControlMemory = &ctrlMem;
    device.pImmediateCommands = &cmdMem;
    device.primaryCommandSize = 0x1000;
    device.primaryControlSize = 0x400;
    device.pQueue = &queueMem;
    device.pNvnDevice = &nvnDev;
    device.pGfxDevice = &pGfxDev;
    device.pCounterBuffers[0] = &counterBuf;
    device.pCounterData[0] = counterData;
    device.ringCount = 2;

    device.BeginPrimaryGate();
    device.SignalPrimaryEvent();
    NN_TEST_CHECK(s_Log.eventSignals == 2 && s_Log.waitEvents == 1);

    u8 winObj = 0, syncObj = 0, tex0 = 0, tex1 = 0;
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
