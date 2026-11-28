#include "agl/agl_CubeMap.h"
#include "agl/agl_DrawContext.h"
#include "agl/agl_Parameter.h"
#include "nn/gfx/gfx_VulkanShim.h"
#include "test_harness.h"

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

}  // namespace

int main() {
    TestTextureHashAndUbo();
    return nn::test::g_Failures == 0 ? 0 : 1;
}
