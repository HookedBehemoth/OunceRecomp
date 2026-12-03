#pragma once

#include "agl/agl_DrawHolder.h"
#include "agl/agl_GpuEvent.h"
#include "gsys/gsys_DeferredLighting.h"
#include "gsys/gsys_GpuCull.h"
#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_SceneDispatch.h"
#include "gsys/gsys_Stars.h"
#include "gsys/gsys_ViewSteps.h"

namespace agl {
struct OcclusionQueryContext;
}

namespace gsys {

/// What the pipeline gives its listener as a view is drawn
struct ColorCopyEvent {
    enum Phase : s32 { Phase_Draw = 0, Phase_Middle = 1, Phase_End = 2 };
    enum Kind : s32 { Kind_View = 0, Kind_Second = 1 };

    agl::DrawHolder* pHolder = nullptr;   // +0x00
    RenderPipeline* pPipeline = nullptr;  // +0x08
    RmViewRecord* pView = nullptr;        // +0x10
    s32 phase = 0;                        // +0x18
    s32 kind = 0;                         // +0x1c
};
static_assert(NN_OFFSETOF(ColorCopyEvent, pView) == 0x10);
static_assert(NN_OFFSETOF(ColorCopyEvent, kind) == 0x1c);

struct CameraAlphaRenderer;   // gsys_CameraAlpha.h
struct LightExposure;         // gsys_LightExposure.h
struct SnapshotPass;   // gsys_Snapshot.h

/// The queries of what the scene's occluders hide
agl::OcclusionQueryContext& GetOcclusionQueries();

/// The listener: the passes of the scene drawn at the pipeline's points (its first part). What most of the parts draw is
/// not known; they are named by the place in which they are called
struct ColorCopyPass {
    /// The textures of one of the parts, by the view; given back at the end
    struct TexturePart {
        struct View {
            u8 input[0xf8] = {};             // +0x000: a texture sampler
            u8 inputB[0xf8] = {};            // +0x0f8: a texture sampler
            void* pMask = nullptr;           // +0x1f0: a dynamic texture
            void* pTextureA = nullptr;       // +0x1f8: dynamic textures
            void* pTextureB = nullptr;       // +0x200
            u8 output[0x318 - 0x208] = {};   // +0x208: a texture sampler
        };
        static_assert(NN_OFFSETOF(View, pMask) == 0x1f0);
        static_assert(NN_OFFSETOF(View, pTextureA) == 0x1f8);
        static_assert(sizeof(View) == 0x318);

        u8 reserved00[8] = {};
        u32 viewCount = 0;                   // +0x08
        u8 reserved0c[4] = {};
        View* pViews = nullptr;              // +0x10
        const agl::ShaderProgram* pMaskProgram = nullptr;   // +0x18
        u8 reserved20[0x10] = {};
        u8 flags = 0;                        // +0x30: bit 0: on
        u8 reserved31[0x68 - 0x31] = {};
        u32 width = 0;                       // +0x68: of the depth textures
        u32 height = 0;
        u32 itemMask = 0;                    // +0x70: of the models drawn into the depth textures
        u32 probeItemMask = 0;               // +0x74: of those drawn into the probes
        u32 keyCount = 0;                    // +0x78
        u8 reserved7c[4] = {};
        const RenderPassKey* pKeys = nullptr;   // +0x80: Key_*

        /// The inside and the outside of the scene's shadow boxes as depths, and a mask from both (pass_depth_probes)
        void DrawDepthProbes(agl::DrawHolder& holder, u32 viewSlot, RmViewRecord& view);
    };
    static_assert(NN_OFFSETOF(TexturePart, pMaskProgram) == 0x18);
    static_assert(NN_OFFSETOF(TexturePart, width) == 0x68);
    static_assert(NN_OFFSETOF(TexturePart, keyCount) == 0x78);
    static_assert(NN_OFFSETOF(TexturePart, pKeys) == 0x80);
    static_assert(NN_OFFSETOF(TexturePart, flags) == 0x30);
    struct TexturePairs {
        struct Pair {
            void* pTextures[2] = {};         // dynamic textures
        };
        s32 count = 0;
        u8 reserved04[4] = {};
        Pair* pPairs = nullptr;              // +0x08: by the view; null: none
    };
    struct MiddleTexturePart {
        struct View {
            u8 reserved000[0x110] = {};
            void* pTexture = nullptr;        // +0x110: a dynamic texture
            u8 reserved118[0x388 - 0x118] = {};
        };
        static_assert(NN_OFFSETOF(View, pTexture) == 0x110);
        static_assert(sizeof(View) == 0x388);

