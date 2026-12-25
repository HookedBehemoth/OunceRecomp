#pragma once

#include "agl/agl_GPUMemBlock.h"
#include "agl/agl_PrimitiveShape.h"
#include "engine/engine_Boundary.h"
#include "nn/gfx/gfx_Program.h"
#include "nn/gfx/gfx_Buffer.h"
#include "nn/gfx/gfx_NvnObject.h"
#include "nn/types.h"
#include "nn/util/util_EnumFlags.h"
#include "sead/sead_Buffer.h"

namespace sead {
class Heap;
}

// agl's draw objects as the engine's code uses them: a draw state, a shader program and its uniforms, a vertex array
// and an index mesh. Their methods are the engine's (not ported); the callers record or replay them.
namespace agl {

struct JobHolder;

// How a target blends: NVN's functions and equations
struct DrawStateBlend {
    u8 srcColor = 0;
    u8 srcAlpha = 0;
    u8 dstColor = 0;
    u8 dstAlpha = 0;
    u8 colorEquation = 0;
    u8 alphaEquation = 0;
};
static_assert(sizeof(DrawStateBlend) == 6);

// A draw state (blend, depth, cull), built by its constructor and applied whole
struct DrawState {
    static constexpr s32 TargetCount = 8;
    /// The bits of flags: bit t, target t blends (flags stays a u32: its users set and clear it as one)
    enum class BlendTarget : u32 {
        Target0 = 1u << 0,
        All = (1u << TargetCount) - 1u,
    };
    /// The bits of polygonOffset
    enum class PolygonOffsetFlag : u8 {
        Enable = 1u << 0,
    };

    u8 depthTest = 0;                     // +0x00
    u8 depthWrite = 0;                    // +0x01
    u8 alphaTest = 0;                     // +0x02 (NVN has no such state: Apply reads none of the three alpha test members)
    u8 stencilTest = 0;                   // +0x03
    u32 flags = 0;                        // +0x04 (bit t: target t blends, as blend[t] says)
    f32 blendColor[4] = {};               // +0x08
    u32 alphaRef = 0;                     // +0x18: an f32
    u32 colorMask = 0;                    // +0x1c (four bits for each target)
    s32 stencilRef = 0;                   // +0x20
    u32 stencilValueMask = 0;             // +0x24
    DrawStateBlend blend[TargetCount];    // +0x28
    f32 polygonOffsetFactor = 0.0f;       // +0x58
    f32 polygonOffsetUnits = 0.0f;        // +0x5c
    f32 polygonOffsetClamp = 0.0f;        // +0x60
    u8 depthFunc = 0;                     // +0x64
    u8 cullMode = 0;                      // +0x65
    u8 alphaFunc = 0;                     // +0x66 (5: greater)
    u8 stencilFail = 0;                   // +0x67
    u8 stencilDepthFail = 0;              // +0x68
    u8 stencilDepthPass = 0;              // +0x69
    u8 stencilFunc = 0;                   // +0x6a
    u8 polygonMode = 0;                   // +0x6b
    u8 polygonModeBack = 0;               // +0x6c: the back faces' (agl's front and back modes; the record applies polygonMode)
    u8 polygonOffset = 0;                 // +0x6d
    u8 depthClamp = 0;                    // +0x6e
    u8 reserved6f = 0;
    u32 unk70 = 0;                        // +0x70 (all ones from the constructor; no reader known)

    // The engine's (f_802a2bf0)
    DrawState();
    // The engine's (draw_state_blend)
    void Apply(JobHolder& holder) const;
    // The engine's: one part of Apply each (f_805c0d50, f_834a5670, f_834a5500)
    void ApplyDepth(JobHolder& holder) const;
    void ApplyBlend(JobHolder& holder) const;
    void ApplyColorMask(JobHolder& holder) const;
};
static_assert(NN_OFFSETOF(DrawState, flags) == 0x04);
static_assert(NN_OFFSETOF(DrawState, colorMask) == 0x1c);
static_assert(NN_OFFSETOF(DrawState, depthClamp) == 0x6e);
static_assert(NN_OFFSETOF(DrawState, blend) == 0x28);
static_assert(NN_OFFSETOF(DrawState, polygonOffsetFactor) == 0x58);
static_assert(NN_OFFSETOF(DrawState, stencilRef) == 0x20);
static_assert(NN_OFFSETOF(DrawState, depthFunc) == 0x64);
static_assert(sizeof(DrawState) == 0x74);

struct ShaderProgram;
struct TextureSamplerData;
using TextureSampler = TextureSamplerData;

// A program's lock word (+0x14), which its update holds while it resolves the program's locations
struct ShaderProgramState {
    u32 lock = 0;

