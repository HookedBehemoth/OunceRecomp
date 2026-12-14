#include <cmath>
#include "test_resource_backend.h"
#include "nn/gfx/gfx_Device.h"
#include <cstddef>
#include <memory>
#include <cstring>
#include "gsys/gsys_VfxBlurModule.h"
#include "gsys/gsys_VfxBlurPrimitive.h"
#include "gsys/gsys_VfxCallback.h"
#include "gsys/gsys_VfxModuleFactory.h"
#include "nn/vfx/vfx_Channel.h"
#include "nn/vfx/vfx_Curve.h"
#include "nn/vfx/vfx_Emission.h"
#include "nn/vfx/vfx_ParticleCalcModules.h"
#include "nn/vfx/vfx_StatefulModules.h"
#include "gsys/gsys_VfxDraw.h"
#include "nn/gfx/gfx_Buffer.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_VulkanShim.h"
#include "nn/util/util_Memory.h"
#include "nn/gfx/gfx_MemoryPool.h"
#include "nn/gfx/gfx_ResourceBackend.h"
#include "nn/util/util_BinaryFormat.h"
#include "nn/vfx/vfx_ResourceFile.h"
#include "nn/vfx/vfx_EmitterBuffer.h"
#include "nn/vfx/vfx_GpuHeap.h"
#include "nn/vfx/vfx_ModuleFactory.h"
#include "nn/vfx/vfx_Primitive.h"
#include "nn/vfx/vfx_Renderer.h"
#include "nn/vfx/vfx_Resource.h"
#include "nn/vfx/vfx_System.h"
#include "nn/vfx/vfx_TemporaryBuffer.h"
#include "test_harness.h"
#include "engine/engine_Waits.h"

// (the game's waits: the test has one thread, so nothing waits and a wake wakes nobody)
namespace engine {
void WaitForChange(nn::os::AtomicRef<u64>, u64&, u64) {}
void WakeWaiters(nn::os::AtomicRef<u64>, u64&) {}
}  // namespace engine

// The engine's system binds (declared in libs): nothing to bind here

// The engine functions libs declares (sead's tick, the core number, the particle sort, the draw list's emplace):
// stand-ins for the test
s32 gsys::GetVfxCoreNumber() {
    return 0;
}

u64 gsys::GetVfxSystemTick() {
    return 0;
}

nn::util::MatrixColumnMajor4x3f nn::vfx::ParticleRenderer::CalcParticleMatrix(RenderInfo&, s32) {
    return {};
}

NN_TEST_BUFFER_MAP()

// The device the pools' builders read the NVN device from, as the game's do (nn::gfx::MemoryPool::Init)
static nn::gfx::Device g_TestDevice{};

namespace {

class MockVfxBackend final : public nn::gfx::CommandBufferBackend {
public:
    s32 uboCount = 0;
    s32 ssboCount = 0;
    s32 vbCount = 0;
    s32 drawCount = 0;
    s32 drawArraysCount = 0;
    u32 lastTopology = 0;
    s32 lastInstances = 0;
    s32 lastBaseInstance = 0;
    u64 lastAddr = 0;
    usize lastSize = 0;

