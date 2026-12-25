#pragma once

#include "engine/engine_Boundary.h"
#include "agl/agl_DrawHolder.h"
#include "agl/agl_GpuEvent.h"
#include "agl/agl_ShaderProgramArchive.h"
#include "gsys/gsys_DeferredLighting.h"
#include "gsys/gsys_GpuCull.h"
#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_ScreenSpaceShadow.h"
#include "gsys/gsys_Ssao.h"
#include "gsys/gsys_SceneDispatch.h"
#include "gsys/gsys_Stars.h"
#include "gsys/gsys_ViewSteps.h"
#include "nn/util/util_EnumFlags.h"

namespace agl {
struct OcclusionQueryContext;
}

namespace gsys {

struct EnvLightScene;

struct LocalShadowManager;   // gsys_LocalShadow.h
struct NoiseTextureSet;   // gsys_NoiseTexture.h
struct WaterSim;   // gsys_SurfaceVfx.h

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

struct MapFrame;              // gsys_MapFrame.h
struct CubeFaceDrawEvent;     // gsys_CubeFaceDraw.h
struct BakeLightDraw;         // gsys_BakeLightDraw.h
struct CameraAlphaRenderer;   // gsys_CameraAlpha.h
struct SceneShadingAnalyzer;  // gsys_SceneShadingAnalyzer.h
struct SnapshotPass;   // gsys_Snapshot.h

/// The queries of what the scene's occluders hide
agl::OcclusionQueryContext& GetOcclusionQueries();

/// ColorCopyPass::listOptions
enum class ColorCopyListOption : u32 {
    None = 0,
    Compute = 1u << 0,
    Foliage = 1u << 1,
    Fog = 1u << 2,
    SumB = 1u << 4,
    DepthEnd = 1u << 11,
    CubeExposure = 1u << 9,
    SumA = 1u << 10,
    SumC = 1u << 12,
    OtherQueue = 1u << 15,   // the exposure's list is of the second kind
    Cull = 1u << 3,
    Fluid = 1u << 5,
    Ssao = 1u << 7,
    ScreenSpaceShadow = 1u << 8,
    Vfx = 1u << 14,
};
NN_UTIL_ENUM_FLAGS(ColorCopyListOption)

/// Result::flags
enum class ColorCopyResultFlag : u8 {
    None = 0,
    Textures = 1u << 0,
};
NN_UTIL_ENUM_FLAGS(ColorCopyResultFlag)

/// Result::flags6d
enum class ColorCopyResultFlag6d : u8 {
    None = 0,
    Switch = 1u << 1,
};
NN_UTIL_ENUM_FLAGS(ColorCopyResultFlag6d)

/// Entry::flags
enum class SampledViewFlag : u8 {
    None = 0,
    HasLast = 1u << 0,   // the last frame's texture can be read
};
NN_UTIL_ENUM_FLAGS(SampledViewFlag)

/// SampledViews::flags18
enum class SampledViewsFlag18 : u8 {
    None = 0,
    On = 1u << 7,
};
NN_UTIL_ENUM_FLAGS(SampledViewsFlag18)

/// SampledViews::flags19
enum class SampledViewsFlag19 : u8 {
    None = 0,
    Plain = 1u << 0,   // one of agl's own textures in place of the given
};
NN_UTIL_ENUM_FLAGS(SampledViewsFlag19)

/// LocalShadows::flags
enum class LocalShadowsFlag : u32 {
    None = 0,
    Blur = 1u << 14,
    OwnTexture = 1u << 15,
};
NN_UTIL_ENUM_FLAGS(LocalShadowsFlag)

/// Fluid::flags
enum class ColorCopyFluidFlag : u32 {
    None = 0,
    Pending = 1u << 3,   // drawn at the next chance
    NoDensity = 1u << 5,   // the effects read its velocity alone
    Own = 1u << 14,   // into a compute list
};
NN_UTIL_ENUM_FLAGS(ColorCopyFluidFlag)

/// ColorCopyPass::captureFlags
enum class ColorCopyCaptureFlag : u32 {
    None = 0,
    OwnLight = 1u << 0,   // the sun shadow as the light is read by the pass
    Unk5 = 1u << 5,   // cleared when a capture is over
    Start = 1u << 6,   // the picture is captured in the next middle phase
    Showing = 1u << 7,   // the captured picture is drawn over the view
    Over = 1u << 8,   // it was shown its frames
    Free = 1u << 9,   // it is given back
    OwnLights = 3u << 0,
};
NN_UTIL_ENUM_FLAGS(ColorCopyCaptureFlag)

/// ColorCopyPass::debugFlags
enum class ColorCopyDebugFlag : u32 {
    None = 0,
    Switches = 1u << 5,   // the bits from 6 on are the switches (ColorCopyPass::GetSwitch)
    CaptureStart = 1u << 15,   // as ColorCopyCaptureFlag::Start, each frame
    CaptureHold = 1u << 16,   // the captured picture is shown and kept
    DebugFog = 1u << 27,
};
NN_UTIL_ENUM_FLAGS(ColorCopyDebugFlag)

/// The listener: the passes of the scene drawn at the pipeline's points (its first part). What most of the parts draw is
/// not known; they are named by the place in which they are called
struct ColorCopyPass {
    /// The textures of one of the parts, by the view; given back at the end
    struct TexturePart {
        struct View {
            agl::TextureSamplerData input;   // +0x000: a texture sampler
            agl::TextureSamplerData inputB;  // +0x0f8: a texture sampler
            void* pMask = nullptr;           // +0x1f0: a dynamic texture
            void* pTextureA = nullptr;       // +0x1f8: dynamic textures
            void* pTextureB = nullptr;       // +0x200
            agl::TextureSamplerData output;  // +0x208: a texture sampler
            void* pOutput = nullptr;         // +0x300: a dynamic texture
            u8 reserved308[0x10] = {};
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
        u32 flags = 0;                       // +0x30: bit 0: on; the models' overlays (DrawModels): bits 3, 4, 7, 8
        u8 reserved34[0x68 - 0x34] = {};
        u32 width = 0;                       // +0x68: of the depth textures
        u32 height = 0;
        u32 itemMask = 0;                    // +0x70: of the models drawn into the depth textures
        u32 probeItemMask = 0;               // +0x74: of those drawn into the probes
        u32 keyCount = 0;                    // +0x78
        u8 reserved7c[4] = {};
        const RenderPassKey* pKeys = nullptr;   // +0x80: Key_*
        u8 reserved88[0xec - 0x88] = {};
        u32 shownFaces = 0;                  // +0xec: the overlays': 0 both sides, 1 the front, 2 the back

