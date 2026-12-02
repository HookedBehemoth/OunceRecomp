#include "gsys/gsys_VfxCallback.h"
#include "gsys/gsys_VfxDraw.h"
#include "nn/gfx/gfx_Buffer.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_VulkanShim.h"
#include "nn/util/util_Memory.h"
#include "nn/vfx/vfx_EmitterBuffer.h"
#include "nn/vfx/vfx_Primitive.h"
#include "nn/vfx/vfx_Renderer.h"
#include "nn/vfx/vfx_Resource.h"
#include "nn/vfx/vfx_System.h"
#include "nn/vfx/vfx_TemporaryBuffer.h"
#include "test_harness.h"

// The engine's system binds (declared in libs): nothing to bind here
void gsys::BindVfxSystemShaderResources(nn::vfx::CameraBlock&) {}

// The engine functions libs declares (sead's tick, the core number, the view parameters, the particle sort, the draw
// list's emplace and sort): stand-ins for the test
s32 gsys::GetVfxCoreNumber() {
    return 0;
}

u64 gsys::GetVfxSystemTick() {
    return 0;
}

void nn::vfx::ViewParam::Build(s32, s32, const f32 viewCols[4][4], const f32[4][4], f32 nearPlane, f32 farPlane) {
    nearDefault = nearPlane;
    farDefault = farPlane;
    sortAxis[0] = viewCols[0][2];
    sortAxis[1] = viewCols[1][2];
    sortAxis[2] = viewCols[2][2];
    sortOffset = viewCols[3][2];
}

void nn::vfx::ViewParam::Finish(f32, f32) {}

void nn::vfx::ParticleRenderer::SortParticles(SortRuns& runs, s32* pOutCount, RenderInfo&) {
    *pOutCount = 0;
}

void nn::vfx::EmplaceDrawEntry(DrawEntryVector& vec, const DrawEntry& entry) {
    if (vec.pEnd < vec.pCapacity) {
        *vec.pEnd = entry;
        ++vec.pEnd;
    }
}