        u8 reserved000[0x1c0] = {};
        u32 viewCount = 0;                   // +0x1c0
        u8 reserved1c4[4] = {};
        View* pViews = nullptr;              // +0x1c8
        u8 reserved1d0[0x18] = {};
        u8 isOn = 0;                         // +0x1e8: 1
    };
    struct CameraAlpha {
        u8 reserved00[0x28] = {};
        u8 flags = 0;                        // +0x28: bit 0: on
    };
    struct BakeLights {
        u8 reserved00[0x11] = {};
        u8 flags = 0;                        // +0x11: bit 0: on
    };
    struct StatePart {
        u8 reserved00[0x21] = {};
        u8 flags = 0;                        // +0x21: bit 0: on
    };
    struct Values {
        u8 reserved00[0x11] = {};
        u8 flags = 0;                        // +0x11: bit 0
        u8 reserved12[2] = {};
        f32 range[2] = {};                   // +0x14
        f32 scale = 0.0f;                    // +0x1c
    };
    /// What a later pass takes of all this
    struct Result {
        static constexpr u8 Flag_Textures = 1u << 0;
        static constexpr u8 Flag6d_Switch = 1u << 1;

        u8 reserved00[0x38] = {};
        u8 isOn = 0;                         // +0x38
        u8 reserved39[3] = {};
        f32 range[2] = {};                   // +0x3c
        f32 scale = 0.0f;                    // +0x44
        u8 settingsOn = 0;                   // +0x48
        u8 reserved49[3] = {};
        f32 settings[8] = {};                // +0x4c
        u8 flags = 0;                        // +0x6c
        u8 flags6d = 0;                      // +0x6d
    };
    struct EndObject {
        u8 reserved00[8] = {};
        void* pDraw = nullptr;               // +0x08
    };
    struct OptionalPart {
        /// A part of the picture in -1..1, and where it is moved to
        struct Rectangle {
            f32 min[2] = {};
            f32 max[2] = {};
            f32 movedMin[2] = {};            // +0x10
            f32 movedMax[2] = {};            // +0x18
            u32 unk20 = 0;
            u8 unk24 = 0;
            u8 move = 0;                     // +0x25: 0: none, 1: both corners, else the max
            u8 reserved26[2] = {};
        };
        static_assert(sizeof(Rectangle) == 0x28);
        struct View {
            static constexpr u32 MaxRectangles = 128;

            void* pTexture = nullptr;        // a dynamic texture
            agl::RenderBuffer buffer;        // +0x0008
            u8 reserved0070[0x270 - 0x70] = {};
            Rectangle rectangles[MaxRectangles];   // +0x0270
            u32 rectangleCount = 0;          // +0x1670: of the next draw
            u32 drawnCount = 0;              // +0x1674
            agl::UniformBlock block;         // +0x1678
        };
        static_assert(NN_OFFSETOF(View, rectangles) == 0x270);
        static_assert(NN_OFFSETOF(View, block) == 0x1678);
        static_assert(sizeof(View) == 0x1700);
        struct Rates {
            u8 rates[0x40] = {};
        };

