#pragma once

#include "engine/engine_Boundary.h"
#include "agl/agl_Draw.h"
#include "agl/agl_DrawHolder.h"
#include "agl/agl_DrawRecord.h"
#include "agl/agl_DynamicTextureAllocator.h"
#include "agl/agl_RenderTarget.h"
#include "agl/agl_TextureSampling.h"
#include "sead/sead_Frustum.h"

namespace gsys {

struct ViewBlockOwnerBase;   // gsys_ViewBlockShapeItem.h

struct ViewItemRenderer;

/// How much of each light can be seen: points drawn into small textures, against the depth
struct LensFlareOcclusion {
    /// A texel drawn to, and its copy in linear memory, which the flares sample (its fields, and a view's, made in heap
    /// memory by Construct)
    struct Result {
        agl::TextureData* pShown = nullptr;   // +0x000
        agl::TextureData* pDrawn = nullptr;   // +0x008
        agl::GPUMemAddress shownMemory;       // +0x010
        agl::GPUMemAddress drawnMemory;       // +0x030
        agl::TextureSamplerData sampler;      // +0x050: of pShown
        agl::TargetData target;               // +0x148: pDrawn

        void Construct();
    };
    static_assert(NN_OFFSETOF(Result, sampler) == 0x50);
    static_assert(NN_OFFSETOF(Result, target) == 0x148);
    static_assert(NN_OFFSETOF(Result, target.texture) == 0x150);
    static_assert(sizeof(Result) == 0x250);

    struct View {
        /// Its block's members, in order (WriteBlock)
        enum Member : s32 {
            Member_Rows0, Member_Rows1, Member_Rows2, Member_Unk128, Member_Near, Member_Range, Member_Aspect,
            Member_Unka4, Member_Unkac, Member_Unk138, Member_Unk13c, Member_Unk140, Member_Unk144, Member_Unk14c,
            Member_Unk150, Member_Unk148,
        };

        agl::UniformBlock block;
        nn::util::Float4 rows0[3] = {};  // +0x088
        nn::util::Float4 rows1[3] = {};  // +0x0b8
        nn::util::Float4 rows2[4] = {};  // +0x0e8
        u8 unk128[0x10] = {};            // +0x128
        f32 unk138 = 0.0f;               // +0x138
        f32 unk13c = 0.0f;               // +0x13c
        f32 unk140 = 0.0f;               // +0x140
        f32 unk144 = 0.0f;               // +0x144
        f32 unk148 = 0.0f;               // +0x148
        f32 unk14c = 0.0f;               // +0x14c
        f32 unk150 = 0.0f;               // +0x150
        u8 cleared154[0x18] = {};        // +0x154: by Initialize
        u8 reserved16c[4] = {};
        sead::Frustum frustum;           // +0x170: the view's
        agl::TextureSamplerData depth;   // +0x3e0
        agl::Viewport viewport;          // +0x4d8
        agl::RenderBuffer buffer;        // +0x500
        s32 resultCount = 0;             // +0x568
        u8 reserved56c[4] = {};
        Result* pResults = nullptr;      // +0x570

        void Construct();
        /// Its block (the other views' share the first one's layout), the depth's sampler, the results and their targets
        void Initialize(const agl::UniformBlock* pFirstBlock, sead::Heap* pHeap);

    private:
        void ClearTargets();
        void AllocateResults(sead::Heap* pHeap);
        void MakeDrawnTexture(Result& result, sead::Heap* pHeap);
        void MakeShownTexture(Result& result, sead::Heap* pHeap);
    };
    static_assert(NN_OFFSETOF(View, rows2) == 0xe8);
    static_assert(NN_OFFSETOF(View, unk128) == 0x128);
    static_assert(NN_OFFSETOF(View, unk150) == 0x150);
    static_assert(NN_OFFSETOF(View, frustum) == 0x170);
    static_assert(NN_OFFSETOF(View, frustum.nearZ) == 0x338);
    static_assert(NN_OFFSETOF(View, frustum.aspect) == 0x344);
    static_assert(NN_OFFSETOF(View, frustum.flags) == 0x3d8);
    static_assert(NN_OFFSETOF(View, depth) == 0x3e0);
    static_assert(NN_OFFSETOF(View, viewport) == 0x4d8);
    static_assert(NN_OFFSETOF(View, buffer) == 0x500);
    static_assert(NN_OFFSETOF(View, resultCount) == 0x568);
    static_assert(NN_OFFSETOF(View, pResults) == 0x570);
    static_assert(sizeof(View) == 0x578);

