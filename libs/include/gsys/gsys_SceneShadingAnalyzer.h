// The scene's light sums that the GPU writes, read back for the exposure.
#pragma once

#include "agl/agl_Draw.h"
#include "agl/agl_DrawContext.h"
#include "agl/agl_DrawHolder.h"
#include "agl/agl_Parameter.h"
#include "engine/engine_Boundary.h"
#include "gsys/gsys_Env.h"
#include "nn/util/util_MathTypes.h"
#include "nn/util/util_EnumFlags.h"

namespace gsys {

extern const agl::utl::ParameterTypeId SceneShadingAnalyzerParamTypeId;

/// game__gfx__SceneShadingAnalyzerParam: how many frames the averages take, and the light sums' settings (meanings U)
struct SceneShadingAnalyzerParam : agl::utl::InheritedParameterObj<SceneShadingAnalyzerParam> {
    u8 reserved28[0x10] = {};
    agl::utl::ParameterCurve charaLightAutoExposureCurve;   // +0x38
    f32 innerMaskDepthLimit = 0.0f;                         // +0x58
    s32 innerMaskRatioSmoothingFrameNum = 0;                // +0x5c
    f32 innerMaskSamplingRangeOffset[2] = {};               // +0x60
    f32 innerMaskSamplingRangeScale[2] = {};                // +0x68
    f32 innerMaskSamplingViewDepthOffset = 0.0f;            // +0x70
    u8 reserved74[4] = {};
    f32 probeDepthLimit = 0.0f;                             // +0x78
    s32 probeRatioSmoothingFrameNum = 0;                    // +0x7c
    f32 probeSamplingRangeOffset[2] = {};                   // +0x80
    f32 probeSamplingRangeScale[2] = {};                    // +0x88
    f32 probeSamplingViewDepthOffset = 0.0f;   // +0x90
    f32 shadowDepthLimit = 0.0f;   // +0x94
    s32 shadowRatioSmoothingFrameNum = 0;   // +0x98
    f32 shadowSamplingRangeOffset[2] = {};   // +0x9c
    f32 shadowSamplingRangeScale[2] = {};   // +0xa4
    f32 shadowSamplingViewDepthOffset = 0.0f;   // +0xac
    u8 ownShadowSamplingRangeScale = 0;   // +0xb0
    u8 ownShadowSamplingRangeOffset = 0;   // +0xb1
    u8 ownShadowSamplingViewDepthOffset = 0;   // +0xb2
    u8 ownShadowDepthLimit = 0;   // +0xb3
    u8 ownShadowRatioSmoothingFrameNum = 0;   // +0xb4
    u8 ownProbeSamplingRangeScale = 0;   // +0xb5
    u8 ownProbeSamplingRangeOffset = 0;      // +0xb6
    u8 ownProbeSamplingViewDepthOffset = 0;  // +0xb7
    u8 ownProbeDepthLimit = 0;               // +0xb8
    u8 ownProbeRatioSmoothingFrameNum = 0;   // +0xb9
    u8 ownInnerMaskSamplingRangeScale = 0;   // +0xba
    u8 ownInnerMaskSamplingRangeOffset = 0;  // +0xbb
    u8 ownInnerMaskSamplingViewDepthOffset = 0;  // +0xbc
    u8 ownInnerMaskDepthLimit = 0;           // +0xbd
    u8 ownInnerMaskRatioSmoothingFrameNum = 0;  // +0xbe
    u8 reservedbf = 0;
    u8 ownCharaLightAutoExposureCurve = 0;   // +0xc0
};
static_assert(NN_OFFSETOF(SceneShadingAnalyzerParam, charaLightAutoExposureCurve) == 0x38);
static_assert(NN_OFFSETOF(SceneShadingAnalyzerParam, ownCharaLightAutoExposureCurve) == 0xc0);
static_assert(NN_OFFSETOF(SceneShadingAnalyzerParam, innerMaskRatioSmoothingFrameNum) == 0x5c);
static_assert(NN_OFFSETOF(SceneShadingAnalyzerParam, probeRatioSmoothingFrameNum) == 0x7c);
static_assert(NN_OFFSETOF(SceneShadingAnalyzerParam, shadowRatioSmoothingFrameNum) == 0x98);
static_assert(NN_OFFSETOF(SceneShadingAnalyzerParam, ownShadowRatioSmoothingFrameNum) == 0xb4);
static_assert(NN_OFFSETOF(SceneShadingAnalyzerParam, ownInnerMaskRatioSmoothingFrameNum) == 0xbe);
static_assert(NN_OFFSETOF(SceneShadingAnalyzerParam, innerMaskDepthLimit) == 0x58);
static_assert(NN_OFFSETOF(SceneShadingAnalyzerParam, shadowDepthLimit) == 0x94);
static_assert(NN_OFFSETOF(SceneShadingAnalyzerParam, shadowSamplingViewDepthOffset) == 0xac);
static_assert(NN_OFFSETOF(SceneShadingAnalyzerParam, ownInnerMaskDepthLimit) == 0xbd);
/// SceneShadingAnalyzerParam's inherited values with their own bytes (in the order of its field visitor, the own bytes' order; a
/// comment: the engine's getter of the value)
constexpr agl::utl::InheritTable<&SceneShadingAnalyzerParamTypeId,
                                 agl::utl::Inherit<&SceneShadingAnalyzerParam::shadowRatioSmoothingFrameNum,
                                                   &SceneShadingAnalyzerParam::ownShadowRatioSmoothingFrameNum>,
                                 agl::utl::Inherit<&SceneShadingAnalyzerParam::probeRatioSmoothingFrameNum,
                                                   &SceneShadingAnalyzerParam::ownProbeRatioSmoothingFrameNum>,
                                 agl::utl::Inherit<&SceneShadingAnalyzerParam::innerMaskRatioSmoothingFrameNum,
                                                   &SceneShadingAnalyzerParam::ownInnerMaskRatioSmoothingFrameNum>,
                                 agl::utl::Inherit<&SceneShadingAnalyzerParam::charaLightAutoExposureCurve,
                                                   &SceneShadingAnalyzerParam::ownCharaLightAutoExposureCurve>,
                                 agl::utl::Inherit<&SceneShadingAnalyzerParam::shadowSamplingRangeScale,
                                                   &SceneShadingAnalyzerParam::ownShadowSamplingRangeScale>,
                                 agl::utl::Inherit<&SceneShadingAnalyzerParam::shadowSamplingRangeOffset,
                                                   &SceneShadingAnalyzerParam::ownShadowSamplingRangeOffset>,
                                 agl::utl::Inherit<&SceneShadingAnalyzerParam::shadowSamplingViewDepthOffset,
                                                   &SceneShadingAnalyzerParam::ownShadowSamplingViewDepthOffset>,
                                 agl::utl::Inherit<&SceneShadingAnalyzerParam::shadowDepthLimit,
                                                   &SceneShadingAnalyzerParam::ownShadowDepthLimit>,
                                 agl::utl::Inherit<&SceneShadingAnalyzerParam::probeSamplingRangeScale,
                                                   &SceneShadingAnalyzerParam::ownProbeSamplingRangeScale>,
                                 agl::utl::Inherit<&SceneShadingAnalyzerParam::probeSamplingRangeOffset,
                                                   &SceneShadingAnalyzerParam::ownProbeSamplingRangeOffset>,
                                 agl::utl::Inherit<&SceneShadingAnalyzerParam::probeSamplingViewDepthOffset,
                                                   &SceneShadingAnalyzerParam::ownProbeSamplingViewDepthOffset>,
                                 agl::utl::Inherit<&SceneShadingAnalyzerParam::probeDepthLimit,
                                                   &SceneShadingAnalyzerParam::ownProbeDepthLimit>,
                                 agl::utl::Inherit<&SceneShadingAnalyzerParam::innerMaskSamplingRangeScale,
                                                   &SceneShadingAnalyzerParam::ownInnerMaskSamplingRangeScale>,
                                 agl::utl::Inherit<&SceneShadingAnalyzerParam::innerMaskSamplingRangeOffset,
                                                   &SceneShadingAnalyzerParam::ownInnerMaskSamplingRangeOffset>,
                                 agl::utl::Inherit<&SceneShadingAnalyzerParam::innerMaskSamplingViewDepthOffset,
                                                   &SceneShadingAnalyzerParam::ownInnerMaskSamplingViewDepthOffset>,
                                 agl::utl::Inherit<&SceneShadingAnalyzerParam::innerMaskDepthLimit,
                                                   &SceneShadingAnalyzerParam::ownInnerMaskDepthLimit>>
InheritedValues(const SceneShadingAnalyzerParam*) { return {}; }

/// The mean of a value over the last frames
struct MovingAverage {
    u32 capacity = 0;           // +0x00
    u8 pad04[4] = {};
    f32* pValues = nullptr;     // +0x08: a ring
    f32 sum = 0.0f;             // +0x10
    f32 mean = 0.0f;            // +0x14
    u8 position = 0;            // +0x18: the next value's
    u8 count = 0;               // +0x19
    u8 pad1a[6] = {};