        u8 reserved00[8] = {};
        u8 bindsTexture = 0;                 // +0x08: 1: once more
        u8 reserved09[7] = {};
        u32 viewCount = 0;                   // +0x10
        u8 reserved14[4] = {};
        View* pViews = nullptr;              // +0x18
        u8 hasShadingRates = 0;              // +0x20: 1
        u8 reserved21 = 0;
        u8 isOn = 0;                         // +0x22: 1; bit 0 set: its textures are kept
        u8 reserved23[2] = {};
        u8 programOptions[3] = {};           // +0x25: the numbers of the program's options 1..3
        u8 reserved28[8] = {};
        f32 values[2] = {};                  // +0x30: for the program (meaning U)
        s32 rateCount = 0;                   // +0x38
        u8 reserved3c[4] = {};
        const Rates* pRates = nullptr;       // +0x40: for each viewport
        const agl::ShaderProgram* pRectangleProgram = nullptr;   // +0x48
        const agl::ShaderProgram* pProgram = nullptr;            // +0x50
        u8 reserved58[0xe0 - 0x58] = {};
        agl::TextureSamplerData sampler;     // +0xe0
        const u32* pTextureId = nullptr;     // +0x1d8
    };
    static_assert(NN_OFFSETOF(OptionalPart, viewCount) == 0x10);
    static_assert(NN_OFFSETOF(OptionalPart, hasShadingRates) == 0x20);
    static_assert(NN_OFFSETOF(OptionalPart, isOn) == 0x22);
    static_assert(NN_OFFSETOF(OptionalPart, rateCount) == 0x38);
    static_assert(NN_OFFSETOF(OptionalPart, pRates) == 0x40);
    static_assert(NN_OFFSETOF(OptionalPart, values) == 0x30);
    static_assert(NN_OFFSETOF(OptionalPart, pProgram) == 0x50);
    static_assert(NN_OFFSETOF(OptionalPart, pTextureId) == 0x1d8);
    /// The textures of the fog through the air, as the views read them
    struct VolumeFog {
        u8 reserved000[0x18] = {};
        u8 isOn = 0;                         // +0x018: 1
        u8 reserved019[0x7b0 - 0x19] = {};
        u8 textureA[0xf8] = {};              // +0x7b0: texture samplers
        u8 textureB[0xf8] = {};              // +0x8a8
        u8 textureC[0x1f0] = {};             // +0x9a0
        u8 textureD[0xf8] = {};              // +0xb90
    };
    static_assert(NN_OFFSETOF(VolumeFog, textureA) == 0x7b0);
    static_assert(NN_OFFSETOF(VolumeFog, textureB) == 0x8a8);
    static_assert(NN_OFFSETOF(VolumeFog, textureC) == 0x9a0);
    static_assert(NN_OFFSETOF(VolumeFog, textureD) == 0xb90);
    struct ViewTextures {
        struct View {
            u8 reserved00[0x88] = {};
            u8 sampler[0xf8] = {};           // +0x088: a texture sampler
            void* pTexture = nullptr;        // +0x180: a dynamic texture
        };
        static_assert(sizeof(View) == 0x188);

        u8 reserved00[0x18] = {};
        u32 viewCount = 0;                   // +0x18
        u8 reserved1c[4] = {};
        View* pViews = nullptr;              // +0x20
    };
    struct SampledViews {
        struct Entry {
            static constexpr u8 Flag_HasLast = 1u << 0;   // the last frame's texture can be read

            agl::TextureSamplerData source;  // +0x000 (meaning U; the new texture has its format)
            u8 reservedf8[8] = {};
            agl::TextureSamplerData texture; // +0x100: the last frame's
            void* pMoved = nullptr;          // +0x1f8: the new one, a dynamic texture
            agl::TextureSamplerData moved;   // +0x200: shows it
            u8 reserved2f8[8] = {};
            u8 flags = 0;                    // +0x300: Flag_*
            u8 reserved301[7] = {};
        };
        static_assert(NN_OFFSETOF(Entry, pMoved) == 0x1f8);
        static_assert(NN_OFFSETOF(Entry, flags) == 0x300);
        static_assert(sizeof(Entry) == 0x308);
        struct View {
            u32 width = 0;
            u32 height = 0;
            u32 entryCount = 0;              // +0x08
            u8 reserved0c[4] = {};
            Entry* pEntry = nullptr;         // +0x10
            u8 reserved18[8] = {};
        };
        static_assert(sizeof(View) == 0x20);

        u8 reserved00[8] = {};
        u32 viewCount = 0;                   // +0x08
        u8 reserved0c[4] = {};
        View* pViews = nullptr;              // +0x10
        u8 flags18 = 0;                      // +0x18: Flag18_*
        u8 flags19 = 0;                      // +0x19: Flag19_*
        static constexpr u8 Flag18_On = 1u << 7;
        static constexpr u8 Flag19_Plain = 1u << 0;   // one of agl's own textures in place of the given

        /// The texture drawn over the view's first (sampled_view_draw)
        void DrawFirst(agl::DrawHolder& holder, u32 viewSlot, agl::TextureSamplerData& texture);
    };
    static_assert(NN_OFFSETOF(SampledViews, flags18) == 0x18);
    struct LocalShadowView {
        u8 reserved000[8] = {};
        void* pCamera = nullptr;             // +0x008
        void* pProjection = nullptr;         // +0x010
        u8 reserved018[0x8d0 - 0x18] = {};
    };
    static_assert(sizeof(LocalShadowView) == 0x8d0);
    struct DepthSources {
        struct View {
            u8 reserved0000[0x7400] = {};
            void* pSource = nullptr;         // +0x7400
        };
        static_assert(sizeof(View) == 0x7408);