    // Resolves the program's locations when the word is set; waits for a thread that does (agl_ShaderProgramState.cpp)
    void Update(const ShaderProgram& program);
};

// A block a shader stage uses, by name
struct ShaderBlockReflection {
    const char* pName = nullptr;                // +0x00
    s32 slot = -1;                              // +0x08
    u32 size = 0;                               // +0x0c
};
static_assert(sizeof(ShaderBlockReflection) == 0x10);

// What a shader stage uses (its record in the shader archive: the pointers are not all aligned)
struct __attribute__((packed)) ShaderSlotReflection {
    const char* pName = nullptr;
    s32 slot = -1;
};
static_assert(sizeof(ShaderSlotReflection) == 0xc);

struct __attribute__((packed)) ShaderStageReflection {
    u64 codeOffset = 0;                                     // +0x00: from the program's code
    u32 unk08 = 0;
    const void* pControl = nullptr;                         // +0x0c: the stage's control data for NVN
    u32 uniformBlockCount = 0;                              // +0x14
    const ShaderBlockReflection* pUniformBlocks = nullptr;  // +0x18
    u32 storageBlockCount = 0;                              // +0x20
    const ShaderBlockReflection* pStorageBlocks = nullptr;  // +0x24
    u32 attributeCount = 0;                                 // +0x2c
    const ShaderSlotReflection* pAttributes = nullptr;      // +0x30
    u32 constantCount = 0;                                  // +0x38
    const ShaderSlotReflection* pConstants = nullptr;       // +0x3c
    u32 textureCount = 0;                                   // +0x44
    const ShaderSlotReflection* pTextures = nullptr;        // +0x48
    u32 imageCount = 0;                                     // +0x50
    const ShaderSlotReflection* pImages = nullptr;          // +0x54
    // (+0x5c: a seventh list in the archive, whose names are made pointers with the others')
};
static_assert(NN_OFFSETOF(ShaderStageReflection, uniformBlockCount) == 0x14);
static_assert(NN_OFFSETOF(ShaderStageReflection, pUniformBlocks) == 0x18);
static_assert(NN_OFFSETOF(ShaderStageReflection, storageBlockCount) == 0x20);
static_assert(NN_OFFSETOF(ShaderStageReflection, pStorageBlocks) == 0x24);
static_assert(NN_OFFSETOF(ShaderStageReflection, pTextures) == 0x48);
static_assert(NN_OFFSETOF(ShaderStageReflection, pImages) == 0x54);

// The stages a program has
enum class ShaderProgramKind : u8 {
    kGraphics = 0,
    kMesh = 1,
    kCompute = 2,
    kStage8 = 3,
};

// A program's stage record
struct ShaderProgramStage {
    const ShaderStageReflection* pReflection = nullptr;
    const void* pSource = nullptr;   // +0x08: its source shader (agl's source compile): none (no-shader-source-compile)
};
static_assert(sizeof(ShaderProgramStage) == 0x10);

// A program's location word entry (16 bytes; the word first)
struct ShaderLocationEntry {
    u32 location = 0;
    u32 reserved04 = 0;
    const char* pName = nullptr;
};

// A program option (a macro the variations vary): its weight in the variation index
struct ShaderProgramOption {
    const char* pName = nullptr;                // +0x00
    const char* pAfterValues = nullptr;         // +0x08: the string that follows its values in the archive
    u32 valueCount = 0;                         // +0x10
    u8 reserved14[4] = {};
    const char* const* ppValues = nullptr;      // +0x18
    u16 stride = 0;                             // +0x20
    u8 reserved22[6] = {};
};
static_assert(NN_OFFSETOF(ShaderProgramOption, stride) == 0x20);
static_assert(sizeof(ShaderProgramOption) == 0x28);

// A program's variations: the default and the others
struct ShaderProgramVariations {
    const char* pName = nullptr;                // +0x00: the program's (shader_program_find_by_name)
    const void* pVirtuals = nullptr;            // +0x08: the table of the object that holds the rest
    const ShaderProgram* pDefault = nullptr;    // +0x10
    u32 count = 0;                              // +0x18
    u32 reserved1c = 0;
    const ShaderProgram* pPrograms = nullptr;   // +0x20: count programs
    u32 optionCount = 0;                        // +0x28
    u32 reserved2c = 0;
    const ShaderProgramOption* pOptions = nullptr;   // +0x30

    // The option's stride (option 0's past the count; inlined at every variation choice)
    u32 GetOptionStride(u32 option) const {
        if (option < optionCount) return pOptions[option].stride;
        return pOptions[0].stride;
    }
    // The variation of an index: 0 the default, k + 1 the program k (the first past the count; inlined at every
    // variation choice)
    const ShaderProgram* GetVariation(u32 index) const;
    // The index of the variation that has the named options' values, the others as the variation `current` has them
    // (agl_ShaderVariation.cpp)
    s32 FindVariation(s32 count, const char* const* ppNames, const char* const* ppValues, s32 current) const;
    // The other variations' programs destroyed, the last first, and freed; the options' values and the options freed
    void Release();
};
static_assert(NN_OFFSETOF(ShaderProgramVariations, pDefault) == 0x10);
static_assert(NN_OFFSETOF(ShaderProgramVariations, count) == 0x18);
static_assert(NN_OFFSETOF(ShaderProgramVariations, pPrograms) == 0x20);
static_assert(NN_OFFSETOF(ShaderProgramVariations, optionCount) == 0x28);
static_assert(NN_OFFSETOF(ShaderProgramVariations, pOptions) == 0x30);

/// A shader program's flags
enum class ShaderProgramFlag : u8 {
    None = 0,
    Ready = 1u << 0,
    Tried = 1u << 1,   // it was made, or could not be
};
NN_UTIL_ENUM_FLAGS(ShaderProgramFlag)

/// What a program's state words ask resolved (its createState: Create; its state: the locations)
enum class ShaderProgramDirty : u32 {
    None = 0,
    Create = 1u << 0,
    Constants = 1u << 1,
    UniformBlocks = 1u << 2,
    Textures = 1u << 3,
    Images = 1u << 4,
    StorageBlocks = 1u << 5,
    Attributes = 1u << 6,
};
NN_UTIL_ENUM_FLAGS(ShaderProgramDirty)

struct ShaderProgram {
    using Flag = ShaderProgramFlag;
    using Dirty = ShaderProgramDirty;

