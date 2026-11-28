#include "nn/g3d/g3d_MaterialObj.h"
#include "nn/g3d/g3d_ResShaderParam.h"
#include "nn/g3d/g3d_ShapeObj.h"
#include "nn/g3d/g3d_SkeletonObj.h"
#include "nn/util/util_Memory.h"
#include "test_harness.h"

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
    state.direction = {0.0f, 1.0f};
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
    NN_TEST_CHECK(nn::g3d::ShapeObj::GetVertexFormatComponentCount(0x1805u) == 3);
    NN_TEST_CHECK(nn::g3d::ShapeObj::GetVertexFormatComponentCount(0x1905u) == 4);
    NN_TEST_CHECK(nn::g3d::RingNext(0u | (3u << 2)) == 1u);
    NN_TEST_CHECK(nn::g3d::RingNext(2u | (3u << 2)) == 0u);
    NN_TEST_CHECK(nn::g3d::CalcCrc32cU64(0u, 0x0102030405060708ull) != 0u);
}

}  // namespace

int main() {
    TestShaderParamConverters();
    TestMaterialDirtyAndCalculate();
    TestSkeletonBillboard();
    TestShapeHelpers();
    return nn::test::g_Failures == 0 ? 0 : 1;
}