        /// The view's models of the depth items drawn again over the picture: see-through, yellow the front faces and
        /// red the back ones, then blue lines (flags: bit 3 or 4 on, bit 4 the probe items too, bit 7 the depth tested,
        /// bit 8 written)
        GUEST_REPLACE(color_copy_texture_part_draw) void DrawModels(agl::DrawHolder& holder, u32 viewSlot,
                                                                    RmViewRecord& view) const;

        /// The inside and the outside of the scene's shadow boxes as depths, and a mask from both (pass_depth_probes)
        void DrawDepthProbes(agl::DrawHolder& holder, u32 viewSlot, RmViewRecord& view);
    };
    static_assert(NN_OFFSETOF(TexturePart, pMaskProgram) == 0x18);
    static_assert(NN_OFFSETOF(TexturePart, width) == 0x68);
    static_assert(NN_OFFSETOF(TexturePart, keyCount) == 0x78);
    static_assert(NN_OFFSETOF(TexturePart, pKeys) == 0x80);
    static_assert(NN_OFFSETOF(TexturePart, flags) == 0x30);
    static_assert(NN_OFFSETOF(TexturePart, shownFaces) == 0xec);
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
            agl::UniformBlock blockA;        // +0x000: for the first program, as the next
            agl::UniformBlock blockB;        // +0x088
            void* pTexture = nullptr;        // +0x110: a dynamic texture
            u8 sampler[0xf8] = {};           // +0x118: shows it
            u8 reserved210[0x388 - 0x210] = {};
        };
        static_assert(NN_OFFSETOF(View, blockB) == 0x88);
        static_assert(NN_OFFSETOF(View, pTexture) == 0x110);
        static_assert(sizeof(View) == 0x388);

        u8 reserved000[0x1c0] = {};
        u32 viewCount = 0;                   // +0x1c0
        u8 reserved1c4[4] = {};
        View* pViews = nullptr;              // +0x1c8
        u8 reserved1d0[0x18] = {};
        u8 isOn = 0;                         // +0x1e8: 1
        u8 reserved1e9[0xff] = {};
        u32 pictureShift = 0;                // +0x2e8: the picture is read this many times halved
        u8 reserved2ec[0x1c] = {};
        u32 cellSize = 0;                    // +0x308: the pixels of a cell's side
        u8 reserved30c[0x3c] = {};
        u32 gridDepth = 0;                   // +0x348
        u8 reserved34c[0x1c] = {};
        u32 isBlurred = 0;                   // +0x368: not 0: in three steps, else in one

