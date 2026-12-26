#pragma once

#include "nn/types.h"

// The programs' constants: the slots of a program's constant list (agl::ShaderProgram::pConstantOffsets), each the name of a
// uniform its stages are asked for. A program's list is its own: the program's set-up gives it its count
// (shader_program_constant_count_set) and the name of each slot (shader_program_constant_name_set), and programs of one
// kind share a list; for the system programs (agl::SystemShaderProgram) that is agl_shader_holder_init, one case a program.
// So the index is the program's, not a global id: SetConstant* take an agl::ProgramConstant, made of one of the enums
// below (or tera's). An enumerator is the uniform's name without its c / u prefix and its [0].

namespace agl {

/// Whether an enum is a program's constant list (AGL_PROGRAM_CONSTANT after it, at the global scope)
template <typename E>
inline constexpr bool IsProgramConstant = false;

#define AGL_PROGRAM_CONSTANT(E) \
    template <>                 \
    inline constexpr bool agl::IsProgramConstant<E> = true

/// A slot of a program's constant list, of the program's own enum
class ProgramConstant {
public:
    template <typename E>
        requires IsProgramConstant<E>
    constexpr ProgramConstant(E constant) : m_Index(static_cast<u32>(constant)) {}

    /// The constant `offset` slots after `first`: an element of a constant the program keeps as an array of slots
    template <typename E>
        requires IsProgramConstant<E>
    static constexpr ProgramConstant At(E first, u32 offset) {
        return ProgramConstant(static_cast<u32>(first) + offset);
    }

    constexpr u32 GetIndex() const { return m_Index; }

private:
    explicit constexpr ProgramConstant(u32 index) : m_Index(index) {}