    u8 reserved00[8] = {};
    const ShaderProgramVariations* pVariations = nullptr;   // +0x08
    mutable ShaderProgramState createState{};     // +0x10
    mutable ShaderProgramState state{};           // +0x14
    u32 usesConstants = 0;                        // +0x18: not 0: the system's constants are bound with it
    u32 constantsLocation = 0xffffffffu;          // +0x1c: where
    Flag flags = Flag::None;                      // +0x20
    ShaderProgramKind kind = ShaderProgramKind::kGraphics;   // +0x21
    u16 variation = 0;                                     // +0x22: its index in the variations
    u32 reserved24 = 0;
    u32 attributeCount = 0;                                // +0x28
    u32 reserved2c = 0;
    const ShaderLocationEntry* pAttributeLocations = nullptr;   // +0x30
    u32 constantCount = 0;                                 // +0x38
    u32 reserved3c = 0;
    const ShaderLocationEntry* pConstantOffsets = nullptr; // +0x40
    u32 uniformCount = 0;                                  // +0x48
    u32 reserved4c = 0;
    const ShaderLocationEntry* pUniformLocations = nullptr;   // +0x50: the uniform blocks' locations, by slot
    u32 storageCount = 0;                                  // +0x58
    u32 reserved5c = 0;
    const ShaderLocationEntry* pStorageLocations = nullptr;   // +0x60: the storage blocks' locations, by slot
    u32 textureCount = 0;                                  // +0x68
    u32 reserved6c = 0;
    const ShaderLocationEntry* pTextureLocations = nullptr;   // +0x70: the textures' locations, by slot (-1: no texture)
    u32 imageCount = 0;                                    // +0x78
    u32 reserved7c = 0;
    const ShaderLocationEntry* pImageLocations = nullptr;  // +0x80
    ShaderProgramStage stages[3];             // +0x88: vertex, task, compute or stage 8; geometry or mesh; fragment
    u8 unkb8[8] = {};
    nn::gfx::Program program;                 // +0xc0: one is there when Flag::Ready says so
    u64 codeAddress = 0;                      // +0x160
    u16 stageMask = 0;                        // +0x168: the stages the program has, nvn's stage bits
    u8 reserved16a[6] = {};

    // The location of uniform / storage slot index (slot 0's past the program's count)
    u32 GetUniformBlockLocation(u32 index) const {
        return pUniformLocations[uniformCount > index ? index : 0u].location;
    }
    u32 GetStorageBlockLocation(u32 index) const {
        return pStorageLocations[storageCount > index ? index : 0u].location;
    }

    // The offset of constant `index` in the system's constants, LocationWord::kNone for none
    u32 GetConstantOffset(u32 index) const { return pConstantOffsets[constantCount > index ? index : 0u].location; }

    // The location of texture slot index (slot 0's past the program's count)
    s32 GetTextureLocation(u32 index) const {
        return static_cast<s32>(pTextureLocations[textureCount > index ? index : 0u].location);
    }

    // A block's location word by its name in the stages' reflection, LocationWord::kNone for none. A name with an array
    // index ("Name[2]") also finds the array.
    u32 FindUniformBlockLocation(const char* pName) const;   // program_uniform_locations_resolve
    u32 FindStorageBlockLocation(const char* pName) const;
    u32 FindTextureLocation(const char* pName) const;   // program_sampler_locations_resolve

    /// Makes the program of the variation's shaders (shader_program_create)
    GUEST_REPLACE(shader_program_create) void Create();
    /// Its destructor: the location tables freed, the variations (the default program's) released and deleted, the
    /// program ended when it was made (shader_program_dtor)
    GUEST_REPLACE(shader_program_dtor) void Destroy();
    /// Its location tables and its variations' freed
    void FreeLocations();
    /// Dirty_*: makes the program, or finds those locations (f_80654d70)
    GUEST_REPLACE(shader_program_resolve) void Resolve(u32 dirty);

    // The engine's (not ported)
    void Activate(JobHolder& holder) const;                                          // shader_program_bind
    // (its constants: agl::record::SetConstantVec4 and the others, agl_TextureDraw.h)
    void Flush(JobHolder& holder) const;                                             // f_809f1170
    void ResolveLocations() const;                                                   // f_80654d70