    void Add(f32 value, s32 frameCount);

private:
    f32& GetSlot() { return pValues[position < capacity ? position : 0]; }
};
static_assert(NN_OFFSETOF(MovingAverage, sum) == 0x10);
static_assert(NN_OFFSETOF(MovingAverage, position) == 0x18);
static_assert(sizeof(MovingAverage) == 0x20);

/// The sums the GPU writes: the header's words and the rest of the 0x1010 bytes
struct LightSumBlock {
    f32 sum = 0.0f;             // +0x00
    f32 unk04 = 0.0f;
    f32 unk08 = 0.0f;
    f32 unk0c = 0.0f;           // +0x0c: the second block's sum
    u8 reserved10[0x1000] = {};
};
static_assert(sizeof(LightSumBlock) == 0x1010);

/// The tint for the shaders
struct SceneTintBlock {
    nn::util::Float4 reserved00{};
    nn::util::Float4 tints[2]{};     // +0x10: the same
    nn::util::Float4 reserved30[6]{};
};
static_assert(sizeof(SceneTintBlock) == 0x90);

/// The sky's light for the shaders
struct SceneLightBlock {
    nn::util::Float3 direction{};    // +0x00: away from the sun
    f32 zenithAngleScale = 0.0f;     // +0x0c: RmSkyGround::zenithAngleScale
    f32 unk10 = 0.0f;                // +0x10: SceneShadingAnalyzer::unk37c
    f32 reserved14[3] = {};
    f32 adhocFogAttenuationGround = 0.0f;  // +0x20: RmSkyGround's
    f32 adhocFogAttenuationSky = 0.0f;  // +0x24: the same
    f32 adhocFogAttenuationSkyMinScale = 0.0f;  // +0x28: the same
    f32 adhocFogDensity = 0.0f;      // +0x2c: the adhocFogColor's w times the scene's exposureScale
    nn::util::Float4 adhocFogColor{};  // +0x30: w: 1
};
static_assert(NN_OFFSETOF(SceneLightBlock, adhocFogAttenuationGround) == 0x20);
static_assert(sizeof(SceneLightBlock) == 0x40);

/// SceneShadingAnalyzer::fixedFlags
enum class SceneShadingFixedFlag : u8 {
    None = 0,
    /// values: which of the sums comes from its fixed value (the next update clears the bit)
    UseAverages = 1u << 1,           // the exposure takes the averages
    Ev = 1u << 2,                                      // it is fixedEv
    A = 1u << 3,
    C = 1u << 4,
    B = 1u << 5,
};
NN_UTIL_ENUM_FLAGS(SceneShadingFixedFlag)

struct SceneShadingAnalyzer {
    /// stateFlags
    static constexpr u32 State_Restart = 1u << 0;      // the next update adds nothing to A and B
    static constexpr u32 State_Restarted = 1u << 1;    // the last one did: nothing to B again

