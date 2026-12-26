#pragma once

#include "agl/agl_DrawHolder.h"
#include "agl/agl_DynamicTextureAllocator.h"
#include "agl/agl_TextureSampling.h"
#include "engine/engine_Boundary.h"
#include "nn/types.h"
#include "sead/sead_OffsetList.h"

namespace agl {

/// What a capture's filters read and write
struct CapturePicture {
    const TextureData* pSource = nullptr;   // +0x00: what is captured
    void* pResult = nullptr;                // +0x08: a dynamic texture, the last filter's (null: none has drawn)
    u32 format = 0;                         // +0x10: the source's (TextureFormat)
    u8 reserved14[4] = {};
    TextureSamplerData sampler;             // +0x18: the result
};
static_assert(NN_OFFSETOF(CapturePicture, sampler) == 0x18);

/// One of a capture's filters (reduce, expand, blur, color_correction, change_format, color_drift, trimming, hdr_compose)
struct GUEST_CLASS(vt_capture_filter) CaptureFilter {
    /// Draws the picture's result anew, or its source when there is none
    GUEST_VIRTUAL(0x58) void Draw(DrawHolder& holder, CapturePicture* pPicture);

    const void* pVirtuals = nullptr;        // +0x00: the image's
    u8 reserved08[0xb0 - 0x08] = {};
    s32 kind = 0;                           // +0xb0: by the names above
    u8 reservedb4[0xd0 - 0xb4] = {};
    u8 isOn = 0;                            // +0xd0: 1
};
static_assert(NN_OFFSETOF(CaptureFilter, kind) == 0xb0);
static_assert(NN_OFFSETOF(CaptureFilter, isOn) == 0xd0);

/// A picture taken from a target or a texture and filtered (a layer's, a capture pane's)
struct Capture {
    struct FilterNode {
        sead::ListNode node;
        CaptureFilter* pFilter = nullptr;   // +0x10
    };

    u8 reserved000[0x1c0] = {};
    sead::ListNode filters = {};            // +0x1c0: the list's head
    s32 filterCount = 0;                    // +0x1d0
    u8 reserved1d4[0x5d8 - 0x1d4] = {};
    CapturePicture picture;                 // +0x5d8
    u8 reserved6e8[0x858 - 0x5d8 - sizeof(CapturePicture)] = {};
    u32 alphaSwizzle = 0;                   // +0x858: the result's alpha channel is read from it
    u8 reserved85c = 0;                     // (cleared with each picture; meaning U)
    u8 reserved85d[0x878 - 0x85d] = {};
    u8 isOn = 0;                            // +0x878
    u8 isReady = 0;                         // +0x879
    u8 reserved87a[0x8f8 - 0x87a] = {};
    u8 resultFilter = 0;                    // +0x8f8: SamplerFilter, of the finished picture
    u8 reserved8f9[7] = {};
    CaptureFilter ownFilter;                // +0x900: before the list's

    /// The picture taken from the texture, each filter that is on drawn in turn, when there are any
    /// (layer_capture_begin)
    GUEST_REPLACE(layer_capture_begin) void Begin(DrawHolder& holder, const TextureData& source);

private:
    void DrawFilter(DrawHolder& holder, CaptureFilter& filter);
};
static_assert(NN_OFFSETOF(Capture, filters) == 0x1c0);
static_assert(NN_OFFSETOF(Capture, filterCount) == 0x1d0);
static_assert(NN_OFFSETOF(Capture, picture) == 0x5d8);
static_assert(NN_OFFSETOF(Capture, alphaSwizzle) == 0x858);
static_assert(NN_OFFSETOF(Capture, isOn) == 0x878);
static_assert(NN_OFFSETOF(Capture, resultFilter) == 0x8f8);
static_assert(NN_OFFSETOF(Capture, ownFilter) == 0x900);

}  // namespace agl
