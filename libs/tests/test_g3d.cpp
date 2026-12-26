#include "gsys/gsys_MaterialBind.h"
#include "gsys/gsys_ModelResource.h"
#include "gsys/gsys_ModelShaderSet.h"
#include "gsys/gsys_VfxDraw.h"
#include "agl/agl_TextureTexels.h"
#include "nn/g3d/g3d_MaterialObj.h"
#include "nn/g3d/g3d_ResShaderProgram.h"
#include "nn/g3d/g3d_ResShaderParam.h"
#include "nn/g3d/g3d_ShapeObj.h"
#include "nn/g3d/g3d_SkeletonObj.h"
#include "nn/util/util_Float16.h"
#include "nn/util/util_Hash.h"
#include "nn/util/util_Memory.h"
#include "gpu_recorder.h"
#include "test_harness.h"

#include <cstdlib>
#include <cstring>

namespace nn::g3d {
void ReleaseShapeHandle(s32*) {}
}  // namespace nn::g3d

// (what gsys::ShapeResource::SetupPrograms reads of the engine's)
namespace gsys {
const VfxManagerConfig s_VfxManagerConfig = {{8, 1, 8, 8}};
}
namespace agl {
ScratchHeap* s_pScratchHeap = nullptr;
}
unsigned char engine::pSetupAllocContextVtable[1] = {};
namespace sead {
void* AlignedAlloc(s64 alignment, usize size) { return std::aligned_alloc(static_cast<usize>(alignment), (size + 15) / 16 * 16); }
}