        u8 reserved00[0x10] = {};
        u32 viewCount = 0;                   // +0x10
        u8 reserved14[4] = {};
        View* pViews = nullptr;              // +0x18
    };
    struct LightTextureSwitch {
        u8 reserved00[0x20] = {};
        u8 isOff = 0;                        // +0x20: 1: the sun shadow is not read as the light
    };
    struct LocalShadows {
        static constexpr u32 Flag_Blur = 1u << 14;
        static constexpr u32 Flag_OwnTexture = 1u << 15;

        u8 reserved000[0x3f0] = {};
        u8 reflection[0x8e8 - 0x3f0] = {};   // +0x3f0: texture samplers
        u8 texture[0xc0c - 0x8e8] = {};      // +0x8e8
        u32 flags = 0;                       // +0xc0c: Flag_*
    };
    static_assert(NN_OFFSETOF(LocalShadows, reflection) == 0x3f0);
    static_assert(NN_OFFSETOF(LocalShadows, texture) == 0x8e8);
    static_assert(NN_OFFSETOF(LocalShadows, flags) == 0xc0c);
    /// The object at pLayerDraw, with the lights' block
    struct LightBlocks {
        u8 reserved00000[0x1c830] = {};
        u8 block[0x88] = {};                 // +0x1c830: a uniform block
    };
    struct WetInputs {
        struct Input {
            u8 reserved000[0xc8] = {};
            u8 texture[0x118] = {};          // +0x0c8
        };
        static_assert(sizeof(Input) == 0x1e0);

        u8 reserved00[8] = {};
        u32 count = 0;                       // +0x08: the second input is read when there is one
        u8 reserved0c[4] = {};
        Input* pInputs = nullptr;            // +0x10
    };
    struct ScreenSpaceShadow {
        u8 reserved000[0x10] = {};
        void* pTexture = nullptr;            // +0x010: a dynamic texture
        u8 sampler[0x300] = {};              // +0x018: a texture sampler
        u8 flags = 0;                        // +0x318: bit 0: on
        u8 reserved319[0x13] = {};
        f32 value = 0.0f;                    // +0x32c
    };
    static_assert(NN_OFFSETOF(ScreenSpaceShadow, flags) == 0x318);
    static_assert(NN_OFFSETOF(ScreenSpaceShadow, value) == 0x32c);
    struct Ssao {
        struct View {
            void* pTexture = nullptr;        // +0x000: dynamic textures
            u8 sampler[0x180] = {};          // +0x008: a texture sampler
            void* pTextureB = nullptr;       // +0x188
            void* pTextureC = nullptr;       // +0x190
            void* pTextureD = nullptr;       // +0x198
            u8 reserved1a0[0x368 - 0x1a0] = {};
        };
        static_assert(NN_OFFSETOF(View, pTextureB) == 0x188);
        static_assert(sizeof(View) == 0x368);

        u8 reserved000[0x1c0] = {};
        u32 viewCount = 0;                   // +0x1c0
        u8 reserved1c4[4] = {};
        View* pViews = nullptr;              // +0x1c8
        u8 reserved1d0[0x18] = {};
        u8 isOn = 0;                         // +0x1e8: 1

        View& GetView(u32 view) const { return pViews[view < viewCount ? view : 0u]; }
    };
    static_assert(NN_OFFSETOF(Ssao, isOn) == 0x1e8);
    struct ClosestSurfaces {
        u8 reserved000[0x198] = {};
        u8 texture[0xf8] = {};               // +0x198: a texture sampler
        u32 flags = 0;                       // +0x290
    };
    static_assert(NN_OFFSETOF(ClosestSurfaces, flags) == 0x290);
    struct Sky : RmSkyGround {
        static constexpr u32 Flags_Drawn = Flag_Copy | Flag_Unk5;
    };
    /// Settings that take what they do not have themselves from another
    struct SettingsNode {
        struct Link {
            void* pTarget = nullptr;
            u8 reserved08[4] = {};
            u32 id = 0;                      // +0x0c
        };