    enum class Mode : u32 { Read = 0, One = 1 };       // A: from the GPU, 1; the others: 0

    u8 reserved000[8] = {};
    const agl::ShaderProgram* pProgramA = nullptr;        // +0x008: SumA's
    const agl::ShaderProgram* pRecordProgram = nullptr;   // +0x010: MakeRecord's
    const agl::ShaderProgram* pProgramB = nullptr;        // +0x018: SumB's
    const agl::ShaderProgram* pCubeProgram = nullptr;     // +0x020: AddCube's
    const agl::ShaderProgram* pProgramC = nullptr;        // +0x028: SumC's
    agl::ShaderStorageBlock sumsA;     // +0x030: LightSumBlock
    agl::ShaderStorageBlock tint;      // +0x0c0: SceneTintBlock
    agl::UniformBlock light;           // +0x150: SceneLightBlock
    agl::ShaderStorageBlock sumsB;     // +0x1d8
    agl::ShaderStorageBlock sumsC;     // +0x268
    f32 baseEv = 0.0f;                 // +0x2f8: the world's exposure
    f32 ev = 0.0f;                     // +0x2fc: the exposure used
    f32 weightA = 0.0f;                // +0x300: of averageA
    f32 weightB = 0.0f;                // +0x304: of averageB
    f32 lowB = 0.0f;                   // +0x308: B is 0 from here
    f32 highB = 0.0f;                  // +0x30c: to 1
    f32 scaleA = 0.0f;                 // +0x310
    s32 cubeLevel = 0;                 // +0x314: the level AddCube reads
    MovingAverage averageA;            // +0x318
    MovingAverage averageB;            // +0x338
    MovingAverage averageC;            // +0x358
    f32 fixedEv = 0.0f;                // +0x378
    f32 unk37c = 0.0f;                 // +0x37c
    f32 fixedA = 0.0f;                 // +0x380
    f32 fixedC = 0.0f;                 // +0x384
    f32 fixedB = 0.0f;                 // +0x388
    u8 reserved38c[4] = {};
    const ParamResource<SceneShadingAnalyzerParam>* pParamResource = nullptr;   // +0x390
    Mode mode = Mode::Read;            // +0x398: One: sum A is not made
    s32 variationB = 0;                // +0x39c: SumB's program's variation
    SceneShadingFixedFlag fixedFlags = SceneShadingFixedFlag::None;  // +0x3a0
    u8 reserved3a1[3] = {};
    u32 stateFlags = 0;                // +0x3a4: State_*, other threads set them
    nn::util::Float4 tintColor{};      // +0x3a8
    u8 reserved3b8 = 0;
    u8 skipsUpdate = 0;                // +0x3b9: 1: the next update does nothing
    u8 reserved3ba[6] = {};