    u32 m_Index;
};
static_assert(sizeof(ProgramConstant) == 4);

/// agl's texture programs, one list for all of them: Texture, Reduce2 to Reduce16, the image filters, Red to Alpha, the
/// depth and colour reductions, Uint, Luminance, Texture2dArray, Texture3d, TextureCubeMap(Array), the colour matrix,
/// texcoord and multisample ones, ColorQuad, ClearQuad, TopBottomColor, the colour space and gamma ones and Nv12decode:
/// 31 slots
enum class TextureConstant : u32 {
    ProjViewWorld = 0,              // uProjViewWorld[0]
    TexSize = 1,                    // cTexSize
    RenderTargetSize = 2,           // cRenderTargetSize
    MipLevel = 3,                   // uMipLevel
    Slice = 4,                      // uSlice
    TexScale = 5,                   // uTexScale
    TexRotate = 6,                  // uTexRotate
    TexTrans = 7,                   // uTexTrans
    MultiSampleNum = 8,             // uMultiSampleNum
    Color = 9,                      // uColor
    ColorMatrix = 10,               // uColorMatrix[0]
    TexFlipY = 11,                  // uTexFlipY
    TexFetchAdjust = 12,            // uTexFetchAdjust
    ColorDriftR = 13,               // cColorDriftR
    ColorDriftG = 14,               // cColorDriftG
    ColorDriftB = 15,               // cColorDriftB
    ColorT = 16,                    // uColorT
    ColorB = 17,                    // uColorB
    CubeMapFace = 18,               // uCubeMapFace
    BlurOffset = 19,                // uBlurOffset
    DepthNear = 20,                 // uDepthNear
    OneMinusNearDivFar = 21,        // uOneMinusNearDivFar
    InvDepthRange = 22,             // uInvDepthRange
    NV12DecodeParam1 = 23,          // cNV12DecodeParam1
    NV12DecodeParam2 = 24,          // cNV12DecodeParam2
    ConversionMatrix = 25,          // uConversionMatrix[0]
    Gamma = 26,                     // uGamma
    QuadTriangleZ = 27,             // uQuadTriangleZ
    NormalizeValue = 28,            // uNormalizeValue
    CasParam = 29,                  // uCasParam[0]
    ITMParam = 30,                  // uITMParam
};

/// CubemapGaussian: 7 slots
enum class CubemapGaussianConstant : u32 {
    TexFlipY = 0,                   // cTexFlipY
    CubeMapFace = 1,                // cCubeMapFace
    CubeMapArrayIndex = 2,          // cCubeMapArrayIndex
    MipLevel = 3,                   // cMipLevel
    TextureWidth = 4,               // cTextureWidth
    AngleScale = 5,                 // cAngleScale
    OffsetScale = 6,                // cOffsetScale
};

/// CubemapHeadExtract: 5 slots
enum class CubemapHeadExtractConstant : u32 {
    TexFlipY = 0,                   // cTexFlipY
    MipLevel = 1,                   // cMipLevel
    CubeMapFace = 2,                // cCubeMapFace
    CubeMapArrayIndex = 3,          // cCubeMapArrayIndex
    TextureWidth = 4,               // cTextureWidth
};

/// CubemapHdrEncode: 7 slots
enum class CubemapHdrEncodeConstant : u32 {
    TexFlipY = 0,                   // cTexFlipY
    MipLevel = 1,                   // cMipLevel
    CubeMapFace = 2,                // cCubeMapFace
    CubeMapArrayIndex = 3,          // cCubeMapArrayIndex
    TextureWidth = 4,               // cTextureWidth
    DynamicRange = 5,               // cDynamicRange
    HDRDecodePower = 6,             // cHDRDecodePower
};

/// CubemapHeadConvoluteFirst and CubemapHeadConvoluteOther (each its own list, the same names): 2 slots
enum class CubemapHeadConvoluteConstant : u32 {
    TexFlipY = 0,                   // cTexFlipY
    TextureWidth = 1,               // cTextureWidth
};

/// CubemapDrawIlluminant: 8 slots
enum class CubemapDrawIlluminantConstant : u32 {
    ProjMtx = 0,                    // cProjMtx[0]
    ViewMtx = 1,                    // cViewMtx[0]
    CenterPos = 2,                  // cCenterPos
    Aspect = 3,                     // cAspect
    Scale = 4,                      // cScale
    Color = 5,                      // cColor
    Intensity = 6,                  // cIntensity
    TexFlipY = 7,                   // cTexFlipY
};

/// TextureCompress, TextureCompressHq: 4 slots
enum class TextureCompressConstant : u32 {
    TexSizeRCP = 0,                 // cTexSizeRCP
    ReferLevel = 1,                 // cReferLevel
    ReferSlice = 2,                 // cReferSlice
    ReferFace = 3,                  // cReferFace
};

/// ReduceAa: 1 slots
enum class ReduceAaConstant : u32 {
    FrameRCP = 0,                   // cFrameRCP
};

/// the SMAA programs (SmaaLineDetection, SmaaWeightCalculation, SmaaCompose, SmaaResolve, SmaacLineDetection,
/// SmaacWeightCalculation, SmaacUtility): 6 slots
enum class SmaaConstant : u32 {
    ScreenParam = 0,                // cScreenParam
    SMAAEdgeParam = 1,              // cSMAAEdgeParam
    SMAAWeightCalcParam = 2,        // cSMAAWeightCalcParam
    SMAASubsampleIndices = 3,       // cSMAASubsampleIndices
    VelocityMapParam = 4,           // cVelocityMapParam
    SMAAComposeParam = 5,           // cSMAAComposeParam
};

/// Fxaa, FxaaLuma, FxaaReprojection, FxaaDebug, FilterAaReprojection: 12 slots
enum class FxaaConstant : u32 {
    FrameSize = 0,                  // cFrameSize
    FrameRCP1H = 1,                 // cFrameRCP1H
    FrameRCPOffset = 2,             // cFrameRCPOffset
    LumaCoeff = 3,                  // cLumaCoeff
    EdgeThreshold = 4,              // cEdgeThreshold
    QualityParam = 5,               // cQualityParam
    AlphaOut = 6,                   // cAlphaOut
    FinalPowerGL = 7,               // cFinalPowerGL
    PrevScreenCoordTrx = 8,         // cPrevScreenCoordTrx[0]
    NearFar = 9,                    // cNearFar
    NearFarCache = 10,              // cNearFarCache
    DrawDepth = 11,                 // cDrawDepth
};

/// DrawImm: 5 slots
enum class DrawImmConstant : u32 {
    World = 0,                      // cWorld[0]
    View = 1,                       // cView[0]
    Proj = 2,                       // cProj[0]
    Color = 3,                      // cColor
    Position = 4,                   // cPosition[0]
};

/// DrawFan: 3 slots
enum class DrawFanConstant : u32 {
    ProjViewWorld = 0,              // cProjViewWorld[0]
    ArcInfo = 1,                    // cArcInfo
    Color = 2,                      // cColor
};

/// DrawCapsule: 4 slots
enum class DrawCapsuleConstant : u32 {
    PVW_Cylinder = 0,               // cPVW_Cylinder[0]
    PVW_Hemisphere = 1,             // cPVW_Hemisphere[0]
    Color = 2,                      // cColor
    HemisphereOffsetLocal = 3,      // cHemisphereOffsetLocal
};

/// LightPrePassDev: 3 slots
enum class LightPrePassDevConstant : u32 {
    WVP = 0,                        // cWVP[0]
    Color = 1,                      // cColor
    SpotCone_CenterScale = 2,       // cSpotCone_CenterScale
};

/// DevUtil: 6 slots
enum class DevUtilConstant : u32 {
    WorldViewProjectionMatrix = 0,  // cWorldViewProjectionMatrix[0]
    WorldViewMatrix = 1,            // cWorldViewMatrix[0]
    DiffuseColor0 = 2,              // cDiffuseColor0
    DiffuseColor1 = 3,              // cDiffuseColor1
    SpecularColor = 4,              // cSpecularColor
    ViewLightDir = 5,               // cViewLightDir
};

/// DepthVisualize: 5 slots
enum class DepthVisualizeConstant : u32 {
    Near = 0,                       // cNear
    Far = 1,                        // cFar
    Depth = 2,                      // cDepth[0]
    Color = 3,                      // cColor[0]
    LineNum = 4,                    // cLineNum
};

/// DevColorBars: 3 slots
enum class DevColorBarsConstant : u32 {
    TransferType = 0,               // cTransferType
    IsLinear = 1,                   // cIsLinear
    InvPaperWhiteNits = 2,          // cInvPaperWhiteNits
};

/// DevColorization: 6 slots
enum class DevColorizationConstant : u32 {
    Param0 = 0,                     // cParam0
    Param1 = 1,                     // cParam1
    Param2 = 2,                     // cParam2
    Param3 = 3,                     // cParam3
    ColorTransform = 4,             // cColorTransform[0]
    LuminanceModel = 5,             // cLuminanceModel
};

/// BloomMask, BloomGaussian, BloomCompose, BloomReduce: 10 slots
enum class BloomConstant : u32 {
    LuminanceWeight = 0,            // cLuminanceWeight
    ThresholdParam = 1,             // cThresholdParam
    DepthParam0 = 2,                // cDepthParam0
    DepthParam1 = 3,                // cDepthParam1
    NearFarTexSize = 4,             // cNearFarTexSize
    ComposeColor = 5,               // cComposeColor
    GaussianParam = 6,              // cGaussianParam
    LuminanceParam = 7,             // cLuminanceParam
    Param6 = 8,                     // cParam6
    Param7 = 9,                     // cParam7
};

/// the depth of field programs (DofNearMask, DofMipmap, DofMipmapDetect, DofDepthMask, DofFinal, DofIndirect,
/// DofVignetting, DofExpandReduce): 14 slots
enum class DofConstant : u32 {
    Param0 = 0,                     // cParam0
    IndirectTexParam = 1,           // cIndirectTexParam
    IndirectTexMtx0 = 2,            // cIndirectTexMtx0
    IndirectTexMtx1 = 3,            // cIndirectTexMtx1
    MulParam = 4,                   // cMulParam
    AddParam = 5,                   // cAddParam
    NearFarParam = 6,               // cNearFarParam
    DepthParam = 7,                 // cDepthParam
    TexParam = 8,                   // cTexParam
    VignettingRadius = 9,           // cVignettingRadius
    VignettingParam = 10,           // cVignettingParam
    VignettingTrans = 11,           // cVignettingTrans
    VignettingColor = 12,           // cVignettingColor
    FarMulColor = 13,               // cFarMulColor
};

/// RadialBlur, RadialBlurCompose: 3 slots
enum class RadialBlurConstant : u32 {
    Radius = 0,                     // cRadius
    BlurPosition = 1,               // cBlurPosition
    VtxColor = 2,                   // cVtxColor[0]
};

/// SsaoAoBuffer, SsaoBlur, SsaoReduce, SsaoMask: 7 slots
enum class SsaoConstant : u32 {
    AOParam0 = 0,                   // cAOParam0
    AOParam1 = 1,                   // cAOParam1
    AOParam2 = 2,                   // cAOParam2
    NearFar = 3,                    // cNearFar
    InvTexSize = 4,                 // cInvTexSize
    SamplePoint = 5,                // cSamplePoint[0]
    Rotate = 6,                     // cRotate[0]
};

/// ScalableAoBuffer: 8 slots
enum class ScalableAoBufferConstant : u32 {
    CameraParam = 0,                // cCameraParam
    FrustumCorner = 1,              // cFrustumCorner
    FrustumCorner2 = 2,             // cFrustumCorner2
    TextureSize = 3,                // cTextureSize
    Param0 = 4,                     // cParam0
    Param1 = 5,                     // cParam1
    Param2 = 6,                     // cParam2
    Param3 = 7,                     // cParam3
};

/// AlchemyAoBuffer: 6 slots
enum class AlchemyAoBufferConstant : u32 {
    CameraParam = 0,                // cCameraParam
    FrustumCorner = 1,              // cFrustumCorner
    FrustumCorner2 = 2,             // cFrustumCorner2
    TextureSize = 3,                // cTextureSize
    Param0 = 4,                     // cParam0
    Param1 = 5,                     // cParam1
};

/// Vsm: 2 slots
enum class VsmConstant : u32 {
    InvTexSize = 0,                 // cInvTexSize
    Slice = 1,                      // cSlice
};

/// the volume mask's programs, one list for all of them (VolumeMaskReducedepth, VolumeMaskLayer, VolumeMaskRaymarch,
/// VolumeMaskDrawtex, VolumeMaskDebug): 14 slots, slot 5 unnamed
enum class VolumeMaskConstant : u32 {
    ArrayIndex = 0,                 // cArrayIndex
    ViewInvMtx = 1,                 // cViewInvMtx[0]
    LayerTrans = 2,                 // cLayerTrans
    LayerRenderInfo = 3,            // cLayerRenderInfo
    LayerNum = 4,                   // cLayerNum
    DepthShadowProj = 6,            // cDepthShadowProj[0]
    DepthShadowLength = 7,          // cDepthShadowLength[0]
    DepthShadowAmplifier = 8,       // cDepthShadowAmplifier
    SizeRcp = 9,                    // cSizeRCP
    CascadeParam = 10,              // cCascadeParam
    ViewProjMtx = 11,               // cViewProjMtx[0]
    ViewZReconstructCoeff = 12,     // cViewZReconstructCoeff
    Color = 13,                     // cColor
};

/// invert_alpha, a program of the colour copy's archive (its names set by f_80b68cd0): 4 slots
enum class InvertAlphaConstant : u32 {
    ProjViewWorld = 0,              // uProjViewWorld[0]
    TexScale = 1,                   // uTexScale
    TexTrans = 2,                   // uTexTrans
    TexRotate = 3,                  // uTexRotate
};

/// expansion_color, one of the programs shader_programs_by_name_setup finds by name: 10 slots
enum class ExpansionColorConstant : u32 {
    InvViewport = 0,                // cInvViewport
    TexcoordOffset = 1,             // cTexcoordOffset[0] to [8]: slots 1 to 9
};

}  // namespace agl