        View& GetView(u32 viewSlot) { return pViews[viewSlot < viewCount ? viewSlot : 0u]; }
        /// The texture (pass_bilateral_grid)
        void MakeTexture(agl::DrawHolder& holder, const agl::TextureData& picture, u32 viewSlot);
        /// Its contents (pass_bilateral_grid_compute). pMask null: one of the system's textures
        void Dispatch(agl::DrawHolder& holder, agl::TextureData& picture, agl::TextureSampler* pPost,
                      const agl::TextureSamplerData* pMask, u32 viewSlot);
    };
    static_assert(NN_OFFSETOF(MiddleTexturePart, isOn) == 0x1e8);
    static_assert(NN_OFFSETOF(MiddleTexturePart, pictureShift) == 0x2e8);
    static_assert(NN_OFFSETOF(MiddleTexturePart, cellSize) == 0x308);
    static_assert(NN_OFFSETOF(MiddleTexturePart, gridDepth) == 0x348);
    static_assert(NN_OFFSETOF(MiddleTexturePart, isBlurred) == 0x368);
    /// A draw with a vertex for each cell of the depth grid (what it draws is not known)
    struct CellDraw {
        struct Program {
            u8 reserved00[8] = {};
            const agl::ShaderProgramVariations* pVariations = nullptr;   // +0x08
        };

        u8 reserved00[8] = {};
        u8 isOn = 0;                         // +0x08: 1
        u8 isSecondProgram = 0;              // +0x09: not 0
        u8 reserved0a[6] = {};
        const Program* pProgram = nullptr;   // +0x10
        f32 offset = 0.0f;                   // +0x18: for the program, as the next two
        f32 scale = 0.0f;                    // +0x1c
        f32 limit = 0.0f;                    // +0x20

        void Draw(agl::DrawHolder& holder, u32 viewSlot, const RenderPipeline& pipeline, RmViewRecord& view) const;
    };
    static_assert(NN_OFFSETOF(CellDraw, pProgram) == 0x10);
    static_assert(NN_OFFSETOF(CellDraw, offset) == 0x18);
    /// The radial blur's first step: the picture is drawn into a small texture, by angle and by distance from a center.
    /// The radial blur renderer of an effect sets its values every calc (gsys_VfxMeshRenderer.cpp: its values' names)
    struct EndTargets {
        struct View {
            f32 innerEllipseScale[2] = {};   // +0x00
            f32 polarTexScale[2] = {};       // +0x08: the texture's width, as a part of the picture's smaller side times
                                             // pi, and its height, as a part of that side
            f32 innerEllipseOffset[2] = {};  // +0x10
            f32 samplePixelScale = 0.0f;     // +0x18: the effect's, times 0.4
            u8 reserved1c[4] = {};
            void* pTexture = nullptr;        // +0x20: a dynamic texture
            u8 isWanted = 0;                 // +0x28: 1: drawn once, then 0
            u8 reserved29[7] = {};
            agl::UniformBlock block;         // +0x30
            u32 isOther = 0;                 // +0xb8: 1: the second of two (meaning U); turns each frame
        };
        static_assert(NN_OFFSETOF(View, pTexture) == 0x20);
        static_assert(NN_OFFSETOF(View, block) == 0x30);
        static_assert(NN_OFFSETOF(View, isOther) == 0xb8);

        u8 reserved00[8] = {};
        const agl::ShaderProgram* pProgram = nullptr;   // +0x08
        u32 viewCount = 0;                   // +0x10
        u8 reserved14[4] = {};
        View* const* ppViews = nullptr;      // +0x18

        void Draw(agl::DrawHolder& holder, u32 viewSlot, const agl::TextureData& picture);
        static void FreeTexture(View& view);
    };
    static_assert(NN_OFFSETOF(EndTargets, ppViews) == 0x18);
    struct CameraAlpha {
        u8 reserved00[0x28] = {};
        u8 flags = 0;                        // +0x28: bit 0: on
    };
    struct StatePart {
        u8 reserved00[0x21] = {};
        u8 flags = 0;                        // +0x21: bit 0: on
    };
    /// What the result's draw reads of the view
    struct ResultInput {
        const agl::TextureSamplerData* pLinearDepth = nullptr;
        const agl::UniformBlock* pViewBlock = nullptr;
        nn::util::MatrixRowMajor4x3f viewMatrix{};
    };
    static_assert(sizeof(ResultInput) == 0x40);
    struct Values {
        u8 reserved00[8] = {};
        const agl::ShaderProgram* pProgram = nullptr;   // +0x08
        u8 reserved10 = 0;
        u8 flags = 0;                        // +0x11: bit 0
        u8 reserved12[2] = {};
        f32 range[2] = {};                   // +0x14
        f32 scale = 0.0f;                    // +0x1c