    /// What is drawn for a light: points in a spiral over a disc
    struct Points {
        /// A point as the shader reads it: how far out it lies, and its angle
        struct Vertex {
            f32 radius;
            f32 sine;
            f32 cosine;
        };
        static constexpr s32 Capacity = 0x100;

        s32 capacity = 0;                    // +0x000
        f32 weightScale = 0.0f;              // +0x004: 1 / the sum of the points' weights
        agl::VertexArray vertices;           // +0x008
        agl::GPUMemBlockBase vertexMemory;   // +0x1e8
        agl::VertexBuffer vertexBuffer;      // +0x228
        agl::GPUMemBlockBase indexMemory;    // +0x350
        agl::IndexStream indices;            // +0x390

        /// Memory for Capacity points from the heap, filled for 8 turns
        void Initialize(f32 angle, sead::Heap* pHeap);
        /// The points in turns, the angle from one point of a turn to the next, and the buffers over them
        void Write(f32 angle, s32 count, s32 turns);

        /// One point in turns of count
        static Vertex MakePoint(f32 angle, s32 index, s32 count, s32 turns);
        /// What the shader's weights sum to over so many points, one of each angle in turn
        static f32 SumWeights(f32 angle, s32 weightCount);
    };
    static_assert(sizeof(Points::Vertex) == 0xc);
    static_assert(NN_OFFSETOF(Points, vertexMemory) == 0x1e8);
    static_assert(NN_OFFSETOF(Points, vertexBuffer) == 0x228);
    static_assert(NN_OFFSETOF(Points, indexMemory) == 0x350);
    static_assert(NN_OFFSETOF(Points, vertices) == 0x08);
    static_assert(NN_OFFSETOF(Points, indices) == 0x390);
    static_assert(sizeof(Points) == 0x3f8);

    static constexpr u8 Flag_On = 1u << 0;
    static constexpr u8 Flag_OtherBorder = 1u << 1;
    static constexpr u8 Flag_TwoTargets = 1u << 2;

    u8 reserved000[8] = {};
    u32 viewCount = 0;                   // +0x008: a view at or past it takes the first
    View* pViews = nullptr;              // +0x010
    agl::DrawState state;                // +0x018
    u8 reserved08c[1] = {};
    u8 flags = 0;                        // +0x08d: Flag_*; bits 2 and 3: the program
    u8 reserved08e[0xa4 - 0x8e] = {};
    f32 unka4 = 0.0f;                    // +0x0a4
    s32 pointTurns = 0;                  // +0x0a8
    f32 unkac = 0.0f;                    // +0x0ac: negated for a view whose depth is not reversed
    f32 pointAngle = 0.0f;               // +0x0b0: in half turns
    s32 pointCount = 0;                  // +0x0b4
    Points points;                       // +0x0b8