        u8 reserved000[0x10] = {};
        const void* pParent = nullptr;       // +0x010
        const Link* pLink = nullptr;         // +0x018
        u32 linkId = 0;                      // +0x020
        u8 reserved024[0x184 - 0x24] = {};
        f32 value = 0.0f;                    // +0x184
        u8 reserved188[0x55] = {};
        u8 flags = 0;                        // +0x1dd: bit 0: its own
    };
    static_assert(NN_OFFSETOF(SettingsNode, value) == 0x184);
    static_assert(NN_OFFSETOF(SettingsNode, flags) == 0x1dd);
    struct Settings {
        u8 reserved000[0x150] = {};
        const SettingsNode* pNode = nullptr; // +0x150
    };
    struct Fluid {
        static constexpr u32 Flag_Pending = 1u << 3;   // drawn at the next chance
        static constexpr u32 Flag_Own = 1u << 14;      // into a compute list
        struct View {
            u8 reserved000[0xe70] = {};
            u8 texture[0x1600 - 0xe70] = {}; // +0xe70: a texture sampler
        };
        static_assert(sizeof(View) == 0x1600);

        u8 reserved00[8] = {};
        u32 flags = 0;                       // +0x08
        u8 reserved0c[0x24] = {};
        u8 isOn = 0;                         // +0x30: 1
        u8 reserved31[0x47] = {};
        u32 viewCount = 0;                   // +0x78
        u8 reserved7c[4] = {};
        View* pViews = nullptr;              // +0x80
    };
    static_assert(NN_OFFSETOF(Fluid, isOn) == 0x30);
    static_assert(NN_OFFSETOF(Fluid, viewCount) == 0x78);
    static_assert(NN_OFFSETOF(Fluid, pViews) == 0x80);
    static_assert(NN_OFFSETOF(Result, range) == 0x3c);
    static_assert(NN_OFFSETOF(Result, scale) == 0x44);
    static_assert(NN_OFFSETOF(Result, settings) == 0x4c);
    static_assert(NN_OFFSETOF(Result, flags6d) == 0x6d);
    static_assert(NN_OFFSETOF(Values, range) == 0x14);
    static_assert(NN_OFFSETOF(MiddleTexturePart, viewCount) == 0x1c0);
    static_assert(NN_OFFSETOF(MiddleTexturePart, isOn) == 0x1e8);