    /// exposure_light_readback, each frame: the averages of the sums, the tint and the light (the scene s_pEnvPlayer's,
    /// as the game's reads it)
    GUEST_REPLACE(exposure_light_readback) void Update(u32 flags);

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
        const agl::TextureData* pTextures[3] = {};
        const agl::UniformBlock* pViewBlock = nullptr;
    };

    void SumA(agl::DrawHolder& holder, const InputA& input);   // exposure_pass_sum_a
    void SumB(agl::DrawHolder& holder, const InputB& input);   // exposure_pass_sum_b
    void SumC(agl::DrawHolder& holder, const InputC& input);   // exposure_pass_sum_c
    void MakeRecord(agl::DrawHolder& holder, agl::TextureSamplerData& texture);   // exposure_record_pass
    /// The cube texture's light into the record (env_cube_exposure_pass)
    void AddCube(agl::DrawHolder& holder, const InputB& input);

private:
    void UpdateA(bool restarts);
    void UpdateB(bool skips);
    void UpdateTint(const RmScene& scene);
    void UpdateC();
    void UpdateLight(const RmScene& scene);
};
static_assert(NN_OFFSETOF(SceneShadingAnalyzer, pProgramA) == 0x8);
static_assert(NN_OFFSETOF(SceneShadingAnalyzer, pProgramC) == 0x28);
static_assert(NN_OFFSETOF(SceneShadingAnalyzer, sumsA) == 0x30);
static_assert(NN_OFFSETOF(SceneShadingAnalyzer, tint) == 0xc0);
static_assert(NN_OFFSETOF(SceneShadingAnalyzer, sumsB) == 0x1d8);
static_assert(NN_OFFSETOF(SceneShadingAnalyzer, sumsC) == 0x268);
static_assert(NN_OFFSETOF(SceneShadingAnalyzer, cubeLevel) == 0x314);
static_assert(NN_OFFSETOF(SceneShadingAnalyzer, variationB) == 0x39c);
static_assert(NN_OFFSETOF(SceneShadingAnalyzer, light) == 0x150);
static_assert(NN_OFFSETOF(SceneShadingAnalyzer, lowB) == 0x308);
static_assert(NN_OFFSETOF(SceneShadingAnalyzer, averageA) == 0x318);
static_assert(NN_OFFSETOF(SceneShadingAnalyzer, pParamResource) == 0x390);
static_assert(NN_OFFSETOF(SceneShadingAnalyzer, tintColor) == 0x3a8);
static_assert(NN_OFFSETOF(SceneShadingAnalyzer, skipsUpdate) == 0x3b9);

}  // namespace gsys
