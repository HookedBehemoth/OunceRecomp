#include "nn/g3d/g3d_MaterialObj.h"
#include "nn/g3d/g3d_ResShaderParam.h"
#include "nn/g3d/g3d_ShapeObj.h"
#include "nn/g3d/g3d_SkeletonObj.h"
#include "nn/gfx/gfx_VulkanShim.h"
#include "nn/util/util_Float16.h"
#include "nn/util/util_Hash.h"
#include "nn/util/util_Memory.h"
#include "test_harness.h"

#include <cstring>

namespace nn::g3d {
void ReleaseShapeHandle(s32*) {}
}  // namespace nn::g3d

NN_TEST_BUFFER_MAP()

namespace {

void TestShaderParamConverters() {
    nn::g3d::ResShaderParam p;
    p.SetType(nn::g3d::ResShaderParam::Type_Srt2d);
    p.InstallDefaultConverter();

    nn::g3d::Srt2d srt2d = {{2.0f, 3.0f}, 0.0f, {5.0f, -7.0f}};
    f32 out2d[6] = {};
    const u32 bytes2d = p.Convert(out2d, &srt2d);
    NN_TEST_CHECK(bytes2d == 24u);
    NN_TEST_NEAR(out2d[0], 2.0f, 1e-5f);
    NN_TEST_NEAR(out2d[1], 0.0f, 1e-5f);
    NN_TEST_NEAR(out2d[2], 0.0f, 1e-5f);
    NN_TEST_NEAR(out2d[3], 3.0f, 1e-5f);
    NN_TEST_NEAR(out2d[4], 5.0f, 1e-5f);
    NN_TEST_NEAR(out2d[5], -7.0f, 1e-5f);

    p.SetType(nn::g3d::ResShaderParam::Type_Srt3d);
    p.InstallDefaultConverter();
    nn::g3d::Srt3d srt3d = {{2.0f, 3.0f, 4.0f}, {0.0f, 0.0f, 0.0f}, {1.0f, 2.0f, 3.0f}};
    nn::util::MatrixRowMajor4x3f out3d = {};
    const u32 bytes3d = p.Convert(&out3d, &srt3d);
    NN_TEST_CHECK(bytes3d == 48u);
    NN_TEST_NEAR(out3d.m[0][0], 2.0f, 1e-5f);
    NN_TEST_NEAR(out3d.m[1][1], 3.0f, 1e-5f);
    NN_TEST_NEAR(out3d.m[2][2], 4.0f, 1e-5f);
    NN_TEST_NEAR(out3d.m[0][3], 1.0f, 1e-5f);
    NN_TEST_NEAR(out3d.m[1][3], 2.0f, 1e-5f);
    NN_TEST_NEAR(out3d.m[2][3], 3.0f, 1e-5f);

    p.SetType(nn::g3d::ResShaderParam::Type_TexSrt);
    p.InstallDefaultConverter();
    nn::g3d::TexSrt texSrt = {nn::g3d::TexSrt::Mode_Maya, {1.0f, 1.0f}, 0.0f, {0.25f, 0.5f}};
    f32 outTex[6] = {};
    NN_TEST_CHECK(p.Convert(outTex, &texSrt) == 24u);
    NN_TEST_NEAR(outTex[0], 1.0f, 1e-5f);
    NN_TEST_NEAR(outTex[3], 1.0f, 1e-5f);
    NN_TEST_NEAR(outTex[4], -0.25f, 1e-5f);
    NN_TEST_NEAR(outTex[5], 0.5f, 1e-5f);
}

void TestMaterialDirtyAndCalculate() {
    nn::g3d::ResShaderParam params[2];
    params[0].SetType(nn::g3d::ResShaderParam::Type_Float4);
    params[0].SetOffset(0);
    params[1].SetType(nn::g3d::ResShaderParam::Type_Srt2d);
    params[1].SetOffset(0x10);
    params[1].InstallDefaultConverter();

    // Build layout-matching ResShaderParamTable and ResMaterial buffers.
    alignas(8) u8 tableBuf[0x50] = {};
    const nn::g3d::ResShaderParam* pParams = params;
    u16 count = 2;
    nn::util::CopyMemory(tableBuf + 0x20, &pParams, sizeof(pParams));
    nn::util::CopyMemory(tableBuf + 0x4a, &count, sizeof(count));

    const auto* pTable = reinterpret_cast<const nn::g3d::ResShaderParamTable*>(tableBuf);
    const nn::g3d::ResShaderParamTable* const* ppTable = &pTable;
    s32 offsets[2] = {0x00, 0x10};
    u32 constMask[1] = {0u};

    alignas(8) u8 resMatBuf[0xa8] = {};
    const s32* pOffsets = offsets;
    const u32* pConstMask = constMask;
    nn::util::CopyMemory(resMatBuf + 0x10, &ppTable, sizeof(ppTable));
    nn::util::CopyMemory(resMatBuf + 0x60, &pOffsets, sizeof(pOffsets));
    nn::util::CopyMemory(resMatBuf + 0x80, &pConstMask, sizeof(pConstMask));
    const auto* pResMat = reinterpret_cast<const nn::g3d::ResMaterial*>(resMatBuf);

    alignas(4) u8 paramValues[0x40] = {};
    f32 vec4[4] = {1.0f, 2.0f, 3.0f, 4.0f};
    nn::g3d::Srt2d srt = {{2.0f, 2.0f}, 0.0f, {9.0f, 10.0f}};
    nn::util::CopyMemory(paramValues + 0x00, vec4, sizeof(vec4));
    nn::util::CopyMemory(paramValues + 0x10, &srt, sizeof(srt));

    u32 sharedMask[1] = {0u};
    u32 copyMasks[2] = {0u, 0u};

    alignas(8) u8 matObjBuf[sizeof(nn::g3d::MaterialObj)] = {};
    nn::g3d::MaterialDirtyState dirty;
    dirty.pSharedMask = sharedMask;
    dirty.pCopyMasks = copyMasks;
    dirty.copyCount = 2;
    dirty.wordCount = 1;
    dirty.activeCount = 1;

    u8* pVals = paramValues;
    nn::util::CopyMemory(matObjBuf + 0x00, &pResMat, sizeof(pResMat));
    nn::util::CopyMemory(matObjBuf + 0x10, &dirty, sizeof(dirty));
    nn::util::CopyMemory(matObjBuf + 0x48, &pVals, sizeof(pVals));
    auto* pMatObj = reinterpret_cast<nn::g3d::MaterialObj*>(matObjBuf);

    pMatObj->SetDirtyFlag(0);
    pMatObj->SetDirtyFlag(1);
    pMatObj->SpreadDirtyFlag();
    NN_TEST_CHECK(sharedMask[0] == 0u);
    NN_TEST_CHECK(copyMasks[0] == 0x3u);
    NN_TEST_CHECK(copyMasks[1] == 0x3u);

    alignas(4) u8 ubo[0x40] = {};
    pMatObj->CalculateMaterial(1, ubo);
    const auto* fUbo = reinterpret_cast<const f32*>(ubo);
    NN_TEST_NEAR(fUbo[0], 1.0f, 1e-5f);
    NN_TEST_NEAR(fUbo[3], 4.0f, 1e-5f);
    NN_TEST_NEAR(fUbo[4], 2.0f, 1e-5f);
    NN_TEST_NEAR(fUbo[8], 9.0f, 1e-5f);
    NN_TEST_NEAR(fUbo[9], 10.0f, 1e-5f);
}

void TestSkeletonBillboard() {
    nn::g3d::ResBone bone;
    bone.flags = nn::g3d::BillboardMode_ScreenViewVector;
    nn::g3d::BoneBillboardState state;
    state.rotation[1] = {0.0f, 1.0f, 0.0f, 0.0f};
    nn::util::MatrixColumnMajor4x3f world = {{
        {2.0f, 0.0f, 0.0f, 0.0f},
        {0.0f, 3.0f, 0.0f, 0.0f},
        {0.0f, 0.0f, 4.0f, 0.0f},
        {5.0f, 6.0f, 7.0f, 0.0f},
    }};
    nn::util::MatrixColumnMajor4x3f camera = {{
        {1.0f, 0.0f, 0.0f, 0.0f},
        {0.0f, 1.0f, 0.0f, 0.0f},
        {0.0f, 0.0f, 1.0f, 0.0f},
        {0.0f, 0.0f, 0.0f, 0.0f},
    }};

    alignas(8) u8 skelBuf[sizeof(nn::g3d::SkeletonObj)] = {};
    const nn::g3d::ResBone* pBones = &bone;
    const nn::g3d::BoneBillboardState* pStates = &state;
    const nn::util::MatrixColumnMajor4x3f* pWorlds = &world;
    nn::util::CopyMemory(skelBuf + 0x10, &pBones, sizeof(pBones));
    nn::util::CopyMemory(skelBuf + 0x18, &pStates, sizeof(pStates));
    nn::util::CopyMemory(skelBuf + 0x20, &pWorlds, sizeof(pWorlds));
    const auto* pSkel = reinterpret_cast<const nn::g3d::SkeletonObj*>(skelBuf);

    nn::util::MatrixColumnMajor4x3f out = {};
    pSkel->CalculateBillboardMtx(&out, camera, 0, true);
    NN_TEST_NEAR(out.c[0].x, 2.0f, 1e-5f);
    NN_TEST_NEAR(out.c[1].y, 3.0f, 1e-5f);
    NN_TEST_NEAR(out.c[2].z, 4.0f, 1e-5f);
    NN_TEST_NEAR(out.c[3].x, 5.0f, 1e-5f);
    NN_TEST_NEAR(out.c[3].y, 6.0f, 1e-5f);
    NN_TEST_NEAR(out.c[3].z, 7.0f, 1e-5f);
}

void TestShapeHelpers() {
    using namespace nn::gfx;
    using nn::g3d::ShapeObj;
    NN_TEST_CHECK(ShapeObj::GetVertexFormatComponentCount(AttributeFormat_32_32_32_Float) == 3);
    NN_TEST_CHECK(ShapeObj::GetVertexFormatComponentCount(AttributeFormat_32_32_32_32_Float) == 4);
    NN_TEST_CHECK(ShapeObj::GetVertexFormatComponentCount(AttributeFormat_10_10_10_2_Snorm) == 3);
    NN_TEST_CHECK(ShapeObj::GetVertexFormatComponentCount(AttributeFormat_16_16_Float) == 2);
    NN_TEST_CHECK(ShapeObj::GetVertexFormatComponentCount(AttributeFormat_8_Unorm) == 1);
    NN_TEST_CHECK(ShapeObj::GetVertexFormatComponentCount(AttributeFormat_16_Snorm) == 0);
    NN_TEST_CHECK(AttributeFormat_32_32_32_Float == 0x1805u);
    NN_TEST_CHECK(AttributeFormat_10_10_10_2_Snorm == 0xe02u);
    NN_TEST_CHECK(nn::g3d::RingNext(0u | (3u << 2)) == 1u);
    NN_TEST_CHECK(nn::g3d::RingNext(2u | (3u << 2)) == 0u);
}

/// The engine's ShapeObj layout, filled by the test and copied in (as engine memory is handed over).
struct ShapeObjImage {
    const nn::g3d::ResShape* pRes;
    u32 flags;
    u8 bufferingCount;
    u8 viewDependent;
    u8 enabled;
    u8 viewCount;
    u8 reserved10[0x10];
    nn::gfx::Buffer* pShapeBlockArray;
    const f32* pBlendWeightArray;
    u8 reserved30[0x18];
    const nn::gfx::Buffer* const* ppBlendShapeBufferArray;
    const void* pUserArea;
    u64 userAreaSize;
    u8 reserved60[0x10];
};
static_assert(sizeof(ShapeObjImage) == sizeof(nn::g3d::ShapeObj));

nn::g3d::ShapeObj MakeShapeObj(const ShapeObjImage& image) {
    nn::g3d::ShapeObj shape;
    std::memcpy(static_cast<void*>(&shape), &image, sizeof(image));
    return shape;
}

nn::gfx::Buffer MakeBuffer(nn::test::TestNativeBuffer* pHandle) {
    nn::gfx::Buffer buffer;
    buffer.SetHandle(reinterpret_cast<NvnBufferObject*>(pHandle));
    return buffer;
}

struct PackedNormal {
    s32 x : 10;
    s32 y : 10;
    s32 z : 10;
    s32 w : 2;
};

void TestShapeBlendShape() {
    using namespace nn::gfx;
    using nn::util::Float16;

    // Output buffer (one copy) holds per vertex: f32 position[3] at 0, half uv[2] at 12, packed normal at 16.
    struct OutVertex {
        f32 position[3];
        Float16 uv[2];
        PackedNormal normal;
    };
    // Key shape source buffer: per vertex the two keys' values.
    struct KeyVertex {
        f32 position1[3];
        f32 position2[3];
        Float16 uv1[2];
        Float16 uv2[2];
        PackedNormal normal1;
        PackedNormal normal2;
    };
    OutVertex outVertices[2] = {};
    KeyVertex keyVertices[2] = {};
    for (s32 v = 0; v < 2; ++v) {
        for (s32 c = 0; c < 3; ++c) {
            keyVertices[v].position1[c] = 10.0f * static_cast<f32>(v + 1) + static_cast<f32>(c);
            keyVertices[v].position2[c] = -4.0f;
        }
        keyVertices[v].uv1[0] = Float16(1.0f);
        keyVertices[v].uv1[1] = Float16(-2.0f);
        keyVertices[v].uv2[0] = Float16(0.5f);
        keyVertices[v].uv2[1] = Float16(8.0f);
        keyVertices[v].normal1 = {200, -100, 40, 1};
        keyVertices[v].normal2 = {-400, 300, 0, 1};
    }
    outVertices[1].normal.w = 1;

    nn::test::TestNativeBuffer outHandle;
    outHandle.pMapped = outVertices;
    nn::test::TestNativeBuffer keyHandle;
    keyHandle.pMapped = keyVertices;
    const Buffer outBuffer = MakeBuffer(&outHandle);
    const Buffer keyBuffer = MakeBuffer(&keyHandle);

    nn::g3d::ResVertexAttr attrs[9];
    const AttributeFormat formats[3] = {AttributeFormat_32_32_32_Float, AttributeFormat_16_16_Float,
                                        AttributeFormat_10_10_10_2_Snorm};
    const u16 outOffsets[3] = {0, 12, 16};
    const u16 key1Offsets[3] = {0, 24, 32};
    const u16 key2Offsets[3] = {12, 28, 36};
    for (s32 a = 0; a < 3; ++a) {
        attrs[a].format = formats[a];
        attrs[a].offset = outOffsets[a];
        attrs[a].bufferIndex = 0;
        attrs[3 + a].format = AttributeFormat_8_Unorm;  // a key shape's own format is not read
        attrs[3 + a].offset = key1Offsets[a];
        attrs[3 + a].bufferIndex = 1;
        attrs[6 + a].format = formats[a];
        attrs[6 + a].offset = key2Offsets[a];
        attrs[6 + a].bufferIndex = 1;
    }
    const Buffer* vertexBuffers[2] = {&outBuffer, &keyBuffer};
    BufferInfoData bufferInfos[2];
    bufferInfos[0].size = sizeof(outVertices);
    bufferInfos[1].size = sizeof(keyVertices);
    VertexBufferStateInfoData bufferStates[2];
    bufferStates[0].stride = sizeof(OutVertex);
    bufferStates[1].stride = sizeof(KeyVertex);

    nn::g3d::ResVertex vertex;
    vertex.pVertexAttrArray = attrs;
    vertex.ppVertexBufferArray = vertexBuffers;
    vertex.pVertexBufferInfoArray = bufferInfos;
    vertex.pVertexBufferStateInfoArray = bufferStates;
    vertex.vertexBufferCount = 2;
    vertex.vertexCount = 2;

    // Key shape 0 is the base (the output attributes), 1 and 2 the blended ones, 3 has a weight under the threshold.
    nn::g3d::ResKeyShape keyShapes[4];
    for (s32 a = 0; a < 3; ++a) {
        keyShapes[0].targetAttribIndices[a] = static_cast<u8>(1 + a);
        keyShapes[1].targetAttribIndices[a] = static_cast<u8>(4 + a);
        keyShapes[2].targetAttribIndices[a] = static_cast<u8>(7 + a);
        keyShapes[3].targetAttribIndices[a] = static_cast<u8>(4 + a);
    }
    const f32 weights[4] = {0.0f, 0.5f, 0.25f, 0.0005f};

    nn::g3d::ResShape res;
    res.pVertex = &vertex;
    res.pKeyShapeArray = keyShapes;
    res.keyShapeCount = 4;

    const Buffer* blendCopies[2] = {&outBuffer, nullptr};
    ShapeObjImage image = {};
    image.pRes = &res;
    image.flags = nn::g3d::ShapeObj::Flag_KeyShapeEnabled;
    image.pBlendWeightArray = weights;
    image.ppBlendShapeBufferArray = blendCopies;
    const nn::g3d::ShapeObj shape = MakeShapeObj(image);
    shape.CalculateBlendShape(0);

    for (s32 v = 0; v < 2; ++v) {
        for (s32 c = 0; c < 3; ++c) {
            NN_TEST_NEAR(outVertices[v].position[c], 0.5f * keyVertices[v].position1[c] + 0.25f * -4.0f, 1e-5f);
        }
        NN_TEST_NEAR(static_cast<f32>(outVertices[v].uv[0]), 0.5f * 1.0f + 0.25f * 0.5f, 1e-3f);
        NN_TEST_NEAR(static_cast<f32>(outVertices[v].uv[1]), 0.5f * -2.0f + 0.25f * 8.0f, 1e-3f);
        NN_TEST_CHECK(outVertices[v].normal.x == 100 - 100);
        NN_TEST_CHECK(outVertices[v].normal.y == -50 + 75);
        NN_TEST_CHECK(outVertices[v].normal.z == 20);
        NN_TEST_CHECK(outVertices[v].normal.w == 0);
    }

    // Disabled: nothing written.
    outVertices[0].position[0] = 123.0f;
    image.flags = 0;
    MakeShapeObj(image).CalculateBlendShape(0);
    NN_TEST_CHECK(outVertices[0].position[0] == 123.0f);
}

void TestShapeBlock() {
    nn::g3d::ResShape res;
    res.vertexSkinCount = 4;
    const u32 userArea[3] = {7u, 8u, 9u};
    nn::g3d::ShapeBlock blocks[2];
    nn::test::TestNativeBuffer handles[2];
    nn::gfx::Buffer buffers[2];
    for (s32 i = 0; i < 2; ++i) {
        handles[i].pMapped = &blocks[i];
        buffers[i] = MakeBuffer(&handles[i]);
    }

    ShapeObjImage image = {};
    image.pRes = &res;
    image.flags = nn::g3d::ShapeObj::Flag_HasSlots;
    image.enabled = 1;
    image.viewDependent = 1;
    image.viewCount = 1;
    image.pShapeBlockArray = buffers;
    image.pUserArea = userArea;
    image.userAreaSize = sizeof(userArea) + 2;  // rounded down to words
    nn::g3d::ShapeObj shape = MakeShapeObj(image);

    const nn::util::MatrixColumnMajor4x3f world = {{
        {1.0f, 2.0f, 3.0f, 0.0f},
        {4.0f, 5.0f, 6.0f, 0.0f},
        {7.0f, 8.0f, 9.0f, 0.0f},
        {10.0f, 11.0f, 12.0f, 0.0f},
    }};
    shape.CalculateShape(1, world, 0);  // view 1 * 1 view + copy 0: block 1
    const nn::g3d::ShapeBlock& b = blocks[1];
    NN_TEST_CHECK(b.vertexSkinCount == 4);
    NN_TEST_CHECK(b.worldMtx[0].x == 1.0f && b.worldMtx[0].y == 4.0f && b.worldMtx[0].w == 10.0f);
    NN_TEST_CHECK(b.worldMtx[2].x == 3.0f && b.worldMtx[2].z == 9.0f && b.worldMtx[2].w == 12.0f);
    u32 copied[4] = {};
    std::memcpy(copied, b.userArea, sizeof(copied));
    NN_TEST_CHECK(copied[0] == 7u && copied[2] == 9u && copied[3] == 0u);
    NN_TEST_CHECK(blocks[0].vertexSkinCount == 0);
}

void TestMeshDrawState() {
    nn::g3d::GeometryModeBytes bytes;
    bytes.unk07 = 3;
    nn::g3d::GeometryModeOwner owner;
    owner.pBytes = &bytes;
    nn::g3d::GeometryModeSource program;
    program.pOwner = &owner;
    nn::g3d::ResMaterialProgram matProgram;
    matProgram.meshKindWord = 2;
    const nn::g3d::ResMaterialProgram* programs[1] = {&matProgram};
    nn::g3d::ResShapeMaterial material;
    material.programCount = 1;
    material.ppPrograms = programs;
    material.unk158 = 1;
    material.unk15a = 1;

    static nn::g3d::ResMesh mesh;
    mesh.nameHash = 0x1234;
    mesh.slots[0].pProgram = &program;
    mesh.slots[0].pProgramObject = &owner;
    mesh.SetDrawState(material);
    NN_TEST_CHECK(mesh.geometryMode == nn::g3d::ShapeGeometryMode_FromByte7);
    NN_TEST_CHECK(mesh.meshKind == nn::g3d::MeshKind_MeshTaskGroups);
    NN_TEST_CHECK(mesh.handle == -1);
    const u32 key = (nn::g3d::ShapeStateKey::Material158 | nn::g3d::ShapeStateKey::GeometryFromByte7)
                    << nn::g3d::ShapeStateKey::ModeShift;
    NN_TEST_CHECK(mesh.slots[1].stateKey == key);
    const u32 hash = ~nn::util::UpdateCrc32c(0xffffffffu, static_cast<u64>(reinterpret_cast<uptr>(&owner)));
    NN_TEST_CHECK(mesh.slots[0].stateKey == (key | ((hash & 0x1fffu) << 7) | 0x34u));
}
}  // namespace

int main() {
    TestShaderParamConverters();
    TestMaterialDirtyAndCalculate();
    TestSkeletonBillboard();
    TestShapeHelpers();
    TestShapeBlendShape();
    TestShapeBlock();
    TestMeshDrawState();
    return nn::test::g_Failures == 0 ? 0 : 1;
}