    // The sampler at texture slot `slot`, when the program has it (agl_TextureBind.cpp)
    void BindTextureSampler(JobHolder& holder, s32 slot, const TextureSampler& sampler) const;
};
static_assert(NN_OFFSETOF(ShaderProgram, pVariations) == 0x08);
static_assert(NN_OFFSETOF(ShaderProgram, createState) == 0x10);
static_assert(NN_OFFSETOF(ShaderProgram, state) == 0x14);
static_assert(NN_OFFSETOF(ShaderProgram, constantsLocation) == 0x1c);
static_assert(NN_OFFSETOF(ShaderProgram, flags) == 0x20);
static_assert(NN_OFFSETOF(ShaderProgram, program) == 0xc0);
static_assert(NN_OFFSETOF(ShaderProgram, kind) == 0x21);
static_assert(NN_OFFSETOF(ShaderProgram, stages) == 0x88);
static_assert(NN_OFFSETOF(ShaderProgram, stageMask) == 0x168);
static_assert(NN_OFFSETOF(ShaderProgram, uniformCount) == 0x48);
static_assert(NN_OFFSETOF(ShaderProgram, pUniformLocations) == 0x50);
static_assert(NN_OFFSETOF(ShaderProgram, storageCount) == 0x58);
static_assert(NN_OFFSETOF(ShaderProgram, pStorageLocations) == 0x60);
static_assert(NN_OFFSETOF(ShaderProgram, codeAddress) == 0x160);
static_assert(sizeof(ShaderProgram) == 0x170);

inline const ShaderProgram* ShaderProgramVariations::GetVariation(u32 index) const {
    if (index == 0) return pDefault;
    const u32 program = index - 1u;
    if (program >= count) return pPrograms;
    return &pPrograms[program];
}

// The agl shader manager's system programs
enum class SystemShaderProgram : s32 {
    DevUtil = 0,
    DevLktUi = 1,
    DevAnalysis = 2,
    DevColorization = 3,
    DevScopeClear = 4,
    DevScopeAnalyze = 5,
    DevScopeDraw = 6,
    DepthVisualize = 7,
    DevColorBars = 8,
    Texture = 9,
    Reduce2 = 10,
    Reduce4 = 11,
    Reduce8 = 12,
    Reduce16 = 13,
    ColorCorrection = 14,
    ColorCorrectionMap = 15,
    ImageFilterGaussian = 16,
    ImageFilterCubic = 17,
    ImageFilterBlur = 18,
    ImageFilterDropshadow = 19,
    TextureMultColor = 20,
    Red = 21,
    Green = 22,
    Blue = 23,
    Alpha = 24,
    DepthRaw = 25,
    DepthLinear = 26,
    DepthLinearArray = 27,
    Depth2d = 28,
    Depth2dArrayQuad = 29,
    Depth2dMin = 30,
    Depth2dArrayMin = 31,
    Depth2dMax = 32,
    Depth2dArrayMax = 33,
    Color2dArrayQuad = 34,
    Color2dMin = 35,
    Color2dArrayMin = 36,
    Color2dMax = 37,
    Color2dArrayMax = 38,
    Uint = 39,
    UintArray = 40,
    DepthMask = 41,
    Luminance = 42,
    Luminance3d = 43,
    Texture2dArray = 44,
    Texture3d = 45,
    TextureCubeMap = 46,
    TextureCubeMapArray = 47,
    TextureClrmtx2d = 48,
    TextureClrmtx2dArray = 49,
    TextureTexcoord = 50,
    TextureTexcoordMultColor = 51,
    TextureMultiSample1x = 52,
    TextureMultiSample2x = 53,
    TextureMultiSample4x = 54,
    TextureMultiSample8x = 55,
    AlphaModify = 56,
    TextureColorDrift = 57,
    ColorQuad = 58,
    ClearQuad = 59,
    TopBottomColor = 60,
    TextureInverseToneMapping = 61,
    TextureColorSpace = 62,
    TextureGamma = 63,
    TextureSrgbGamma = 64,
    TexturePerceptualQuantizer = 65,
    Clear = 66,
    DrawImm = 67,
    DrawFan = 68,
    DrawCapsule = 69,
    FrameBufferFlipY = 70,
    FrameBufferNoFlip = 71,
    BloomMask = 72,
    BloomGaussian = 73,
    BloomCompose = 74,
    BloomReduce = 75,
    HdrCompose = 76,
    DofNearMask = 77,
    DofMipmap = 78,
    DofMipmapDetect = 79,
    DofDepthMask = 80,
    DofFinal = 81,
    DofIndirect = 82,
    DofVignetting = 83,
    DofExpandReduce = 84,
    DofCocCreateCocMap = 85,
    DofCocTileCocMap = 86,
    DofCocDilateTileCocMap = 87,
    DofCocGather = 88,
    DofCocComposite = 89,
    Fxaa = 90,
    FxaaLuma = 91,
    FxaaReprojection = 92,
    FxaaDebug = 93,
    FilterAaReprojection = 94,
    ReduceAa = 95,
    SmaaLineDetection = 96,
    SmaaWeightCalculation = 97,
    SmaaCompose = 98,
    SmaaResolve = 99,
    SmaacLineDetection = 100,
    SmaacWeightCalculation = 101,
    SmaacUtility = 102,
    Lightmap = 103,
    LightmapClear = 104,
    LocalLightmap = 105,
    LightPrePassPointLight = 106,
    LightPrePassSpotLight = 107,
    LightPrePassProjLight = 108,
    LightPrePassDev = 109,
    MultiFilterReduce = 110,
    MultiFilterExpand = 111,
    StaticDepthShadow = 112,
    CubemapGaussian = 113,
    CubemapHeadExtract = 114,
    CubemapHeadConvoluteFirst = 115,
    CubemapHeadConvoluteOther = 116,
    CubemapHdrEncode = 117,
    CubemapDrawIlluminant = 118,
    Nv12decode = 119,
    VideoRecorderRgbToYuv = 120,
    ScreenPick = 121,
    DebugCubemap = 122,
    DepthShadowDebug = 123,
    Esm = 124,
    Vsm = 125,
    RaymarchDepthShadow = 126,
    SsaoAoBuffer = 127,
    SsaoBlur = 128,
    SsaoReduce = 129,
    SsaoMask = 130,
    AlchemyAoBuffer = 131,
    ScalableAoBuffer = 132,
    SsaoBilateral = 133,
    OcclusionQuery = 134,
    OcclusionRendererClearBuf = 135,
    OcclusionRenderer = 136,
    OccludedEffectLensflare = 137,
    TextureCompress = 138,
    TextureCompressHq = 139,
    TexturePick = 140,
    ShadowMask = 141,
    RadialBlur = 142,
    RadialBlurCompose = 143,
    Ssii = 144,
    SsiiRef = 145,
    SsiiReduce = 146,
    SsiiReduceG = 147,
    SsiiPreRender = 148,
    SsiiExpand = 149,
    SsiiAntiHowling = 150,
    NormalMap = 151,
    AutoExposure = 152,
    SssssBlur = 153,
    SssssExpandSss = 154,
    SssssReduce = 155,
    SssssMerge = 156,
    SssssMergeWeight = 157,
    GlareFilterSeed = 158,
    GlareFilterBlur = 159,
    GlareFilterDepth = 160,
    GlareFilterClear = 161,
    FlareFilterFlare = 162,
    FlareFilterCopy = 163,
    PlanarReflection = 164,
    ShadowPrePass = 165,
    ScreenSpaceSelfShadow = 166,
    ScreenSpaceSelfShadowCreateHiz = 167,
    DecalSimple = 168,
    DecalTrail = 169,
    DecalTextureDrawer = 170,
    NormalDrawerPost = 171,
    DebugPrimitive = 172,
    DebugShapeInstanced = 173,
    DebugPointInstanced = 174,
    DebugLineInstanced = 175,
    DebugTriangleInstanced = 176,
    DebugColoredMesh = 177,
    CubemapIrradiance = 178,
    CubemapSh = 179,
    CubemapShPoint = 180,
    CubemapShOcclusion = 181,
    CubemapFilterGgx = 182,
    CubemapMipmap = 183,
    DebugShVolumeVtx = 184,
    DebugShVolumeFrag = 185,
    DebugShVolumeHemiLight = 186,
    ShVolumeLighting = 187,
    ShVolumeCubemapLighting = 188,
    ShVolumeClearAllSlices = 189,
    ShVolumeClearSingleSlice = 190,
    ShVolumePoint = 191,
    ShVolumePointMrt = 192,
    ShVolumeRectMrt = 193,
    ShVolumeCopyMrt = 194,
    ShVolumeCopyMrtSingleSlice = 195,
    ShVolumeDiffUpdateMrt = 196,
    ShVolumeCopyCubemapMrt = 197,
    ShVolumeCubemapFaceFilter = 198,
    Vdm = 199,
    Cloud = 200,
    VolumeMaskReducedepth = 201,
    VolumeMaskLayer = 202,
    VolumeMaskRaymarch = 203,
    VolumeMaskDrawtex = 204,
    VolumeMaskDebug = 205,
    SkyTransmittance = 206,
    SkyIrradiance = 207,
    SkyInscatter = 208,
    SkyDeltaInscatter = 209,
    SkyCopyIrradiance = 210,
    SkyCopyInscatter = 211,
    SkyBakeInscatter = 212,
    SkyBakeIrradiance = 213,
    SkyBakeRangeTransmittance = 214,
    SkyPostfxSky = 215,
    SkyPostfxGround = 216,
    SkyCalcSh = 217,
    StarRender = 218,
    StarFieldRender = 219,
    NoiseGradient = 220,
    NoiseWorley = 221,
    NoiseCaustics = 222,
    NoiseCellular = 223,
    NoiseCloud = 224,
    NoiseValue = 225,
    NoiseVoronoise = 226,
    NoisePartialDifferentialAnalytical = 227,
    NoisePartialDifferentialFetchSrc = 228,
    OceanFft = 229,
    OceanNormal = 230,
    OceanCaustics = 231,
    OceanSurface = 232,
    OceanSpectrum = 233,
    OceanFftCs = 234,
    RainRippleSead = 235,
    RainRippleNormal = 236,
    DrawObj = 237,
    DepthBufferExToLinearFull = 238,
    DepthBufferExToLinearHalfQuat = 239,
    DepthBufferExReducedBuffer = 240,
    DepthBufferExComputeOcclusion = 241,
    DepthBufferExDrawOcclusion = 242,
    DepthBufferExAnalyzeDepth = 243,
    HierarchicalZCompute = 244,
    InvalidPixelDetector = 245,
    InvalidPixelVisualizer = 246,
    CvdSimulator = 247,
    Mipmap = 248,
    ViewFrustumCluster = 249,
    HdrColorMappingComputeColorLut = 250,
    HdrColorMappingApplyColorLut = 251,
    HdrColorMappingCompose = 252,
    LocalExposureCommon = 253,
    LocalExposureCreate = 254,
    LocalExposureProcess = 255,
    AutoExposureCommon = 256,
    AutoExposureHistogram = 257,
    AutoExposureAggregation = 258,
    MotionBlur = 259,
    VolumetricCloudNoise = 260,
    VolumetricCloudWeather = 261,
    VolumetricCloudRender = 262,
    VolumetricCloudUpscale = 263,
    VolumetricCloudCompose = 264,
    VolumetricCloudCubemap = 265,
    Count = 266,
};

/// The agl shader manager's table of system programs
struct SystemPrograms {
    u8 reserved00[0x10] = {};
    const ShaderProgram* const* ppPrograms = nullptr;   // +0x10
};
static_assert(NN_OFFSETOF(SystemPrograms, ppPrograms) == 0x10);
__attribute__((weak)) extern const SystemPrograms* const s_pSystemPrograms;

// Binds a registered texture and sampler at a program location; nothing with an id of -1 (agl_TextureBind.cpp)
void BindTexture(JobHolder& holder, s32 location, const s32* pTextureId, const s16* pSamplerId);

// A vertex array's buffer (agl::VertexBuffer), as a draw binds it
struct VertexBuffer {
    /// A vertex element: its format, its offset in a vertex, whether it is used
    struct Element {
        u32 format = 1;
        u32 offset = 0;
        u8 enabled = 0;
        u8 instanced = 0;
        u8 reserved0a[2] = {};
    };
    static constexpr s32 ElementCount = 16;

