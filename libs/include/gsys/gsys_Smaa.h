#pragma once

#include "engine/engine_Boundary.h"
#include "agl/agl_DrawHolder.h"
#include "agl/agl_DynamicTextureAllocator.h"
#include "nn/types.h"

// The compute version of the anti-aliasing (SMAA): edges, blend weights, blending

namespace agl {
struct Viewport;
struct TextureSamplerData;
class RenderBuffer;
}  // namespace agl

namespace gsys {

struct RmViewRecord;
struct SmaaGraphicsArguments;
struct UpscaleArguments;

/// The programs of the compute passes and the memory they share
struct SmaaPrograms {
    static constexpr usize ProgramSize = 0xa0;

    struct GroupSize {
        u16 x = 1;
        u16 y = 1;
    };

    u8 edge[ProgramSize] = {};               // +0x000: the NVN programs
    u8 weights[ProgramSize] = {};            // +0x0a0
    u8 blend[ProgramSize] = {};              // +0x140
    u8 blendFlagged[ProgramSize] = {};       // +0x1e0
    u8 blendFlaggedRgb9e5f[ProgramSize] = {};  // +0x280: for RGB9E5F
    GroupSize edgeGroup;                     // +0x320
    GroupSize blendGroup;                    // +0x324
    GroupSize blendFlaggedGroup;             // +0x328
    GroupSize blendFlaggedRgb9e5fGroup;        // +0x32c
    u8 reserved330[0x3b8 - 0x330] = {};
    u64 lookupTexture = 0;                   // +0x3b8: a texture handle
    u8 reserved3c0[0x470 - 0x3c0] = {};
    u64 argumentAddress = 0;                 // +0x470: the edge count: a block and a dispatch's arguments
    u64 argumentSize = 0;                    // +0x478
};
static_assert(NN_OFFSETOF(SmaaPrograms, blendFlaggedRgb9e5f) == 0x280);
static_assert(NN_OFFSETOF(SmaaPrograms, edgeGroup) == 0x320);
static_assert(NN_OFFSETOF(SmaaPrograms, lookupTexture) == 0x3b8);
static_assert(NN_OFFSETOF(SmaaPrograms, argumentAddress) == 0x470);

/// One quality's networks and programs
struct SmaaNetwork {
    static constexpr u32 Kind_FirstCompute = 5;   // kinds 5 and 6 run the compute passes
    static constexpr u32 ComputeKinds = 2;

    u32 kind = 0;                    // +0x0000
    u8 reserved0004[0x468 - 4] = {};
    SmaaPrograms programs;           // +0x0468
    u8 reserved08e8[0x2a30 - 0x468 - sizeof(SmaaPrograms)] = {};
    s32 colorSampler = 0;            // +0x2a30: sampler ids
    u8 reserved2a34[0x2b08 - 0x2a34] = {};
    s32 linearSampler = 0;           // +0x2b08
    u8 reserved2b0c[0x2c18 - 0x2b0c] = {};
    const void* pDevice = nullptr;   // +0x2c18: the NVNdevice

    /// The version with draws (smaa_graphics)
    GUEST_CALL(smaa_graphics) void DrawGraphics(void* pCommands, const SmaaGraphicsArguments& arguments);
    bool HasCompute() const { return kind - Kind_FirstCompute < ComputeKinds; }
};
static_assert(NN_OFFSETOF(SmaaNetwork, programs) == 0x468);
static_assert(NN_OFFSETOF(SmaaNetwork, colorSampler) == 0x2a30);
static_assert(NN_OFFSETOF(SmaaNetwork, linearSampler) == 0x2b08);
static_assert(NN_OFFSETOF(SmaaNetwork, pDevice) == 0x2c18);

/// One of the networks that upscale, seen as what chooses its call (the other views of the same object: SmaaNetwork)
struct UpscaleNetwork {
    enum Kind : u32 { Kind_Fixed = 1, Kind_Variable = 2, Kind_VariableLight = 3 };
    static constexpr u32 KindCount = 3;

    Kind GetKind() const;
    GUEST_CALL(ndsr_network_run_kind1) void RunFixed(void* pCommands, const UpscaleArguments& arguments);
    GUEST_CALL(ndsr_network_run_kind2) void RunVariable(void* pCommands, const UpscaleArguments& arguments);
    /// The host's upscaler, or the game's
    void RunVariableLight(void* pCommands, const UpscaleArguments& arguments);

    u8 reserved000[0x997] = {};
    u8 kindBits = 0;   // +0x997: the kind's number, from bit 4 on
};
static_assert(NN_OFFSETOF(UpscaleNetwork, kindBits) == 0x997);

/// Texture ids for the passes' own views, given out in turn
struct SmaaTextureIds {
    static constexpr s32 Count = 12;

    u8 reserved00[0xe0] = {};
    s32 ids[Count] = {};   // +0xe0
    u32 next = 0;          // +0x110

    s32 Take();
};
static_assert(NN_OFFSETOF(SmaaTextureIds, next) == 0x110);

struct SmaaRenderer {
    static constexpr u32 NetworkCount = 3;

    struct Table {
        SmaaNetwork* pNetworks[NetworkCount] = {};
        SmaaTextureIds* pTextureIds = nullptr;   // +0x18
    };

    u8 reserved00[8] = {};
    /// What is set for a network
    struct Entry {
        u8 reserved00[8] = {};
        u8 isDithered = 0;       // +0x08: of the variable kind (the name is a guess)
        f32 sharpening = 0.0f;   // +0x0c: (the name is a guess)
        s32 config = 0;          // +0x10: the network's configuration
        f32 scale = 1.0f;        // +0x14
        u8 isUpscaled = 0;       // +0x18: the network runs
    };
    static_assert(sizeof(Entry) == 0x1c);