namespace {

void TestShaderParamConverters() {
    nn::g3d::ResShaderParam p;
    p.SetType(nn::g3d::ResShaderParam::Type_Srt2d);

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
    pMatObj->WriteDirtyParams(ubo, &copyMasks[1]);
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

nn::gfx::Buffer MakeBuffer(nn::test::gpu::BufferOver* pOver) {
    nn::gfx::Buffer buffer;
    buffer.SetHandle(&pOver->buffer);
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

    nn::test::gpu::BufferOver outHandle;
    outHandle.SetUp(outVertices, sizeof(outVertices));
    nn::test::gpu::BufferOver keyHandle;
    keyHandle.SetUp(keyVertices, sizeof(keyVertices));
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
    nn::test::gpu::BufferOver handles[2];
    nn::gfx::Buffer buffers[2];
    for (s32 i = 0; i < 2; ++i) {
        handles[i].SetUp(&blocks[i], sizeof(blocks[i]));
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

/// A dictionary over keys, in the file's form
template <s32 Count>
struct TestDic {
    alignas(8) u8 storage[sizeof(nn::util::ResDic) + sizeof(nn::util::ResDic::Entry) * Count] = {};
    alignas(8) u8 keys[Count][32] = {};

    explicit TestDic(const char* const (&names)[Count]) {
        nn::util::ResDic& dic = Get();
        dic.count = Count;
        for (s32 i = 0; i < Count; ++i) dic.entries[i + 1].pKey = GetKey(i, names[i]);
        dic.Build();
    }
    nn::util::ResDic& Get() { return *reinterpret_cast<nn::util::ResDic*>(storage); }
    const nn::util::ResString* GetKey(s32 i) const { return reinterpret_cast<const nn::util::ResString*>(keys[i]); }

private:
    const nn::util::ResString* GetKey(s32 i, const char* pName) {
        auto* pKey = reinterpret_cast<nn::util::ResString*>(keys[i]);
        pKey->length = static_cast<u16>(std::strlen(pName));
        std::memcpy(keys[i] + 2, pName, pKey->length + 1u);
        return pKey;
    }
};

s32 s_MadeProgram = -1;
s32 s_MadeCount = 0;
void MakeProgram(const nn::gfx::Device*, nn::g3d::ResShadingModelData* pModel, s32 index) {
    s_MadeProgram = index;
    ++s_MadeCount;
    pModel->pPrograms[index].flags = nn::g3d::ResShaderProgramFlag::Made;
}

/// The dynamic options choose a program by its key; it is made the first time
void TestShaderSelector() {
    // two dynamic options: bits 0-1 of the first word and 4-7 of the second; one uniform option; a static key of a word
    nn::g3d::ResShaderOption options[3] = {};
    options[0].mask = 0x3, options[0].keyIndex = 1, options[0].keyOffset = 1, options[0].defaultChoice = 1;
    options[1].mask = 0xf0, options[1].keyIndex = 2, options[1].keyOffset = 1, options[1].shift = 4, options[1].defaultChoice = 2;
    options[2].mask = 0xff, options[2].flags = nn::g3d::ResShaderOptionFlag::Uniform, options[2].defaultChoice = 9;
    const u32 keys[] = {7, 0, 0x00, 8, 0, 0x10, 8, 1, 0x20, 8, 1, 0x30, 8, 2, 0x00, 9, 1, 0x20};
    nn::g3d::ResShaderProgram programs[6] = {};
    nn::g3d::ResShaderArchive archive = {};
    archive.pSetupProgram = MakeProgram;
    nn::g3d::ResShadingModelData model = {};
    model.pDynamicOptions = options, model.dynamicOptionCount = 3;
    model.pPrograms = programs, model.programCount = 6, model.pKeyTable = keys;
    model.staticKeyLength = 1, model.dynamicKeyLength = 2, model.pArchive = &archive;
    for (auto& program : programs) program.pModel = &model, program.flags = nn::g3d::ResShaderProgramFlag::NotMade;

    nn::g3d::ShadingModelObj object = {.pModel = &model, .range = {keys + 1 * 3 + 1, keys + 5 * 3 + 1}};   // static key 8
    u32 dynamicKey[2] = {}, uniformKey[1] = {}, programKey[2];
    model.WriteInvalidDynamicKey(programKey);
    NN_TEST_CHECK(programKey[0] == ~0u && programKey[1] == ~0u);
    nn::g3d::ShaderSelector selector = {&object, dynamicKey, uniformKey, programKey, nullptr};
    selector.ResetDynamicKey();
    NN_TEST_CHECK(dynamicKey[0] == 1 && dynamicKey[1] == 0x20 && uniformKey[0] == 9);
    NN_TEST_CHECK(selector.UpdateProgram(nullptr) && selector.pProgram == &programs[2] && s_MadeProgram == 2 && s_MadeCount == 1);
    NN_TEST_CHECK(selector.UpdateProgram(nullptr) && s_MadeCount == 1);
    selector.WriteDynamicKey(1, 3);
    NN_TEST_CHECK(selector.UpdateProgram(nullptr) && selector.pProgram == &programs[3] && s_MadeCount == 2);
    selector.WriteDynamicKey(1, 4);   // between two programs' keys
    NN_TEST_CHECK(!selector.UpdateProgram(nullptr) && selector.pProgram == nullptr && programKey[0] == ~0u);
    selector.WriteDynamicKey(0, 3);   // after the last
    NN_TEST_CHECK(!selector.UpdateProgram(nullptr));
    selector.WriteDynamicKey(0, 0);
    selector.WriteDynamicKey(1, 1);
    NN_TEST_CHECK(selector.UpdateProgram(nullptr) && selector.pProgram == &programs[1]);
}

/// A shape's vertex data at the locations of the shading model, and its programs prepared for the formats
void TestShapeVertexInput() {
    TestDic<3> modelNames({"_p0", "_n0", "_i0"});
    TestDic<3> infoNames({"_i0", "_p0", "_n0"});
    TestDic<2> shapeNames({"position", "bones"});
    TestDic<3> given({"bones", "position", "normal"});   // (the shape has no normal)
    const nn::util::ResString* names[] = {given.GetKey(0), given.GetKey(1), given.GetKey(2)};
    gsys::ShadingInfo info = {};
    info.pAttributeDic = &infoNames.Get();
    gsys::MaterialShadingData shading = {};
    shading.pInfo = &info, shading.ppAttributeNames = names;
    gsys::MaterialRenderInfos material = {};

    const nn::g3d::ResShaderAttribute locations[] = {{0, 0}, {1, 1}, {2, 6}};
    nn::g3d::ResShadingModelData model = {};
    model.pAttributes = locations, model.pAttributeDic = &modelNames.Get(), model.attributeCount = 3;

    nn::g3d::ResVertexAttr attributes[2] = {};
    attributes[0].format = nn::gfx::AttributeFormat_32_32_32_Float;
    attributes[1].format = nn::gfx::AttributeFormat_8_8_8_8_Uint, attributes[1].offset = 4, attributes[1].bufferIndex = 2;
    nn::gfx::Buffer buffers[3] = {};
    const nn::gfx::Buffer* bufferPointers[] = {&buffers[0], &buffers[1], &buffers[2]};
    const nn::gfx::BufferInfoData sizes[3] = {{120}, {0}, {80}};
    const nn::gfx::VertexBufferStateInfoData strides[3] = {{12}, {0}, {8}};
    nn::g3d::ResVertex vertex = {};
    vertex.pVertexAttrArray = attributes, vertex.pVertexAttrDic = &shapeNames.Get();
    vertex.ppVertexBufferArray = bufferPointers, vertex.pVertexBufferInfoArray = sizes, vertex.pVertexBufferStateInfoArray = strides;
    nn::g3d::ResShape shape = {};
    shape.pVertex = &vertex;

    alignas(8) u8 state[0x100] = {};
    gsys::ShapeVertexInput input = {};
    input.state.pStreams = reinterpret_cast<const nn::gfx::VertexStreamState*>(state);
    input.Setup(&material, &shape, &model, nullptr);
    NN_TEST_CHECK(input.attributeCount == 0 && input.state.isMade == 0);   // (no shader)
    material.pShadingData = &shading;
    input.Setup(&material, &shape, &model, nullptr);
    NN_TEST_CHECK(input.programAttributeCount == 3 && input.attributeCount == 2 && input.bufferCount == 2);
    NN_TEST_CHECK(input.buffers[1].pBuffer == &buffers[2] && input.buffers[1].stride == 8 && input.buffers[1].size == 80 && input.buffers[1].bufferIndex == 2);
    NN_TEST_CHECK(input.attributes[1].location == 6 && input.attributes[1].buffer == 1 && input.attributes[1].offset == 4 &&
                  input.attributes[1].vertexFormat == static_cast<u16>(nvn::Format::Rgba8ui));
    NN_TEST_CHECK(input.state.isMade == 1 && input.state.attributeCount == 7 && input.stateSize == 7 * 4 + 2 * 8);
    NN_TEST_CHECK(input.state.pAttributes[6].format == static_cast<u8>(nvn::Format::Rgba8ui) && input.state.pAttributes[1].format == 0);
    nn::g3d::ResShaderProgram reader = {};
    reader.attributeBits = 1u << 2;
    input.Setup(&material, &shape, &model, &reader);
    NN_TEST_CHECK(input.attributeCount == 1 && input.bufferCount == 1 && input.attributes[0].location == 6);

    static gsys::ShapeResource s_Shape{};
    gsys::ShapeVertexInput* inputs[] = {&input};
    s_Shape.ppVertexInputs = inputs, s_Shape.vertexInputCount = 1;
    nn::gfx::Program program;
    const nn::gfx::ShaderStageCode stages[2] = {};
    program.Create(2, stages);
    gsys::DrawProgram draw = {};
    draw.pProgram = &program;
    s_Shape.slots[4].pProgramObject = &draw, s_Shape.slots[4].owner = 4;
    s_Shape.slots[5].pProgramObject = &draw, s_Shape.slots[5].owner = 4;
    const s32 before = nn::test::gpu::GetPreparedProgram().count;
    s_Shape.PreparePrograms();
    const nn::test::gpu::PreparedProgram& prepared = nn::test::gpu::GetPreparedProgram();
    NN_TEST_CHECK(prepared.count == before + 1 && prepared.pProgram == program.Get());
    NN_TEST_CHECK(prepared.formats[6] == static_cast<u8>(nvn::Format::Rgba8ui));
    program.Destroy();
}

/// The options choose each pass slot's program; the slots of one program share its entry, equal tables and textures are one
void TestShapePrograms() {
    using nn::g3d::ResShadingModelData;
    TestDic<2> optionNames({"gsys_assign_type", "gsys_weight"});
    TestDic<2> assignChoices({"gsys_assign_material", "gsys_assign_zonly"});
    TestDic<3> weightChoices({"0", "1", "2"});
    nn::g3d::ResShaderOption options[2] = {};
    options[0].pChoices = &assignChoices.Get(), options[0].mask = 0x3;
    options[1].pChoices = &weightChoices.Get(), options[1].mask = 0xf0, options[1].shift = 4;
    TestDic<2> samplerNames({"_a0", "gsys_depth_buffer"});
    TestDic<2> uniformNames({"gsys_context", "gsys_material"});
    const u8 stageColumns[3] = {0, ResShadingModelData::NoColumn, 1};   // vertex, geometry, pixel
    const u32 keys[] = {0x10, 0x11};
    const u32 samplerSlots[] = {~0u, 3, ~0u, 5};
    const u32 uniformSlots[] = {1, 1, ~0u, 8};
    const u32 otherUniformSlots[] = {1, 1, ~0u, 7};

    nn::gfx::Program native[2];
    nn::gfx::Shader shaders[2];
    nn::gfx::ResShaderProgram codes[2] = {};
    nn::gfx::ResShaderVariation variations[2] = {};
    nn::g3d::ResShaderProgram programs[2] = {};
    ResShadingModelData model = {};
    model.pDynamicOptions = options, model.pDynamicOptionDic = &optionNames.Get(), model.dynamicOptionCount = 2;
    model.pSamplerDic = &samplerNames.Get(), model.samplerCount = 2, model.pUniformBlockDic = &uniformNames.Get();
    model.pPrograms = programs, model.programCount = 2, model.pKeyTable = keys, model.dynamicKeyLength = 1;
    model.pStageColumns = stageColumns, model.stageCount = 3, model.rowSize = 2;
    for (s32 i = 0; i < 2; ++i) {
        shaders[i].SetProgram(&native[i], nn::gfx::ShaderStageBit_Vertex | nn::gfx::ShaderStageBit_Pixel);
        codes[i].pShader = &shaders[i], variations[i].pPrograms[2] = &codes[i];
        programs[i].pVariation = &variations[i], programs[i].pModel = &model;
        programs[i].flags = nn::g3d::ResShaderProgramFlag::Made | nn::g3d::ResShaderProgramFlag::Binary;
        programs[i].pSamplerSlots = samplerSlots, programs[i].pUniformBlockSlots = i == 0 ? uniformSlots : otherUniformSlots;
    }

    gsys::DrawProgram draws[3];
    const gsys::DrawProgram* others[] = {&draws[0], &draws[1]};
    using enum gsys::DrawProgramFlag;
    draws[0].SetupLocations(programs[0], nullptr, 0, {});
    NN_TEST_CHECK(draws[0].pUniforms->view == 0xff01ff01u && draws[0].pUniforms->material == 0xff08ffffu && draws[0].pUniforms->env == ~0u);
    NN_TEST_CHECK(draws[0].pTextures->mask == 1u << 19 && draws[0].pTextures->locations[19] == 0xff05ffffu);
    NN_TEST_CHECK(draws[0].flags == (OwnsUniforms | OwnsStorages | OwnsTextures | OwnsLimits | SharedUniforms));   // (no storage block: not shared)
    draws[1].SetupLocations(programs[1], others, 1, {});
    NN_TEST_CHECK(draws[1].flags == OwnsUniforms && draws[1].pTextures == draws[0].pTextures && draws[1].pStorages == draws[0].pStorages);
    NN_TEST_CHECK(draws[1].pUniforms->table != draws[0].pUniforms->table && draws[1].pUniforms->material == 0xff07ffffu);
    draws[2].SetupLocations(programs[1], others, 2, {});
    NN_TEST_CHECK(draws[2].flags == None && draws[2].pUniforms == draws[1].pUniforms);

    gsys::DrawProgram* drawPointers[] = {&draws[0], &draws[1]};
    gsys::DrawProgramTable table = {};
    nn::os::InitializeMutex(&table.mutex, false, 0);
    table.ppPrograms = drawPointers;
    model.pUserPtr = &table;

    nn::g3d::ShadingModelObj object = {.pModel = &model, .range = {keys, keys + 2}};
    u32 dynamicKey[1] = {}, uniformKey[1] = {}, programKey[1] = {~0u};
    static gsys::ModelShaderSet s_Set{};
    s_Set.buffers.pShadingModel = &model;
    s_Set.selector = {&object, dynamicKey, uniformKey, programKey, nullptr};
    gsys::ModelShaderSet* sets[] = {&s_Set};

    TestDic<1> namedSamplers({"_a0"});
    TestDic<2> materialSamplers({"normal", "albedo"});
    const nn::util::ResString* samplerTexts[] = {materialSamplers.GetKey(1)};
    const gsys::ShadingInfo info = {.pSamplerDic = &namedSamplers.Get()};
    const gsys::MaterialShadingData shading = {.pInfo = &info, .ppSamplerNames = samplerTexts};
    gsys::MaterialRenderInfos file = {};
    file.pShadingData = &shading, file.pSamplerDic = &materialSamplers.Get();
    gsys::MaterialResource material{};
    material.pRenderInfos = &file, material.ppShadingModels = sets, material.shadingModelCount = 1;
    material.passes[0] = {.assignType = 0, .firstSet = 0};
    material.passes[1] = {.assignType = 1, .firstSet = 0};
    material.passes[2] = {.assignType = 0, .firstSet = 0};
    material.passes[3] = {.assignType = 2, .firstSet = 0};   // (a choice the model has not: the default's program)

    alignas(8) static u8 s_Resource[sizeof(gsys::ModelResource)] = {};
    alignas(8) static u8 s_Model[sizeof(gsys::ModelResourceModel)] = {};
    auto* pResource = reinterpret_cast<gsys::ModelResource*>(s_Resource);
    auto* pModel = reinterpret_cast<gsys::ModelResourceModel*>(s_Model);
    pResource->cacheCount = 2, pModel->pResource = pResource, pModel->pMaterials = &material;

    const gsys::LodMesh mesh = {};
    const nn::g3d::ResVertex vertex = {};
    nn::g3d::ResShape shapeFile = {};
    shapeFile.pMeshArray = &mesh, shapeFile.pVertex = &vertex, shapeFile.vertexSkinCount = 1;
    static gsys::ShapeResource s_Shape{};
    gsys::ShapeVertexInput* inputs[4] = {};
    s_Shape.pFile = &shapeFile, s_Shape.ppVertexInputs = inputs, s_Shape.vertexInputLimit = 4;
    s_Shape.SetupPrograms(pModel, gsys::ShapeListFlag::None, {});

    const auto& slots = s_Shape.slots;
    NN_TEST_CHECK(slots[0].pProgram == &programs[0] && slots[0].pProgramObject == &draws[0] && slots[0].shaderSet == 0);
    NN_TEST_CHECK(slots[1].pProgram == &programs[1] && slots[1].owner == 1 && slots[1].cacheListOffset == 2);
    NN_TEST_CHECK(slots[2].pProgram == &programs[0] && slots[2].owner == 0 && slots[3].owner == 0 && slots[4].pProgram == nullptr);
    NN_TEST_CHECK(draws[0].pProgram == &native[0] && draws[0].stages != nn::gfx::ProgramStageBit{});
    NN_TEST_CHECK(s_Shape.slotEntries[1] == 1 && s_Shape.slotEntries[2] == 0 && s_Shape.slotEntries[4] == -1);
    NN_TEST_CHECK(s_Shape.entryCount == 2 && s_Shape.cacheCount == 2 && s_Shape.cacheCommandSize == 4 && s_Shape.passTextures == 1u << 19);
    const auto& textures = *static_cast<const gsys::ProgramTextures*>(slots[0].pTextures);
    NN_TEST_CHECK(textures.count == 1 && textures.entries[0].index == 1 && textures.entries[0].location == 0xff03ffffu);
    NN_TEST_CHECK(slots[1].pTextures == &textures && slots[1].flags == gsys::ShapeSlotFlag::None && slots[0].flags == gsys::ShapeSlotFlag::OwnsTextures);
    NN_TEST_CHECK(s_Shape.vertexInputCount == 1 && inputs[0] == s_Shape.pVertexInputMemory && inputs[0]->attributeLimit == 0);

    s_Shape.SetupPrograms(pModel, gsys::ShapeListFlag::NoLodLists, {});   // (every slot its own entry)
    NN_TEST_CHECK(slots[2].owner == 2 && s_Shape.entryCount == 4 && s_Shape.cacheCommandSize == 0 && slots[2].pTextures == &textures);
    NN_TEST_CHECK(inputs[0] == s_Shape.pVertexInputMemory && s_Shape.listFlags == gsys::ShapeListFlag::None);
}

}  // namespace

int main() {
    TestShaderParamConverters();
    TestMaterialDirtyAndCalculate();
    TestSkeletonBillboard();
    TestShapeHelpers();
    TestShapeBlendShape();
    TestShapeBlock();
    TestShaderSelector();
    TestShapeVertexInput();
    TestShapePrograms();
    return nn::test::g_Failures == 0 ? 0 : 1;
}
