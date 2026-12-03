#pragma once

#include "agl/agl_OcclusionDepth.h"
#include "nn/types.h"
#include "nn/util/util_MathTypes.h"
#include "sead/sead_Camera.h"
#include "sead/sead_Projection.h"

namespace gsys {

/// A camera and projection that take the place of a view's own
struct ViewCameraAttachment {
    u8 reserved000[0x8] = {};
    u8 camera[0x8] = {};                      // +0x008: its sead::Camera starts here (GetCamera; view is its matrix)
    nn::util::MatrixRowMajor4x3f view = {};   // +0x010
    u8 reserved040[0x120] = {};
    sead::Projection* pProjection = nullptr;  // +0x160

    const sead::Camera& GetCamera() const { return reinterpret_cast<const sead::Camera&>(camera); }
};
static_assert(sizeof(ViewCameraAttachment) == 0x168);
static_assert(NN_OFFSETOF(ViewCameraAttachment, view) == 0x10);
static_assert(NN_OFFSETOF(ViewCameraAttachment, pProjection) == 0x160);

/// What a view is drawn from: its camera and projection, its viewport, its order among the views
struct ViewCameraHolder {
    static constexpr u16 Flag88_Unk2 = 1u << 2;
    static constexpr u16 Flag88_Unk15 = 1u << 15;
    static constexpr u16 Flag_Unk0 = 1u << 0;
    static constexpr u16 Flag_Unk1 = 1u << 1;
    static constexpr u16 Flag_Unk5 = 1u << 5;
    static constexpr u8 Flag92_ClearsColor = 3u;            // (either bit)
    static constexpr u16 Flag884_KeepsColor = 1u << 1;      // the view starts with the colour drawn before
    static constexpr u16 Flag884_Unk4 = 1u << 4;            // with unk228: the view does not draw
    static constexpr u8 Flag8e9_LowestPriority = 1u << 0;   // below every priority
    static constexpr u8 Flag8e9_Unk4 = 1u << 4;             // into the view's Flag_Unk3
    static constexpr u8 Flag8e9_KeepTarget = 1u << 3;       // the sun shadow's override does not reallocate

    struct Config {
        u8 reserved000[0x1d8] = {};
        u8 unk1d8 = 0;                   // +0x1d8: 1: the cameras' flags46a are kept
    };

    u8 reserved000[0x20] = {};
    const Config* pConfig = nullptr;                      // +0x020
    u8 reserved028[0x58 - 0x28] = {};
    agl::ViewportBounds viewport;                         // +0x058
    u8 reserved074[4] = {};
    const sead::Camera* pCamera = nullptr;                // +0x078: null: GetDefaultCamera()
    sead::Projection* pProjection = nullptr;              // +0x080: null: GetDefaultProjection()
    u16 flags88 = 0;                                      // +0x088: Flag88_*
    u16 flags = 0;                                        // +0x08a: Flag_*
    u8 reserved08c[5] = {};
    u8 isDrawn = 0;                                       // +0x091: 0: the view does not draw
    u8 flags92 = 0;                                       // +0x092: Flag92_*
    u8 reserved093 = 0;
    s32 priority = 0;                                     // +0x094
    u8 reserved098[4] = {};
    f32 clearColor[4] = {};                               // +0x09c
    u8 reserved0ac[0x1f0 - 0xac] = {};
    const ViewCameraAttachment* pAttachment = nullptr;    // +0x1f0
    u8 reserved1f8[0x228 - 0x1f8] = {};
    const void* pUnk228 = nullptr;                        // +0x228
    u8 reserved230[0x884 - 0x230] = {};
    u16 flags884 = 0;                                     // +0x884: Flag884_*
    u8 reserved886[0x8e9 - 0x886] = {};
    u8 flags8e9 = 0;                                      // +0x8e9: Flag8e9_*
    u8 reserved8ea[6] = {};

    /// The attachment when it is in use, else null
    const ViewCameraAttachment* GetUsedAttachment() const {
        const bool isUsed = (flags & (Flag_Unk0 | Flag_Unk5)) != 0 && (flags & Flag_Unk1) != 0;
        return isUsed ? pAttachment : nullptr;
    }
};
static_assert(sizeof(ViewCameraHolder) == 0x8f0);
static_assert(NN_OFFSETOF(ViewCameraHolder, pCamera) == 0x78);
static_assert(NN_OFFSETOF(ViewCameraHolder, flags) == 0x8a);
static_assert(NN_OFFSETOF(ViewCameraHolder, flags92) == 0x92);
static_assert(NN_OFFSETOF(ViewCameraHolder, priority) == 0x94);
static_assert(NN_OFFSETOF(ViewCameraHolder, clearColor) == 0x9c);
static_assert(NN_OFFSETOF(ViewCameraHolder, pAttachment) == 0x1f0);
static_assert(NN_OFFSETOF(ViewCameraHolder, flags8e9) == 0x8e9);

}  // namespace gsys
