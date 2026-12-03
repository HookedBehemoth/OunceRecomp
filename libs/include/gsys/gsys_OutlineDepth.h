#pragma once

#include "agl/agl_RenderTarget.h"
#include "agl/agl_TextureSampling.h"

namespace agl {
struct DrawHolder;
}

namespace gsys {

/// The depth the outlined models are drawn to first: a texture for each view (the object of pass_silhouette)
struct OutlineDepth {
    struct View {
        void* pTexture = nullptr;                  // a dynamic texture
        agl::TargetData target;                    // +0x008
        agl::RenderBuffer buffer;                  // +0x110
        agl::TextureSamplerData sampler;           // +0x178
        s32 width = 0;                             // +0x270
        s32 height = 0;                            // +0x274

        void SetSize(s32 newWidth, s32 newHeight);
        /// A new texture, cleared, is what is drawn to
        void Begin(agl::DrawHolder& holder);
        void End(agl::DrawHolder& holder);
    };
    static_assert(NN_OFFSETOF(View, buffer) == 0x110);
    static_assert(NN_OFFSETOF(View, sampler) == 0x178);
    static_assert(NN_OFFSETOF(View, width) == 0x270);

    u8 reserved00[8] = {};
    u32 viewCount = 0;                             // +0x08
    u8 reserved0c[4] = {};
    View** ppViews = nullptr;                      // +0x10
    s32 isOn = 0;                                  // +0x18: 1
};
static_assert(NN_OFFSETOF(OutlineDepth, ppViews) == 0x10);
static_assert(NN_OFFSETOF(OutlineDepth, isOn) == 0x18);

}  // namespace gsys