    const void* pVirtuals = nullptr;          // +0x00
    NvnBufferObject buffer{};           // +0x08: over the memory, while it has memory
    Element elements[ElementCount] = {};      // +0x38
    GPUMemAddress memory;                     // +0xf8: where the vertices lie (no pool: none)
    u32 stride = 0;                           // +0x118: a vertex's bytes
    u32 vertexCount = 0;                      // +0x11c
    s32 size = 0;                             // +0x120: the buffer's bytes

    /// Made in its memory: its table, no element used, no memory (the padding and the NVN buffer left as they were)
    void Construct();
    /// The destructor's body: its table; with memory, the buffer finalized, the elements unused and the memory's
    /// place cleared (agl_VertexBuffer.cpp)
    GUEST_REPLACE(agl_vertex_buffer_destruct) void Destruct();
    /// The buffer over the memory (agl_vertex_buffer_setup): a buffer it had released first; the place, the stride, the
    /// whole vertices in the bytes (none for a stride of 0: one vertex of all the bytes), the NVN buffer made over them
    /// and, in a CPU-cached pool, their cache lines flushed
    GUEST_REPLACE(agl_vertex_buffer_setup) void SetUp(const GPUMemAddress& address, u64 newStride, u64 byteCount);
    /// The cache lines of its bytes [offset, offset + byteCount) flushed when its pool is CPU-cached
    /// (agl_vertex_buffer_flush_range)
    GUEST_REPLACE(agl_vertex_buffer_flush_range) void FlushRange(u64 offset, u64 byteCount) const;
    /// An element of the format at the offset in a vertex, used, and per instance or per vertex
    /// (agl_vertex_buffer_set_element; an index of 16 or more sets the first)
    GUEST_REPLACE(agl_vertex_buffer_set_element) void SetElement(u32 index, u32 format, u32 offset, bool perInstance) {
        Element& element = index < ElementCount ? elements[index] : elements[0];
        element.format = format;
        element.offset = offset;
        element.enabled = 1;
        element.instanced = perInstance;
    }
    /// An element by its index; an index of 16 or more (or below 0) reads the first
    const Element& GetElement(s8 index) const {
        return static_cast<u64>(static_cast<s64>(index)) < ElementCount ? elements[index] : elements[0];
    }

private:
    /// The NVN buffer finalized, the elements unused and the memory's place cleared
    void ReleaseBuffer();
};
static_assert(sizeof(VertexBuffer::Element) == 0x0c);
static_assert(NN_OFFSETOF(VertexBuffer, elements) == 0x38);
static_assert(NN_OFFSETOF(VertexBuffer, memory) == 0xf8);
static_assert(NN_OFFSETOF(VertexBuffer, size) == 0x120);

/// What a vertex array's flags hold
enum class VertexArrayFlag : u8 {
    None = 0,
    StatesMade = 1u << 0,
    OwnsBuffers = 1u << 1,   // ppBuffers is its own, freed with it
};
NN_UTIL_ENUM_FLAGS(VertexArrayFlag)

// A vertex array (0x1e0 bytes): its attributes' sources, the buffer count, the buffers, the attribute and stream states
struct VertexArray {
    static constexpr s32 AttributeCount = 0x10;
    using Flag = VertexArrayFlag;

