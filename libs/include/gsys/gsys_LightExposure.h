#pragma once

#include "agl/agl_Draw.h"
#include "agl/agl_DrawHolder.h"
#include "agl/agl_Parameter.h"
#include "agl/agl_TextureSampling.h"

namespace gsys {

/// The settings of the light sums (meanings U); a value that is not the object's own is its parent's
struct LightExposureParam : agl::utl::ParameterObjHeader {
    u8 reserved28[0x30] = {};
    f32 lastC = 0.0f;            // +0x58
    u8 reserved5c[4] = {};
    f32 secondC[2] = {};         // +0x60
    f32 firstC[2] = {};          // +0x68
    f32 valueC = 0.0f;           // +0x70
    u8 reserved74[4] = {};
    f32 lastB = 0.0f;            // +0x78
    u8 reserved7c[4] = {};
    f32 secondB[2] = {};         // +0x80
    f32 firstB[2] = {};          // +0x88
    f32 valueB = 0.0f;           // +0x90
    f32 lastA = 0.0f;            // +0x94
    u8 reserved98[4] = {};
    f32 secondA[2] = {};         // +0x9c
    f32 firstA[2] = {};          // +0xa4
    f32 valueA = 0.0f;           // +0xac
    u8 ownFirstA = 0;            // +0xb0
    u8 ownSecondA = 0;           // +0xb1
    u8 ownValueA = 0;            // +0xb2
    u8 ownLastA = 0;             // +0xb3
    u8 reservedb4 = 0;
    u8 ownFirstB = 0;            // +0xb5
    u8 ownSecondB = 0;           // +0xb6
    u8 ownValueB = 0;            // +0xb7
    u8 ownLastB = 0;             // +0xb8
    u8 reservedb9 = 0;
    u8 ownFirstC = 0;            // +0xba
    u8 ownSecondC = 0;           // +0xbb
    u8 ownValueC = 0;            // +0xbc
    u8 ownLastC = 0;             // +0xbd
};
static_assert(NN_OFFSETOF(LightExposureParam, lastC) == 0x58);
static_assert(NN_OFFSETOF(LightExposureParam, lastA) == 0x94);
static_assert(NN_OFFSETOF(LightExposureParam, valueA) == 0xac);
static_assert(NN_OFFSETOF(LightExposureParam, ownLastC) == 0xbd);

/// The sums the GPU makes of a frame's light, and the record and the block made from them
struct LightExposure {
    struct Params {
        u8 reserved000[0x150] = {};
        const LightExposureParam* pParam = nullptr;   // +0x150
    };

    u8 reserved000[8] = {};
    const agl::ShaderProgram* pProgramA = nullptr;        // +0x008
    const agl::ShaderProgram* pRecordProgram = nullptr;   // +0x010
    const agl::ShaderProgram* pProgramB = nullptr;        // +0x018
    const agl::ShaderProgram* pCubeProgram = nullptr;     // +0x020
    const agl::ShaderProgram* pProgramC = nullptr;        // +0x028
    agl::ShaderStorageBlock sumA;             // +0x030
    agl::ShaderStorageBlock record;           // +0x0c0
    agl::UniformBlock light;                  // +0x150
    agl::ShaderStorageBlock sumB;             // +0x1d8
    agl::ShaderStorageBlock sumC;             // +0x268
    u8 reserved2f8[0x1c] = {};
    s32 cubeLevel = 0;                        // +0x314
    u8 reserved318[0x78] = {};
    const Params* pParams = nullptr;          // +0x390
    u32 mode = 0;                             // +0x398: 1: sum A is not made
    s32 variationB = 0;                       // +0x39c

    struct InputA {
        agl::TextureSamplerData* pDepth = nullptr;
        agl::TextureSamplerData* pShadow = nullptr;
        agl::TextureSamplerData* pLight = nullptr;
        agl::TextureSamplerData* pProjection = nullptr;   // null: none
        const agl::UniformBlock* pViewBlock = nullptr;
        const agl::UniformBlock* pEnvBlock = nullptr;
    };
    struct InputB {
        agl::TextureSamplerData* pDepth = nullptr;
        const agl::UniformBlock* pViewBlock = nullptr;
        const agl::UniformBlock* pEnvBlock = nullptr;
    };
    struct InputC {
        const agl::RegisteredTextureData* pTextures[3] = {};
        const agl::UniformBlock* pViewBlock = nullptr;
    };

    void SumA(agl::DrawHolder& holder, const InputA& input);   // exposure_pass_sum_a
    void SumB(agl::DrawHolder& holder, const InputB& input);   // exposure_pass_sum_b
    void SumC(agl::DrawHolder& holder, const InputC& input);   // exposure_pass_sum_c
    void MakeRecord(agl::DrawHolder& holder, agl::TextureSamplerData& texture);   // exposure_record_pass
    /// The cube texture's light into the record (env_cube_exposure_pass)
    void AddCube(agl::DrawHolder& holder, const InputB& input);
};
static_assert(NN_OFFSETOF(LightExposure, sumA) == 0x30);
static_assert(NN_OFFSETOF(LightExposure, record) == 0xc0);
static_assert(NN_OFFSETOF(LightExposure, light) == 0x150);
static_assert(NN_OFFSETOF(LightExposure, sumB) == 0x1d8);
static_assert(NN_OFFSETOF(LightExposure, sumC) == 0x268);
static_assert(NN_OFFSETOF(LightExposure, cubeLevel) == 0x314);
static_assert(NN_OFFSETOF(LightExposure, pParams) == 0x390);
static_assert(NN_OFFSETOF(LightExposure, variationB) == 0x39c);

}  // namespace gsys