void nn::vfx::SortDrawEntries(DrawEntry* pBegin, DrawEntry* pEnd) {
    for (DrawEntry* pIt = pBegin + 1; pIt < pEnd; ++pIt) {
        const DrawEntry entry = *pIt;
        DrawEntry* pPos = pIt;
        while (pPos > pBegin && entry.key < (pPos - 1)->key) {
            *pPos = *(pPos - 1);
            --pPos;
        }
        *pPos = entry;
    }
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

void TestRendererAndResource() {
    struct TestParticleResource final : nn::vfx::ParticleResource {};
    TestParticleResource res;
    NN_TEST_CHECK(res.variationIndex[0] == 0);
    nn::vfx::BindCache cache;
    NN_TEST_CHECK(cache.viewSlot0 == ~0u);
    NN_TEST_CHECK(!cache.textureAId.IsValid());

    MockVfxBackend backend;
    nn::gfx::CommandBuffer cmd;
    cmd.SetBackend(&backend);
    class TestParticleRenderer final : public nn::vfx::ParticleRenderer {};
    TestParticleRenderer rdr;
    rdr.DrawQuadInstanced(&cmd, 7, 3);
    NN_TEST_CHECK(backend.drawArraysCount == 1);
    NN_TEST_CHECK(backend.lastTopology == nn::gfx::ToNvnPrimitive(nn::gfx::PrimitiveTopology_TriangleStrip));
    NN_TEST_CHECK(backend.lastInstances == 7);
    NN_TEST_CHECK(backend.lastBaseInstance == 3);
}

void TestDrawListAndDispatch() {
    alignas(8) u8 esetAStorage[sizeof(nn::vfx::EmitterSet)] = {};
    alignas(8) u8 esetBStorage[sizeof(nn::vfx::EmitterSet)] = {};
    alignas(8) u8 esetStoppedStorage[sizeof(nn::vfx::EmitterSet)] = {};

    auto initEset = [](u8* buf, u8 alive, u8 stopped, u64 groupMask, u64 methodMask, f32 sortBias) {
        const s64 handle = -1;
        const f32 alpha = 1.0f;
        buf[0x18] = alive;
        buf[0x1a] = stopped;
        nn::util::CopyMemory(buf + 0x28, &sortBias, sizeof(sortBias));
        nn::util::CopyMemory(buf + 0x30, &groupMask, sizeof(groupMask));
        nn::util::CopyMemory(buf + 0x38, &methodMask, sizeof(methodMask));
        nn::util::CopyMemory(buf + 0x40, &handle, sizeof(handle));
        nn::util::CopyMemory(buf + 0x32c, &alpha, sizeof(alpha));
    };

    initEset(esetAStorage, 1, 0, 0x1u, 0x4u, -2.0f);
    initEset(esetBStorage, 1, 0, 0x1u, 0x4u, -10.0f);
    initEset(esetStoppedStorage, 1, 1, 0x1u, 0x4u, -5.0f);

    auto* pEsetA = reinterpret_cast<nn::vfx::EmitterSet*>(esetAStorage);
    auto* pEsetB = reinterpret_cast<nn::vfx::EmitterSet*>(esetBStorage);
    auto* pEsetStopped = reinterpret_cast<nn::vfx::EmitterSet*>(esetStoppedStorage);
    nn::vfx::EmitterSet* group0Esets[3] = {pEsetA, pEsetStopped, pEsetB};

    nn::vfx::GroupEsets groupEsets[1] = {};
    groupEsets[0].ppEmitterSets = group0Esets;
    nn::vfx::GroupRange groupRanges[1] = {{0, 3, 0}};

    nn::vfx::DrawEntry entryStorage[8] = {};
    nn::vfx::DrawEntryVector entryVec{entryStorage, entryStorage, entryStorage + 8};
    nn::vfx::CoreDrawList coreLists[1] = {{&entryVec, {}}};

    const u64 groupMasks[1] = {0x4u};
    nn::vfx::GroupMaskEntry maskEntries[1] = {};
    maskEntries[0].pGroupMasks = groupMasks;

    alignas(8) u8 sysStorage[sizeof(nn::vfx::System)] = {};
    const s32 groupCount = 1;
    const s32 maskEntryCount = 1;
    auto* pGroupEsets = groupEsets;
    auto* pGroupRanges = groupRanges;
    auto* pCoreLists = coreLists;
    const auto* pMaskEntries = maskEntries;
    u64 coreSlot = 0;
    u64 coreTex = 0;
    u64* pCoreSlot = &coreSlot;
    u64* pCoreTex = &coreTex;
    u64 cursor = 0;
    u64* pCursor = &cursor;
    u64* const* ppCursors = &pCursor;
    alignas(8) u8 ringStorage[0x1d0] = {};
    u8* pRing = ringStorage;
    alignas(8) u8 runStorage[0x10] = {};
    u8* pRun = runStorage;

    nn::util::CopyMemory(sysStorage + 0x20, &pGroupEsets, sizeof(pGroupEsets));
    nn::util::CopyMemory(sysStorage + 0x28, &groupCount, sizeof(groupCount));
    nn::util::CopyMemory(sysStorage + 0x38, &pGroupRanges, sizeof(pGroupRanges));
    nn::util::CopyMemory(sysStorage + 0x50, &pCoreLists, sizeof(pCoreLists));
    nn::util::CopyMemory(sysStorage + 0x68, &pMaskEntries, sizeof(pMaskEntries));
    nn::util::CopyMemory(sysStorage + 0x70, &maskEntryCount, sizeof(maskEntryCount));
    nn::util::CopyMemory(sysStorage + 0x718, &pRing, sizeof(pRing));
    nn::util::CopyMemory(sysStorage + 0x748, &ppCursors, sizeof(ppCursors));
    nn::util::CopyMemory(sysStorage + 0x760, &pRun, sizeof(pRun));
    nn::util::CopyMemory(sysStorage + 0x900, &pCoreSlot, sizeof(pCoreSlot));
    nn::util::CopyMemory(sysStorage + 0x918, &pCoreTex, sizeof(pCoreTex));

    auto* pSys = reinterpret_cast<nn::vfx::System*>(sysStorage);
    NN_TEST_CHECK(pSys->HasGroupEmitters(0, 0x4u));
    NN_TEST_CHECK(!pSys->HasGroupEmitters(0, 0x8u));

    nn::vfx::ViewParam vp;
    vp.InitializeDefaults();
    nn::vfx::CameraBlock cb{};
    const nn::vfx::DrawContext ctx{&vp, &cb, 0, 0};

    pSys->BuildDrawList(0, 0x4u, 0x1u, ctx, 0);
    NN_TEST_CHECK(entryVec.size() == 2u);
    pSys->SortDrawList(0);
    NN_TEST_CHECK(entryVec.pBegin[0].pEmitterSet == pEsetB);
    NN_TEST_CHECK(entryVec.pBegin[1].pEmitterSet == pEsetA);
    pSys->ResetDrawList(0);
    NN_TEST_CHECK(entryVec.empty());

    gsys::VfxManager mgr{};
    mgr.pSystem = pSys;
    mgr.esetMask = 0x1u;
    mgr.profileOff[0] = 1u;
    gsys::VfxGfxContext gfx{};
    MockVfxBackend backend;
    gfx.commandBuffer.SetBackend(&backend);
    const s32 groups[1] = {0};
    mgr.DrawMethodDispatch(&gfx, groups, 1, 0x4u, cb, false);
    NN_TEST_CHECK(entryVec.empty());
}

}  // namespace

int main() {
    TestTemporaryBufferUpload();
    TestEmitterBuffersAndMesh();
    TestRendererAndResource();
    TestDrawListAndDispatch();
    return nn::test::g_Failures == 0 ? 0 : 1;
}
