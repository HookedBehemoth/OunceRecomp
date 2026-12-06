#include "gsys/gsys_VfxCallback.h"
#include "gsys/gsys_VfxModuleFactory.h"
#include "nn/vfx/vfx_Curve.h"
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

namespace {

s32 g_FlushCount = 0;

void* TestMapBuffer(nn::gfx::vk::VulkanBufferHandle* pHandle) {
    return pHandle ? pHandle->pMapped : nullptr;
}

void TestFlushBuffer(nn::gfx::vk::VulkanBufferHandle*, isize, usize) {
    ++g_FlushCount;
}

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

    void BindBlendState(void*, const nn::gfx::BlendTargetState*) override {}
    void BindChannelMaskState(void*, const void*) override {}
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
    void BindVertexBuffer(void*, s32, u64 addr, usize size) override {
        ++vbCount;
        lastAddr = addr;
        lastSize = size;
    }
    void BindUniformBuffer(void*, u32, s32, u64 addr, usize size) override {
        ++uboCount;
        lastAddr = addr;
        lastSize = size;
    }
    void BindStorageBuffer(void*, u32, s32, u64 addr, usize size) override {
        ++ssboCount;
        lastAddr = addr;
        lastSize = size;
    }
    u64 GetTextureHandle(void*, u32, u32) override { return 0; }
    void BindTexture(void*, u32, s32, u64) override {}
    void DrawArraysInstanced(void*, u32 topology, s32, s32, s32 instanceCount, s32 baseInstance) override {
        ++drawArraysCount;
        lastTopology = topology;
        lastInstances = instanceCount;
        lastBaseInstance = baseInstance;
    }
    void DrawElementsInstanced(void*, u32, u32, u64 addr, s32, s32, s32, s32) override {
        ++drawCount;
        lastAddr = addr;
    }
};

