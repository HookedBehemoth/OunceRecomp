#pragma once

#include "agl/agl_DrawContext.h"
#include "nn/types.h"

// The gates of a view's depth of field and bloom: whether the stage runs, which version of it, and what it is given.
// The stages themselves draw and are not ported. Offsets are the engine's; spans nobody reads are reserved.

namespace gsys {

/// A texture as the stages hold it (engine layout over the fields read)
struct PostTexture {
    u8 reserved00[0xb8] = {};
    u8 format = 0;                       // +0xb8
};
static_assert(NN_OFFSETOF(PostTexture, format) == 0xb8);

/// The render buffer's targets (engine layout over the fields read)
struct PostDepthTarget {
    u8 reserved00[0x18] = {};
    const void* pDepth = nullptr;        // +0x18

    const u8* GetInfo() const { return reserved00 + 8; }
};
struct PostRenderBuffer {
    u8 reserved00[0x20] = {};
    const PostDepthTarget* pDepthTarget = nullptr;   // +0x20
};
static_assert(NN_OFFSETOF(PostDepthTarget, pDepth) == 0x18);
static_assert(NN_OFFSETOF(PostRenderBuffer, pDepthTarget) == 0x20);

// ---- Depth of field ---------------------------------------------------------------------------------------------

struct DofViewParam {
    u8 reserved00[0x758] = {};
};

/// What the first version's draw takes (filled by InitDraw)
struct DofDraw {
    u8 reserved00[0x38] = {};
};

struct DofStage {
    static constexpr s32 Type_Final = 0;
    static constexpr s32 Type_Other = 1;

    /// Draws the view's depth of field, when it is on for it. `unk30` is what is drawn over when not zero; the flags'
    /// bit 0 counts.
    void Draw(agl::JobHolder& holder, u32 view, const PostRenderBuffer& buffer, const void* pTexture, u32 unkFlagA,
              u32 unkFlagB, u32 unkFlagC, f32 nearZ, f32 farZ);

    u8 reserved0000[8] = {};
    u32 viewMask = 0;                    // +0x0008: bit v: on for view v
    u8 reserved000c[0xc] = {};
    u32 contextMask = 0;                 // +0x0018: view & it is the view's context
    u8 reserved001c[0x59c] = {};
    u32 viewParamCount = 0;              // +0x05b8: a view at or past it takes the first
    u8 reserved05bc[4] = {};
    const DofViewParam* pViewParams = nullptr;   // +0x05c0
    u32 contextCount = 0;                // +0x05c8: a context at or past it takes the first
    u8 reserved05cc[4] = {};
    void* const* ppContexts = nullptr;   // +0x05d0
    u8 reserved05d8[0x1e8] = {};
    s32 type = 0;                        // +0x07c0: Type_*; any other draws nothing
    u8 reserved07c4[0x91c] = {};
    u8 enabled = 0;                      // +0x10e0: 1
    u8 reserved10e1[0x197] = {};
    u8 other[8] = {};                    // +0x1278: the other version's object

private:
    // Engine functions, not ported: the first version's set-up and draw, the other version's draw
    void InitDraw(DofDraw* pDraw, u32 view, const DofViewParam& param, void* pContext, const PostRenderBuffer& buffer,
                  const void* pTexture, bool flagA, bool flagB, bool flagC, f32 nearZ, f32 farZ);
    void DrawFinal(agl::JobHolder& holder, const DofDraw& draw);
    static void DrawOther(void* pOther, agl::JobHolder& holder, u32 view, const PostRenderBuffer& buffer, bool flagC,
                          f32 nearZ, f32 farZ);
};
static_assert(NN_OFFSETOF(DofStage, viewMask) == 0x8);
static_assert(NN_OFFSETOF(DofStage, contextMask) == 0x18);
static_assert(NN_OFFSETOF(DofStage, viewParamCount) == 0x5b8);
static_assert(NN_OFFSETOF(DofStage, ppContexts) == 0x5d0);
static_assert(NN_OFFSETOF(DofStage, type) == 0x7c0);
static_assert(NN_OFFSETOF(DofStage, enabled) == 0x10e0);
static_assert(NN_OFFSETOF(DofStage, other) == 0x1278);

/// The graphics system's flags word (bit 1: the depth barrier also invalidates the L2 cache; gsys_SunShadow.h's
/// GetGraphicsSystemFlags)
u32 GetGraphicsSystemFlags();

// ---- Bloom --------------------------------------------------------------------------------------------------------

/// What the bloom's draws take (0x38 bytes)
struct BloomDrawArg {
    const PostRenderBuffer* pBuffer = nullptr;   // +0x00
    u64 unk08 = 0;                       // +0x08: the view's +0x528
    u64 unk10 = 0;                       // +0x10
    const PostTexture* pTexture = nullptr;       // +0x18
    u8 isOtherFormat = 0;                // +0x20: 1 with a texture whose format is not one of 0x5a..0x5e
    u8 reserved21[7] = {};
    const void* pBufferInfo = nullptr;   // +0x28: in the buffer's depth target
    const void* pLightShaft = nullptr;   // +0x30: the light shaft's target; null: not drawn over it
};
static_assert(sizeof(BloomDrawArg) == 0x38);

/// The view the bloom is drawn for (engine layout over the fields read)
struct BloomView {
    u8 reserved000[8] = {};
    u8 index = 0;                        // +0x008
    u8 reserved009[0x517] = {};
    const PostRenderBuffer* pBuffer = nullptr;   // +0x520
    u64 unk528 = 0;                      // +0x528
};
static_assert(NN_OFFSETOF(BloomView, pBuffer) == 0x520);
static_assert(NN_OFFSETOF(BloomView, unk528) == 0x528);

struct BloomContext {
    u8 reserved000[0x590] = {};
    u8 useLightShaft = 0;                // +0x590: 1
};

/// The bloom's object
struct Bloom {
    u8 reserved000[8] = {};
    u32 viewMask = 0;                    // +0x008: bit v: on for view v
    u8 reserved00c[0xc] = {};
    u32 contextMask = 0;                 // +0x018
    u8 reserved01c[0x5f4] = {};
    u32 contextCount = 0;                // +0x610: a context at or past it takes the first
    u8 reserved614[4] = {};
    const BloomContext* const* ppContexts = nullptr;   // +0x618
    u8 reserved620[0x1e8] = {};
    u8 enabled = 0;                      // +0x808: 1