    u8 reserved0000[0x858] = {};
    u8 secondArgument[0x988 - 0x858] = {};             // +0x0858
    u32 localShadowViewCount = 0;                      // +0x0988
    u8 reserved098c[4] = {};
    LocalShadowView* pLocalShadowViews = nullptr;      // +0x0990
    u8 reserved0998[0x68] = {};
    void* pSkyModel = nullptr;                         // +0x0a00: null: none
    u8 reserved0a08[0xaf8 - 0xa08] = {};
    union {
        CameraAlpha* pCameraAlpha = nullptr;           // +0x0af8
        CameraAlphaRenderer* pCameraAlphaRenderer;     // (the same object)
    };
    u8 reserved0b00[8] = {};
    void* pFirst = nullptr;                            // +0x0b08: drawn first
    BakeLights* pBakeLights = nullptr;                 // +0x0b10
    u8 reserved0b18[0x10] = {};
    DepthSources* pDepthSources = nullptr;             // +0x0b28
    LightTextureSwitch* pLightSwitch = nullptr;        // +0x0b30
    u8 reserved0b38[8] = {};
    void* pRequests = nullptr;                         // +0x0b40 (meaning U)
    u8 reserved0b48[8] = {};
    union {
        SunOcclusion* pSunOcclusion = nullptr;         // +0x0b50: null: none
        SceneDispatch* pDispatch;                      // (the same object, as the scene's small compute pass reads it)
    };
    u8 reserved0b58[8] = {};
    TexturePart* pTexturePart = nullptr;               // +0x0b60
    Fluid* pFluid = nullptr;                           // +0x0b68
    void* pMapFrame = nullptr;                         // +0x0b70
    StatePart* pState = nullptr;                      // +0x0b78: a state is set before the draws
    SceneDispatchSource* pDispatchSource = nullptr;    // +0x0b80
    Values* pValues = nullptr;                         // +0x0b88
    u8 reserved0b90[8] = {};
    Result* pResult = nullptr;                         // +0x0b98
    void* pLayerDraw = nullptr;                        // +0x0ba0
    LocalShadows* pLocalShadows = nullptr;             // +0x0ba8
    u8 reserved0bb0[8] = {};
    TexturePairs* pPairs = nullptr;                    // +0x0bb8
    u8 reserved0bc0[0x10] = {};
    WetInputs* pWetInputs = nullptr;                   // +0x0bd0
    SampledViews* pSampledViews = nullptr;             // +0x0bd8
    void* pUnk0be0 = nullptr;                          // +0x0be0: an argument of the end object's draw
    u8 reserved0be8[8] = {};
    void* pCubeMaps = nullptr;                         // +0x0bf0
    u8 reserved0bf8[8] = {};
    LightExposure* pExposure = nullptr;                // +0x0c00
    ScreenSpaceShadow* pScreenSpaceShadow = nullptr;                // +0x0c08
    OptionalPart* pOptional = nullptr;                 // +0x0c10: null: none
    SnapshotPass* pLast = nullptr;                           // +0x0c18: drawn last; the snapshots
    ViewTextures* pViewTextures = nullptr;             // +0x0c20: null: none
    Ssao* pSsao = nullptr;                             // +0x0c28: null: none
    DeferredLighting* pLighting = nullptr;             // +0x0c30
    Stars* pStars = nullptr;                           // +0x0c38
    EndObject* pEnd = nullptr;                         // +0x0c40
    u8 reserved0c48[8] = {};
    VolumeFog* pVolumeFog = nullptr;                   // +0x0c50
    void* pWater = nullptr;                            // +0x0c58
    ClosestSurfaces* pMiddle = nullptr;                           // +0x0c60: the closest surfaces too
    void* pTextures = nullptr;                         // +0x0c68
    u8 reserved0c70[0x10] = {};
    GpuCull* pCull = nullptr;                          // +0x0c80
    void* pCopy = nullptr;                             // +0x0c88
    u8 reserved0c90[8] = {};
    Sky* pSky = nullptr;                               // +0x0c98
    Sky* pFrameSky = nullptr;                          // +0x0ca0: the per-frame copy
    MiddleTexturePart* pMiddleTextures = nullptr;      // +0x0ca8: null: none
    void* pSecondCopy = nullptr;                       // +0x0cb0
    u8 reserved0cb8[0x10] = {};
    void* pSecondLayerDraw = nullptr;                  // +0x0cc8
    u8 reserved0cd0[0x18] = {};
    Result* pSecondResult = nullptr;                   // +0x0ce8
    u8 reserved0cf0[0x38] = {};
    Settings* pSettings = nullptr;                     // +0x0d28
    u8 reserved0d30[0xdcc - 0xd30] = {};
    f32 wetness = 0.0f;                                // +0x0dcc: above 0: the wet mask is drawn
    u8 reserved0dd0[0x50] = {};
    u64 switches = 0;                                  // +0x0e20
    u32 listOptions = 0;                               // +0x0e28: ListOption_*
    u8 reserved0e2c[4] = {};
    u32 captureFlags = 0;                              // +0x0e30: the debug capture's
    u32 debugFlags = 0;                                // +0x0e34
    u8 reserved0e38[0x10] = {};
    void* pSkyModelDraw = nullptr;                     // +0x0e48
    u8 reserved0e50[0x15] = {};
    u8 startFrames = 0;                                // +0x0e65: counts to 5, then a switch is set
    u8 reserved0e66[0x11d8 - 0xe66] = {};
    agl::ListEvent foliageCullingEvent;                // +0x11d8
    agl::ListEvent foliagePlacementEvent;              // +0x1210
    agl::ListEvent surfaceEvent;                       // +0x1248: what the lists of a view wait on
    agl::ListEvent ssaoEvent;                          // +0x1280
    agl::ListEvent event12b8;
    agl::ListEvent depthProbesEvent;                   // +0x12f0
    agl::ListEvent event1328;
    agl::ListEvent shadowEvent;                        // +0x1360
    agl::ListEvent lightEvent;                         // +0x1398
    agl::ListEvent fluidEvent;                         // +0x13d0
    agl::ListEvent waterEvent;                         // +0x1408
    agl::ListEvent fogEvent;                           // +0x1440
    agl::ListEvent endEvent;                           // +0x1478
    agl::ListEvent vfxEvent;                           // +0x14b0
    u8 reserved14e8[0x1558 - 0x14e8] = {};
    RenderPipeline* pFogPipeline = nullptr;            // +0x1558
    u8 reserved1560[8] = {};
    f32 settingsEnd[4] = {};                           // +0x1568: the results' settings 4 to 7
    f32 settingsStart[4] = {};                         // +0x1578: and 0 to 3
    u8 settingsOn = 0;                                 // +0x1588

    /// A debug capture of the picture is on (it stays the game's)
    bool IsCapturing() const;
    static constexpr s32 Phase_Start = 0;
    static constexpr s32 Phase_SunOcclusion = 8;
    static constexpr s32 Phase_Shadows = 9;
    static constexpr s32 Phase_Lights = 0xc;
    static constexpr s32 Phase_AfterOpaque = 0x10;

