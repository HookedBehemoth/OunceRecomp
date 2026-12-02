#include "agl/agl_CubeMap.h"
#include "agl/agl_Draw.h"
#include "agl/agl_DrawContext.h"
#include "agl/agl_OcclusionDepth.h"
#include "agl/agl_Parameter.h"
#include "agl/agl_PrimitiveShape.h"
#include "agl/agl_ViewFrustumCluster.h"
#include "nn/gfx/gfx_VulkanShim.h"
#include "test_harness.h"

// The engine functions the tested units declare (not called here)
const agl::ShaderProgram* agl::GetSystemShaderProgram(s32) {
    return nullptr;
}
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
void agl::OcclusionDepthCallback::Invoke(const OcclusionDepthCallbackArg&) {}
agl::DrawState::DrawState() {}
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

void TestOcclusionDepthAndQueries() {
    const agl::DecodedShaderLocation gfx = agl::DecodeShaderLocation(0xff02ff01u);
    NN_TEST_CHECK(gfx.valid && gfx.vertexSlot == 1 && gfx.fragmentSlot == 2 && gfx.geometrySlot == -1);
    const agl::DecodedShaderLocation comp = agl::DecodeShaderLocation(0xfdffff03u);
    NN_TEST_CHECK(comp.valid && comp.computeSlot == 3 && comp.vertexSlot == -1);
    NN_TEST_CHECK(!agl::DecodeShaderLocation(0xffffffffu).valid);

    agl::OcclusionDepthInput din{};
    din.enableOccluderDraw = true;
    din.gridX = 32u;
    din.gridY = 18u;
    din.quadIndexCount = 36u;
    const agl::OcclusionDepthPlan dplan = agl::BuildOcclusionDepthPlan(din);
    NN_TEST_CHECK(dplan.targetWidth == 256u && dplan.targetHeight == 144u);
    NN_TEST_CHECK(dplan.drawOccluder && dplan.occluderInstanceCount == 32u * 18u);
    NN_TEST_NEAR(dplan.viewport.x1, 256.0f, 1e-5f);
    NN_TEST_NEAR(dplan.viewport.y1, 144.0f, 1e-5f);

    agl::OcclusionQueryEntry entries[2]{};
    entries[0].viewMask = 1u;
    entries[0].kind = 1u;
    entries[0].reportC = 2u;
    entries[0].reportF = 3u;
    entries[0].markCount = 16u;
    entries[0].reportAddress = 0x1000u;
    entries[1].viewMask = 2u;  // filtered out for view 0
    const u32 counts[3] = {12u, 24u, 36u};
    agl::OcclusionQueryInput qin{};
    qin.hasQuerySet = true;
    qin.queryFlags = 3u;
    qin.queryCount = 2u;
    qin.pEntries = entries;
    qin.pUnitMeshCounts = counts;
    qin.view = 0u;
    agl::OcclusionQueryDraw draws[2]{};
    const agl::OcclusionQueryPlan qplan = agl::BuildOcclusionQueryPlan(qin, draws, 2u);
    NN_TEST_CHECK(qplan.run && qplan.drawCount == 1u && qplan.queryStatusFlags == 6u);
    NN_TEST_CHECK(draws[0].objectIndex == 0u && draws[0].meshKind == 1u && draws[0].drawMesh);
    NN_TEST_CHECK(draws[0].markIndex == 6u && draws[0].reportAddress == 0x1000u + 6u * 0x20u);
}

}  // namespace

int main() {
    TestTextureHashAndUbo();
    TestPrimitiveShapes();
    TestViewFrustumCluster();
    TestOcclusionDepthAndQueries();
    return nn::test::g_Failures == 0 ? 0 : 1;
}