        /// Over the screen through the program from the linear depth, with the player's place in the view, the range
        /// and the scale (by flags bit 0)
        GUEST_REPLACE(color_copy_result_draw) void Draw(agl::DrawHolder& holder, u32 viewSlot,
                                                        const ResultInput& input) const;
    };
    static_assert(NN_OFFSETOF(Values, pProgram) == 0x08);
    static_assert(NN_OFFSETOF(Values, range) == 0x14);
    /// What a later pass takes of all this
    struct Result {
        u8 reserved00[0x38] = {};
        u8 isOn = 0;                         // +0x38
        u8 reserved39[3] = {};
        f32 range[2] = {};                   // +0x3c
        f32 scale = 0.0f;                    // +0x44
        u8 settingsOn = 0;                   // +0x48
        u8 reserved49[3] = {};
        f32 settings[8] = {};                // +0x4c
        ColorCopyResultFlag flags = ColorCopyResultFlag::None;  // +0x6c
        ColorCopyResultFlag6d flags6d = ColorCopyResultFlag6d::None;  // +0x6d
    };
    /// Points of the picture that are marked with lines and text, by the view
    struct Markers {
        /// A marked point (the picked one: its text, "[PickPos]...", is made and not shown)
        struct Marker {
            u8 reserved00[0xc] = {};
            nn::util::Float2 position{};     // +0x0c: in the picture, 0..1 from its top left
        };
        struct View {
            u8 reserved000[0x138] = {};
            s32 count = 0;                   // +0x138
            u8 reserved13c[4] = {};
            Marker** ppMarkers = nullptr;    // +0x140
            u8 reserved148[0x158 - 0x148] = {};
        };
        static_assert(NN_OFFSETOF(View, ppMarkers) == 0x140);
        static_assert(sizeof(View) == 0x158);

        u8 reserved00[8] = {};
        u32 viewCount = 0;                   // +0x08
        u8 reserved0c[4] = {};
        View* pViews = nullptr;              // +0x10
        u8 reserved18[0x10] = {};
        nn::os::MutexType mutex;             // +0x28
        u8 reserved48 = 0;
        u8 isDrawn = 0;                      // +0x49: bit 0

        bool IsDrawn(u32 viewSlot) const { return (isDrawn & 1) != 0 && GetView(viewSlot).count > 0; }
        const View& GetView(u32 viewSlot) const { return pViews[viewSlot < viewCount ? viewSlot : 0]; }
        /// The view's markers as crosses in the picture of the size, each with a bar of its colour down the left side
        GUEST_REPLACE(color_copy_end_draw) void Draw(agl::DrawHolder& holder, u32 viewSlot, const f32 (&size)[2]);
    };
    static_assert(NN_OFFSETOF(Markers, mutex) == 0x28);
    static_assert(NN_OFFSETOF(Markers, isDrawn) == 0x49);
    struct EndObject {
        u8 reserved00[8] = {};
        Markers* pDraw = nullptr;            // +0x08
    };
    /// A copy of the picture, made when it is asked for
    struct Copy {
        u8 reserved000[8] = {};
        agl::RenderBuffer buffer;            // +0x008: what the copy is drawn into
        u8 reserved070[0x490 - 0x70] = {};
        agl::DynamicTextureShape shape;      // +0x490: of the copy's texture (over the source's: the draw's scale)
        u8 reserved4b8[0x524 - 0x4b8] = {};
        s8 askedKind = -1;                   // +0x524: -1: nothing is asked for
        u8 reserved525[0x548 - 0x525] = {};
        agl::Viewport viewport;              // +0x548: the part of the source the copy takes

        bool IsAsked(s32 kind) const { return askedKind == kind; }
        /// The source's first colour target drawn into the buffer, its part of the viewport filling it, when the kind
        /// is the one asked for; then nothing is (the viewport is not read)
        GUEST_REPLACE(color_copy_draw) void Draw(agl::DrawHolder& holder, u32 kind, const agl::RenderBuffer& source,
                                                 const agl::Viewport* pUnread);
        /// The same, its alpha alone inverted (the archive's invert_alpha), the copy left asked for; then a barrier on the
        /// buffer
        GUEST_REPLACE(color_copy_second_draw) void DrawInvertedAlpha(agl::DrawHolder& holder, u32 kind,
                                                                     const agl::ShaderProgramArchive& programs,
                                                                     const agl::RenderBuffer& source,
                                                                     const agl::Viewport* pUnread);
    };
    static_assert(NN_OFFSETOF(Copy, buffer) == 0x8);
    static_assert(NN_OFFSETOF(Copy, shape) == 0x490);
    static_assert(NN_OFFSETOF(Copy, askedKind) == 0x524);
    static_assert(NN_OFFSETOF(Copy, viewport) == 0x548);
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
            agl::TargetData target;          // +0x0070: of the buffer
            agl::TextureSamplerData sampler; // +0x0178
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
        u8 bindsImage = 0;                   // +0x21: bit 0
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
        agl::UniformBlock block58;           // +0x58: the overlay program's block 2 (meaning U)
        agl::TextureSamplerData sampler;     // +0xe0
        const u32* pTextureId = nullptr;     // +0x1d8

