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

}  // namespace

int main() {
    TestTemporaryBufferUpload();
    TestEmitterBuffersAndMesh();
    return nn::test::g_Failures == 0 ? 0 : 1;
}