    View& GetView(u32 view) const { return pViews[view < viewCount ? view : 0u]; }
    /// The views and the points (lens_flare_occlusion_init)
    GUEST_REPLACE(lens_flare_occlusion_init) void Initialize(u32 newViewCount, sead::Heap* pHeap);
    /// (f_809ed4d0)
    void Draw(agl::DrawHolder& holder, u32 view, agl::RenderTarget& depth);
    /// The view's block: its rows and values, then flushed, when the occlusion is on
    GUEST_REPLACE(lens_flare_occlusion_block_write) void WriteBlock(u32 view);

private:
    void AllocateViews(s32 count, sead::Heap* pHeap);
};
static_assert(NN_OFFSETOF(LensFlareOcclusion, state) == 0x18);
static_assert(NN_OFFSETOF(LensFlareOcclusion, flags) == 0x8d);
static_assert(NN_OFFSETOF(LensFlareOcclusion, unka4) == 0xa4);
static_assert(NN_OFFSETOF(LensFlareOcclusion, unkac) == 0xac);
static_assert(NN_OFFSETOF(LensFlareOcclusion, points) == 0xb8);
static_assert(NN_OFFSETOF(LensFlareOcclusion, points.vertices) == 0xc0);
static_assert(NN_OFFSETOF(LensFlareOcclusion, points.indices) == 0x448);
static_assert(sizeof(LensFlareOcclusion) == 0x4b0);

/// A lens flare: shapes drawn over the picture
struct LensFlare {
    static constexpr u32 ShapeCount = 4;

    /// How a part looks
    struct Part {
        static constexpr s32 Blend_Add = 0;
        static constexpr s32 Blend_Over = 1;

        u8 reserved000[0x18] = {};
        s32 texture = 0;                 // +0x018: below 0: none
        u8 reserved01c[0x1c] = {};
        s32 secondTexture = 0;           // +0x038
        u8 reserved03c[0x5c] = {};
        f32 unk98 = 0.0f;                // +0x098
        u8 reserved09c[0x5c] = {};
        f32 color[4] = {};               // +0x0f8
        u8 reserved108[0x18] = {};
        s32 blend = 0;                   // +0x120: Blend_*
        u8 reserved124[0x1c] = {};
        u8 isOn = 0;                     // +0x140
        u8 reserved141[0x5f] = {};
        u8 option4 = 0;                  // +0x1a0: the program's options
        u8 reserved1a1[0x1f] = {};
        u8 option3 = 0;                  // +0x1c0
        u8 reserved1c1[0x1f] = {};
        u8 option2 = 0;                  // +0x1e0
        u8 reserved1e1[0x11f] = {};
        u8 hasOtherShape = 0;            // +0x300: 1
    };
    static_assert(NN_OFFSETOF(Part, secondTexture) == 0x38);
    static_assert(NN_OFFSETOF(Part, unk98) == 0x98);
    static_assert(NN_OFFSETOF(Part, color) == 0xf8);
    static_assert(NN_OFFSETOF(Part, blend) == 0x120);
    static_assert(NN_OFFSETOF(Part, isOn) == 0x140);
    static_assert(NN_OFFSETOF(Part, option4) == 0x1a0);
    static_assert(NN_OFFSETOF(Part, option2) == 0x1e0);
    static_assert(NN_OFFSETOF(Part, hasOtherShape) == 0x300);

    struct Parameters {
        u8 reserved000[0x2d0] = {};
        u32 partCount = 0;               // +0x2d0
        u8 reserved2d4[4] = {};
        const Part* const* ppParts = nullptr;   // +0x2d8
        u8 reserved2e0[0x48] = {};
        s32 kind = 0;                    // +0x328: the program's
    };
    static_assert(NN_OFFSETOF(Parameters, ppParts) == 0x2d8);
    static_assert(NN_OFFSETOF(Parameters, kind) == 0x328);

    struct Texture {
        u8 reserved000[0x150] = {};
        agl::TextureSamplerData sampler;   // +0x150
        u8 isLoaded = 0;                 // +0x248
        u8 reserved249[0x8f] = {};
        u8 flags = 0;                    // +0x2d8: bit 0: the other half of the shapes
    };
    static_assert(NN_OFFSETOF(Texture, isLoaded) == 0x248);
    static_assert(NN_OFFSETOF(Texture, flags) == 0x2d8);

    /// What all flares share
    struct System {
        struct Shape {
            agl::IndexStream indices;
            u8 reserved68[0x210 - sizeof(agl::IndexStream)] = {};
        };

        u8 reserved0000[0xe10] = {};
        Texture* const* ppTextures = nullptr;   // +0x0e10
        u8 reserved0e18[0x2628 - 0xe18] = {};
        Shape shapes[ShapeCount];        // +0x2628
    };
    static_assert(NN_OFFSETOF(System, ppTextures) == 0xe10);
    static_assert(NN_OFFSETOF(System, shapes) == 0x2628);