        const View& GetView(u32 viewSlot) const { return pViews[viewSlot < viewCount ? viewSlot : 0]; }
    };
    static_assert(NN_OFFSETOF(OptionalPart, viewCount) == 0x10);
    static_assert(NN_OFFSETOF(OptionalPart, hasShadingRates) == 0x20);
    static_assert(NN_OFFSETOF(OptionalPart, isOn) == 0x22);
    static_assert(NN_OFFSETOF(OptionalPart, rateCount) == 0x38);
    static_assert(NN_OFFSETOF(OptionalPart, pRates) == 0x40);
    static_assert(NN_OFFSETOF(OptionalPart, values) == 0x30);
    static_assert(NN_OFFSETOF(OptionalPart, pProgram) == 0x50);
    static_assert(NN_OFFSETOF(OptionalPart, block58) == 0x58);
    static_assert(NN_OFFSETOF(OptionalPart, sampler) == 0xe0);
    static_assert(NN_OFFSETOF(OptionalPart, pTextureId) == 0x1d8);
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
            agl::TextureSamplerData source;  // +0x000 (meaning U; the new texture has its format)
            u8 reservedf8[8] = {};
            agl::TextureSamplerData texture; // +0x100: the last frame's
            void* pMoved = nullptr;          // +0x1f8: the new one, a dynamic texture
            agl::TextureSamplerData moved;   // +0x200: shows it
            u8 reserved2f8[8] = {};
            SampledViewFlag flags = SampledViewFlag::None;  // +0x300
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
        SampledViewsFlag18 flags18 = SampledViewsFlag18::None;  // +0x18
        SampledViewsFlag19 flags19 = SampledViewsFlag19::None;  // +0x19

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
    /// The same of the second kind of event
    struct SecondLocalShadowView {
        u8 reserved000[8] = {};
        void* pCamera = nullptr;             // +0x008
        void* pProjection = nullptr;         // +0x010
        u8 reserved018[0x648 - 0x18] = {};
    };
    static_assert(sizeof(SecondLocalShadowView) == 0x648);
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
        u8 reserved000[0x3f0] = {};
        u8 reflection[0x8e8 - 0x3f0] = {};   // +0x3f0: texture samplers
        u8 texture[0xc0c - 0x8e8] = {};      // +0x8e8
        LocalShadowsFlag flags = LocalShadowsFlag::None;  // +0xc0c
    };
    static_assert(NN_OFFSETOF(LocalShadows, reflection) == 0x3f0);
    static_assert(NN_OFFSETOF(LocalShadows, texture) == 0x8e8);
    static_assert(NN_OFFSETOF(LocalShadows, flags) == 0xc0c);
    /// The models of the after effects drawn into the depth alone ("Model(AfterEffectZOnly)")
    struct AfterEffectDepth {
        u8 reserved00[0x18] = {};
        RenderQueue* pQueue = nullptr;       // +0x18: of the models

        /// Into the view's targets, with the view's texture table 0xe, when the queue has records
        GUEST_REPLACE(color_copy_first_draw) void Draw(agl::DrawHolder& holder, RmViewRecord& view) const;
    };
    static_assert(NN_OFFSETOF(AfterEffectDepth, pQueue) == 0x18);
    /// The view's blur texture (what the motion and radial blurs read) drawn over the screen through its program
    struct BlurTextureDraw {
        u8 reserved00[8] = {};
        const agl::ShaderProgram* pProgram = nullptr;   // +0x08
        agl::UniformBlock block;             // +0x10: the program's first block
        u8 reserved98[0xbc - 0x98] = {};
        u8 flags = 0;                        // +0xbc: bit 0: drawn

        GUEST_REPLACE(color_copy_textures_draw) void Draw(agl::DrawHolder& holder, u32 viewSlot,
                                                          const RenderPassConfig& config) const;
    };
    static_assert(NN_OFFSETOF(BlurTextureDraw, block) == 0x10);
    static_assert(NN_OFFSETOF(BlurTextureDraw, flags) == 0xbc);
    struct ClosestSurfaces {
        u8 reserved000[0xd0] = {};
        void* pTexture = nullptr;            // +0x0d0: a dynamic texture
        u8 reserved0d8[0xc0] = {};
        agl::TextureSamplerData texture;     // +0x198: a texture sampler
        u32 flags = 0;                       // +0x290

        /// The opaque models drawn again over the picture, see-through yellow and as red lines (by flags: bit 2; bit 5
        /// the depth tested; bit 1 a state of the polygon offset set first)
        GUEST_REPLACE(color_copy_middle_draw) void Draw(agl::DrawHolder& holder, u32 viewSlot, RmViewRecord& view) const;
    };
    static_assert(NN_OFFSETOF(ClosestSurfaces, flags) == 0x290);
    struct Sky : RmSkyGround {
        static constexpr RmSkyGroundFlag Flags_Drawn = RmSkyGroundFlag::Copy | RmSkyGroundFlag::Unk5;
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
        struct View {
            u8 reserved000[0xe70] = {};
            u8 texture[0x1600 - 0xe70] = {}; // +0xe70: a texture sampler
        };
        static_assert(sizeof(View) == 0x1600);

        u8 reserved00[8] = {};
        ColorCopyFluidFlag flags = ColorCopyFluidFlag::None;  // +0x08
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
    agl::ShaderProgramArchive secondPrograms;          // +0x0858: the second copy's (invert_alpha)
    u8 reserved08e0[0x988 - 0x8e0] = {};
    u32 localShadowViewCount = 0;                      // +0x0988
    u8 reserved098c[4] = {};
    LocalShadowView* pLocalShadowViews = nullptr;      // +0x0990
    u32 secondLocalShadowViewCount = 0;                // +0x0998
    u8 reserved099c[4] = {};
    SecondLocalShadowView* pSecondLocalShadowViews = nullptr;   // +0x09a0
    u8 reserved09a8[0x58] = {};
    void* pSkyModel = nullptr;                         // +0x0a00: null: none
    u8 reserved0a08[8] = {};
    void* pCubeSkyModel = nullptr;                     // +0x0a10: drawn alone into some of the cubes
    u8 reserved0a18[0x90] = {};
    void* pSecondCubeModel = nullptr;                  // +0x0aa8: drawn for the second kind of event
    u8 reserved0ab0[0x48] = {};
    union {
        CameraAlpha* pCameraAlpha = nullptr;           // +0x0af8
        CameraAlphaRenderer* pCameraAlphaRenderer;     // (the same object)
    };
    CellDraw* pCellDraw = nullptr;                     // +0x0b00
    AfterEffectDepth* pFirst = nullptr;                // +0x0b08: drawn first
    BakeLightDraw* pBakeLights = nullptr;                 // +0x0b10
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
    EndTargets* pEndTargets = nullptr;                 // +0x0b58
    TexturePart* pTexturePart = nullptr;               // +0x0b60
    Fluid* pFluid = nullptr;                           // +0x0b68
    MapFrame* pMapFrame = nullptr;                     // +0x0b70
    StatePart* pState = nullptr;                      // +0x0b78: a state is set before the draws
    SceneDispatchSource* pDispatchSource = nullptr;    // +0x0b80
    Values* pValues = nullptr;                         // +0x0b88
    u8 reserved0b90[8] = {};
    Result* pResult = nullptr;                         // +0x0b98
    EnvLightScene* pLights = nullptr;                  // +0x0ba0: the scene's lights
    LocalShadows* pLocalShadows = nullptr;             // +0x0ba8
    u8 reserved0bb0[8] = {};
    TexturePairs* pPairs = nullptr;                    // +0x0bb8
    u8 reserved0bc0[0x10] = {};
    NoiseTextureSet* pNoises = nullptr;                // +0x0bd0
    SampledViews* pSampledViews = nullptr;             // +0x0bd8
    void* pUnk0be0 = nullptr;                          // +0x0be0: an argument of the end object's draw
    u8 reserved0be8[8] = {};
    void* pCubeMaps = nullptr;                         // +0x0bf0
    u8 reserved0bf8[8] = {};
    SceneShadingAnalyzer* pExposure = nullptr;         // +0x0c00
    ScreenSpaceShadow* pScreenSpaceShadow = nullptr;                // +0x0c08
    OptionalPart* pOptional = nullptr;                 // +0x0c10: null: none
    SnapshotPass* pLast = nullptr;                           // +0x0c18: drawn last; the snapshots
    ViewTextures* pViewTextures = nullptr;             // +0x0c20: null: none
    Ssao* pSsao = nullptr;                             // +0x0c28: null: none
    DeferredLighting* pLighting = nullptr;             // +0x0c30
    Stars* pStars = nullptr;                           // +0x0c38
    EndObject* pEnd = nullptr;                         // +0x0c40
    u8 reserved0c48[8] = {};
    EnvVolumeFog* pVolumeFog = nullptr;                // +0x0c50
    WaterSim* pWater = nullptr;                        // +0x0c58
    ClosestSurfaces* pMiddle = nullptr;                           // +0x0c60: the closest surfaces too
    BlurTextureDraw* pTextures = nullptr;              // +0x0c68
    u8 reserved0c70[0x10] = {};
    GpuCull* pCull = nullptr;                          // +0x0c80
    Copy* pCopy = nullptr;                             // +0x0c88
    u8 reserved0c90[8] = {};
    Sky* pSky = nullptr;                               // +0x0c98
    Sky* pFrameSky = nullptr;                          // +0x0ca0: the per-frame copy
    MiddleTexturePart* pMiddleTextures = nullptr;      // +0x0ca8: null: none
    Copy* pSecondCopy = nullptr;                       // +0x0cb0
    u8 reserved0cb8[8] = {};
    LocalShadowManager* pSecondLocalShadows = nullptr; // +0x0cc0
    EnvLightScene* pSecondLights = nullptr;            // +0x0cc8: the second scene's
    u8 reserved0cd0[0x10] = {};
    SceneDispatchSource* pFogSource = nullptr;         // +0x0ce0: the same of the fog of type 3
    Result* pSecondResult = nullptr;                   // +0x0ce8
    u8 reserved0cf0[0x38] = {};
    Settings* pSettings = nullptr;                     // +0x0d28
    u8 reserved0d30[0x80] = {};
    f32 cubeBakeLightScale = 0.0f;                     // +0x0db0
    u8 reserved0db4[0x18] = {};
    f32 wetness = 0.0f;                                // +0x0dcc: above 0: the wet mask is drawn
    u8 reserved0dd0[0x50] = {};
    u64 switches = 0;                                  // +0x0e20
    ColorCopyListOption listOptions = ColorCopyListOption::None;  // +0x0e28
    u8 reserved0e2c[4] = {};
    ColorCopyCaptureFlag captureFlags = ColorCopyCaptureFlag::None;  // +0x0e30: the debug capture's
    ColorCopyDebugFlag debugFlags = ColorCopyDebugFlag::None;  // +0x0e34
    u8 reserved0e38[0x10] = {};
    void* pSkyModelDraw = nullptr;                     // +0x0e48
    u8 reserved0e50[0x15] = {};
    u8 startFrames = 0;                                // +0x0e65: counts to 5, then a switch is set
    u8 reserved0e66[0xe70 - 0xe66] = {};
    f32 fade = 0.0f;                                   // +0x0e70: (the name is a guess)
    f32 cubeSkyScale = 0.0f;                           // +0x0e74
    u8 reserved0e78[0x1170 - 0xe78] = {};
    agl::DynamicTexture* pCaptureTexture = nullptr;    // +0x1170: the captured picture
    u8 reserved1178[0x11d8 - 0x1178] = {};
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
    u8 reserved1589[3] = {};
    u32 captureCount = 0;                              // +0x158c: the frames the captured picture is shown
    u32 captureFrame = 0;                              // +0x1590: those shown
    u32 nextCaptureCount = 0;                          // +0x1594: the next capture's count, when hasNextCaptureCount
    u8 hasNextCaptureCount = 0;                        // +0x1598

    static constexpr s32 Phase_Start = 0;
    static constexpr s32 Phase_SunOcclusion = 8;
    static constexpr s32 Phase_Shadows = 9;
    static constexpr s32 Phase_Lights = 0xc;
    static constexpr s32 Phase_AfterOpaque = 0x10;
    static constexpr s32 Phase_EndStart = 0;   // of DrawEnd
    static constexpr s32 Phase_EndTarget = 1;
    static constexpr s32 Phase_EndFog = 2;
    static constexpr s32 Phase_EndFree = 3;


    /// The passes of a phase, by the event's kind; true (pass_scene_pipeline_entry)
    GUEST_REPLACE(pass_scene_pipeline_entry) bool DrawScenePhase(const ColorCopyEvent& event);
    /// The passes of a phase of a view's event (pass_scene_pipeline)
    void DrawPhase(const ColorCopyEvent& event);
    /// The passes of a phase of the second kind's event: its local shadows, the fog's half depth and reduce prepass at
    /// the lights' phase, the surfaces' default texture at the shadows' (pass_scene_second_phase)
    GUEST_REPLACE(pass_scene_second_phase) void DrawSecondPhase(const ColorCopyEvent& event);    /// The compute work before the scene, and the passes it needs (pass_vegetation_compute)
    void Prepare(const ColorCopyEvent& event);
    /// What the scene adds to a face of an environment cube; true (scene_listener_draw)
    GUEST_REPLACE(scene_listener_draw) bool DrawCubeFace(const CubeFaceDrawEvent& event);
    /// The passes after the translucent models (pass_vrs_bilateral)
    void DrawEnd(const ColorCopyEvent& event);
    /// (pass_copy_color_buffer)
    void Handle(const ColorCopyEvent& event);

private:
    void PrepareView(const ColorCopyEvent& event);
    void PrepareMiddle(const ColorCopyEvent& event);
    void DispatchFoliage(agl::DrawHolder& holder, RmViewRecord& view);
    void DrawView(const ColorCopyEvent& event);
    void DrawMiddle(const ColorCopyEvent& event);
    void DrawCapture(const ColorCopyEvent& event);
    void EndView(const ColorCopyEvent& event);
    void DrawSecond(const ColorCopyEvent& event);
    void CopyTarget(Copy& copy, const ColorCopyEvent& event, u32 viewSlot);
    void MakeResult(const ColorCopyEvent& event);
    bool GetSwitch(u32 switchBit, u32 debugBit) const;
    bool UsesCompute(ColorCopyListOption option) const {
        const ColorCopyListOption both = ColorCopyListOption::Compute | option;
        return (listOptions & both) == both;
    }
    void DrawStart(const ColorCopyEvent& event);
    void DrawStartCompute(const ColorCopyEvent& event, agl::DrawHolder& compute);
    void DrawFluid(agl::DrawHolder& holder, agl::DrawHolder& compute, RmViewRecord& view);
    /// scene_cull_gate
    void Cull(agl::DrawHolder& holder, agl::DrawHolder& compute, RmViewRecord& view);
    void SetFluidTexture(RmViewRecord& view) const;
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
    void DrawEndStart(const ColorCopyEvent& event);
    void DrawEndTarget(const ColorCopyEvent& event);
    void DrawEndFog(const ColorCopyEvent& event);
    void DrawEndFree(const ColorCopyEvent& event);
    void DrawEndSecond(const ColorCopyEvent& event);
    void FreeEndTextures(RmViewRecord& view);
    void DrawIndirectModels(const ColorCopyEvent& event);
};
static_assert(NN_OFFSETOF(ColorCopyPass, pCellDraw) == 0xb00);
static_assert(NN_OFFSETOF(ColorCopyPass, pEndTargets) == 0xb58);
static_assert(NN_OFFSETOF(ColorCopyPass, pSecondLocalShadows) == 0xcc0);
static_assert(NN_OFFSETOF(ColorCopyPass, fade) == 0xe70);
static_assert(NN_OFFSETOF(ColorCopyPass, pRequests) == 0xb40);
static_assert(NN_OFFSETOF(ColorCopyPass, pCubeMaps) == 0xbf0);
static_assert(NN_OFFSETOF(ColorCopyPass, pFrameSky) == 0xca0);
static_assert(NN_OFFSETOF(ColorCopyPass, startFrames) == 0xe65);
static_assert(NN_OFFSETOF(ColorCopyPass, foliageCullingEvent) == 0x11d8);
static_assert(NN_OFFSETOF(ColorCopyPass, surfaceEvent) == 0x1248);
static_assert(NN_OFFSETOF(ColorCopyPass, secondPrograms) == 0x858);
static_assert(NN_OFFSETOF(ColorCopyPass, pCameraAlpha) == 0xaf8);
static_assert(NN_OFFSETOF(ColorCopyPass, pCubeSkyModel) == 0xa10);
static_assert(NN_OFFSETOF(ColorCopyPass, pSecondCubeModel) == 0xaa8);
static_assert(NN_OFFSETOF(ColorCopyPass, cubeBakeLightScale) == 0xdb0);
static_assert(NN_OFFSETOF(ColorCopyPass, cubeSkyScale) == 0xe74);
static_assert(NN_OFFSETOF(ColorCopyPass, pBakeLights) == 0xb10);
static_assert(NN_OFFSETOF(ColorCopyPass, pTexturePart) == 0xb60);
static_assert(NN_OFFSETOF(ColorCopyPass, pState) == 0xb78);
static_assert(NN_OFFSETOF(ColorCopyPass, pValues) == 0xb88);
static_assert(NN_OFFSETOF(ColorCopyPass, pResult) == 0xb98);
static_assert(NN_OFFSETOF(ColorCopyPass, pLights) == 0xba0);
static_assert(NN_OFFSETOF(ColorCopyPass, pPairs) == 0xbb8);
static_assert(NN_OFFSETOF(ColorCopyPass, pOptional) == 0xc10);
static_assert(NN_OFFSETOF(ColorCopyPass, pEnd) == 0xc40);
static_assert(NN_OFFSETOF(ColorCopyPass, pTextures) == 0xc68);
static_assert(NN_OFFSETOF(ColorCopyPass, pCopy) == 0xc88);
static_assert(NN_OFFSETOF(ColorCopyPass, pSecondCopy) == 0xcb0);
static_assert(NN_OFFSETOF(ColorCopyPass, pSecondLights) == 0xcc8);
static_assert(NN_OFFSETOF(ColorCopyPass, pSecondResult) == 0xce8);
static_assert(NN_OFFSETOF(ColorCopyPass, pFogSource) == 0xce0);
static_assert(NN_OFFSETOF(ColorCopyPass, switches) == 0xe20);
static_assert(NN_OFFSETOF(ColorCopyPass, captureFlags) == 0xe30);
static_assert(NN_OFFSETOF(ColorCopyPass, pCaptureTexture) == 0x1170);
static_assert(NN_OFFSETOF(ColorCopyPass, captureCount) == 0x158c);
static_assert(NN_OFFSETOF(ColorCopyPass, hasNextCaptureCount) == 0x1598);
static_assert(NN_OFFSETOF(ColorCopyPass, pLocalShadowViews) == 0x990);
static_assert(NN_OFFSETOF(ColorCopyPass, secondLocalShadowViewCount) == 0x998);
static_assert(NN_OFFSETOF(ColorCopyPass, pSecondLocalShadowViews) == 0x9a0);
static_assert(NN_OFFSETOF(ColorCopyPass, pSkyModel) == 0xa00);
static_assert(NN_OFFSETOF(ColorCopyPass, pDepthSources) == 0xb28);
static_assert(NN_OFFSETOF(ColorCopyPass, pLocalShadows) == 0xba8);
static_assert(NN_OFFSETOF(ColorCopyPass, pNoises) == 0xbd0);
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