    static constexpr u32 ListOption_Compute = 1u << 0;
    static constexpr u32 ListOption_Foliage = 1u << 1;
    static constexpr u32 ListOption_Fog = 1u << 2;
    static constexpr u32 ListOption_SumB = 1u << 4;
    static constexpr u32 ListOption_CubeExposure = 1u << 9;
    static constexpr u32 ListOption_SumA = 1u << 10;
    static constexpr u32 ListOption_SumC = 1u << 12;
    static constexpr u32 ListOption_OtherQueue = 1u << 15;   // the exposure's list is of the second kind
    static constexpr u32 ListOption_Cull = 1u << 3;
    static constexpr u32 ListOption_Fluid = 1u << 5;
    static constexpr u32 ListOption_Ssao = 1u << 7;
    static constexpr u32 ListOption_ScreenSpaceShadow = 1u << 8;
    static constexpr u32 ListOption_Vfx = 1u << 14;

    /// The passes of a phase (pass_scene_pipeline)
    void DrawPhase(const ColorCopyEvent& event);
    /// The compute work before the scene, and the passes it needs (pass_vegetation_compute)
    void Prepare(const ColorCopyEvent& event);
    /// (pass_copy_color_buffer)
    void Handle(const ColorCopyEvent& event);

private:
    void PrepareView(const ColorCopyEvent& event);
    void PrepareMiddle(const ColorCopyEvent& event);
    void DispatchFoliage(agl::DrawHolder& holder, RmViewRecord& view);
    void DrawView(const ColorCopyEvent& event);
    void DrawMiddle(const ColorCopyEvent& event);
    void EndView(const ColorCopyEvent& event);
    void DrawSecond(const ColorCopyEvent& event);
    void CopyTarget(void* pCopyPart, const ColorCopyEvent& event, u32 viewSlot);
    void MakeResult(const ColorCopyEvent& event);
    bool GetSwitch(u32 switchBit, u32 debugBit) const;
    bool UsesCompute(u32 option) const { return (listOptions & (ListOption_Compute | option)) == (ListOption_Compute | option); }
    void DrawStart(const ColorCopyEvent& event);
    void DrawStartCompute(const ColorCopyEvent& event, agl::DrawHolder& compute);
    void DrawFluid(agl::DrawHolder& holder, agl::DrawHolder& compute, RmViewRecord& view);
    void DrawShadows(const ColorCopyEvent& event);
    void DrawShadowCompute(const ColorCopyEvent& event);
    void DrawAfterOpaque(const ColorCopyEvent& event);
    void FreeViewTextures(u32 viewSlot);
    void SetShadingRates(agl::DrawHolder& holder);
    void SetShadingRatePalettes(agl::DrawHolder& holder);
    void DrawLights(const ColorCopyEvent& event);
    void DrawVolumeFog(const ColorCopyEvent& event);
    void DrawExposure(const ColorCopyEvent& event);
    void DrawCubeExposure(const ColorCopyEvent& event, agl::DrawHolder& compute);   // pass_env_cube_compute
    void DrawExposureSums(const ColorCopyEvent& event, agl::DrawHolder& compute);
    void DrawLightPrepass(const ColorCopyEvent& event);
    void DrawLocalShadows(const ColorCopyEvent& event);
    void DrawSky(const ColorCopyEvent& event);
    void DrawLighting(const ColorCopyEvent& event);
    f32 GetShadowValue() const;
    void SetLitTextures(RmViewRecord& view);
    void DrawFog(const ColorCopyEvent& event);
    void DrawShadingRates(const ColorCopyEvent& event);
    void SetFogTextures(RmViewRecord& view);
    void DrawIndirectModels(const ColorCopyEvent& event);
};
static_assert(NN_OFFSETOF(ColorCopyPass, pRequests) == 0xb40);
static_assert(NN_OFFSETOF(ColorCopyPass, pCubeMaps) == 0xbf0);
static_assert(NN_OFFSETOF(ColorCopyPass, pFrameSky) == 0xca0);
static_assert(NN_OFFSETOF(ColorCopyPass, startFrames) == 0xe65);
static_assert(NN_OFFSETOF(ColorCopyPass, foliageCullingEvent) == 0x11d8);
static_assert(NN_OFFSETOF(ColorCopyPass, surfaceEvent) == 0x1248);
static_assert(NN_OFFSETOF(ColorCopyPass, secondArgument) == 0x858);
static_assert(NN_OFFSETOF(ColorCopyPass, pCameraAlpha) == 0xaf8);
static_assert(NN_OFFSETOF(ColorCopyPass, pBakeLights) == 0xb10);
static_assert(NN_OFFSETOF(ColorCopyPass, pTexturePart) == 0xb60);
static_assert(NN_OFFSETOF(ColorCopyPass, pState) == 0xb78);
static_assert(NN_OFFSETOF(ColorCopyPass, pValues) == 0xb88);
static_assert(NN_OFFSETOF(ColorCopyPass, pResult) == 0xb98);
static_assert(NN_OFFSETOF(ColorCopyPass, pLayerDraw) == 0xba0);
static_assert(NN_OFFSETOF(ColorCopyPass, pPairs) == 0xbb8);
static_assert(NN_OFFSETOF(ColorCopyPass, pOptional) == 0xc10);
static_assert(NN_OFFSETOF(ColorCopyPass, pEnd) == 0xc40);
static_assert(NN_OFFSETOF(ColorCopyPass, pTextures) == 0xc68);
static_assert(NN_OFFSETOF(ColorCopyPass, pCopy) == 0xc88);
static_assert(NN_OFFSETOF(ColorCopyPass, pSecondCopy) == 0xcb0);
static_assert(NN_OFFSETOF(ColorCopyPass, pSecondLayerDraw) == 0xcc8);
static_assert(NN_OFFSETOF(ColorCopyPass, pSecondResult) == 0xce8);
static_assert(NN_OFFSETOF(ColorCopyPass, switches) == 0xe20);
static_assert(NN_OFFSETOF(ColorCopyPass, captureFlags) == 0xe30);
static_assert(NN_OFFSETOF(ColorCopyPass, pLocalShadowViews) == 0x990);
static_assert(NN_OFFSETOF(ColorCopyPass, pSkyModel) == 0xa00);
static_assert(NN_OFFSETOF(ColorCopyPass, pDepthSources) == 0xb28);
static_assert(NN_OFFSETOF(ColorCopyPass, pLocalShadows) == 0xba8);
static_assert(NN_OFFSETOF(ColorCopyPass, pWetInputs) == 0xbd0);
static_assert(NN_OFFSETOF(ColorCopyPass, pExposure) == 0xc00);
static_assert(NN_OFFSETOF(ColorCopyPass, pLighting) == 0xc30);
static_assert(NN_OFFSETOF(ColorCopyPass, pSky) == 0xc98);
static_assert(NN_OFFSETOF(ColorCopyPass, pSettings) == 0xd28);
static_assert(NN_OFFSETOF(ColorCopyPass, wetness) == 0xdcc);
static_assert(NN_OFFSETOF(ColorCopyPass, pSkyModelDraw) == 0xe48);
static_assert(NN_OFFSETOF(ColorCopyPass, pSunOcclusion) == 0xb50);
static_assert(NN_OFFSETOF(ColorCopyPass, pDispatchSource) == 0xb80);
static_assert(NN_OFFSETOF(ColorCopyPass, pSampledViews) == 0xbd8);
static_assert(NN_OFFSETOF(ColorCopyPass, pScreenSpaceShadow) == 0xc08);
static_assert(NN_OFFSETOF(ColorCopyPass, pViewTextures) == 0xc20);
static_assert(NN_OFFSETOF(ColorCopyPass, pStars) == 0xc38);
static_assert(NN_OFFSETOF(ColorCopyPass, pVolumeFog) == 0xc50);
static_assert(NN_OFFSETOF(ColorCopyPass, pCull) == 0xc80);
static_assert(NN_OFFSETOF(ColorCopyPass, listOptions) == 0xe28);
static_assert(NN_OFFSETOF(ColorCopyPass, surfaceEvent) == 0x1248);
static_assert(NN_OFFSETOF(ColorCopyPass, depthProbesEvent) == 0x12f0);
static_assert(NN_OFFSETOF(ColorCopyPass, endEvent) == 0x1478);
static_assert(NN_OFFSETOF(ColorCopyPass, vfxEvent) == 0x14b0);
static_assert(NN_OFFSETOF(ColorCopyPass, pFogPipeline) == 0x1558);
static_assert(NN_OFFSETOF(ColorCopyPass, settingsEnd) == 0x1568);
static_assert(NN_OFFSETOF(ColorCopyPass, settingsStart) == 0x1578);
static_assert(NN_OFFSETOF(ColorCopyPass, settingsOn) == 0x1588);

}  // namespace gsys
