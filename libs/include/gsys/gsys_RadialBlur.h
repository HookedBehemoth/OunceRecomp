#pragma once

#include "agl/agl_Draw.h"
#include "agl/agl_DrawHolder.h"
#include "agl/agl_DynamicTextureAllocator.h"
#include "agl/agl_RenderTarget.h"
#include "gsys/gsys_SunShadow.h"

namespace gsys {

/// Blurs the picture away from a point: from objects in the scene, then from the middle of the view
struct RadialBlur {
    /// How an object, or the view, blurs
    struct Item {
        u8 reserved00[0x10] = {};
        f32 strength = 0.0f;        // +0x10 (a guess)
        f32 colors[4][4] = {};      // +0x14 (a guess)
        u8 depthTest = 0;           // +0x54
        u8 reserved55[7] = {};
        u8 blends = 0;              // +0x5c: 1
        u8 reserved5d[3] = {};
        u8 blendSource = 0;         // +0x60
        u8 reserved61[3] = {};
        u8 blendDestination = 0;    // +0x64
        u8 reserved65[3] = {};
        u8 blendEquation = 0;       // +0x68
        u8 reserved69[3] = {};
        f32 scale = 0.0f;           // +0x6c: the blurred picture's size over its source's
        s32 sampleCount = 0;        // +0x70

        agl::DrawState MakeState() const;
    };
    static_assert(NN_OFFSETOF(Item, colors) == 0x14);
    static_assert(NN_OFFSETOF(Item, depthTest) == 0x54);
    static_assert(NN_OFFSETOF(Item, scale) == 0x6c);
    static_assert(sizeof(Item) == 0x74);

    /// Where it blurs from, on the view
    struct Place {
        f32 x = 0.0f;
        f32 y = 0.0f;
        f32 depth = 0.0f;
        f32 size = 0.0f;
    };

    /// A temporary texture, and its memory
    struct Texture {
        agl::DynamicTexture* pTexture = nullptr;
        agl::GPUMemAddress memory{};   // +0x08

        void Allocate(agl::DrawHolder& holder, const agl::RegisteredTextureData& like, u32 divisor, const char* pName,
                      engine::TexturePlace place);
        void Free();
    };
    static_assert(NN_OFFSETOF(Texture, memory) == 0x8);

    /// What it keeps for a view
    struct View {
        u32 placeCount = 0;                // +0x000: an index at or past a count takes the first
        u8 reserved004[4] = {};
        const Place* pPlaces = nullptr;    // +0x008: by the object
        Place middle;                      // +0x010
        u32 orderCount = 0;                // +0x020
        u8 reserved024[4] = {};
        const u32* pOrder = nullptr;       // +0x028: the objects as they are drawn
        Texture picture;                   // +0x030
        agl::RegisteredTextureData blurred;   // +0x058: a size of a texture's memory
        agl::RenderBuffer buffer;          // +0x118
        agl::RenderTargetColor target;     // +0x180
        u8 reserved270[0x288 - 0x180 - sizeof(agl::RenderTargetColor)] = {};
        ShadowTextureSampler sampler;      // +0x288
        Texture half;                      // +0x380
        u8 isDepthReversed = 0;            // +0x3a8
        u8 reserved3a9[7] = {};

        /// The blurred texture over the memory
        void ShowMemory(const Texture& memory, const agl::RegisteredTextureData& like, u32 width, u32 height);
        void BeginBlurred(agl::DrawHolder& holder, u32 width, u32 height);
        void Reduce(agl::DrawHolder& holder, const agl::RegisteredTextureData& source);
        void Blur(agl::DrawHolder& holder, const Item& item, const Place& place, const agl::RegisteredTextureData& source);
        void DrawBlurred(agl::DrawHolder& holder, const Item& item, const RadialBlur& blur, const Place& place);
    };

    /// The temporary textures of the view
    void Begin(agl::DrawHolder& holder, u32 view, const agl::RegisteredTextureData& color);
    void End(u32 view);
    /// From each object of the view
    void DrawObjects(agl::DrawHolder& holder, u32 view, agl::RenderBuffer& target, const agl::RegisteredTextureData& color);
    /// From the middle of the view (pass_radial_blur)
    void DrawMiddle(agl::DrawHolder& holder, u32 view, agl::RenderBuffer& target, const agl::RegisteredTextureData& color);
    View& GetView(u32 view) { return pViews[view < viewCount ? view : 0u]; }

    u8 reserved000[8] = {};
    u32 maskCount = 0;                 // +0x008
    u8 reserved00c[4] = {};
    const u32* pViewMasks = nullptr;   // +0x010: by the object: a bit per view it blurs
    u32 itemCount = 0;                 // +0x018
    u8 reserved01c[4] = {};
    const Item* pItems = nullptr;      // +0x020: by the object
    u32 viewMask = 0;                  // +0x028: a bit per view that is blurred from its middle
    Item middle;                       // +0x02c
    s32 count = 0;                     // +0x0a0: the objects
    u8 reserved0a4[4] = {};
    agl::VertexArray vertices;         // +0x0a8
    u8 indices[0x68] = {};             // +0x288: an agl::IndexStream
    u32 viewCount = 0;                 // +0x2f0
    u8 reserved2f4[4] = {};
    View* pViews = nullptr;            // +0x2f8

private:
    void DrawOver(agl::DrawHolder& holder, View& view, const Item& item, const Place& place, agl::RenderBuffer& target,
                  const agl::RegisteredTextureData& source, bool isObject);
};
static_assert(NN_OFFSETOF(RadialBlur::View, middle) == 0x10);
static_assert(NN_OFFSETOF(RadialBlur::View, picture) == 0x30);
static_assert(NN_OFFSETOF(RadialBlur::View, blurred) == 0x58);
static_assert(NN_OFFSETOF(RadialBlur::View, buffer) == 0x118);
static_assert(NN_OFFSETOF(RadialBlur::View, target) == 0x180);
static_assert(NN_OFFSETOF(RadialBlur::View, sampler) == 0x288);
static_assert(NN_OFFSETOF(RadialBlur::View, half) == 0x380);
static_assert(NN_OFFSETOF(RadialBlur::View, isDepthReversed) == 0x3a8);
static_assert(sizeof(RadialBlur::View) == 0x3b0);
static_assert(NN_OFFSETOF(RadialBlur, viewMask) == 0x28);
static_assert(NN_OFFSETOF(RadialBlur, middle) == 0x2c);
static_assert(NN_OFFSETOF(RadialBlur, count) == 0xa0);
static_assert(NN_OFFSETOF(RadialBlur, vertices) == 0xa8);
static_assert(NN_OFFSETOF(RadialBlur, indices) == 0x288);
static_assert(NN_OFFSETOF(RadialBlur, viewCount) == 0x2f0);
static_assert(NN_OFFSETOF(RadialBlur, pViews) == 0x2f8);

}  // namespace gsys