void TestTemporaryBufferUpload() {
    nn::gfx::vk::VulkanDispatch vkDispatch;
    vkDispatch.mapBuffer = &TestMapBuffer;
    vkDispatch.flushBuffer = &TestFlushBuffer;
    nn::gfx::vk::SetActiveVulkanDispatch(&vkDispatch);

    u8 backing[0x1000] = {};
    nn::gfx::vk::VulkanBufferHandle bufHandle;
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
            m_SubCount = subs;
            m_IndexCount = idxCount;
            m_IndexBuffer = idxBuf;
            m_pVertexBuffers = pVbs;
            m_VertexBufferCount = vbCount;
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
        void TextureCalcSizes(const void*, const nn::gfx::TextureDesc&, u64*, u64*, u64*, u32*) override {}
        bool TextureInit(void*, const void*, const nn::gfx::TextureDesc&, void*, s64) override { return true; }
        void TextureFinalize(void*) override {}
        u32 TextureGetTarget(const void*) override { return 0; }
        s32 TextureGetWidth(const void*) override { return 0; }
        s32 TextureGetHeight(const void*) override { return 0; }
        s32 TextureGetDepth(const void*) override { return 0; }
        u32 TextureGetFormat(const void*) override { return 0; }
        u32 TextureGetFlags(const void*) override { return 0; }
        u64 TextureGetAddress(const void*) override { return 0; }
        void TextureWriteTexels(const void*, const void*, const nn::gfx::CopyRegion*, const void*) override {}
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
        void QueueSubmitCommands(void*, s32, const u64*) override {}
        void QueueFlush(void*) override {}
        void QueueFinish(void*) override {}
        void QueueFenceSync(void*, void*, u32, u32) override {}
        void QueuePresentTexture(void*, void*, s32) override {}
        u32 SyncWait(const void*, u64) override { return 1; }
        void EventSignal(void*, u32, u32) override {}
    };

    MockResBackend resBackend;
    nn::gfx::SetResourceBackend(&resBackend);

    TestAllocator allocator;
    {
        nn::vfx::DefaultMemoryPoolHeap gpuHeap;
        NN_TEST_CHECK(gpuHeap.Init(nullptr, allocator, 0x22, 0x10000, 0x1000, 2));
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
    nn::vfx::InitContext ctx;
    ctx.pHeap = &heap;
    ctx.pSetHeap = &heap;
    nn::vfx::DefaultModuleFactory factory;

    nn::vfx::RendererData moduleData;
    const char* pModuleDesc = reinterpret_cast<const char*>(&moduleData);
    for (const nn::vfx::ModuleKind kind : {
             nn::vfx::ModuleKind::Physics,
             nn::vfx::ModuleKind::EmissionDistanceBased,
             nn::vfx::ModuleKind::Lifetime,
             nn::vfx::ModuleKind::Randomness,
             nn::vfx::ModuleKind::InheritVelocity,
             nn::vfx::ModuleKind::EmissionTimeBased,
             nn::vfx::ModuleKind::StartingVelocity,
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
    nn::vfx::RendererModuleResource* pRenRes = factory.CreateRenderer(&ctx, pRendererDesc, nullptr, "Test");
    NN_TEST_CHECK(pRenRes != nullptr);
    nn::vfx::RendererCreateInfo renCreate;
    renCreate.pContext = &ctx;
    nn::vfx::Renderer* pRen = pRenRes->CreateRenderer(renCreate);
    NN_TEST_CHECK(pRen != nullptr);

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

    nn::vfx::EmissionTimeBasedResource timeRes;
    NN_TEST_CHECK(timeRes.Init(nullptr, modInit));
    NN_TEST_CHECK(timeRes.rateId != 0);

    nn::vfx::EmissionDistanceBasedResource distRes;
    NN_TEST_CHECK(distRes.Init(nullptr, modInit));

    nn::vfx::LifetimeResource lifeRes;
    NN_TEST_CHECK(lifeRes.Init(nullptr, modInit));
    NN_TEST_CHECK(lifeRes.lifespanId != 0);

    nn::vfx::StartingVelocityResource velRes;
    NN_TEST_CHECK(velRes.Init(nullptr, modInit));

    nn::vfx::InheritVelocityResource inheritRes;
    NN_TEST_CHECK(inheritRes.Init(nullptr, modInit));

    nn::vfx::RandomnessResource randRes;
    NN_TEST_CHECK(randRes.Init(nullptr, modInit));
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
    nn::vfx::InitContext ctx;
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
             nn::vfx::ModuleKind::Fluctuation,
             nn::vfx::ModuleKind::EmitterShapeBoxSurface,
             nn::vfx::ModuleKind::Gravity,
             nn::vfx::ModuleKind::Random2,
             nn::vfx::ModuleKind::CurlNoise,
             nn::vfx::ModuleKind::EmitterShapeCylinder,
             nn::vfx::ModuleKind::EmitterShapeSphereFill,
             nn::vfx::ModuleKind::EmitterEvent,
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
             nn::vfx::ModuleKind::EmissionTimeBased2,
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
        nn::vfx::ModuleCreateInfo createInfo;
        createInfo.pContext = &ctx;
        NN_TEST_CHECK(pRes->CreateModule(createInfo) != nullptr);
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

    gsys::VfxSystemCallback cb;
    nn::vfx::CallbackObject& cbBase = cb;
    nn::vfx::EmitterSetEventInfo esetEvent{};
    nn::vfx::EmitterSetOwner esetOwner{};
    NN_TEST_CHECK(cbBase.OnEmitterSetValuesInit(nullptr, esetOwner, esetEvent));
    nn::vfx::EmitterEventInfo emitterEvent{};
    NN_TEST_CHECK(cbBase.OnEmitterModulesInit(nullptr, owner, emitterEvent));

    struct TestCurveSource final : nn::vfx::CurveFunctionSource {};
    TestCurveSource curveSource;
    (void)curveSource.Find(0, static_cast<nn::vfx::ChannelKind>(0));

    nn::vfx::ModuleResourceInitInfo resInit;
    resInit.pOwner = &owner;
    nn::vfx::VelocityDeltaResource velDeltaRes;
    NN_TEST_CHECK(velDeltaRes.Init(nullptr, resInit));
    NN_TEST_CHECK(velDeltaRes.velocityDeltaId != 0);

    nn::vfx::FadeInResource fadeInRes;
    NN_TEST_CHECK(fadeInRes.Init(nullptr, resInit));
    nn::vfx::GravityResource gravityRes;
    NN_TEST_CHECK(gravityRes.Init(nullptr, resInit));
    nn::vfx::FluctuationResource fluctRes;
    NN_TEST_CHECK(fluctRes.Init(nullptr, resInit));
    nn::vfx::EmissionDivideResource divideRes;
    NN_TEST_CHECK(divideRes.Init(nullptr, resInit));

    nn::vfx::SimpleCollisionModule collisionMod;
    NN_TEST_CHECK(collisionMod.HasAttributeBindEvent());
    NN_TEST_CHECK(collisionMod.HasParticleInitEvent());
    NN_TEST_CHECK(collisionMod.HasParticleCalcEvent());

    nn::vfx::VelocityDeltaModule velDeltaMod;
    NN_TEST_CHECK(velDeltaMod.HasStartEvent());
    NN_TEST_CHECK(velDeltaMod.HasAttributeBindEvent());
    NN_TEST_CHECK(velDeltaMod.HasParticleCalcEvent());

    nn::vfx::FadeInModule fadeInMod;
    NN_TEST_CHECK(fadeInMod.HasStartEvent());
    NN_TEST_CHECK(fadeInMod.HasCalcEvent());

    // EmissionDivideModuleT variants: EmitCount + EmitShape
    nn::vfx::EmissionDivideModuleT<nn::vfx::DivideShapeKind::Divide16> div16;
    nn::vfx::EmissionDivideModuleT<nn::vfx::DivideShapeKind::Divide32> div32;
    nn::vfx::EmissionDivideModuleT<nn::vfx::DivideShapeKind::Divide64> div64;
    nn::vfx::EmissionDivideModuleT<nn::vfx::DivideShapeKind::DivideCircle> divCircle;
    NN_TEST_CHECK(div16.HasStartEvent());
    NN_TEST_CHECK(div16.HasEmitCountEvent());
    NN_TEST_CHECK(div16.HasEmitShapeEvent());
    NN_TEST_CHECK(div32.IsEmissionReplaced());
    nn::vfx::EmitBatchInfo batchInfo{};
    NN_TEST_CHECK(div64.ModifyEmitCount(batchInfo, 4) == 4);
    nn::vfx::EmitShapeInfo shapeInfo{};
    nn::util::Float3 pos{};
    nn::util::Float3 dir{};
    NN_TEST_CHECK(div16.OnEmitShape(&pos, &dir, shapeInfo));
    NN_TEST_CHECK(div32.OnEmitShape(&pos, &dir, shapeInfo));
    NN_TEST_CHECK(div64.OnEmitShape(&pos, &dir, shapeInfo));
    NN_TEST_CHECK(divCircle.OnEmitShape(&pos, &dir, shapeInfo));

    // EmitterEventModule
    nn::vfx::EmitterEventModule eventMod;
    NN_TEST_CHECK(eventMod.HasStartEvent());
    NN_TEST_CHECK(eventMod.HasEmitShapeEvent());
    NN_TEST_CHECK(eventMod.OnEmitShape(&pos, &dir, shapeInfo));

    // gsys::VfxModuleFactory CreateModule -> CreateModule() returns a valid Module
    desc.typeId = static_cast<u64>(gsys::CustomModuleKind::Custom0);
    nn::vfx::ModuleResource* pCustomModRes = gsysFactory.CreateModule(&ctx, pDesc, &owner, nullptr, "Custom0");
    NN_TEST_CHECK(pCustomModRes != nullptr);
    nn::vfx::ModuleCreateInfo modCreate{};
    modCreate.pContext = &ctx;
    NN_TEST_CHECK(pCustomModRes->CreateModule(modCreate) != nullptr);

    // gsys::VfxSystemCallback::OnEmitterSetState returns Continue
    nn::vfx::StateCallbackInfo* pStateInfo = nullptr;
    NN_TEST_CHECK(cbBase.OnEmitterSetState(1.0f, nullptr, *pStateInfo) == nn::vfx::EmitterState_Continue);
}

void TestResourceLoadAndRelease() {
    class TestHeap final : public nn::vfx::Heap {
    public:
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
        u32 GetDeviceInteger(const void*, u32) override { return 0x100; }
        u64 GetTextureHandle(const void*, s32, s32) override { return 0; }
        u64 GetImageHandle(const void*, s32) override { return 0; }
        void MemoryPoolInit(void*, const void*, u32, void*, u64) override { ++poolInitCount; }
        void MemoryPoolFinalize(void*) override { ++poolFinalizeCount; }
        u32 MemoryPoolGetFlags(void*) override { return 0x24; }
        void MemoryPoolFlushMappedRange(void*, s64, u64) override {}
        void MemoryPoolInvalidateMappedRange(void*, s64, u64) override {}
        void BufferInit(void*, const void*, void*, s64, u64) override { ++bufferInitCount; }
        void BufferFinalize(void*) override { ++bufferFinalizeCount; }
        u64 BufferGetAddress(const void*) override { return 0x12000; }
        void* BufferMap(const void*) override { return mappedStaging; }
        void BufferFlushMappedRange(const void*, s64, u64) override {}
        void BufferInvalidateMappedRange(const void*, s64, u64) override {}
        void TextureCalcSizes(const void*, const nn::gfx::TextureDesc&, u64*, u64*, u64*, u32*) override {}
        bool TextureInit(void*, const void*, const nn::gfx::TextureDesc&, void*, s64) override { return true; }
        void TextureFinalize(void*) override {}
        u32 TextureGetTarget(const void*) override { return 0; }
        s32 TextureGetWidth(const void*) override { return 0; }
        s32 TextureGetHeight(const void*) override { return 0; }
        s32 TextureGetDepth(const void*) override { return 0; }
        u32 TextureGetFormat(const void*) override { return 0; }
        u32 TextureGetFlags(const void*) override { return 0; }
        u64 TextureGetAddress(const void*) override { return 0; }
        void TextureWriteTexels(const void*, const void*, const nn::gfx::CopyRegion*, const void*) override {}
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
        void QueueSubmitCommands(void*, s32, const u64*) override {}
        void QueueFlush(void*) override {}
        void QueueFinish(void*) override {}
        void QueueFenceSync(void*, void*, u32, u32) override {}
        void QueuePresentTexture(void*, void*, s32) override {}
        u32 SyncWait(const void*, u64) override { return 1; }
        void EventSignal(void*, u32, u32) override {}

        s32 poolInitCount = 0;
        s32 poolFinalizeCount = 0;
        s32 bufferInitCount = 0;
        s32 bufferFinalizeCount = 0;
        alignas(16) u8 mappedStaging[256] = {};
    };

    MockResBackend backend;
    nn::gfx::SetResourceBackend(&backend);
    TestHeap heap;

    // 1. ShaderFile::Init: rejects non-"nvn2", accepts "nvn2" and relocates header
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
    NN_TEST_CHECK(shaderFile.Init(nullptr, reinterpret_cast<const u8*>(&goodShaderData), nullptr));
    NN_TEST_CHECK(shaderFile.IsInitialized());
    NN_TEST_CHECK(shaderBin.file.header.IsRelocated());
    shaderFile.Finalize(nullptr, nullptr);
    NN_TEST_CHECK(!shaderFile.IsInitialized());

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
    fullTexFile.file.header.relocationTableOffset = offsetof(FullMockTextureFile, reloc);
    fullTexFile.reloc.thisOffset = offsetof(FullMockTextureFile, reloc);
    fullTexFile.file.pTextureDataBlock = &texBlock.header;
    fullTexFile.file.pMemoryPool = &texPool;
    nn::vfx::TextureFile* pLoadedTex = nn::vfx::LoadTextureFile(nullptr, &fullTexFile.file);
    NN_TEST_CHECK(pLoadedTex == &fullTexFile.file);
    NN_TEST_CHECK(fullTexFile.file.header.IsRelocated());
    NN_TEST_CHECK(backend.poolInitCount == 1);

    // 3. FileMesh::Init & Finalize
    struct MockMeshAttr {
        const void* pData = nullptr;
        u8 kind = 0;
        u8 pad[7] = {};
    };
    const f32 positions[9] = {0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f};
    const f32 uvs[6] = {0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f};
    const u32 indices[3] = {0, 1, 2};
    MockMeshAttr attrs[2] = {{positions, 0, {}}, {uvs, 6, {}}};
    struct MockMeshData {
        u8 reserved00[0x10] = {};
        s32 vertexCount = 3;
        s32 indexCount = 3;
        const MockMeshAttr* pAttributes = nullptr;
        s32 attributeCount = 2;
        s32 attributeStride = sizeof(MockMeshAttr);
        const void* pIndexData = nullptr;
    } meshData;
    meshData.pAttributes = attrs;
    meshData.pIndexData = indices;

    nn::vfx::FileMesh mesh;
    NN_TEST_CHECK(mesh.Init(nullptr, &heap, reinterpret_cast<const u8*>(&meshData), "TriMesh"));
    NN_TEST_CHECK(mesh.GetVertexBufferCount() == 2);
    NN_TEST_CHECK(backend.bufferInitCount == 3);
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

    nn::vfx::InitContext ctx{};
    ctx.pHeap = &heap;

    nn::vfx::System system{};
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
    NN_TEST_CHECK(initSystem.Initialize(nullptr, &heap, &heap, &calcRes, sysInfo, "TestVfxSystem"));
    NN_TEST_CHECK(initSystem.IsInitialized());
    NN_TEST_CHECK(initSystem.GetBufferCount() == 2);
    NN_TEST_CHECK(initSystem.GetGroupCount() == 4);
    NN_TEST_CHECK(initSystem.GetDuration() == 1.0f);
    NN_TEST_CHECK(initSystem.ContextRef().ready == 1);
    NN_TEST_CHECK(initSystem.ContextRef().pGpuHeap != nullptr);
    initSystem.Finalize();
    NN_TEST_CHECK(!initSystem.IsInitialized());
    NN_TEST_CHECK(initSystem.ContextRef().pGpuHeap == nullptr);

    nn::gfx::SetResourceBackend(nullptr);
}

}  // namespace

int main() {
    TestTemporaryBufferUpload();
    TestEmitterBuffersAndMesh();
    TestGpuHeapAndValueSources();
    TestGsysVfxFactoryAndModules();
    TestResourceLoadAndRelease();
    return nn::test::g_Failures == 0 ? 0 : 1;
}