    /// An attribute's source: an element of a buffer, and the stream it is read from
    struct Attribute {
        const VertexBuffer* pBuffer = nullptr;   // +0x00: none: the attribute is not read
        s8 element = 0;                          // +0x08: the buffer's element (VertexBuffer::GetElement)
        s8 stream = 0;                           // +0x09
        u8 reserved0a[6] = {};
    };

    const void* pVirtuals = nullptr;          // +0x000
    Attribute attributes[AttributeCount] = {};   // +0x008
    s32 bufferCount = 0;                      // +0x108
    u8 reserved10c[4] = {};
    const VertexBuffer* const* ppBuffers = nullptr;   // +0x110: null: the binding keeps its buffer
    Flag flags = Flag::None;                  // +0x118
    u8 reserved119[3] = {};
    nn::gfx::VertexAttribState attributeStates[AttributeCount] = {};   // +0x11c
    u8 reserved15c[4] = {};
    nn::gfx::VertexStreamState streamStates[AttributeCount] = {};      // +0x160

    /// Made in its memory: its table, no attribute read, no buffers (the states left as they were)
    void Construct();
    /// The attribute and stream states of the sources (agl_vertex_array_setup_states): each state's defaults, an
    /// attribute's format, offset and stream from its buffer's element, a stream's divisor 1 for an instanced element,
    /// each buffer's stride as its stream's, then Flag::StatesMade
    GUEST_REPLACE(agl_vertex_array_setup_states) void SetUpStates();
    /// The destructor's body (agl_vertex_array_destruct): its table, no attribute's buffer, the buffer list's entries
    /// cleared, Flag::StatesMade cleared, and a list of its own (Flag::OwnsBuffers) freed with the flags cleared
    GUEST_REPLACE(agl_vertex_array_destruct) void Destruct();

    /// The sources cleared for a list of buffers of its own (agl_vertex_array_init): with a count, a list of that many
    /// from the heap (null: the thread's current heap) taken as the buffers when it is got; no attribute's buffer, the
    /// list's entries cleared, Flag::StatesMade cleared and Flag::OwnsBuffers set
    GUEST_REPLACE(agl_vertex_array_init) void Initialize(s32 newBufferCount, sead::Heap* pHeap);
    /// An attribute read from a buffer's element (agl_vertex_array_set_attribute; an index of -1: nothing): the buffer
    /// it read before taken out of the list when no other attribute reads it, then with a buffer its stream the buffer's
    /// place in the list, else the list's lowest empty entry it is put in (none: the first entry is overwritten and the
    /// stream is -1)
    GUEST_REPLACE(agl_vertex_array_set_attribute) void SetAttribute(s32 index, const VertexBuffer* pBuffer, s8 element);

    // The engine's (not ported)
    void Validate();                          // f_809f1180
    void Bind(JobHolder& holder) const;       // agl_vertex_array_buffers_bind (the attribute and stream states, buffers)
    void BindAttributes(JobHolder& holder) const;   // (inlined there) the attribute and stream states
    void BindBuffers(JobHolder& holder) const;      // f_809f0a20: the vertex buffers
};
static_assert(sizeof(VertexArray::Attribute) == 0x10);
static_assert(NN_OFFSETOF(VertexArray, attributes) == 0x008);
static_assert(NN_OFFSETOF(VertexArray, flags) == 0x118);
static_assert(NN_OFFSETOF(VertexArray, bufferCount) == 0x108);
static_assert(NN_OFFSETOF(VertexArray, ppBuffers) == 0x110);
static_assert(NN_OFFSETOF(VertexArray, attributeStates) == 0x11c);
static_assert(NN_OFFSETOF(VertexArray, streamStates) == 0x160);
static_assert(sizeof(VertexArray) == 0x1e0);

struct IndexMesh {
    u8 reserved00[0xc] = {};
    u32 indexCount = 0;                       // +0x0c

    // The engine's (agl_index_mesh_draw)
    void Draw(JobHolder& holder, u32 indexCount, u32 instanceCount) const;
};
static_assert(NN_OFFSETOF(IndexMesh, indexCount) == 0x0c);

// An index buffer and its draw (agl::IndexStream, 0x68 bytes): the primitive shapes' meshes
struct IndexStream {
    static constexpr u64 AllocationSize = 0x68;

    const void* pVirtuals = nullptr;          // +0x00
    nn::gfx::IndexType indexType{};           // +0x08
    nn::gfx::DrawPrimitive primitive{};       // +0x0c
    GPUMemAddress memory;                     // +0x10: where the indices lie (no pool: none)
    u32 indexCount = 0;                       // +0x30 (0: nothing to draw)
    u32 indexSize = 0;                        // +0x34: an index's bytes, of its type
    NvnBufferObject buffer{};           // +0x38: the index buffer, while it has memory

