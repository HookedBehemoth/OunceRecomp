#include "nn/gfx/gfx_Buffer.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/gfx/gfx_GpuAddress.h"
#include "nn/gfx/gfx_Shader.h"
#include "nn/gfx/gfx_State.h"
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

    void BindBlendState(void*, const nn::gfx::BlendTargetState*) override { ++blendBinds; }
    void BindChannelMaskState(void*, const void*) override {}
    void BindColorState(void*, const void*) override {}
    void SetBlendColor(void*, const f32[4]) override {}

    void BindDepthStencilState(void*, const void*) override {}
    void SetStencilValueMask(void*, u32, u32) override {}
    void SetStencilMask(void*, u32, u32) override {}
    void SetStencilRef(void*, u32, u32) override {}
    void SetDepthBounds(void*, bool, f32, f32) override { ++depthBoundsCalls; }

    void BindPolygonState(void*, const void*) override {}
    void SetPolygonOffsetClamp(void*, f32, f32, f32) override {}
    void BindMultisampleState(void*, const void*) override {}
    void SetSampleMask(void*, u32) override { ++sampleMaskCalls; }
    void SetDepthClamp(void*, bool enable) override { depthClamp = enable; }
    void SetRasterizerDiscard(void*, bool enable) override { rasterDiscard = enable; }
    void SetConservativeRasterEnable(void*, bool enable) override { conservativeRaster = enable; }

    void BindProgram(void*, const void* pProgram, u32 nvnStageBits) override {
        boundProgram = pProgram;
        boundStageBits = nvnStageBits;
    }
    void BindVertexAttribState(void*, s32, const void*) override {}
    void BindVertexStreamState(void*, s32, const void*) override {}
    void BindVertexBuffer(void*, s32, u64, usize) override {}
    void BindUniformBuffer(void*, u32 nvnStage, s32 slot, u64 address, usize size) override {
        lastUboStage = nvnStage;
        lastUboSlot = slot;
        lastUboAddr = address;
        lastUboSize = size;
    }
    void BindStorageBuffer(void*, u32, s32, u64, usize) override {}
    u64 GetTextureHandle(void*, u32 texId, u32 sampId) override {
        return (static_cast<u64>(sampId) << 32) | texId;
    }
    void BindTexture(void*, u32, s32, u64) override {}
    void DrawElementsInstanced(void*, u32, u32, u64, s32, s32, s32, s32) override { ++drawCalls; }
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

    u32 dummyProgram = 0;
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
}

}  // namespace

int main() {
    TestEnumConversions();
    TestCommandBuffer();
    return nn::test::g_Failures == 0 ? 0 : 1;
}