    Table* pTable = nullptr;         // +0x08
    u32 quality = 0;                 // +0x10
    Entry entries[NetworkCount] = {};   // +0x14

    struct Size {
        s32 width;
        s32 height;
    };
    /// The anti-aliased picture of the colour texture (pass_smaa_edge).
    void Draw(agl::DrawHolder& holder, agl::DynamicTexture& color, Size size, agl::DynamicTexture& output, Size offset,
              u32 drawFlags);

    /// The same into a texture in between, then by the network into the output (pass_smaa_output). viewSize: may be 0
    void DrawUpscaled(agl::DrawHolder& holder, agl::DynamicTexture& color, Size size, agl::DynamicTexture& output, Size outputSize,
                      Size viewSize);

    /// At the entry's scale: by the upscaler when the sizes differ (ndsr_stage_pass)
    void DrawScaled(agl::DrawHolder& holder, agl::DynamicTexture& color, Size size, agl::DynamicTexture& output, Size outputSize,
                    Size offset);

    static constexpr u32 DrawFlag_Flagged = 1u << 0;   // the blending takes its flagged program ...
    static constexpr u32 DrawFlag_Barrier = 1u << 0;   // ... and a barrier follows

private:
    void DrawTo(agl::DrawHolder& holder, agl::DynamicTexture& color, Size size, agl::DynamicTexture& output, Size outputSize,
                Size offset);
    const Entry& GetEntry() const { return entries[quality < NetworkCount ? quality : 0u]; }
    SmaaNetwork& GetNetwork() const { return *pTable->pNetworks[quality < NetworkCount ? quality : 0u]; }
    void DrawCompute(agl::DrawHolder& holder, agl::DynamicTexture& color, Size size, agl::DynamicTexture& output, Size offset,
                     u32 drawFlags);
    void DrawGraphics(agl::DrawHolder& holder, agl::DynamicTexture& color, Size size, agl::DynamicTexture& output, Size offset,
                      u32 drawFlags);
};
static_assert(NN_OFFSETOF(SmaaRenderer, pTable) == 0x8);
static_assert(NN_OFFSETOF(SmaaRenderer, quality) == 0x10);
static_assert(NN_OFFSETOF(SmaaRenderer, entries) == 0x14);

/// The layer's anti-aliasing: the colour texture into the buffer's, over the viewport (ndsr_layer_draw)
struct SmaaLayer {
    struct Target {
        agl::DynamicTexture* pColor = nullptr;
        agl::RenderBuffer* pBuffer = nullptr;
        const agl::Viewport* pViewport = nullptr;
    };

    u8 reserved000[0x2f8] = {};
    SmaaRenderer* pRenderer = nullptr;   // +0x2f8

    GUEST_REPLACE(ndsr_layer_draw) void Draw(agl::DrawHolder& holder, const Target& target);
};
static_assert(NN_OFFSETOF(SmaaLayer, pRenderer) == 0x2f8);

/// The anti-aliasing's settings and its textures, by view
struct SmaaSettings {
    static constexpr u32 Flag_History = 1u << 0;
    static constexpr u32 Flag_SecondHistory = 1u << 1;
    static constexpr u32 Flag_Unk2 = 1u << 2;

    struct View {
        u8 reserved000[0x100] = {};
        void* pSecondHistory = nullptr;   // +0x100
        void* pHistory = nullptr;         // +0x108
        u8 reserved110[0x10] = {};
        void* pUnk120 = nullptr;          // +0x120
        u8 reserved128[0x18] = {};
    };
    static_assert(sizeof(View) == 0x140);

    u8 reserved000[0x1c0] = {};
    u32 viewCount = 0;      // +0x1c0
    u8 reserved1c4[4] = {};
    View* pViews = nullptr; // +0x1c8
    u8 reserved1d0[0x278 - 0x1d0] = {};
    u32 flags = 0;          // +0x278

    /// The anti-aliased colour into the buffer (smaa_draw)
    GUEST_CALL(smaa_draw) void Draw(agl::DrawHolder& holder, u32 viewSlot, agl::RenderBuffer& buffer, const agl::Viewport& viewport,
              agl::TextureSamplerData& color);
    View& GetView(u32 slot) const { return pViews[slot < viewCount ? slot : 0u]; }
};
static_assert(NN_OFFSETOF(SmaaSettings, pViews) == 0x1c8);
static_assert(NN_OFFSETOF(SmaaSettings, flags) == 0x278);

/// What the game's anti-aliasing object is given
struct SmaaInput {
    const RmViewRecord* pView = nullptr;
    void* pColor = nullptr;
    void* pLinearDepth = nullptr;
    void* pReducedDepth = nullptr;
    void* pTextureB = nullptr;
    void* pBuffer = nullptr;
    const agl::Viewport* pViewport = nullptr;
    void* pHistory = nullptr;
    void* pSecondHistory = nullptr;
    void* pUnk120 = nullptr;
    u8 isUnk2 = 0;
};

/// The game's own anti-aliasing with a history (a sead delegate: its object's method draws it)
struct GUEST_CLASS(vt_smaa_output_delegate) SmaaOutput {
    GUEST_VIRTUAL(0x0) void Draw(agl::DrawHolder& holder, SmaaInput& input);

    const void* pVirtuals = nullptr;
};

}  // namespace gsys