    /// Made in its memory: its table, 16-bit indices of triangles, no memory (the NVN buffer left as it was)
    void Construct();
    /// The buffer over the memory (agl_index_buffer_setup): a buffer it had released first; the place, the count, the
    /// type and its index size (types 0..2: 1, 2, 4 bytes), the NVN buffer made over the indices and, in a CPU-cached
    /// pool, their cache lines flushed
    GUEST_REPLACE(agl_index_buffer_setup) void SetUp(const GPUMemAddress& address, nn::gfx::IndexType newIndexType, u32 count);
    /// The cache lines of its indices [first, first + count) flushed when its pool is CPU-cached
    /// (agl_index_stream_flush_range)
    GUEST_REPLACE(agl_index_stream_flush_range) void FlushRange(u32 first, u32 count) const;

    /// The destructor's body: its table; with memory, the buffer finalized and the memory's place and the count
    /// cleared (agl_VertexBuffer.cpp)
    GUEST_REPLACE(agl_index_stream_destruct) void Destruct();
    /// The deleting destructor: its table; with memory, the buffer finalized; the object given back
    GUEST_REPLACE(agl_index_stream_delete) void DestructAndDelete();

    // The engine's (inlined there: the buffer's address and DrawElements / DrawElementsInstanced)
    void Draw(JobHolder& holder) const;
    void DrawInstanced(JobHolder& holder, s32 baseVertex, s32 baseInstance, u32 instanceCount) const;
    // The engine's (f_809f0900)
    void DrawInstances(JobHolder& holder, u32 firstInstance, u32 instanceCount) const;

private:
    /// The NVN buffer finalized and the memory's place, the count and the index size cleared
    void ReleaseBuffer();
};
static_assert(NN_OFFSETOF(IndexStream, memory) == 0x10);
static_assert(NN_OFFSETOF(IndexStream, indexCount) == 0x30);
static_assert(NN_OFFSETOF(IndexStream, buffer) == 0x38);
static_assert(sizeof(IndexStream) == 0x68);

// A vertex buffer, its vertex array and the GPU memory of its vertices (0x398 bytes): an element of the list of them
// that the 0x3350-byte object f_8093d320 ends keeps at +0x3058
struct VertexBufferSet {
    VertexBuffer buffer;                      // +0x000
    u8 unk128[0x170 - 0x128];                 // +0x128: (its destructor, f_8093e6c0, is empty)
    VertexArray array;                        // +0x170
    GPUMemBlockBase memory;                   // +0x350
    u32 reserved390;                          // +0x390
    u8 reserved394[4];

    /// Its end: the memory's, the array's, the buffer's
    void Destruct();
};
static_assert(NN_OFFSETOF(VertexBufferSet, array) == 0x170);
static_assert(NN_OFFSETOF(VertexBufferSet, memory) == 0x350);
static_assert(sizeof(VertexBufferSet) == 0x398);

// An index stream and the GPU memory of its indices (0xb0 bytes): an element of the list of them that the same object
// keeps at +0x3068
struct IndexStreamSet {
    IndexStream stream;                       // +0x00
    GPUMemBlockBase memory;                   // +0x68
    u32 reserveda8;                           // +0xa8
    u8 reservedac[4];

    /// Its end: the memory's, the stream's
    void Destruct();
};
static_assert(NN_OFFSETOF(IndexStreamSet, memory) == 0x68);
static_assert(sizeof(IndexStreamSet) == 0xb0);

/// A list of vertex buffer sets given back (agl_vertex_buffer_sets_free): each set ended, the last first, then the
/// list's memory freed and the list emptied; nothing without memory
GUEST_REPLACE(agl_vertex_buffer_sets_free) void FreeVertexBufferSets(sead::Buffer<VertexBufferSet>* pSets);
/// A list of index stream sets given back the same way (agl_index_stream_sets_free)
GUEST_REPLACE(agl_index_stream_sets_free) void FreeIndexStreamSets(sead::Buffer<IndexStreamSet>* pSets);

/// A primitive shape without levels of detail: 8-bit indices
struct PrimitiveFlatMeshes {
    GPUMemBlockBase vertexMemory;             // +0x000
    GPUMemBlockBase triangleMemory;           // +0x040
    GPUMemBlockBase lineMemory;               // +0x080
    VertexBuffer vertices;                    // +0x0c0
    IndexStream triangles;                    // +0x1e8
    IndexStream lines;                        // +0x250
};
static_assert(NN_OFFSETOF(PrimitiveFlatMeshes, vertices) == 0xc0);
static_assert(NN_OFFSETOF(PrimitiveFlatMeshes, triangles) == 0x1e8);
static_assert(sizeof(PrimitiveFlatMeshes) == 0x2b8);

/// A primitive shape at the levels of detail 0..2, each with its triangles, its lines and its vertices as points
struct PrimitiveRoundMeshes {
    struct LevelMemory {
        GPUMemBlockBase triangles;            // +0x00
        GPUMemBlockBase lines;                // +0x40
        GPUMemBlockBase points;               // +0x80
    };
    struct Level {
        IndexStream triangles;                // +0x00
        IndexStream lines;                    // +0x68
        IndexStream points;                   // +0xd0
    };