AGL_PROGRAM_CONSTANT(agl::TextureConstant);
AGL_PROGRAM_CONSTANT(agl::CubemapGaussianConstant);
AGL_PROGRAM_CONSTANT(agl::CubemapHeadExtractConstant);
AGL_PROGRAM_CONSTANT(agl::CubemapHdrEncodeConstant);
AGL_PROGRAM_CONSTANT(agl::CubemapHeadConvoluteConstant);
AGL_PROGRAM_CONSTANT(agl::CubemapDrawIlluminantConstant);
AGL_PROGRAM_CONSTANT(agl::TextureCompressConstant);
AGL_PROGRAM_CONSTANT(agl::ReduceAaConstant);
AGL_PROGRAM_CONSTANT(agl::SmaaConstant);
AGL_PROGRAM_CONSTANT(agl::FxaaConstant);
AGL_PROGRAM_CONSTANT(agl::InvertAlphaConstant);
AGL_PROGRAM_CONSTANT(agl::DrawImmConstant);
AGL_PROGRAM_CONSTANT(agl::DrawFanConstant);
AGL_PROGRAM_CONSTANT(agl::DrawCapsuleConstant);
AGL_PROGRAM_CONSTANT(agl::LightPrePassDevConstant);
AGL_PROGRAM_CONSTANT(agl::DevUtilConstant);
AGL_PROGRAM_CONSTANT(agl::DepthVisualizeConstant);
AGL_PROGRAM_CONSTANT(agl::DevColorBarsConstant);
AGL_PROGRAM_CONSTANT(agl::DevColorizationConstant);
AGL_PROGRAM_CONSTANT(agl::BloomConstant);
AGL_PROGRAM_CONSTANT(agl::DofConstant);
AGL_PROGRAM_CONSTANT(agl::RadialBlurConstant);
AGL_PROGRAM_CONSTANT(agl::SsaoConstant);
AGL_PROGRAM_CONSTANT(agl::ScalableAoBufferConstant);
AGL_PROGRAM_CONSTANT(agl::AlchemyAoBufferConstant);
AGL_PROGRAM_CONSTANT(agl::VsmConstant);
AGL_PROGRAM_CONSTANT(agl::ExpansionColorConstant);
AGL_PROGRAM_CONSTANT(agl::VolumeMaskConstant);
