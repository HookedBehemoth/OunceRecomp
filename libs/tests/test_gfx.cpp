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
#include "nn/gfx/gfx_StateInfo.h"
#include "nn/gfx/gfx_Texture.h"
#include "agl/agl_TextureRegistry.h"
#include "engine/engine_Calls.h"
#include "nn/util/util_Hash.h"
#include "tera/tera_Node.h"
#include "gpu_recorder.h"
#include "test_harness.h"

namespace engine {
extern const u32 pNvnFormats[];
const u32 pNvnFormats[0x100] = {};
}  // namespace engine

namespace {

class MockResourceBackend final : public nn::gfx::ResourceBackend {
public:
        TEST_RESOURCE_BACKEND_NVN_PROCS
public:

    u32 GetDeviceInteger(const nn::gfx::Device*, u32) override { return 256; }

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
    bool MemoryPoolInitialize(NvnMemoryPoolObject*, const NvnMemoryPoolBuilderObject*, const nn::gfx::PoolMaker&) override { return true; }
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


    void MemoryPoolBuilderSetDevice(NvnMemoryPoolBuilderObject*, NvnDeviceObject*) override {}
    void MemoryPoolBuilderSetDefaults(NvnMemoryPoolBuilderObject*) override {}
    void MemoryPoolBuilderSetFlags(NvnMemoryPoolBuilderObject*, nn::gfx::NvnMemoryPoolFlags) override {}
    void MemoryPoolBuilderSetStorage(NvnMemoryPoolBuilderObject*, void*, u64) override {}
};

void TestEnumConversions() {
    NN_TEST_CHECK(nn::gfx::ToDrawPrimitive(nn::gfx::PrimitiveTopology_TriangleList) == nn::gfx::DrawPrimitive::Triangles);
    NN_TEST_CHECK(nn::gfx::ToIndexType(nn::gfx::IndexFormat_Uint32) == nn::gfx::IndexType::UnsignedInt);
    NN_TEST_CHECK(nn::gfx::ToProgramStage(nn::gfx::ShaderStage_Vertex) == nn::gfx::ProgramStage::Vertex);
    NN_TEST_CHECK(nn::gfx::ToProgramStage(nn::gfx::ShaderStage_Pixel) == nn::gfx::ProgramStage::Fragment);
    NN_TEST_CHECK(nn::gfx::ToProgramStage(nn::gfx::ShaderStage_Compute) == nn::gfx::ProgramStage::Compute);
    NN_TEST_CHECK(nn::gfx::ToProgramStageBits(nn::gfx::ShaderStageBit_Vertex | nn::gfx::ShaderStageBit_Pixel) ==
                  (nn::gfx::ProgramStageBit::Vertex | nn::gfx::ProgramStageBit::Fragment));
}

using nn::test::gpu::Count;
using nn::test::gpu::Last;

// The states made from their infos are the values the renderer takes, in the memory the engine has for them
void TestStates() {
    using namespace nn::gfx;
    BlendTargetStateInfo targetInfos[2];
    targetInfos[1].flags = BlendTargetStateInfo::Flag_Blend;
    targetInfos[1].sourceColor = BlendFactor::SourceAlpha;
    targetInfos[1].destinationColor = BlendFactor::OneMinusSourceAlpha;
    targetInfos[1].alphaFunction = BlendFunction::Max;
    targetInfos[1].channelMask = 0x5;
    BlendStateInfo blendInfo;
    blendInfo.targetCount = 2;
    blendInfo.flags = 1u << 2;   // each target its own
    blendInfo.pTargets = targetInfos;
    BlendTargetState targets[2];
    BlendState blend;
    NN_TEST_CHECK(blendInfo.CalcMemorySize() == sizeof(targets));
    blend.SetMemory(targets, sizeof(targets));
    InitializeState(&blend, nullptr, blendInfo);
    NN_TEST_CHECK(blend.GetTargetCount() == 2 && blend.GetColorState().blendTargets == 0b10 && blend.GetColorState().logicOp == LogicOp::Copy);
    NN_TEST_CHECK(blend.GetChannelMaskState().channels == 0xffffff5fu);
    NN_TEST_CHECK(targets[0].target == 0 && targets[0].srcColor == BlendFunc::One && targets[0].dstColor == BlendFunc::Zero);
    NN_TEST_CHECK(targets[1].target == 1 && targets[1].srcColor == BlendFunc::SrcAlpha && targets[1].dstColor == BlendFunc::OneMinusSrcAlpha &&
                  targets[1].colorEquation == BlendEquation::Add && targets[1].alphaEquation == BlendEquation::Max);

    DepthStencilStateInfo depthInfo;
    depthInfo.compareFunction = CompareFunction::GreaterEqual;
    depthInfo.flags = DepthStencilStateInfo::Flag_DepthTest | 1u << 2;
    depthInfo.front.compareFunction = 2;
    depthInfo.back.passOperation = 2;
    depthInfo.back.reference = 9;
    DepthStencilState depth;
    InitializeState(&depth, nullptr, depthInfo);
    const DepthStencilTestState& test = depth.GetTestState();
    NN_TEST_CHECK(test.depthTest && !test.depthWrite && test.stencilTest && test.depthFunc == CompareFunc::Gequal);
    NN_TEST_CHECK(test.front.func == CompareFunc::Equal && test.front.depthPass == StencilOp::Keep);
    NN_TEST_CHECK(test.back.func == CompareFunc::Always && test.back.depthPass == StencilOp::Replace && depth.GetStencilRefBack() == 9);

    RasterizerStateInfo rasterInfo;
    rasterInfo.depthBias = 2;
    rasterInfo.multisampleFlags = 1;
    RasterizerState raster;
    InitializeState(&raster, nullptr, rasterInfo);
    NN_TEST_CHECK(raster.GetPolygonState().cullFace == Face::Back && raster.GetPolygonState().frontFace == FrontFace::Ccw &&
                  raster.GetPolygonState().mode == PolygonMode::Fill && raster.GetPolygonState().offset == PolygonOffset::All);
    NN_TEST_CHECK(raster.GetMultisampleState().alphaToCoverage && raster.GetMultisampleState().samples == 0 && raster.GetDepthBias() == 2.0f);

    // An attribute at location 2: the locations below it are ones no buffer has
    VertexAttributeStateInfo attribute;
    attribute.location = 2;
    attribute.bufferIndex = 1;
    attribute.offset = 0x14;
    attribute.format = AttributeFormat_32_32_32_Float;
    const VertexBufferStateInfo buffers[2] = {{0x20, 0}, {0x30, 1}};
    VertexStateInfo vertexInfo;
    vertexInfo.attributeCount = 1;
    vertexInfo.bufferCount = 2;
    vertexInfo.pAttributes = &attribute;
    vertexInfo.pBuffers = buffers;
    alignas(8) u8 memory[2 * sizeof(VertexStreamState) + 3 * sizeof(VertexAttribState)];
    std::memset(memory, 0xcc, sizeof(memory));
    NN_TEST_CHECK(vertexInfo.CalcMemorySize() == sizeof(memory));
    VertexState vertex;
    vertex.SetMemory(memory, sizeof(memory));
    InitializeState(&vertex, nullptr, vertexInfo, nullptr);
    NN_TEST_CHECK(vertex.IsPresent() && vertex.GetStreamCount() == 2 && vertex.GetAttribCount() == 3);
    NN_TEST_CHECK(vertex.GetStreams()[1].stride == 0x30 && vertex.GetStreams()[1].divisor == 1);
    NN_TEST_CHECK(vertex.GetAttribs()[0].format == 0 && vertex.GetAttribs()[1].format == 0);
    NN_TEST_CHECK(vertex.GetAttribs()[2].format == static_cast<u8>(nvn::Format::Rgb32f) && vertex.GetAttribs()[2].stream == 1 &&
                  vertex.GetAttribs()[2].offset == 0x14);
}

// Each command is one call of the renderer's, on the open list of the command buffer, with its arguments converted
void TestCommandBuffer() {
    nn::test::gpu::Reset();
    NvnCommandBufferObject nvnCommandBuffer;
    const nn::gfx::CommandBuffer cmd(&nvnCommandBuffer);
    cmd.InitializeNative();
    NN_TEST_CHECK(cmd.GetOpenList() == nullptr);
    cmd.BeginRecording({.loadKind = nn::gfx::LoadListKind::DrawList});
    NN_TEST_CHECK(cmd.GetOpenList() != nullptr && Last("list_begin").args[0] == 1 && Last("list_begin").args[1] == 2);

    nn::gfx::BlendTargetState targets[2] = {{1}, {2}};
    nn::gfx::BlendState blend;
    blend.SetTargets(targets, 2);
    cmd.SetBlendState(&blend);
    NN_TEST_CHECK(Count("BindBlendState") == 2 && Count("BindChannelMaskState") == 1 && Count("BindColorState") == 1);
    NN_TEST_CHECK(Last("BindBlendState").pList == cmd.GetOpenList());

    nn::gfx::DepthStencilState depth;
    cmd.SetDepthStencilState(&depth);
    NN_TEST_CHECK(Count("BindDepthStencilState") == 1 && Count("SetStencil") == 4);

    nn::gfx::RasterizerState raster;
    cmd.SetRasterizerState(&raster);
    NN_TEST_CHECK(Last("SetDepthClamp").args[0] == 1 && Last("SetRasterizerDiscard").args[0] == 1);

    nn::gfx::Program program;
    const nn::gfx::ShaderStageCode stages[7] = {};
    NN_TEST_CHECK(!program.Create(7, stages) && program.Get() == nullptr && program.Create(2, stages) && nn::test::gpu::GetProgramCount() == 1);
    nn::gfx::Shader shader;
    shader.SetProgram(&program, 0x13u, false);
    cmd.SetShader(&shader, nn::gfx::ShaderStageBit_Vertex);
    NN_TEST_CHECK(Last("BindProgram").args[0] == reinterpret_cast<u64>(program.Get()) && Last("BindProgram").args[1] == 0x13u);
    shader.SetProgram(&program, 0x13u, true);
    cmd.SetShader(&shader, nn::gfx::ShaderStageBit_Pixel);
    NN_TEST_CHECK(Last("BindProgram").args[1] == (1u << 1));
    cmd.SetShader(&shader, 0x1ffu);   // nvn_stage_bits_from_g3d: every stage
    NN_TEST_CHECK(Last("BindProgram").args[1] == 0x1ffu);
    shader.SetProgram(&program, nn::gfx::Shader::StageBits_ShaderData, false);   // (three words, no program)
    cmd.SetShader(&shader, nn::gfx::ShaderStageBit_Vertex);
    NN_TEST_CHECK(Last("BindProgram").args[0] == 0 && Last("BindProgram").args[1] == nn::gfx::Shader::StageBits_ShaderData);
    shader.SetProgram(&program, nn::gfx::Shader::StageBits_ShaderData, true);   // (for the caller's stages: none all the same)
    cmd.SetShader(&shader, nn::gfx::ShaderStageBit_Vertex);
    NN_TEST_CHECK(Last("BindProgram").args[0] == 0 && Last("BindProgram").args[1] == 1);
    program.Destroy();
    program.Destroy();
    NN_TEST_CHECK(nn::test::gpu::GetProgramCount() == 0 && program.Get() == nullptr);
    cmd.SetShader(nullptr, nn::gfx::ShaderStageBit_Pixel | (1u << 1) | (1u << 7));
    NN_TEST_CHECK(Last("BindProgram").args[0] == 0 && Last("BindProgram").args[1] == ((1u << 1) | (1u << 3) | (1u << 6)));

    nn::gfx::GpuAddress address(0x1000u);
    address.Offset(0x40);
    cmd.SetConstantBuffer(3, nn::gfx::ShaderStage_Pixel, address, 0x200);
    const nn::test::gpu::Call& bind = Last("BindUniformBuffer");   // (stage, slot, address, size)
    NN_TEST_CHECK(bind.args[0] == 1 && bind.args[1] == 3 && bind.args[2] == 0x1040u && bind.args[3] == 0x200u);
    cmd.UpdateUniformBuffer(0x2000u, 0x100, 0x20, sizeof(address), &address);
    NN_TEST_CHECK(Last("UpdateUniformBuffer").args[0] == 0x2020u && Last("UpdateUniformBuffer").args[1] == sizeof(address));

    // The game's order (base vertex, instances) and libs' (instances, base vertex); no instances draw nothing
    cmd.DrawIndexed(nn::gfx::PrimitiveTopology_TriangleList, nn::gfx::IndexFormat_Uint32, address, 36, 4, 5, 6);
    const nn::test::gpu::Call& draw = Last("DrawElements");   // (primitive, index type, count, base vertex, base instance, instances, indices)
    NN_TEST_CHECK(draw.args[0] == 4 && draw.args[1] == 2 && draw.args[2] == 36 && draw.args[3] == 5 && draw.args[4] == 6 &&
                  draw.args[5] == 4 && draw.args[6] == 0x1040u);
    cmd.DrawIndexedOfGame(nn::gfx::PrimitiveTopology_TriangleList, nn::gfx::IndexFormat_Uint32, address, 36, 5, 0, 6);
    NN_TEST_CHECK(Count("DrawElements") == 1);
    cmd.Draw(nn::gfx::PrimitiveTopology_TriangleStrip, 4, 0, 3, 0);
    cmd.Draw(nn::gfx::PrimitiveTopology_TriangleStrip, 4, 0, 0, 0);
    NN_TEST_CHECK(Count("DrawArrays") == 1 && Last("DrawArrays").args[4] == 3);

    nn::gfx::RenderingInfo rendering;
    rendering.colorAttachmentCount = 1;
    rendering.colorAttachments[0].loadOp = nn::gfx::LoadOp_Clear;   // (without a texture: nothing to clear)
    cmd.BeginRendering(rendering);
    cmd.EndRendering();
    NN_TEST_CHECK(Count("SetRenderTargets") == 1 && Last("SetRenderTargets").args[0] == 1 && Count("ClearColor") == 0);
    cmd.SetScissor(0, 0, 1280, 720);
    NN_TEST_CHECK(Last("SetScissor").args[2] == 1280);
    const s32 scissors[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    cmd.SetScissors(0, 2, scissors);   // (one scissor: the first viewport's)
    cmd.SetScissors(1, 1, scissors);
    NN_TEST_CHECK(Count("SetScissor") == 2 && Last("SetScissor").args[3] == 4);

    cmd.DrawElementsIndirect(nn::gfx::PrimitiveTopology_TriangleList, nn::gfx::IndexFormat_Uint32, address, address);
    cmd.DrawMeshTasks(0, 4);
    cmd.DrawMeshTasksIndirect(address.GetValue());
    NN_TEST_CHECK(Count("DrawElementsIndirect") == 1 && Count("DrawMeshTasks") == 1 && Count("DrawMeshTasksIndirect") == 1);

    const nn::gfx::DescriptorHandle handles[2] = {nn::gfx::GetImageHandle(42), nn::gfx::GetImageHandle(43)};
    cmd.BindTextures(nn::gfx::ProgramStage::TessEvaluation, 0, 2, handles);
    NN_TEST_CHECK(Last("BindTextures").args[3] == 0);   // (read now)
    cmd.BindTexturesDeferred(nn::gfx::ProgramStage::TessEvaluation, 0, 2, handles);
    NN_TEST_CHECK(Last("BindTextures").args[3] == reinterpret_cast<u64>(handles));   // (read at the submission)
    cmd.Barrier(nn::gfx::BarrierBit_OrderFragments | nn::gfx::BarrierBit_InvalidateTexture);
    NN_TEST_CHECK(Last("Barrier").args[0] == (nn::gfx::BarrierBit_OrderFragments | nn::gfx::BarrierBit_InvalidateTexture));
    int holders[2] = {1, 1};
    nn::gfx::NativeCommandList* const lists[2] = {reinterpret_cast<nn::gfx::NativeCommandList*>(&holders[0]),
                                                  reinterpret_cast<nn::gfx::NativeCommandList*>(&holders[1])};
    cmd.CallCommands(2, lists);
    NN_TEST_CHECK(Count("list_call") == 1 && Last("list_call").args[0] == 2);

    cmd.BeginQuery(nn::gfx::QueryTarget::SamplesPassed);
    NN_TEST_CHECK(Last("ResetCounter").args[0] == 1);
    cmd.BeginQuery(nn::gfx::QueryTarget::PixelShaderInvocations);
    NN_TEST_CHECK(Last("ResetCounter").args[0] == 8);
    cmd.BeginQuery(nn::gfx::QueryTarget::ComputeShaderInvocations);   // NVN has no such counter: nothing
    NN_TEST_CHECK(Count("ResetCounter") == 2);
    cmd.EndQuery(nn::gfx::GpuAddress(0x2000u, 7u), nn::gfx::QueryTarget::GeometryShaderPrimitives);
    NN_TEST_CHECK(Last("ReportCounter").args[0] == 10 && Last("ReportCounter").args[1] == 0x2000u);
    cmd.EndQuery(nn::gfx::GpuAddress(0x2000u, 7u), nn::gfx::QueryTarget::ComputeShaderInvocations);
    NN_TEST_CHECK(Count("ReportCounter") == 1);
    cmd.WriteTimestamp(nn::gfx::GpuAddress(0x3010u));
    NN_TEST_CHECK(Last("ReportCounter").args[0] == 0 && Last("ReportCounter").args[1] == 0x3010u);

    void* const pList = cmd.GetOpenList();
    nn::gfx::CommandListRef recorded = cmd.EndRecording();
    NN_TEST_CHECK(static_cast<void*>(recorded.Get()) == pList && cmd.GetOpenList() == nullptr && Last("list_end").pList == pList);
    cmd.ContinueRecording();   // (what follows is of the same kind)
    NN_TEST_CHECK(Count("list_begin") == 2 && Last("list_begin").args[1] == 2);
    cmd.FinalizeNative();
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

void TestResourceBackendAndQueue() {
    MockResourceBackend res;
    nn::gfx::SetResourceBackend(&res);

    u64 size = 0;
    u64 align = 0;
    nn::gfx::Texture::CalcSizes(nullptr, nn::gfx::TextureDesc{}, &size, &align);
    NN_TEST_CHECK(size == 4096u);
    NN_TEST_CHECK(align == 256u);

    // The ids in one number, as the SDK answers them: texture 0 is none whatever the sampler, and an id is signed (Castle
    // Town's guard house passes texture -1 with sampler 264)
    struct HandleCase { s32 texture, sampler; u64 handle; };
    constexpr s32 Lowest = -0x7fffffff - 1;
    constexpr HandleCase Handles[] = {
        {-1, 264, ~0ull}, {0, 264, 0}, {0, -1, 0}, {1, 264, 0x10800001}, {0xfffff, 0xfff, 0xffffffff}, {0x100000, 264, 0x10900000},
        {-2, 264, ~0ull - 1}, {1, -1, 0xfffffffffff00001}, {Lowest, 0, 0xffffffff80000000}, {1, Lowest, 0xfff8000000000001},
    };
    for (const HandleCase& test : Handles) NN_TEST_CHECK(nn::util::ToUnderlying(nn::gfx::GetTextureHandle(test.texture, test.sampler)) == test.handle);
    NN_TEST_CHECK(nn::util::ToUnderlying(nn::gfx::GetImageHandle(7)) == 7);
    NN_TEST_CHECK(nn::gfx::Buffer::GetAddress(nullptr) == 0x20000u);

    nn::test::gpu::Reset();
    nn::gfx::Queue queue;
    int holders = 1;
    const nn::gfx::CommandListRef list(reinterpret_cast<nn::gfx::NativeCommandList*>(&holders));
    queue.Submit(list);
    NN_TEST_CHECK(nn::test::gpu::Count("queue_submit") == 1 && nn::test::gpu::Last("queue_submit").args[0] == 1);
    nn::gfx::Sync sync;
    sync.Wait();   // (no queue has set it: nothing to wait for)
    NN_TEST_CHECK(nn::test::gpu::Count("fence_wait") == 0);
    queue.Fence(sync);
    sync.Wait();
    NN_TEST_CHECK(nn::test::gpu::Count("fence_wait") == 1);
    nn::gfx::Event event;
    NN_TEST_CHECK(event.GetValue() == 0);
    event.Signal(3);
    NN_TEST_CHECK(event.GetValue() == 3);

    nn::gfx::SetResourceBackend(nullptr);
}

// A texture file's relocation (ResTextureFile::ResCast): the table's two sections, the first based on the file, the
// second on its own pointer; null offsets and padding stay; a second cast changes nothing
// A stage-8 code's shader data lies where a program would: no finalize takes it for one, and a new set-up makes one there
void TestShaderData() {
    MockResourceBackend res;
    nn::gfx::SetResourceBackend(&res);
    nn::gfx::Shader shader;
    nn::gfx::ResShaderCode code;
    code.codeAddress = 0x12345600;
    nn::gfx::ResShaderProgram data;
    data.pCodes[nn::gfx::ShaderStage_Stage8] = &code;
    const s32 programs = nn::test::gpu::GetProgramCount();
    NN_TEST_CHECK(nn::gfx::InitializeShader(&shader, nullptr, &data) == 0 && shader.IsInitialized());
    NN_TEST_CHECK(shader.GetProgram() == nullptr && shader.GetStageBits() == nn::gfx::Shader::StageBits_ShaderData);
    nn::gfx::FinalizeShader(&shader, nullptr);
    nn::gfx::FinalizeShader(&shader, nullptr);
    NN_TEST_CHECK(nn::test::gpu::GetProgramCount() == programs && !shader.IsInitialized());

    nn::gfx::ResShaderProgram graphics;
    graphics.pCodes[nn::gfx::ShaderStage_Vertex] = &code;
    NN_TEST_CHECK(nn::gfx::InitializeShader(&shader, nullptr, &graphics) == 0 && nn::test::gpu::GetProgramCount() == programs + 1);
    nn::gfx::FinalizeShader(&shader, nullptr);
    nn::gfx::FinalizeShader(&shader, nullptr);
    NN_TEST_CHECK(nn::test::gpu::GetProgramCount() == programs);
    nn::gfx::SetResourceBackend(nullptr);
}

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
    NN_TEST_CHECK(pFile->container.textureCount == 1);
    NN_TEST_CHECK(reinterpret_cast<u64>(pFile->GetResTexture(0)) == base + 0x60);

    nn::gfx::ResTextureFile::ResCast(file);
    NN_TEST_CHECK(get64(0x40) == base + 0x60);
    NN_TEST_CHECK(get64(0x58) == otherBase + 0x8);
}

/// A resource's data without a GPU memory: the bytes the game's tera_resource_data_construct writes under `re emu` (its
/// pointers into itself and the table apart)
void TestResourceData() {
    constexpr u32 kGameHash = 0x6ddfdb22;
    tera::Descriptor desc{};
    desc.id = 1;
    desc.slot = 2;
    desc.texels = 256;
    desc.border = 2;
    desc.format = 0x0b;
    desc.flags = 0x100;
    desc.load_flags = tera::Descriptor::Flag_GpuTexels;
    desc.cpu_size = 0x20880;
    MockResourceBackend backend;
    nn::gfx::SetResourceBackend(&backend);
    alignas(agl::GraphicsDevice) static u8 s_Device[sizeof(agl::GraphicsDevice)];
    agl::s_pGraphicsDevice = reinterpret_cast<agl::GraphicsDevice*>(s_Device);
    alignas(16) u8 memory[sizeof(tera::ResourceData)];
    std::memset(memory, 0xcc, sizeof(memory));
    tera::ResourceData* pData =
        tera::ResourceData::Construct(memory, desc, {}, reinterpret_cast<const u8*>(0x1111000), reinterpret_cast<u8*>(0x2222000),
                                      tera::ResourceLoadFlag::GpuTexels);
    NN_TEST_CHECK(reinterpret_cast<u8*>(pData) == memory);
    NN_TEST_CHECK(reinterpret_cast<const u8*>(pData->texture.pName) == memory + 0xa8);
    NN_TEST_CHECK(pData->texture.pTexture == &pData->gfx_texture && pData->texture.pView == &pData->gfx_view);
    NN_TEST_CHECK(pData->gfx_view.GetUserPtr() == &pData->texture);
    for (const u32 pointer : {0x0u, 0x68u, 0x88u, 0x90u, 0x2c8u}) std::memset(memory + pointer, 0, 8);
    agl::s_pGraphicsDevice = nullptr;
    nn::gfx::SetResourceBackend(nullptr);
    NN_TEST_CHECK(nn::util::CalculateCrc32(static_cast<const void*>(memory), sizeof(memory)) == kGameHash);
}

}  // namespace

int main() {
    TestEnumConversions();
    TestStates();
    TestCommandBuffer();
    TestCommandListRef();
    TestResourceBackendAndQueue();
    TestResourceData();
    TestShaderData();
    TestResTextureFileRelocation();
    return nn::test::g_Failures == 0 ? 0 : 1;
}