    GPUMemBlockBase vertexMemory;             // +0x000
    LevelMemory levelMemory[PrimitiveLevelCount];   // +0x040
    VertexBuffer vertices;                    // +0x280
    Level levels[PrimitiveLevelCount];        // +0x3a8
};
static_assert(NN_OFFSETOF(PrimitiveRoundMeshes, vertices) == 0x280);
static_assert(NN_OFFSETOF(PrimitiveRoundMeshes, levels) == 0x3a8);
static_assert(sizeof(PrimitiveRoundMeshes) == 0x750);

/// A primitive shape at the levels of detail 0..2, its triangles before its lines
struct PrimitiveSolidMeshes {
    GPUMemBlockBase vertexMemory;             // +0x000
    GPUMemBlockBase triangleMemory[PrimitiveLevelCount];   // +0x040
    GPUMemBlockBase lineMemory[PrimitiveLevelCount];       // +0x100
    VertexBuffer vertices;                    // +0x1c0
    IndexStream triangles[PrimitiveLevelCount];   // +0x2e8
    IndexStream lines[PrimitiveLevelCount];       // +0x420
};
static_assert(NN_OFFSETOF(PrimitiveSolidMeshes, vertices) == 0x1c0);
static_assert(NN_OFFSETOF(PrimitiveSolidMeshes, triangles) == 0x2e8);
static_assert(sizeof(PrimitiveSolidMeshes) == 0x558);

/// The primitive shapes' meshes and their memory (agl::PrimitiveShape describes the shapes), an engine singleton
/// (detail::InitializePrimitiveMeshes fills it)
struct PrimitiveShapeMeshes {
    const void* pVirtuals = nullptr;          // +0x0000: the image's
    PrimitiveFlatMeshes quad;                 // +0x0008
    PrimitiveFlatMeshes screenQuad;           // +0x02c0
    PrimitiveFlatMeshes box;                  // +0x0578
    PrimitiveFlatMeshes pyramid;              // +0x0830
    PrimitiveRoundMeshes disc;                // +0x0ae8
    PrimitiveRoundMeshes sphere;              // +0x1238
    PrimitiveRoundMeshes hemisphere;          // +0x1988
    PrimitiveSolidMeshes cylinder;            // +0x20d8
    PrimitiveSolidMeshes capsule;             // +0x2630
    PrimitiveSolidMeshes cone;                // +0x2b88
    PrimitiveSolidMeshes torus;               // +0x30e0
    IcosahedronFace icosahedronFaces[IcosahedronFaceCount];   // +0x3638: what the icosphere is made from
    PrimitiveRoundMeshes icosphere;           // +0x3908
    u8 disposer[0x20] = {};                    // (its disposer)
};
static_assert(NN_OFFSETOF(PrimitiveShapeMeshes, quad) == 0x0008);
static_assert(NN_OFFSETOF(PrimitiveShapeMeshes, disc) == 0x0ae8);
static_assert(NN_OFFSETOF(PrimitiveShapeMeshes, cylinder) == 0x20d8);
static_assert(NN_OFFSETOF(PrimitiveShapeMeshes, icosahedronFaces) == 0x3638);
static_assert(NN_OFFSETOF(PrimitiveShapeMeshes, icosphere) == 0x3908);
static_assert(sizeof(PrimitiveShapeMeshes) == 0x4078);

struct PrimitiveShapeVertexArrays {
    const void* pVirtuals = nullptr;          // +0x000: the image's
    VertexArray box;                          // +0x008
    VertexArray boxMeshVertices;              // +0x1e8: the vertices of the box's triangles and lines
    VertexArray cone;                         // +0x3c8
    VertexArray cylinder;                     // +0x5a8
    VertexArray capsule;                      // +0x788: system program DrawCapsule's (agl_capsule_draw)
    VertexArray sphereLevelPositions;         // +0x968: the sphere levels' positions only
    VertexArray sphereLevels;                 // +0xb48: their positions and normals
    VertexArray quadPositions;                // +0xd28: the unit quad's positions only
    VertexArray quadWithNormals;              // +0xf08: the unit quad's positions and normals
    VertexArray screenQuadPositions;          // +0x10e8: the screen quad's positions only
    VertexArray screenQuad;                   // +0x12c8
    VertexArray disc;                         // +0x14a8: the disc's positions and texture coordinates
    VertexArray pyramidPositions;             // +0x1688: the square pyramid's positions only
    VertexArray pyramid;                      // +0x1868: its positions and normals
    VertexArray hemisphere;                   // +0x1a48
    VertexArray icosphere;                    // +0x1c28: its positions and normals
    /// "agl::VertexAttributeHolder": every attribute read from one zeroed vertex of an Rgba32f element
    VertexArray attributeHolder;              // +0x1e08
    VertexBuffer attributeHolderBuffer;       // +0x1fe8
    GPUMemBlockBase attributeHolderMemory;    // +0x2110
};
static_assert(NN_OFFSETOF(PrimitiveShapeVertexArrays, box) == 0x008);
static_assert(NN_OFFSETOF(PrimitiveShapeVertexArrays, boxMeshVertices) == 0x1e8);
static_assert(NN_OFFSETOF(PrimitiveShapeVertexArrays, cone) == 0x3c8);
static_assert(NN_OFFSETOF(PrimitiveShapeVertexArrays, cylinder) == 0x5a8);
static_assert(NN_OFFSETOF(PrimitiveShapeVertexArrays, sphereLevelPositions) == 0x968);
static_assert(NN_OFFSETOF(PrimitiveShapeVertexArrays, quadPositions) == 0xd28);
static_assert(NN_OFFSETOF(PrimitiveShapeVertexArrays, screenQuad) == 0x12c8);
static_assert(NN_OFFSETOF(PrimitiveShapeVertexArrays, disc) == 0x14a8);
static_assert(NN_OFFSETOF(PrimitiveShapeVertexArrays, icosphere) == 0x1c28);
static_assert(NN_OFFSETOF(PrimitiveShapeVertexArrays, attributeHolder) == 0x1e08);
static_assert(NN_OFFSETOF(PrimitiveShapeVertexArrays, attributeHolderBuffer) == 0x1fe8);
static_assert(NN_OFFSETOF(PrimitiveShapeVertexArrays, attributeHolderMemory) == 0x2110);
static_assert(sizeof(PrimitiveShapeVertexArrays) == 0x2150);

/// The engine's primitive shapes (agl_primitive_vertex_arrays_create makes them)
__attribute__((weak)) extern PrimitiveShapeMeshes* s_pPrimitiveMeshes;
__attribute__((weak)) extern PrimitiveShapeVertexArrays* s_pPrimitiveVertexArrays;

}  // namespace agl