    void BindBlendState(NvnCommandBufferObject*, const nn::gfx::BlendTargetState*) override {}
    void BindChannelMaskState(NvnCommandBufferObject*, const NvnChannelMaskStateObject*) override {}
    void BindColorState(NvnCommandBufferObject*, const NvnColorStateObject*) override {}
    void CopyTextureToBuffer(NvnCommandBufferObject*, const NvnTextureObject*, const NvnTextureViewObject*, const nn::gfx::CopyRegion*, u64, u32) override {}
    void CopyBufferToTexture(NvnCommandBufferObject*, u64, const NvnTextureObject*, const NvnTextureViewObject*, const nn::gfx::CopyRegion*, u32) override {}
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
    void BindVertexBuffer(NvnCommandBufferObject*, s32, u64 addr, usize size) override {
        ++vbCount;
        lastAddr = addr;
        lastSize = size;
    }
    void BindUniformBuffer(NvnCommandBufferObject*, u32, s32, u64 addr, usize size) override {
        ++uboCount;
        lastAddr = addr;
        lastSize = size;
    }
    void BindStorageBuffer(NvnCommandBufferObject*, u32, s32, u64 addr, usize size) override {
        ++ssboCount;
        lastAddr = addr;
        lastSize = size;
    }
    u64 GetTextureHandle(const nn::gfx::Device*, u32, u32) override { return 0; }
    void BindTexture(NvnCommandBufferObject*, u32, s32, u64) override {}
    void DrawArraysInstanced(NvnCommandBufferObject*, u32 topology, s32, s32, s32 instanceCount, s32 baseInstance) override {
        ++drawArraysCount;
        lastTopology = topology;
        lastInstances = instanceCount;
        lastBaseInstance = baseInstance;
    }
    void DrawElementsInstanced(NvnCommandBufferObject*, u32, u32, u64 addr, s32, s32, s32, s32) override {
        ++drawCount;
        lastAddr = addr;
    }
};

void TestTemporaryBufferUpload() {
    u8 backing[0x1000] = {};
    nn::test::TestNativeBuffer bufHandle;
    bufHandle.pMapped = backing;

    alignas(8) u8 bufStorage[sizeof(nn::vfx::TemporaryBuffer)] = {};
    u64 stride = 0x400;
    nn::gfx::GpuAddress baseAddr(0x10000u, 0x77u);
    u8 gfxFlags = nn::gfx::Buffer::Flag_CpuCached;
    void* pHandle = &bufHandle;
    u64 size = 0x400;
    u64 flushSize = 0x400;

    nn::util::CopyMemory(bufStorage + 0x08, &stride, sizeof(stride));
    nn::util::CopyMemory(bufStorage + 0x10, &baseAddr, sizeof(baseAddr));
    nn::util::CopyMemory(bufStorage + 0x21, &gfxFlags, sizeof(gfxFlags));
    nn::util::CopyMemory(bufStorage + 0x28, &pHandle, sizeof(pHandle));
    nn::util::CopyMemory(bufStorage + 0x68, &size, sizeof(size));
    nn::util::CopyMemory(bufStorage + 0x88, &flushSize, sizeof(flushSize));
    const auto* pTemp = reinterpret_cast<const nn::vfx::TemporaryBuffer*>(bufStorage);

    u8 payload[0x20];
    nn::util::FillMemory(payload, 0x5a, sizeof(payload));

    u64 cursor = 3;
    nn::gfx::GpuAddress outAddr;
    NN_TEST_CHECK(pTemp->UploadBlock(&outAddr, &cursor, payload, sizeof(payload), 1, 0x100));
    NN_TEST_CHECK(cursor == 0x120);
    NN_TEST_CHECK(outAddr.GetValue() == 0x10500u);
    NN_TEST_CHECK(outAddr.GetExtra() == 0x77u);
    NN_TEST_CHECK(backing[0x500] == 0x5a);
    NN_TEST_CHECK(backing[0x51f] == 0x5a);

    // Overflow check leaves cursor unchanged.
    cursor = 0x3f0;
    NN_TEST_CHECK(!pTemp->UploadBlock(&outAddr, &cursor, payload, sizeof(payload), 1, 0x10));
    NN_TEST_CHECK(cursor == 0x3f0);
}

void TestEmitterBuffersAndMesh() {
    MockVfxBackend backend;
    nn::gfx::CommandBuffer cmd;
    cmd.SetBackend(&backend);

    alignas(8) u8 emBufStorage[sizeof(nn::vfx::EmitterBuffer)] = {};
    u64 stride = 0x80;
    nn::gfx::GpuAddress baseAddr(0x20000u);
    u64 size = 0x60;
    nn::util::CopyMemory(emBufStorage + 0x08, &stride, sizeof(stride));
    nn::util::CopyMemory(emBufStorage + 0x10, &baseAddr, sizeof(baseAddr));
    nn::util::CopyMemory(emBufStorage + 0x30, &size, sizeof(size));
    const auto* pEmBuf = reinterpret_cast<const nn::vfx::EmitterBuffer*>(emBufStorage);

    nn::vfx::BufferSlots slots = {1, 2, {}, nn::vfx::BufferKind_Storage};
    pEmBuf->BindSlots(&cmd, slots, nn::vfx::BufferKind_Storage, 2);
    NN_TEST_CHECK(backend.ssboCount == 2);
    NN_TEST_CHECK(backend.lastAddr == 0x20100u);
    NN_TEST_CHECK(backend.lastSize == 0x60u);

    // Negative copy clamps to copy 0.
    pEmBuf->BindSlots(&cmd, slots, nn::vfx::BufferKind_Uniform, -1);
    NN_TEST_CHECK(backend.uboCount == 2);
    NN_TEST_CHECK(backend.lastAddr == 0x20000u);

    // Test MeshPrimitive via a derived test class to populate protected fields.
    class TestMesh final : public nn::vfx::MeshPrimitive {
    public:
        void Setup(s32 subs, u32 idxCount, nn::gfx::GpuAddress idxBuf, const nn::vfx::VertexBufferRecord* pVbs,
                   s32 vbCount) {
            m_VertexCount = subs;
            m_IndexCount = idxCount;
            m_IndexAddress = idxBuf;
            m_Records.pItems = const_cast<nn::vfx::VertexBufferRecord*>(pVbs);
            m_Records.count = vbCount;
        }
    };

    nn::vfx::VertexBufferRecord vbs[1] = {{nn::gfx::GpuAddress(0x30000u), 0x400u, 0x20, {}}};
    TestMesh mesh;
    mesh.Setup(1, 36, nn::gfx::GpuAddress(0x40000u), vbs, 1);

    const nn::vfx::Primitive* pPrim = &mesh;
    nn::vfx::PrimitiveDrawInfo primInfo;
    pPrim->BindVertexBuffer(&cmd, 0, primInfo);
    NN_TEST_CHECK(backend.vbCount == 1);
    NN_TEST_CHECK(backend.lastAddr == 0x30000u);
    NN_TEST_CHECK(backend.lastSize == 0x400u);

    pPrim->BindVertexBuffer(&cmd, 1, primInfo);  // out of bounds
    NN_TEST_CHECK(backend.vbCount == 1);

    pPrim->DrawInstanced(&cmd, 10, 0, primInfo);
    NN_TEST_CHECK(backend.drawCount == 1);
    NN_TEST_CHECK(backend.lastAddr == 0x40000u);
}

void TestGpuHeapAndValueSources() {
    class TestAllocator final : public nn::vfx::Allocator {
    public:
        using nn::vfx::Allocator::Allocate;
        void* Allocate(u64 size, u64 alignment) override {
            const u64 aligned = (used + alignment - 1) & ~(alignment - 1);
            if (aligned + size > sizeof(storage)) return nullptr;
            used = aligned + size;
            return storage + aligned;
        }
        bool IsFreeNeeded() override { return false; }

        alignas(0x10000) u8 storage[0x40000] = {};
        u64 used = 0;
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
        void TextureCalcSizes(const nn::gfx::Device*, const nn::gfx::TextureDesc&, u64*, u64*, u64*, u32*) override {}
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
        void QueuePresentTexture(NvnQueueObject*, NvnWindowObject*, s32) override {}
        u32 SyncWait(const NvnSyncObject*, u64) override { return 1; }
        void EventSignal(NvnEventObject*, u32, u32) override {}
    };

    MockResBackend resBackend;
    nn::gfx::SetResourceBackend(&resBackend);

    TestAllocator allocator;
    {
        nn::vfx::DefaultMemoryPoolHeap gpuHeap;
        NN_TEST_CHECK(gpuHeap.Init(&g_TestDevice, allocator, 0x22, 0x10000, 0x1000, 2));
        NN_TEST_CHECK(gpuHeap.GetMemoryPool() != nullptr);
        NN_TEST_CHECK(gpuHeap.GetMemoryPoolType() == 0x22u);

        const s64 a = gpuHeap.Allocate(0x400, 0x100);
        const s64 b = gpuHeap.Allocate(0x400, 0x1000);
        NN_TEST_CHECK(a == 0);
        NN_TEST_CHECK(b == 0x1000);
        NN_TEST_CHECK(gpuHeap.GetUsedSize() == 0x800u);

        gpuHeap.Free(a);
        gpuHeap.Swap();
        gpuHeap.Swap();
        NN_TEST_CHECK(gpuHeap.GetUsedSize() == 0x400u);
        NN_TEST_CHECK(gpuHeap.Allocate(0x400, 0x100) == 0);
    }
    nn::gfx::SetResourceBackend(nullptr);

    nn::vfx::EmitterOwner owner;
    owner.pName = "TestEmitter";
    owner.nameLength = 11;
    nn::vfx::Emitter emitter(&owner);
    NN_TEST_CHECK(emitter.GetOwner() == &owner);
    NN_TEST_CHECK(emitter.GetTime() == 0.0f);

    const f32* pFloat = nullptr;
    NN_TEST_CHECK(emitter.FindFloat(&pFloat, "Missing/Value") == nn::vfx::FindResult::NotFound);

    nn::vfx::EmitterSet set;
    NN_TEST_CHECK(set.GetIndex() == -1);
    NN_TEST_CHECK(set.FindFloat(&pFloat, "Missing/Value") == nn::vfx::FindResult::NotFound);

    class TestHeap final : public nn::vfx::Heap {
    public:
        using nn::vfx::Allocator::Allocate;
        void* Allocate(u64 size, u64 alignment) override {
            const u64 aligned = (used + alignment - 1) & ~(alignment - 1);
            if (aligned + size > sizeof(storage)) return nullptr;
            used = aligned + size;
            return storage + aligned;
        }
        bool IsFreeNeeded() override { return false; }

        alignas(16) u8 storage[0x4000] = {};
        u64 used = 0;
    };

    TestHeap heap;
    nn::vfx::System system{};   // (a context is only ever its system's member)
    nn::vfx::InitContext& ctx = system.ContextRef();
    ctx.pHeap = &heap;
    ctx.pSetHeap = &heap;
    nn::vfx::DefaultModuleFactory factory;
    // Set up over host heaps, the system allocates through the context's own; a context finds its system
    NN_TEST_CHECK(&nn::vfx::System::FromContext(ctx) == &system);
    NN_TEST_CHECK(ctx.GetHostHeap() == &heap && ctx.GetHostSetHeap() == &heap);

    nn::vfx::RendererData moduleData;
    const char* pModuleDesc = reinterpret_cast<const char*>(&moduleData);
    for (const nn::vfx::ModuleKind kind : {
             nn::vfx::ModuleKind::Unnamed219e,
             nn::vfx::ModuleKind::FadeOut,
             nn::vfx::ModuleKind::ParticleLifetime,
             nn::vfx::ModuleKind::EmissionDistanceBased,
             nn::vfx::ModuleKind::InitialVelocitySetting,
             nn::vfx::ModuleKind::InheritEmitterVelocity,
         }) {
        moduleData.typeId = static_cast<u64>(kind);
        NN_TEST_CHECK(factory.IsModule(pModuleDesc));
        nn::vfx::ModuleResource* pModRes = factory.CreateModule(&ctx, pModuleDesc, &owner, nullptr, "Test");
        NN_TEST_CHECK(pModRes != nullptr);
        nn::vfx::ModuleCreateInfo modCreate;
        modCreate.pContext = &ctx;
        nn::vfx::Module* pMod = pModRes->CreateModule(modCreate);
        NN_TEST_CHECK(pMod != nullptr);
    }

    nn::vfx::RendererData rendererData;
    rendererData.typeId = 0xbf374c673874f3e1ull;
    const char* pRendererDesc = reinterpret_cast<const char*>(&rendererData);
    NN_TEST_CHECK(factory.IsRenderer(pRendererDesc));
    nn::vfx::RendererResource* pRenRes = factory.CreateRenderer(&ctx, pRendererDesc, nullptr, "Test");
    NN_TEST_CHECK(pRenRes != nullptr);
    nn::vfx::RendererCreateInfo renCreate;
    renCreate.pContext = &ctx;
    nn::vfx::Renderer* pRen = pRenRes->CreateRenderer(renCreate);
    NN_TEST_CHECK(pRen != nullptr);
    {
        // Finalized, a renderer has no resource and no pass, a module no resource
        nn::vfx::ModuleCreateInfo finalizeCreate;
        finalizeCreate.pContext = &ctx;
        moduleData.typeId = static_cast<u64>(nn::vfx::ModuleKind::FadeOut);
        nn::vfx::Module* pFinalized =
            factory.CreateModule(&ctx, pModuleDesc, &owner, nullptr, "Test")->CreateModule(finalizeCreate);
        nn::vfx::ModuleDestroyInfo destroy{};
        destroy.pContext = &ctx;
        destroy.pSystem = &system;
        NN_TEST_CHECK(pFinalized->GetResource() != nullptr);
        pFinalized->Finalize(destroy);
        NN_TEST_CHECK(pFinalized->GetResource() == nullptr && pFinalized->GetEmitter() == nullptr);
        nn::vfx::Renderer* pFinalizedRenderer = pRenRes->CreateRenderer(renCreate);
        // No draw module: the checks pass, the base draw draws nothing
        nn::vfx::RenderInfo renderInfo{};
        NN_TEST_CHECK(pFinalizedRenderer->CheckModules(renderInfo) &&
                      pFinalizedRenderer->CheckCommandModules(nullptr, renderInfo));
        pFinalizedRenderer->SetDrawPass(3);
        pFinalizedRenderer->SetMethodMask(5);
        pFinalizedRenderer->Finalize(destroy);
        NN_TEST_CHECK(pFinalizedRenderer->GetResource() == nullptr && pFinalizedRenderer->GetDrawPass() == -1 &&
                      pFinalizedRenderer->GetMethodMask() == 0);
    }

    rendererData.typeId = 0x31af0b30cc4431a4ull;  // StripeA
    NN_TEST_CHECK(factory.IsRenderer(pRendererDesc));
    NN_TEST_CHECK(factory.CreateRenderer(&ctx, pRendererDesc, nullptr, "Test") != nullptr);
    rendererData.typeId = 0xb3a97066caca4aaaull;  // StripeB
    NN_TEST_CHECK(factory.IsRenderer(pRendererDesc));
    NN_TEST_CHECK(factory.CreateRenderer(&ctx, pRendererDesc, nullptr, "Test") != nullptr);
    rendererData.typeId = 0xe5925121064ecda0ull;  // StripeC
    NN_TEST_CHECK(factory.IsRenderer(pRendererDesc));
    NN_TEST_CHECK(factory.CreateRenderer(&ctx, pRendererDesc, nullptr, "Test") != nullptr);

    nn::vfx::ModuleResourceInitInfo modInit;
    modInit.pOwner = &owner;
    u8 isEndless = 1;
    u8 isEndlessIgnored = 0;
    modInit.pIsEndless = &isEndless;
    modInit.pIsEndlessIgnored = &isEndlessIgnored;

    // A module's record: its name at +0x20, the first part of its channels' names
    struct ModuleRecord {
        u8 reserved00[0x20] = {};
        const char* pName = nullptr;
    };
    const auto record = [](const char* pName) {
        ModuleRecord r;
        r.pName = pName;
        return r;
    };
    const ModuleRecord timeRec = record("EmissionTimeBased"), distRec = record("EmissionDistanceBased"),
                       lifeRec = record("ParticleLifetime"), velRec = record("InitialVelocitySetting"),
                       inheritRec = record("InheritEmitterVelocity"), randRec = record("Randomness");
    const auto data = [](const ModuleRecord& r) { return reinterpret_cast<const char*>(&r); };

    // (the emission resources need IsOneTimeEnabled, which the owner does not have)
    nn::vfx::EmissionTimeBasedResource timeRes;
    NN_TEST_CHECK(!timeRes.Init(data(timeRec), modInit));
    NN_TEST_CHECK(timeRes.rateId != 0);
    NN_TEST_CHECK(timeRes.HasMaxParticleCount());
    {
        // Two batches and one for every interval the lifespan covers: 3 * 2 + ceil(2.5 * ceil(10 / 4))
        const s32 duration = 0;
        const u8 isOneTime = 0, isInfinite = 0;
        timeRes.pDuration = &duration;
        timeRes.pIsOneTime = &isOneTime;
        timeRes.pIsInfiniteLifespan = &isInfinite;
        timeRes.rateRange.range[0] = 2.5f;
        timeRes.intervalRange.range[1] = 4;
        nn::vfx::MaxParticleArgs args;
        args.lifespan = 10;
        NN_TEST_CHECK(timeRes.CalcMaxParticleCount(args) == 14);
        // one time: the duration's single emission
        const u8 oneTime = 1;
        timeRes.pIsOneTime = &oneTime;
        NN_TEST_CHECK(timeRes.CalcMaxParticleCount(args) == 9);
        args.isRateIgnored = 1;
        NN_TEST_CHECK(timeRes.CalcMaxParticleCount(args) == 3);
    }

    nn::vfx::EmissionDistanceBasedResource distRes;
    NN_TEST_CHECK(!distRes.Init(data(distRec), modInit));
    NN_TEST_CHECK(distRes.HasMaxParticleCount());
    {
        const s32 maxCount = 7;
        distRes.pMaxParticleCount = &maxCount;
        NN_TEST_CHECK(distRes.CalcMaxParticleCount(nn::vfx::MaxParticleArgs{}) == 7);
    }

    nn::vfx::LifetimeResource lifeRes;
    NN_TEST_CHECK(lifeRes.Init(data(lifeRec), modInit));
    NN_TEST_CHECK(lifeRes.lifespanId != 0);

    nn::vfx::StartingVelocityResource velRes;
    NN_TEST_CHECK(velRes.Init(data(velRec), modInit));

    nn::vfx::InheritVelocityResource inheritRes;
    NN_TEST_CHECK(inheritRes.Init(data(inheritRec), modInit));

    nn::vfx::RandomnessResource randRes;
    NN_TEST_CHECK(randRes.Init(data(randRec), modInit));
    NN_TEST_CHECK(randRes.GetName() == "Randomness");
    NN_TEST_CHECK(randRes.GetOwner() == &owner);
    NN_TEST_CHECK(randRes.IsInitialized());
}

void TestGsysVfxFactoryAndModules() {
    alignas(16) u8 mem[16384] = {};
    nn::vfx::LinearAllocator linAlloc;
    linAlloc.Init(mem, sizeof(mem));
    nn::vfx::Allocator& alloc = linAlloc;
    NN_TEST_CHECK(!alloc.IsFreeNeeded());
    NN_TEST_CHECK(alloc.Allocate(64, 16) != nullptr);

    class LocalHeap final : public nn::vfx::Heap {
    public:
        using nn::vfx::Allocator::Allocate;
        void* Allocate(u64 size, u64 alignment) override {
            const u64 aligned = (used + alignment - 1) & ~(alignment - 1);
            if (aligned + size > sizeof(storage)) return nullptr;
            used = aligned + size;
            return storage + aligned;
        }
        bool IsFreeNeeded() override { return false; }

        alignas(16) u8 storage[0x8000] = {};
        u64 used = 0;
    };

    LocalHeap heap;
    nn::vfx::System system{};   // (a context is only ever its system's member)
    nn::vfx::InitContext& ctx = system.ContextRef();
    ctx.pHeap = &heap;
    ctx.pSetHeap = &heap;

    gsys::VfxModuleFactory gsysFactory;
    nn::vfx::EmitterOwner owner;
    nn::vfx::RendererData desc{};
    const char* pDesc = reinterpret_cast<const char*>(&desc);

    for (const nn::vfx::ModuleKind kind : {
             nn::vfx::ModuleKind::Wind,
             nn::vfx::ModuleKind::RandomEmissionPosition,
             nn::vfx::ModuleKind::PositionAddon,
             nn::vfx::ModuleKind::RandomPosition,
             nn::vfx::ModuleKind::GpuNoise,
             nn::vfx::ModuleKind::EmitterShapeBoxSurface,
             nn::vfx::ModuleKind::Vfx2Physics,
             nn::vfx::ModuleKind::Magnet,
             nn::vfx::ModuleKind::Randomness,
             nn::vfx::ModuleKind::CurlNoise,
             nn::vfx::ModuleKind::EmitterShapeCylinder,
             nn::vfx::ModuleKind::EmitterShapeSphereFill,
             nn::vfx::ModuleKind::EmitterShapeMesh,
             nn::vfx::ModuleKind::SimpleCollision,
             nn::vfx::ModuleKind::EmitterShapeBoxFill,
             nn::vfx::ModuleKind::FadeIn,
             nn::vfx::ModuleKind::EmitterDivide64,
             nn::vfx::ModuleKind::EmitterShapeDisc,
             nn::vfx::ModuleKind::EmitterShapeSphere,
             nn::vfx::ModuleKind::EmitterShapeCircleFill,
             nn::vfx::ModuleKind::EmitterDivide16,
             nn::vfx::ModuleKind::EmitterShapeBox,
             nn::vfx::ModuleKind::Spin,
             nn::vfx::ModuleKind::Noop,
             nn::vfx::ModuleKind::EmitterShapePoint,
             nn::vfx::ModuleKind::EmitterMatrixPerParticle,
             nn::vfx::ModuleKind::VelocityDelta,
             nn::vfx::ModuleKind::EmissionTimeBased,
             nn::vfx::ModuleKind::EmitterShapeCircle,
             nn::vfx::ModuleKind::EmitterDivideCircle,
             nn::vfx::ModuleKind::Converge,
             nn::vfx::ModuleKind::EmitterDivide32,
             nn::vfx::ModuleKind::EmitterShapeLine,
         }) {
        desc.typeId = static_cast<u64>(kind);
        NN_TEST_CHECK(gsysFactory.IsModule(pDesc));
        nn::vfx::ModuleResource* pRes = gsysFactory.CreateModule(&ctx, pDesc, &owner, nullptr, "Test");
        NN_TEST_CHECK(pRes != nullptr);
        // Its record: the name at +0x20 (none of its values are in the owner)
        struct ModuleRecord {
            u8 reserved00[0x20] = {};
            const char* pName = "Test";
        } record;
        nn::vfx::ModuleResourceInitInfo resInit;
        resInit.pOwner = &owner;
        // (the divided and mesh shapes need their emission type, the time based emission IsOneTimeEnabled,
        // which the owner does not have)
        const bool isDivided = kind == nn::vfx::ModuleKind::EmissionTimeBased ||
                               kind == nn::vfx::ModuleKind::EmitterShapeMesh ||
                               kind == nn::vfx::ModuleKind::EmitterDivide16 ||
                               kind == nn::vfx::ModuleKind::EmitterDivide32 ||
                               kind == nn::vfx::ModuleKind::EmitterDivide64 ||
                               kind == nn::vfx::ModuleKind::EmitterDivideCircle;
        NN_TEST_CHECK(pRes->Init(reinterpret_cast<const char*>(&record), resInit) != isDivided);
        // (Randomness draws its seed when it is made: by the RandomType the file has)
        if (kind == nn::vfx::ModuleKind::Randomness) continue;
        nn::vfx::ModuleCreateInfo createInfo;
        createInfo.pContext = &ctx;
        nn::vfx::Module* pModule = pRes->CreateModule(createInfo);
        NN_TEST_CHECK(pModule != nullptr);
        NN_TEST_CHECK(pModule->GetResource() == pRes);
    }

    for (const gsys::CustomModuleKind kind : {
             gsys::CustomModuleKind::Custom0,
             gsys::CustomModuleKind::Custom1,
             gsys::CustomModuleKind::Custom2,
             gsys::CustomModuleKind::Custom3,
             gsys::CustomModuleKind::Custom4,
             gsys::CustomModuleKind::Custom5,
         }) {
        desc.typeId = static_cast<u64>(kind);
        NN_TEST_CHECK(gsysFactory.IsModule(pDesc));
        NN_TEST_CHECK(gsysFactory.CreateModule(&ctx, pDesc, &owner, nullptr, "Test") != nullptr);
    }

    for (const gsys::CustomRendererKind kind : {
             gsys::CustomRendererKind::Light,
             gsys::CustomRendererKind::Volume,
             gsys::CustomRendererKind::RadialBlur,
             gsys::CustomRendererKind::Custom3,
             gsys::CustomRendererKind::Custom4,
         }) {
        desc.typeId = static_cast<u64>(kind);
        NN_TEST_CHECK(gsysFactory.IsRenderer(pDesc));
        NN_TEST_CHECK(gsysFactory.CreateRenderer(&ctx, pDesc, nullptr, "Test") != nullptr);
    }

    desc.typeId = static_cast<u64>(nn::vfx::DrawModuleKind::Default);
    NN_TEST_CHECK(gsysFactory.IsDrawModule(pDesc));
    NN_TEST_CHECK(gsysFactory.CreateDrawModule(&ctx, pDesc, nullptr, "Test") != nullptr);

    desc.typeId = static_cast<u64>(gsys::CustomDrawModuleKind::Custom0);
    NN_TEST_CHECK(gsysFactory.IsDrawModule(pDesc));
    NN_TEST_CHECK(gsysFactory.CreateDrawModule(&ctx, pDesc, nullptr, "Test") != nullptr);

    // The engine's callback slots (a virtual's member pointer is its vtable offset + 1)
    const auto slot = [](auto pMember) {
        u64 raw = 0;
        std::memcpy(&raw, &pMember, sizeof(raw));
        return raw - 1;
    };
    using CB = nn::vfx::CallbackObject;
    NN_TEST_CHECK(slot(&CB::GetPriority) == 0x10);
    NN_TEST_CHECK(slot(&CB::OnEmitterSetInit) == 0x18);
    NN_TEST_CHECK(slot(&CB::OnEmitterSetDestroy) == 0x38);
    NN_TEST_CHECK(slot(&CB::OnRendererCreate) == 0x90);
    NN_TEST_CHECK(slot(&CB::OnRendererStart) == 0xa0);
    NN_TEST_CHECK(slot(&CB::OnEmitterSetState) == 0xd8);
    NN_TEST_CHECK(slot(&CB::OnEmitterState) == 0xe0);
    NN_TEST_CHECK(slot(&CB::CheckEmitterSetDraw) == 0xf8);
    NN_TEST_CHECK(slot(&CB::OnRendererPrepare) == 0x108);
    NN_TEST_CHECK(slot(&CB::CheckRendererDraw) == 0x110);
    NN_TEST_CHECK(slot(&CB::OnProgramBind) == 0x120);
    NN_TEST_CHECK(slot(&CB::OnRendererBind) == 0x130);
    NN_TEST_CHECK(slot(&CB::OnRendererBindArgs) == 0x138);
    NN_TEST_CHECK(slot(&CB::OnPassBind) == 0x140);
    NN_TEST_CHECK(slot(&CB::OnRendererPost) == 0x148);
    NN_TEST_CHECK(slot(&CB::CheckCompute) == 0x150);
    NN_TEST_CHECK(slot(&CB::OnEmitterSetDrawBegin) == 0x190);
    NN_TEST_CHECK(slot(&CB::OnEmitterDrawEnd) == 0x1a8);
    NN_TEST_CHECK(slot(&CB::OnComputeBegin) == 0x1c0);
    NN_TEST_CHECK(slot(&CB::OnComputeEnd) == 0x1c8);
    NN_TEST_CHECK(slot(&CB::UsesPassBind) == 0x1d0);
    NN_TEST_CHECK(slot(&CB::UsesEmitterSetState) == 0x298);
    NN_TEST_CHECK(slot(&CB::UsesComputeEnd) == 0x370);
    alignas(gsys::VfxSystemCallback) static u8 cbMemory[sizeof(gsys::VfxSystemCallback)];
    auto* pCb = std::construct_at(reinterpret_cast<gsys::VfxSystemCallback*>(cbMemory));
    CB& cbBase = *pCb;
    NN_TEST_CHECK(cbBase.GetPriority() == 1000);
    NN_TEST_CHECK(cbBase.UsesRendererBind() && !cbBase.UsesRendererPost());

    struct TestCurveSource final : nn::vfx::CurveFunctionSource {};
    TestCurveSource curveSource;
    NN_TEST_CHECK(curveSource.Find(0x2f7067fc728f6b79ull, static_cast<nn::vfx::ChannelKind>(0)) ==
                  nn::vfx::FindCurveFunction(0x2f7067fc728f6b79ull));

    nn::vfx::ModuleResourceInitInfo resInit;
    resInit.pOwner = &owner;
    // A module's record: its name at +0x20 (none of its values are in the owner)
    struct ModuleRecord {
        u8 reserved00[0x20] = {};
        const char* pName = "Test";
    } const testRecord;
    const char* const kTestRecord = reinterpret_cast<const char*>(&testRecord);
    nn::vfx::VelocityDeltaResource velDeltaRes;
    NN_TEST_CHECK(velDeltaRes.Init(kTestRecord, resInit));
    NN_TEST_CHECK(velDeltaRes.velocityDeltaId != 0);

    nn::vfx::FadeInResource fadeInRes;
    NN_TEST_CHECK(fadeInRes.Init(kTestRecord, resInit));
    nn::vfx::Vfx2PhysicsResource gravityRes;
    NN_TEST_CHECK(gravityRes.Init(kTestRecord, resInit));
    nn::vfx::GpuNoiseResource fluctRes;
    NN_TEST_CHECK(fluctRes.Init(kTestRecord, resInit));
    nn::vfx::EmitterDivideCircleResource divideRes;
    NN_TEST_CHECK(!divideRes.Init(kTestRecord, resInit));   // its two values are needed

    nn::vfx::SimpleCollisionModule collisionMod;
    NN_TEST_CHECK(!collisionMod.HasAttributeBindEvent());
    NN_TEST_CHECK(collisionMod.HasParticleInitEvent());
    NN_TEST_CHECK(collisionMod.HasParticlePreCalcEvent());

    nn::vfx::VelocityDeltaModule velDeltaMod;
    NN_TEST_CHECK(velDeltaMod.HasStartEvent());
    NN_TEST_CHECK(!velDeltaMod.HasAttributeBindEvent());
    NN_TEST_CHECK(velDeltaMod.HasParticleCalcEvent());

    nn::vfx::FadeInModule fadeInMod;
    NN_TEST_CHECK(fadeInMod.HasStartEvent());
    NN_TEST_CHECK(fadeInMod.HasCalcEvent());

    // The divided shapes: their events
    nn::vfx::EmitterDivide16Module div16;
    nn::vfx::EmitterDivide32Module div32;
    nn::vfx::EmitterDivide64Module div64;
    nn::vfx::EmitterDivideCircleModule divCircle;
    NN_TEST_CHECK(div16.HasStartEvent() && div16.HasCalcEvent() && div16.HasEmitCountEvent() && div16.HasEmitShapeEvent());
    NN_TEST_CHECK(div32.HasCalcEvent() && div32.HasEmitShapeEvent());
    NN_TEST_CHECK(div64.HasCalcEvent() && div64.HasEmitShapeEvent());
    NN_TEST_CHECK(divCircle.HasEmitBatchEvent() && !divCircle.HasCalcEvent());
    nn::vfx::EmitShapeInfo shapeInfo{};
    nn::util::Float3 pos{};
    nn::util::Float3 dir{};

    // The mesh shape without a mesh: a random point of the ball, a unit direction
    nn::vfx::EmitterShapeMeshModule meshMod;
    NN_TEST_CHECK(meshMod.HasInitEvent() && meshMod.HasEmitShapeEvent() && meshMod.HasEmitCountEvent());

    // gsys::VfxModuleFactory CreateModule -> CreateModule() returns a valid Module
    desc.typeId = static_cast<u64>(gsys::CustomModuleKind::Custom0);
    nn::vfx::ModuleResource* pCustomModRes = gsysFactory.CreateModule(&ctx, pDesc, &owner, nullptr, "Custom0");
    NN_TEST_CHECK(pCustomModRes != nullptr);
    nn::vfx::ModuleCreateInfo modCreate{};
    modCreate.pContext = &ctx;
    NN_TEST_CHECK(pCustomModRes->CreateModule(modCreate) != nullptr);

    // gsys::VfxSystemCallback::OnEmitterSetState: Continue without the game's data; Stop / Finish from the data's
    // flags and the state's; a set culled when the state culls the sets of bit 5
    nn::vfx::StateCallbackInfo* pStateInfo = nullptr;
    nn::vfx::EmitterSet stateSet;
    NN_TEST_CHECK(cbBase.OnEmitterSetState(1.0f, &stateSet, *pStateInfo) == nn::vfx::EmitterState_Continue);
    gsys::VfxSetUserData stateData{};
    stateSet.SetUserData(&stateData);
    gsys::VfxGsysState& gsysState = *gsys::s_pVfxGsys;
    NN_TEST_CHECK(cbBase.OnEmitterSetState(1.0f, &stateSet, *pStateInfo) == nn::vfx::EmitterState_Continue);
    using SetFlag = gsys::VfxSetUserDataFlag;
    stateData.flags = SetFlag::Culled | SetFlag::StopWithState;
    gsysState.flags = 1u << 9;
    NN_TEST_CHECK(cbBase.OnEmitterSetState(1.0f, &stateSet, *pStateInfo) == nn::vfx::EmitterState_Stop);
    NN_TEST_CHECK(stateData.flags == SetFlag::StopWithState);
    stateData.flags = SetFlag::FinishWithState;
    gsysState.flags = 1u << 11;
    NN_TEST_CHECK(cbBase.OnEmitterSetState(1.0f, &stateSet, *pStateInfo) == nn::vfx::EmitterState_Finish);
    stateData.flags = SetFlag::CullWithState;
    gsysState.flags = 1u << 9;
    NN_TEST_CHECK(cbBase.OnEmitterSetState(1.0f, &stateSet, *pStateInfo) == nn::vfx::EmitterState_Continue);
    NN_TEST_CHECK(stateSet.GetValue368() == 1);
    gsysState.flags = 0;
    stateSet.SetUserData(nullptr);
}

void TestResourceLoadAndRelease() {
    class TestHeap final : public nn::vfx::Heap {
    public:
        using nn::vfx::Allocator::Allocate;
        void* Allocate(u64 size, u64 alignment) override {
            const u64 aligned = (used + alignment - 1) & ~(alignment - 1);
            if (aligned + size > sizeof(storage)) return nullptr;
            used = aligned + size;
            return storage + aligned;
        }
        bool IsFreeNeeded() override { return false; }

        alignas(0x1000) u8 storage[0x40000] = {};
        u64 used = 0;
    };

    struct MockResBackend final : nn::gfx::ResourceBackend {
        TEST_RESOURCE_BACKEND_NVN_PROCS
        u32 GetDeviceInteger(const nn::gfx::Device*, u32) override { return 0x100; }
        u64 GetTextureHandle(const nn::gfx::Device*, s32, s32) override { return 0; }
        u64 GetImageHandle(const nn::gfx::Device*, s32) override { return 0; }
        void MemoryPoolFinalize(NvnMemoryPoolObject*) override { ++poolFinalizeCount; }
        nn::gfx::NvnMemoryPoolFlags MemoryPoolGetFlags(NvnMemoryPoolObject*) override { return nn::gfx::NvnMemoryPoolFlags::CpuCached | nn::gfx::NvnMemoryPoolFlags::GpuCached; }
        void MemoryPoolFlushMappedRange(NvnMemoryPoolObject*, s64, u64) override {}
        void MemoryPoolInvalidateMappedRange(NvnMemoryPoolObject*, s64, u64) override {}
        void BufferInit(NvnBufferObject*, const nn::gfx::Device*, NvnMemoryPoolObject*, s64, u64) override { ++bufferInitCount; }
        void BufferFinalize(NvnBufferObject*) override { ++bufferFinalizeCount; }
        u64 BufferGetAddress(const NvnBufferObject*) override { return 0x12000; }
        void* BufferMap(const NvnBufferObject*) override { return mappedStaging; }
        void BufferFlushMappedRange(const NvnBufferObject*, s64, u64) override {}
        void BufferInvalidateMappedRange(const NvnBufferObject*, s64, u64) override {}
        void TextureCalcSizes(const nn::gfx::Device*, const nn::gfx::TextureDesc&, u64*, u64*, u64*, u32*) override {}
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
        bool MemoryPoolInitialize(NvnMemoryPoolObject*, const NvnMemoryPoolBuilderObject*) override {
            ++poolInitCount;
            return true;
        }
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
        void QueuePresentTexture(NvnQueueObject*, NvnWindowObject*, s32) override {}
        u32 SyncWait(const NvnSyncObject*, u64) override { return 1; }
        void EventSignal(NvnEventObject*, u32, u32) override {}

        s32 poolInitCount = 0;
        s32 poolFinalizeCount = 0;
        s32 bufferInitCount = 0;
        s32 bufferFinalizeCount = 0;
        alignas(16) u8 mappedStaging[256] = {};
    };

    MockResBackend backend;
    nn::gfx::SetResourceBackend(&backend);
    TestHeap heap;

    // 1. ShaderFile::Init: rejects non-"nvn2"; a file without a container is relocated and fails (as the engine's);
    // without a shader file it succeeds
    struct MockRelocBinary {
        nn::gfx::ResShaderFile file{};
        nn::util::RelocationTable reloc{};
    } shaderBin;
    shaderBin.file.header.relocationTableOffset = sizeof(nn::util::BinaryFileHeader);
    shaderBin.reloc.thisOffset = sizeof(nn::util::BinaryFileHeader);
    nn::vfx::ShaderFileData badShaderData{};
    badShaderData.pPlatform = "gl";
    nn::vfx::ShaderFile shaderFile;
    NN_TEST_CHECK(!shaderFile.Init(nullptr, reinterpret_cast<const u8*>(&badShaderData), nullptr));
    NN_TEST_CHECK(!shaderFile.IsInitialized());

    nn::vfx::ShaderFileData goodShaderData{};
    goodShaderData.pResShaderFile = &shaderBin.file;
    goodShaderData.pPlatform = "nvn2";
    {
        nn::vfx::System shaderSystem{};
        NN_TEST_CHECK(!shaderFile.Init(nullptr, reinterpret_cast<const u8*>(&goodShaderData), &shaderSystem));
        NN_TEST_CHECK(!shaderFile.IsInitialized());
        NN_TEST_CHECK(shaderBin.file.header.IsRelocated());
    }
    nn::vfx::ShaderFileData emptyShaderData{};
    emptyShaderData.pPlatform = "nvn2";
    emptyShaderData.reserved30 = 0x40;
    NN_TEST_CHECK(shaderFile.Init(nullptr, reinterpret_cast<const u8*>(&emptyShaderData), nullptr));
    NN_TEST_CHECK(shaderFile.IsInitialized());
    NN_TEST_CHECK(shaderFile.reserved10 == 0x40);
    shaderFile.Finalize(nullptr, nullptr);
    NN_TEST_CHECK(!shaderFile.IsInitialized());
    NN_TEST_CHECK(shaderFile.pData == nullptr && shaderFile.reserved10 == 0);

    // 2. LoadTextureFile: relocates and initializes memory pool
    struct MockTextureBlock {
        nn::util::BinaryBlockHeader header{};
        u8 payload[64] = {};
    } texBlock;
    texBlock.header.blockSize = sizeof(MockTextureBlock);
    nn::gfx::MemoryPool texPool{};
    struct FullMockTextureFile {
        nn::vfx::TextureFile file{};
        nn::util::RelocationTable reloc{};
    } fullTexFile;
    fullTexFile.file.header.relocationTableOffset = NN_OFFSETOF(FullMockTextureFile, reloc);
    fullTexFile.reloc.thisOffset = NN_OFFSETOF(FullMockTextureFile, reloc);
    fullTexFile.file.pTextureDataBlock = &texBlock.header;
    fullTexFile.file.pMemoryPool = &texPool;
    nn::vfx::TextureFile* pLoadedTex = nn::vfx::LoadTextureFile(&g_TestDevice, &fullTexFile.file);
    NN_TEST_CHECK(pLoadedTex == &fullTexFile.file);
    NN_TEST_CHECK(fullTexFile.file.header.IsRelocated());
    NN_TEST_CHECK(backend.poolInitCount == 1);

    // 3. MeshPrimitive::Init & Finalize
    // (the engine's layout: an attribute names its data's slot in the header, its buffer's and its record's formats)
    struct MockMeshAttr {
        const char* pName = nullptr;
        u8 slot = 0;
        u8 bufferFormat = 0;
        u8 attributeFormat = 0;
        u8 pad[5] = {};
    };
    const f32 positions[9] = {0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f};
    const f32 uvs[6] = {0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f};
    const u32 indices[3] = {0, 1, 2};
    MockMeshAttr attrs[3] = {{"NnVfx3VertexAttrPosition0", 0, 2, 2, {}},
                             {"NnVfx3VertexAttrUv0", 6, 1, 1, {}},
                             {"NnVfx3VertexAttrColor0", 4, 4, 3, {}}};   // no buffer
    struct MockMeshData {
        u8 reserved00[0x10] = {};
        s32 vertexCount = 3;
        s32 indexCount = 3;
        const MockMeshAttr* pAttributes = nullptr;
        s32 attributeCount = 3;
        s32 attributeStride = sizeof(MockMeshAttr);
        const void* pIndexData = nullptr;
        u8 reserved30[8] = {};
        struct {
            const void* pData = nullptr;
            u64 reserved = 0;
        } attributeData[10];
    } meshData;
    meshData.pAttributes = attrs;
    meshData.pIndexData = indices;
    meshData.attributeData[0].pData = positions;
    meshData.attributeData[6].pData = uvs;

    nn::vfx::MeshPrimitive mesh;
    NN_TEST_CHECK(mesh.Init(&g_TestDevice, &heap, reinterpret_cast<const nn::vfx::MeshFileHeader*>(&meshData), "TriMesh",
                            "TriMesh"));
    NN_TEST_CHECK(mesh.GetVertexBufferCount() == 3);
    NN_TEST_CHECK(backend.bufferInitCount == 3);
    const nn::vfx::VertexBufferRecord* pRecords = mesh.GetVertexBufferRecords();
    NN_TEST_CHECK(mesh.GetPosition(1).x == 1.0f && mesh.GetUv0(2).y == 1.0f && mesh.GetColor0(0).w == 1.0f);
    NN_TEST_CHECK(mesh.GetNormal(0).z == 1.0f && mesh.GetTangent(0).x == 1.0f && mesh.GetBinormal(0).y == 1.0f);
    NN_TEST_CHECK(pRecords[0].size == sizeof(positions) && pRecords[0].stride == 12 && pRecords[0].format == 0x1805);
    NN_TEST_CHECK(pRecords[1].size == sizeof(uvs) && pRecords[1].stride == 8 && pRecords[1].format == 0x1705);
    NN_TEST_CHECK(pRecords[2].size == 0 && pRecords[2].stride == 16 && pRecords[2].format == 0x1905);
    mesh.Finalize(nullptr, &heap);
    NN_TEST_CHECK(mesh.GetVertexBufferCount() == 0);
    NN_TEST_CHECK(backend.bufferFinalizeCount == 3);

    // 4. Resource::Load & Resource::Release end-to-end
    const char* emitterName = "SparkSet";
    nn::vfx::EmitterOwnerState emitterOwnerState{};
    emitterOwnerState.pName = "SparkEmitter";
    emitterOwnerState.calcType = 0;
    const nn::vfx::EmitterOwnerState* emitterOwners[1] = {&emitterOwnerState};

    nn::vfx::EmitterSetData setData{};
    setData.pName = emitterName;
    setData.ppEmitterOwners = emitterOwners;
    setData.emitterCount = 1;
    setData.emitterStride = sizeof(nn::vfx::EmitterOwnerState*);

    const char* shaderNames[1] = {"101"};
    const s32 shaderIndices[1] = {0};
    const u64 shaderHashes[1] = {nn::vfx::CalcNameHash("101")};
    nn::vfx::ShaderFileData resShaderData{};
    resShaderData.pPlatform = "nvn2";
    resShaderData.shaders.ppNames = shaderNames;
    resShaderData.shaders.pValues = reinterpret_cast<const u8*>(shaderIndices);
    resShaderData.shaders.pHashes = shaderHashes;
    resShaderData.shaders.count = 1;
    resShaderData.shaders.valueStride = sizeof(s32);

    nn::vfx::ResourceData resData{};
    resData.emitterSets.count = 1;
    resData.emitterSets.stride = sizeof(nn::vfx::EmitterSetData);
    resData.emitterSets.pItems = reinterpret_cast<const u8*>(&setData);
    resData.shaderFiles.count = 1;
    resData.shaderFiles.stride = sizeof(nn::vfx::ShaderFileData);
    resData.shaderFiles.pItems = reinterpret_cast<u8*>(&resShaderData);

    class TestModuleFactory final : public nn::vfx::ModuleFactory {};
    TestModuleFactory modFactory;
    nn::vfx::ResourceFactories factories{};
    factories.pModuleFactory = &modFactory;

    nn::vfx::System system{};   // (a context is only ever its system's member)
    nn::vfx::InitContext& ctx = system.ContextRef();
    ctx.pHeap = &heap;

    nn::vfx::ResourceLoadInfo loadInfo{&factories, &system, &ctx, 0};

    nn::vfx::Resource resource;
    NN_TEST_CHECK(resource.Load(resData, loadInfo, 42, "TestRes"));
    NN_TEST_CHECK(resource.IsReady());
    NN_TEST_CHECK(resource.GetId() == 42u);
    NN_TEST_CHECK(resource.GetEmitterSetOwners().count == 1);
    NN_TEST_CHECK(resource.GetEmitterSetOwners().pItems[0]->pName != nullptr);
    NN_TEST_CHECK(resource.GetEmitterSetNames().count == 1);
    NN_TEST_CHECK(std::string_view(resource.GetEmitterSetNames().pItems[0].pText,
                                   resource.GetEmitterSetNames().pItems[0].length) == "SparkSet");

    resource.Release(loadInfo);
    NN_TEST_CHECK(!resource.IsReady());
    NN_TEST_CHECK(resource.GetEmitterSetOwners().count == 0);

    // 5. RuntimeManager::Initialize & System::Initialize
    alignas(16) u8 mgrHeapStorage[0x4000] = {};
    nn::vfx::RuntimeManagerInfo mgrInfo{};
    nn::vfx::RuntimeManager runtimeMgr;
    runtimeMgr.SetMemory(mgrHeapStorage, sizeof(mgrHeapStorage));
    NN_TEST_CHECK(runtimeMgr.Initialize(mgrInfo));
    NN_TEST_CHECK(runtimeMgr.IsInitialized());
    NN_TEST_CHECK(runtimeMgr.GetHeap() != nullptr);
    NN_TEST_CHECK(runtimeMgr.GetModuleFactory() != nullptr);
    runtimeMgr.Finalize();
    NN_TEST_CHECK(!runtimeMgr.IsInitialized());

    nn::vfx::SystemInfo sysInfo{};
    sysInfo.gpuHeapSize = 0x2000;
    sysInfo.bufferCount = 2;
    sysInfo.groupCount = 4;
    sysInfo.coreCount = 2;
    sysInfo.coreCountA = 2;
    sysInfo.coreCountB = 2;
    sysInfo.maxEmitterSetCount = 16;

    nn::vfx::CalcResource calcRes{};
    nn::vfx::System initSystem{};
    NN_TEST_CHECK(initSystem.Initialize(&g_TestDevice, &heap, &heap, &calcRes, sysInfo, "TestVfxSystem"));
    NN_TEST_CHECK(initSystem.IsInitialized());
    NN_TEST_CHECK(initSystem.GetBufferCount() == 2);
    NN_TEST_CHECK(initSystem.GetGroupCount() == 4);
    NN_TEST_CHECK(initSystem.GetDuration() == 3000000.0f);
    NN_TEST_CHECK(initSystem.ContextRef().ready == 1);
    NN_TEST_CHECK(initSystem.ContextRef().pGpuHeap != nullptr);
    initSystem.Finalize();
    NN_TEST_CHECK(!initSystem.IsInitialized());
    NN_TEST_CHECK(initSystem.ContextRef().pGpuHeap == nullptr);

    nn::gfx::SetResourceBackend(nullptr);
}

// gsys' blur module: without an emitter, or a link, it makes nothing
void TestVfxBlurModule() {
    // (made and freed as the engine does: its destructor, which tells the game, does not run)
    alignas(gsys::VfxBlurDrawModule) static unsigned char storage[sizeof(gsys::VfxBlurDrawModule)];
    gsys::VfxBlurDrawModule& module = *std::construct_at(reinterpret_cast<gsys::VfxBlurDrawModule*>(storage));
    nn::vfx::RenderInfo info{};
    NN_TEST_CHECK(module.FindPrimitive(info) == nullptr);
    game::ProcLink link;
    NN_TEST_CHECK(!link.IsSet() && !link.IsAlive());
    NN_TEST_CHECK(module.HasPrimitiveOverrideEvent() && module.HasCalcEvent());
}

// gsys' blur mesh: a record of the game's pool becomes an object of libs with its values; its vertex input
void TestVfxBlurPrimitive() {
    static gsys::VfxBlurPrimitiveRecord record;
    gsys::VfxBlurPrimitiveData data;
    data.isValid = 1;
    data.bufferCount = 3;
    data.vertexCount = 12;
    data.stride = 0xc;
    nn::gfx::GpuAddress block[4];
    data.pAddressBlock = block;
    std::memcpy(record.primitiveStorage + sizeof(void*), &data, sizeof(data));
    const gsys::VfxBlurPrimitive* pPrimitive = record.AdoptPrimitive();
    NN_TEST_CHECK(pPrimitive->GetVertexCount() == 12);
    NN_TEST_CHECK(pPrimitive->GetVertexBufferCount() == 3);
    const nn::vfx::Primitive& base = *pPrimitive;
    NN_TEST_CHECK(base.GetNormal(0).z == 1.0f);

    nn::gfx::VertexAttributeStateInfo attributes[3];
    nn::gfx::VertexBufferStateInfo buffers[3];
    for (auto& attribute : attributes) attribute.location = 7;
    base.GetVertexInput(attributes, 3, buffers, 3, nullptr);
    NN_TEST_CHECK(attributes[0].format == nn::gfx::AttributeFormat_32_32_32_Float);
    NN_TEST_CHECK(attributes[2].format == nn::gfx::AttributeFormat_32_32_Float);
    NN_TEST_CHECK(attributes[2].bufferIndex == 2 && attributes[2].location == 7);
    NN_TEST_CHECK(buffers[1].stride == 0xc);
    // too few attributes: nothing
    buffers[1].stride = 0;
    base.GetVertexInput(attributes, 2, buffers, 3, nullptr);
    NN_TEST_CHECK(buffers[1].stride == 0);
}

}  // namespace

