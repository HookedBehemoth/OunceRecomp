#include <cstring>
#include <utility>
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
#include "gpu_recorder.h"
#include "test_harness.h"

namespace {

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

    void QueueSubmitCommands(NvnQueueObject*, s32, nn::gfx::NativeCommandList* const*) override { ++queueSubmits; }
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

using nn::test::gpu::CommandBytes;
using nn::test::gpu::Count;
using nn::test::gpu::Last;

// Each command is one call of the renderer's, on the open list of the command buffer, with its arguments converted
void TestCommandBuffer() {
    nn::test::gpu::Reset();
    NvnCommandBufferObject nvnCommandBuffer{};
    const nn::gfx::CommandBuffer cmd(&nvnCommandBuffer);

    nn::gfx::BlendTargetState targets[2] = {{1}, {2}};
    nn::gfx::BlendState blend;
    blend.SetTargets(targets, 2);
    cmd.SetBlendState(&blend);
    NN_TEST_CHECK(Count("bind_blend_state") == 2 && Count("bind_channel_mask_state") == 1 && Count("bind_color_state") == 1);
    NN_TEST_CHECK(Last("bind_blend_state").pCommands == &nvnCommandBuffer);

    nn::gfx::DepthStencilState depth;
    cmd.SetDepthStencilState(&depth);
    NN_TEST_CHECK(Count("bind_depth_stencil_state") == 1 && Count("set_stencil") == 4);

    nn::gfx::RasterizerState raster;
    cmd.SetRasterizerState(&raster);
    NN_TEST_CHECK(Last("set_depth_clamp").args[0] == 1 && Last("set_rasterizer_discard").args[0] == 1);

    NvnProgramObject program{};
    nn::gfx::Shader shader;
    shader.SetProgram(&program, 0x13u, false);
    cmd.SetShader(&shader, nn::gfx::ShaderStageBit_Vertex);
    NN_TEST_CHECK(Last("bind_program").args[0] == reinterpret_cast<u64>(&program) && Last("bind_program").args[1] == 0x13u);
    shader.SetProgram(&program, 0x13u, true);
    cmd.SetShader(&shader, nn::gfx::ShaderStageBit_Pixel);
    NN_TEST_CHECK(Last("bind_program").args[1] == (1u << 1));
    cmd.SetShader(&shader, 0x1ffu);   // nvn_stage_bits_from_g3d: every stage
    NN_TEST_CHECK(Last("bind_program").args[1] == 0x1ffu);
    cmd.SetShader(nullptr, nn::gfx::ShaderStageBit_Pixel | (1u << 1) | (1u << 7));
    NN_TEST_CHECK(Last("bind_program").args[0] == 0 && Last("bind_program").args[1] == ((1u << 1) | (1u << 3) | (1u << 6)));

    nn::gfx::GpuAddress address(0x1000u);
    address.Offset(0x40);
    cmd.SetConstantBuffer(3, nn::gfx::ShaderStage_Pixel, address, 0x200);
    const nn::test::gpu::Call& bind = Last("bind_uniform_buffer");   // (stage, slot, address, size)
    NN_TEST_CHECK(bind.args[0] == 1 && bind.args[1] == 3 && bind.args[2] == 0x1040u && bind.args[3] == 0x200u);
    cmd.UpdateUniformBuffer(0x2000u, 0x100, 0x20, sizeof(address), &address);
    NN_TEST_CHECK(Last("update_uniform_buffer").args[0] == 0x2020u && Last("update_uniform_buffer").args[1] == sizeof(address));

    // The game's order (base vertex, instances) and libs' (instances, base vertex); no instances draw nothing
    cmd.DrawIndexed(nn::gfx::PrimitiveTopology_TriangleList, nn::gfx::IndexFormat_Uint32, address, 36, 4, 5, 6);
    const nn::test::gpu::Call& draw = Last("draw_elements");   // (primitive, index type, count, base vertex, base instance, instances, indices)
    NN_TEST_CHECK(draw.args[0] == 4 && draw.args[1] == 2 && draw.args[2] == 36 && draw.args[3] == 5 && draw.args[4] == 6 &&
                  draw.args[5] == 4 && draw.args[6] == 0x1040u);
    cmd.DrawIndexedOfGame(nn::gfx::PrimitiveTopology_TriangleList, nn::gfx::IndexFormat_Uint32, address, 36, 5, 0, 6);
    NN_TEST_CHECK(Count("draw_elements") == 1);
    cmd.Draw(nn::gfx::PrimitiveTopology_TriangleStrip, 4, 0, 3, 0);
    cmd.Draw(nn::gfx::PrimitiveTopology_TriangleStrip, 4, 0, 0, 0);
    NN_TEST_CHECK(Count("draw_arrays") == 1 && Last("draw_arrays").args[4] == 3);

    nn::gfx::RenderingInfo rendering;
    rendering.colorAttachmentCount = 1;
    rendering.colorAttachments[0].loadOp = nn::gfx::LoadOp_Clear;   // (without a texture: nothing to clear)
    cmd.BeginRendering(rendering);
    cmd.EndRendering();
    NN_TEST_CHECK(Count("set_render_targets") == 1 && Last("set_render_targets").args[0] == 1 && Count("clear_color") == 0);
    cmd.SetScissor(0, 0, 1280, 720);
    NN_TEST_CHECK(Last("set_scissor").args[2] == 1280);
    const s32 scissors[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    cmd.SetScissors(0, 2, scissors);   // (one scissor: the first viewport's)
    cmd.SetScissors(1, 1, scissors);
    NN_TEST_CHECK(Count("set_scissor") == 2 && Last("set_scissor").args[3] == 4);

    cmd.DrawElementsIndirect(nn::gfx::PrimitiveTopology_TriangleList, nn::gfx::IndexFormat_Uint32, address, address);
    cmd.DrawMeshTasks(0, 4);
    cmd.DrawMeshTasksIndirect(address.GetValue());
    NN_TEST_CHECK(Count("draw_indirect") == 1 && Count("draw_mesh") == 2);

    const u64 handles[2] = {42, 43};
    cmd.BindTextures(4, 0, 2, handles);
    NN_TEST_CHECK(Last("bind_textures").args[3] == 0);   // (read now)
    cmd.BindTexturesDeferred(4, 0, 2, handles);
    NN_TEST_CHECK(Last("bind_textures").args[3] == reinterpret_cast<u64>(handles));   // (read at the submission)
    cmd.Barrier(nn::gfx::BarrierBit_OrderFragments | nn::gfx::BarrierBit_InvalidateTexture);
    NN_TEST_CHECK(Last("barrier").args[0] == (nn::gfx::BarrierBit_OrderFragments | nn::gfx::BarrierBit_InvalidateTexture));
    int holders[2] = {1, 1};
    nn::gfx::NativeCommandList* const lists[2] = {reinterpret_cast<nn::gfx::NativeCommandList*>(&holders[0]),
                                                  reinterpret_cast<nn::gfx::NativeCommandList*>(&holders[1])};
    cmd.CallCommands(2, lists);
    NN_TEST_CHECK(Count("call_commands") == 1 && Last("call_commands").args[0] == 2);

    cmd.BeginQuery(nn::gfx::QueryTarget::SamplesPassed);
    NN_TEST_CHECK(Last("reset_counter").args[0] == 1);
    cmd.BeginQuery(nn::gfx::QueryTarget::PixelShaderInvocations);
    NN_TEST_CHECK(Last("reset_counter").args[0] == 8);
    cmd.BeginQuery(nn::gfx::QueryTarget::ComputeShaderInvocations);   // NVN has no such counter: nothing
    NN_TEST_CHECK(Count("reset_counter") == 2);
    cmd.EndQuery(nn::gfx::GpuAddress(0x2000u, 7u), nn::gfx::QueryTarget::GeometryShaderPrimitives);
    NN_TEST_CHECK(Last("report_counter").args[0] == 10 && Last("report_counter").args[1] == 0x2000u);
    cmd.EndQuery(nn::gfx::GpuAddress(0x2000u, 7u), nn::gfx::QueryTarget::ComputeShaderInvocations);
    NN_TEST_CHECK(Count("report_counter") == 1);
    cmd.WriteTimestamp(nn::gfx::GpuAddress(0x3010u));
    NN_TEST_CHECK(Last("report_counter").args[0] == 0 && Last("report_counter").args[1] == 0x3010u);
}

// A recorded list is let go of once by each that holds it
void TestCommandListRef() {
    int holders[2] = {1, 1};   // (who recorded each)
    {
        nn::gfx::CommandListRef first(reinterpret_cast<nn::gfx::NativeCommandList*>(&holders[0]));
        nn::gfx::CommandListRef copy = first;
        NN_TEST_CHECK(holders[0] == 2 && copy.Get() == first.Get());
        const nn::gfx::CommandListRef moved = std::move(first);
        NN_TEST_CHECK(holders[0] == 2 && first.Get() == nullptr);
        copy = nn::gfx::CommandListRef(reinterpret_cast<nn::gfx::NativeCommandList*>(&holders[1]));   // (recorded again)
        NN_TEST_CHECK(holders[0] == 1 && holders[1] == 1);
        copy.Reset();
        copy.Reset();
        NN_TEST_CHECK(holders[1] == 0);
    }
    NN_TEST_CHECK(holders[0] == 0);
}

// The bytes the console's driver writes for a command, which agl sizes its command memory by
void TestCommandBytes() {
    NvnCommandBufferObject nvnCommandBuffer{};
    const nn::gfx::CommandBuffer cmd(&nvnCommandBuffer);
    const auto bytesOf = [&](auto&& record) {
        nn::test::gpu::Reset();
        record();
        return CommandBytes();
    };
    const u8 data[0x40] = {};
    const u64 handles[4] = {};
    const f32 rects[8] = {};
    NN_TEST_CHECK(bytesOf([&] { cmd.DrawElements(4, 2, 0, 3); }) == 48);
    NN_TEST_CHECK(bytesOf([&] { cmd.DrawElements(4, 2, 0, 3, 1, 0, 0); }) == 44);
    NN_TEST_CHECK(bytesOf([&] { cmd.DrawArrays(4u, 0, 3); }) == 32);
    NN_TEST_CHECK(bytesOf([&] { cmd.BindUniformBuffer(0, 0, 0, 0x100); }) == 20);
    NN_TEST_CHECK(bytesOf([&] { cmd.BindTextures(0, 0, 4, handles); }) == 32);
    NN_TEST_CHECK(bytesOf([&] { cmd.BindImage(5u, 0, 0); }) == 24);
    NN_TEST_CHECK(bytesOf([&] { cmd.SetViewports(0, 2, rects); }) == 48);
    NN_TEST_CHECK(bytesOf([&] { cmd.UpdateUniformBuffer(0, 0x100, 0, 0x14, data); }) == 48);
    NN_TEST_CHECK(bytesOf([&] { cmd.PushComputeConstants(0, 0x12, data); }) == 40);
    NN_TEST_CHECK(bytesOf([&] { cmd.SetPointSize(1.0f); cmd.EndRendering(); }) == 0);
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

    nn::gfx::Queue queue(nullptr);
    nn::gfx::NativeCommandList* pList = nullptr;
    queue.SubmitCommands(1, &pList);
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
    TestCommandListRef();
    TestCommandBytes();
    TestResourceBackendAndQueue();
    TestResTextureFileRelocation();
    return nn::test::g_Failures == 0 ? 0 : 1;
}