    /// A part as it is drawn
    struct Item {
        agl::TextureSamplerData* pTexture = nullptr;   // null: the part's
        agl::TextureSamplerData* pSecondTexture = nullptr;   // +0x08: null: the part's
        s32 index = 0;                   // +0x10: of the part
    };
    struct ViewBlocks {
        u32 count = 0;
        u8 reserved04[4] = {};
        agl::UniformBlock* pBlocks = nullptr;   // +0x08: of each part
    };
    struct View {
        u8 reserved000[0xb4] = {};
        u8 isOn = 0;                     // +0x0b4
        u8 reserved0b5[0x330 - 0xb5] = {};
    };

    u8 reserved000[0x60] = {};
    u8 isOn = 0;                         // +0x060: 1
    u8 reserved061[0x9f] = {};
    u32 viewCount = 0;                   // +0x100: a view at or past it takes the first
    u8 reserved104[4] = {};
    View* pViews = nullptr;              // +0x108
    u8 reserved110[8] = {};
    ViewBlockOwnerBase* pParameterObject = nullptr;   // +0x118
    u8 reserved120[0x38] = {};
    LensFlareOcclusion occlusion;        // +0x158
    u8 reserved608[0x638 - 0x158 - sizeof(LensFlareOcclusion)] = {};
    System* pSystem = nullptr;           // +0x638
    u8 reserved640[0x88] = {};
    u32 blockViewCount = 0;              // +0x6c8
    u8 reserved6cc[4] = {};
    ViewBlocks* const* ppViewBlocks = nullptr;   // +0x6d0
    s32 itemCount = 0;                   // +0x6d8
    u8 reserved6dc[4] = {};
    const Item* const* ppItems = nullptr;   // +0x6e0
    u8 reserved6e8[0x18] = {};
    agl::VertexArray vertices[ShapeCount];   // +0x700
    agl::UniformBlock* pExtraBlock = nullptr;   // +0xe80: null: none

    const View& GetView(u32 view) const { return pViews[view < viewCount ? view : 0u]; }
    /// Its parameter object as the flares' class (a view block item's owner is one too); null: it has none
    /// (lens_flare_parameters)
    GUEST_REPLACE(lens_flare_parameters) const Parameters* GetParameters() const;
    /// (f_809d0690)
    void Draw(agl::DrawHolder& holder, u32 view, agl::RenderBuffer& buffer, const agl::Viewport& viewport,
              const LensFlareOcclusion& hidden);

private:
    void DrawItem(agl::DrawHolder& holder, u32 view, const Parameters& parameters, const Item& item,
                  const LensFlareOcclusion& hidden, s32& blend);
    Texture* GetTexture(s32 index) const { return index < 0 ? nullptr : pSystem->ppTextures[index]; }
    u32 GetVariationIndex(const Part& part, s32 kind, bool hasSecond) const;
};
static_assert(NN_OFFSETOF(LensFlare, viewCount) == 0x100);
static_assert(NN_OFFSETOF(LensFlare, pParameterObject) == 0x118);
static_assert(NN_OFFSETOF(LensFlare, occlusion) == 0x158);
static_assert(NN_OFFSETOF(LensFlare, pSystem) == 0x638);
static_assert(NN_OFFSETOF(LensFlare, blockViewCount) == 0x6c8);
static_assert(NN_OFFSETOF(LensFlare, itemCount) == 0x6d8);
static_assert(NN_OFFSETOF(LensFlare, vertices) == 0x700);
static_assert(NN_OFFSETOF(LensFlare, pExtraBlock) == 0xe80);

/// The view's flares, after the bloom (view_items_after_bloom)
void DrawLensFlares(agl::DrawHolder& holder, const ViewItemRenderer& renderer, u32 view, agl::RenderBuffer& buffer,
                    const agl::Viewport& viewport);

}  // namespace gsys
