#pragma once

#include "agl/agl_DrawHolder.h"
#include "agl/agl_GpuEvent.h"
#include "gsys/gsys_GpuCull.h"
#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_SceneDispatch.h"
#include "gsys/gsys_Stars.h"
#include "gsys/gsys_ViewSteps.h"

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

/// The listener: the passes of the scene drawn at the pipeline's points (its first part). What most of the parts draw is
/// not known; they are named by the place in which they are called
struct ColorCopyPass {
    /// The textures of one of the parts, by the view; given back at the end
    struct TexturePart {
        struct View {
            u8 input[0xf8] = {};             // +0x000: a texture sampler
            u8 inputB[0x100] = {};           // +0x0f8: a texture sampler
            void* pTextureA = nullptr;       // +0x1f8: dynamic textures
            void* pTextureB = nullptr;       // +0x200
            u8 reserved208[0x318 - 0x208] = {};
        };
        static_assert(NN_OFFSETOF(View, pTextureA) == 0x1f8);
        static_assert(sizeof(View) == 0x318);

        u8 reserved00[8] = {};
        u32 viewCount = 0;                   // +0x08
        u8 reserved0c[4] = {};
        View* pViews = nullptr;              // +0x10
    };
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
        struct View {
            void* pTexture = nullptr;        // a dynamic texture
            u8 reserved008[0x1700 - 8] = {};
        };
        static_assert(sizeof(View) == 0x1700);
        struct Rates {
            u8 rates[0x40] = {};
        };

        u8 reserved00[0x10] = {};
        u32 viewCount = 0;                   // +0x10
        u8 reserved14[4] = {};
        View* pViews = nullptr;              // +0x18
        u8 hasShadingRates = 0;              // +0x20: 1
        u8 reserved21 = 0;
        u8 isOn = 0;                         // +0x22: 1; bit 0 set: its textures are kept
        u8 reserved23[0x15] = {};
        s32 rateCount = 0;                   // +0x38
        u8 reserved3c[4] = {};
        const Rates* pRates = nullptr;       // +0x40: for each viewport
    };
    static_assert(NN_OFFSETOF(OptionalPart, viewCount) == 0x10);
    static_assert(NN_OFFSETOF(OptionalPart, hasShadingRates) == 0x20);
    static_assert(NN_OFFSETOF(OptionalPart, isOn) == 0x22);
    static_assert(NN_OFFSETOF(OptionalPart, rateCount) == 0x38);
    static_assert(NN_OFFSETOF(OptionalPart, pRates) == 0x40);
    /// The textures of the fog through the air, as the views read them
    struct VolumeFog {
        u8 reserved000[0x18] = {};
        u8 isOn = 0;                         // +0x018: 1
        u8 reserved019[0x7b0 - 0x19] = {};
        u8 textureA[0xf8] = {};              // +0x7b0: texture samplers
        u8 textureB[0xf8] = {};              // +0x8a8
    };
    static_assert(NN_OFFSETOF(VolumeFog, textureA) == 0x7b0);
    static_assert(NN_OFFSETOF(VolumeFog, textureB) == 0x8a8);
    struct ViewTextures {
        struct View {
            u8 reserved00[0x180] = {};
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
            u8 reserved00[0x100] = {};
            u8 texture[8] = {};              // +0x100: a texture sampler (its first part)
        };
        struct View {
            u8 reserved00[0x10] = {};
            Entry* pEntry = nullptr;         // +0x10
            u8 reserved18[8] = {};
        };
        static_assert(sizeof(View) == 0x20);

        u8 reserved00[8] = {};
        u32 viewCount = 0;                   // +0x08
        u8 reserved0c[4] = {};
        View* pViews = nullptr;              // +0x10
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
    u8 secondArgument[0xaf8 - 0x858] = {};             // +0x0858
    CameraAlpha* pCameraAlpha = nullptr;               // +0x0af8
    u8 reserved0b00[8] = {};
    void* pFirst = nullptr;                            // +0x0b08: drawn first
    BakeLights* pBakeLights = nullptr;                 // +0x0b10
    u8 reserved0b18[0x38] = {};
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
    u8 reserved0ba8[0x10] = {};
    TexturePairs* pPairs = nullptr;                    // +0x0bb8
    u8 reserved0bc0[0x18] = {};
    SampledViews* pSampledViews = nullptr;             // +0x0bd8
    u8 reserved0be0[0x28] = {};
    void* pScreenSpaceShadow = nullptr;                // +0x0c08
    OptionalPart* pOptional = nullptr;                 // +0x0c10: null: none
    void* pLast = nullptr;                             // +0x0c18: drawn last; the snapshots
    ViewTextures* pViewTextures = nullptr;             // +0x0c20: null: none
    void* pSsao = nullptr;                             // +0x0c28: null: none
    u8 reserved0c30[8] = {};
    Stars* pStars = nullptr;                           // +0x0c38
    EndObject* pEnd = nullptr;                         // +0x0c40
    u8 reserved0c48[8] = {};
    VolumeFog* pVolumeFog = nullptr;                   // +0x0c50
    void* pWater = nullptr;                            // +0x0c58
    void* pMiddle = nullptr;                           // +0x0c60: the closest surfaces too
    void* pTextures = nullptr;                         // +0x0c68
    u8 reserved0c70[0x10] = {};
    GpuCull* pCull = nullptr;                          // +0x0c80
    void* pCopy = nullptr;                             // +0x0c88
    u8 reserved0c90[0x18] = {};
    MiddleTexturePart* pMiddleTextures = nullptr;      // +0x0ca8: null: none
    void* pSecondCopy = nullptr;                       // +0x0cb0
    u8 reserved0cb8[0x10] = {};
    void* pSecondLayerDraw = nullptr;                  // +0x0cc8
    u8 reserved0cd0[0x18] = {};
    Result* pSecondResult = nullptr;                   // +0x0ce8
    u8 reserved0cf0[0xe20 - 0xcf0] = {};
    u64 switches = 0;                                  // +0x0e20
    u32 listOptions = 0;                               // +0x0e28: ListOption_*
    u8 reserved0e2c[4] = {};
    u32 captureFlags = 0;                              // +0x0e30: the debug capture's
    u32 debugFlags = 0;                                // +0x0e34
    u8 reserved0e38[0x1248 - 0xe38] = {};
    agl::ListEvent surfaceEvent;                       // +0x1248: what the lists of a view wait on
    agl::ListEvent ssaoEvent;                          // +0x1280
    agl::ListEvent event12b8;
    agl::ListEvent depthProbesEvent;                   // +0x12f0
    agl::ListEvent event1328;
    agl::ListEvent shadowEvent;                        // +0x1360
    agl::ListEvent event1398;
    agl::ListEvent fluidEvent;                         // +0x13d0
    agl::ListEvent waterEvent;                         // +0x1408
    agl::ListEvent event1440;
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
    static constexpr u32 ListOption_Cull = 1u << 3;
    static constexpr u32 ListOption_Fluid = 1u << 5;
    static constexpr u32 ListOption_Ssao = 1u << 7;
    static constexpr u32 ListOption_ScreenSpaceShadow = 1u << 8;
    static constexpr u32 ListOption_Vfx = 1u << 14;

    /// The passes of a phase (pass_scene_pipeline); Phase_Lights is the game's
    void DrawPhase(const ColorCopyEvent& event);
    /// (pass_copy_color_buffer)
    void Handle(const ColorCopyEvent& event);

private:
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
    void SetFogTextures(RmViewRecord& view);
    void DrawIndirectModels(const ColorCopyEvent& event);
};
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