    /// The two versions of the draw (engine functions, not ported)
    void DrawDetect(agl::JobHolder& holder, u32 view, const BloomDrawArg& arg, u32 unk);
    void DrawOther(agl::JobHolder& holder, u32 view, const BloomDrawArg& arg);
};
static_assert(NN_OFFSETOF(BloomContext, useLightShaft) == 0x590);
static_assert(NN_OFFSETOF(Bloom, contextCount) == 0x610);
static_assert(NN_OFFSETOF(Bloom, enabled) == 0x808);

/// The light shaft's object
struct LightShaftContext {
    u8 reserved00[0x18] = {};
    u8 enabled = 0;                      // +0x18: 1
};
struct LightShaftTarget {
    u8 reserved000[0x430] = {};
};
struct LightShaftView {
    u8 reserved0000[0x12b4] = {};
    s32 current = 0;                     // +0x12b4: the current target
    u8 reserved12b8[0x138] = {};

    /// Target k begins at +0x430 * k; what the bloom takes lies 0x1f8 into it.
    const u8* GetCurrentTarget() const { return reinterpret_cast<const u8*>(this) + sizeof(LightShaftTarget) * current + 0x1f8; }
};
struct LightShaft {
    u8 reserved000[0x18] = {};
    u32 contextMask = 0;                 // +0x018
    u8 reserved01c[0x2c4] = {};
    u32 viewCount = 0;                   // +0x2e0: a view at or past it takes the first
    u8 reserved2e4[4] = {};
    const LightShaftView* pViews = nullptr;   // +0x2e8
    u32 contextCount = 0;                // +0x2f0
    u8 reserved2f4[4] = {};
    const LightShaftContext* const* ppContexts = nullptr;   // +0x2f8
};
static_assert(sizeof(LightShaftView) == 0x13f0);
static_assert(NN_OFFSETOF(LightShaftView, current) == 0x12b4);
static_assert(NN_OFFSETOF(LightShaft, viewCount) == 0x2e0);
static_assert(NN_OFFSETOF(LightShaft, ppContexts) == 0x2f8);

struct PostStageOptions {
    u8 reserved000[0x8e0] = {};
    u8 enableBloom = 0;                  // +0x8e0: 1
    u8 reserved8e1[0x3f] = {};
    u8 enableLightShaft = 0;             // +0x920: 1
    u8 reserved921[0x1f] = {};
    u8 enableBloomDetect = 0;            // +0x940: 1
};
static_assert(NN_OFFSETOF(PostStageOptions, enableLightShaft) == 0x920);
static_assert(NN_OFFSETOF(PostStageOptions, enableBloomDetect) == 0x940);

/// The bloom's gate (the pipeline's object at +0x19e8, over the fields the gate reads)
struct BloomStage {
    static constexpr u32 Flag_NoDetect = 1u << 0;
    static constexpr u32 Flag_ForceDetect = 1u << 1;

    u8 reserved00[8] = {};
    const PostStageOptions* pOptions = nullptr;   // +0x08
    u8 reserved10[0x40] = {};
    u8 detectReady = 0;                  // +0x50: bit 0
    u8 reserved51[7] = {};
    u32 flags = 0;                       // +0x58: Flag_*
    u8 reserved5c[4] = {};
    Bloom* pBloom = nullptr;             // +0x60
    u8 reserved68[0x10] = {};
    const LightShaft* pLightShaft = nullptr;   // +0x78
    u8 reserved80[8] = {};
    const void* pDetect = nullptr;       // +0x88

    /// Draws the view's bloom, when it is on for it, over the light shaft's target when that is on too.
    void Draw(agl::JobHolder& holder, const BloomView& view, const PostTexture* pTexture);

private:
    const void* GetLightShaftTarget(u32 view) const;
    bool IsDetectUsed() const;
};
static_assert(NN_OFFSETOF(BloomStage, pBloom) == 0x60);
static_assert(NN_OFFSETOF(BloomStage, pDetect) == 0x88);

}  // namespace gsys