// The curves over a particle's life take the lifespan, the time and the birth time; the age is a part of the lifespan
void TestParticleCurves() {
    using nn::vfx::Float3Key;
    using nn::vfx::FloatKey;
    const auto pFloat3 = reinterpret_cast<nn::vfx::LifeCurveFunction<Float3Key>>(nn::vfx::FindCurveFunction(0xfd22be1c4488f0bbull));
    NN_TEST_CHECK(pFloat3 != nullptr);
    Float3Key keys3[2]{};
    keys3[1].value = {1.0f, 2.0f, 4.0f};
    keys3[1].time = 1.0f;
    const nn::util::Float3 mid = pFloat3(keys3, 10, 15.0f, 10.0f);
    NN_TEST_CHECK(mid.x == 0.5f && mid.y == 1.0f && mid.z == 2.0f);
    const nn::util::Float3 end = pFloat3(keys3, 10, 40.0f, 10.0f);
    NN_TEST_CHECK(end.x == 1.0f && end.z == 4.0f);

    const auto pFloat = reinterpret_cast<nn::vfx::LifeCurveFunction<FloatKey>>(nn::vfx::FindCurveFunction(0x7e494d9c38cb9d5eull));
    NN_TEST_CHECK(pFloat != nullptr);
    const FloatKey keys[2] = {{2.0f, 0.0f}, {4.0f, 1.0f}};
    NN_TEST_CHECK(pFloat(keys, 4, 3.0f, 2.0f) == 2.5f);

    // Navi's colour: over the age, looped from a random start
    const auto pLooped = reinterpret_cast<nn::vfx::LoopedCurveFunction<Float3Key>>(nn::vfx::FindCurveFunction(0x2989b99408db9084ull));
    NN_TEST_CHECK(pLooped != nullptr);
    Float3Key keys5[5]{};
    for (int i = 0; i < 5; ++i) {
        keys5[i].value = {static_cast<f32>(i), 0.0f, 0.0f};
        keys5[i].time = static_cast<f32>(i);
    }
    NN_TEST_CHECK(pLooped(keys5, 1.0f, 0.5f, 4.0f).x == 3.0f);

    // The whole table: a pick of three (a half goes to the second), two values split at a half (to the first)
    const auto pPick3 = reinterpret_cast<nn::vfx::PickFunction<FloatKey>>(nn::vfx::FindCurveFunction(0xe34c9b44ae31e7e4ull));
    const f32 picks[3] = {1.0f, 2.0f, 3.0f};
    NN_TEST_CHECK(pPick3(picks, 0.2f) == 1.0f && pPick3(picks, 0.5f) == 2.0f && pPick3(picks, 0.9f) == 3.0f);
    const auto pPick2 = reinterpret_cast<nn::vfx::PickFunction<FloatKey>>(nn::vfx::FindCurveFunction(0x1940be588e563154ull));
    NN_TEST_CHECK(pPick2(picks, 0.5f) == 1.0f && pPick2(picks, 0.51f) == 2.0f);
    // Looped over the life: a step function's loop is the length itself, a linear one's a part of the lifespan
    const FloatKey halves[2] = {{0.0f, 0.0f}, {1.0f, 0.5f}};
    const auto pStepLoop =
        reinterpret_cast<nn::vfx::LoopedLifeCurveFunction<FloatKey>>(nn::vfx::FindCurveFunction(0xd86ae4d7d350e81dull));
    NN_TEST_CHECK(pStepLoop(halves, 10, 7.0f, 0.0f, 0.0f, 5.0f) == 1.0f);
    const FloatKey ramp[2] = {{0.0f, 0.0f}, {1.0f, 1.0f}};
    const auto pLinearLoop =
        reinterpret_cast<nn::vfx::LoopedLifeCurveFunction<FloatKey>>(nn::vfx::FindCurveFunction(0x9a2e1dbd7a09a4d5ull));
    NN_TEST_CHECK(std::fabs(pLinearLoop(ramp, 10, 7.0f, 0.0f, 0.0f, 5.0f) - 0.2f) < 1e-5f);
    // An int's linear function gives the last key's value
    const nn::vfx::IntKey ints[2] = {{3, 0.0f}, {7, 1.0f}};
    const auto pInt = reinterpret_cast<nn::vfx::CurveFunction<nn::vfx::IntKey>>(nn::vfx::FindCurveFunction(0x43f31cd0c11ee14full));
    NN_TEST_CHECK(pInt(ints, 0.5f) == 3 && pInt(ints, 1.0f) == 7);

    // A Float3 pick read with a particle: its state is the function, the values from +0x10 (0x10 apart) and then the
    // particle's random number's reference (here the CPU slot's first random)
    struct PickState {
        nn::vfx::AnyCurveFunction pFunction;
        u64 reserved08;
        nn::util::Float4 values[3];
        nn::vfx::ParticleAttributeRef random;
    };
    static_assert(NN_OFFSETOF(PickState, values) == 0x10 && NN_OFFSETOF(PickState, random) == 0x40);
    alignas(0x10) PickState pick{};
    pick.pFunction = nn::vfx::FindCurveFunction(0xb2e6d76842f89cf5ull);   // Float3, uniform, three values
    NN_TEST_CHECK(pick.pFunction != nullptr);
    pick.values[0] = {1.0f, 0.0f, 0.0f, 0.0f};
    pick.values[1] = {0.0f, 2.0f, 0.0f, 0.0f};
    pick.values[2] = {0.0f, 0.0f, 3.0f, 0.0f};
    pick.random.source = nn::vfx::ParticleAttributeSource_CpuSlot18;
    nn::vfx::ChannelAnimation animation{};
    animation.pState = &pick;
    animation.kind = nn::vfx::AnimationKind_Float3Pick + 3 - nn::vfx::MinCurveKeyCount;
    nn::vfx::Float3ChannelRef ref{};
    ref.pAnimation = &animation;
    nn::vfx::EmitterOwner owner;
    nn::vfx::Emitter emitter(&owner);
    nn::vfx::ParticleLifeSlot lifeSlots[2]{};
    nn::vfx::ParticleCpuSlot cpuSlots[2]{};
    cpuSlots[0].random0 = 0.1f;
    cpuSlots[1].random0 = 0.9f;
    emitter.LifeSlotsRef() = lifeSlots;
    emitter.CpuSlotsRef() = cpuSlots;
    const nn::util::Float3 first = ref.Evaluate(nn::vfx::ChannelParticle{&emitter, 0});
    const nn::util::Float3 last = ref.Evaluate(nn::vfx::ChannelParticle{&emitter, 1});
    NN_TEST_CHECK(first.x == 1.0f && first.y == 0.0f && first.z == 0.0f);
    NN_TEST_CHECK(last.x == 0.0f && last.y == 0.0f && last.z == 3.0f);
    emitter.LifeSlotsRef() = nullptr;
    emitter.CpuSlotsRef() = nullptr;
}

int main() {
    TestParticleCurves();
    TestTemporaryBufferUpload();
    TestVfxBlurPrimitive();
    TestVfxBlurModule();
    TestEmitterBuffersAndMesh();
    TestGpuHeapAndValueSources();
    TestGsysVfxFactoryAndModules();
    TestResourceLoadAndRelease();
    return nn::test::g_Failures == 0 ? 0 : 1;
}
