#pragma once

#include "nn/types.h"
#include "nn/util/util_MathTypes.h"

// The scene's depth of field: what the game sets in a frame, and its way into the stage's parameters

namespace gsys {

struct DofContext;       // gsys_PostStage.h
struct DofStage;         // gsys_PostStage.h
struct VfxGsysState;     // gsys_VfxCallback.h

/// What is in focus
struct DofFocus {
    enum Type : s32 {
        Type_Lens = 0,    // the stage's first version
        Type_Other = 1,   // its other version
    };

    struct Lens {
        f32 fNumber;       // +0x00
        f32 distance;      // +0x04
        f32 level;         // +0x08: of the blur
        f32 minDistance;   // +0x0c: with useNearest
        f32 depthBlur;     // +0x10
        u8 useNearest;     // +0x14: 1: the view's nearest distance is in focus
        u8 nearOn;         // +0x15
        u8 depthBlurOn;    // +0x16: 1
        u8 reserved17;
        u8 useFarMax;      // +0x18
        u8 reserved19[3];
    };
    struct Other {
        f32 fNumber;       // +0x00
        f32 aperture;      // +0x04
        f32 focus;         // +0x08
        f32 unk0c;
        f32 unk10;
        s32 blurSize;      // +0x14
        s32 fillSize;      // +0x18
        u8 useNear;        // +0x1c
        u8 reserved1d[3];
    };

    union {
        u32 words[7];
        Lens lens;
        Other other = {};
    };
    s32 type = Type_Lens;   // +0x20
};
static_assert(sizeof(DofFocus) == 0x24);

/// The darkened edges of the picture
struct DofVignetting {
    nn::util::Float4 color{};          // +0x00
    nn::util::Float2 shapeParam58{};   // +0x10: the first shape's
    nn::util::Float2 shapeParam78{};   // +0x18
    nn::util::Float2 shapeParam38{};   // +0x20
    f32 blur = 0.0f;                   // +0x28
    s32 shapeType = 0;                 // +0x2c
    s32 blend = 0;                     // +0x30
    u8 isOn = 0;                       // +0x34
    u8 useColor = 0;                   // +0x35
    u8 useBlur = 0;                    // +0x36
    u8 pad37 = 0;
};
static_assert(sizeof(DofVignetting) == 0x38);

/// The picture moved by a texture
struct DofIndirect {
    f32 weight = 0.0f;                 // +0x00: 0: off; also the part of the values below that is taken
    f32 level = 0.0f;                  // +0x04: of the blur
    f32 scale = 0.0f;                  // +0x08
    nn::util::Float2 texScale{};       // +0x0c
    nn::util::Float2 texTranslation{}; // +0x14
    f32 start = 0.0f;                  // +0x1c
    f32 end = 0.0f;                    // +0x20
};
static_assert(sizeof(DofIndirect) == 0x24);

/// The depth of field of every view (the scene's +0xb38). A setting is written into a slot, and the last slot that was
/// written in a frame counts.
struct DofSettings {
    static constexpr u32 SlotCount = 5;
    static constexpr u32 FirstEventSlot = 2;   // from here on the blur has weights

    struct View {
        DofFocus focuses[SlotCount];           // +0x000
        u32 focusMask = 0;                     // +0x0b4: the slots written in this frame
        u8 focusSlot = 0;                      // +0x0b8: the one that counts
        u8 reserved0b9[3] = {};
        DofVignetting settings[SlotCount];     // +0x0bc
        u32 settingsMask = 0;                  // +0x1d4
        u8 settingsSlot = 0;                   // +0x1d8
        u8 reserved1d9[3] = {};
        DofIndirect indirects[SlotCount];      // +0x1dc
        u32 indirectMask = 0;                  // +0x290
        u8 indirectSlot = 0;                   // +0x294
        u8 reserved295[3] = {};
        DofVignetting keptVignetting;          // +0x298: the context's own, while a slot's is on
        f32 nearestDistance = 0.0f;            // +0x2d0
        u8 reserved2d4[0xc] = {};

        const DofFocus& GetFocus() const { return focuses[focusSlot < SlotCount ? focusSlot : 0]; }
        const DofIndirect& GetIndirect() const { return indirects[indirectSlot < SlotCount ? indirectSlot : 0]; }
        /// Takes the slots that were written; they start again
        void ChooseSlots();
    };

    u8 reserved00[8] = {};
    s32 viewCount = 0;                         // +0x08
    u8 pad0c[4] = {};
    View* pViews = nullptr;                    // +0x10
    DofStage* pStage = nullptr;                // +0x18
    s32 type = DofFocus::Type_Lens;            // +0x20: DofFocus::Type of the frame
    u8 unk24 = 0;                              // +0x24
    u8 unk25 = 0;                              // +0x25
    u8 unk26 = 0;                              // +0x26

    /// Sets a slot's vignetting for a view, -1: all (not ported)
    void SetSettings(const DofVignetting& settings, u32 slot, s32 viewIndex);
    /// The frame's slots, and the version of the stage they ask for
    void Update(VfxGsysState& gsys);
    /// A view's settings into its context
    void UpdateView(u32 viewIndex, f32 fovy);

private:
    void ChooseType();
    static void ApplyFocus(DofContext& context, const View& view, bool useBlurWeight, f32 fovy);
    static void ApplyVignetting(DofContext& context, View& view);
    static void ApplyIndirect(DofContext& context, const DofIndirect& indirect);
};
static_assert(NN_OFFSETOF(DofSettings::View, focusMask) == 0xb4);
static_assert(NN_OFFSETOF(DofSettings::View, settings) == 0xbc);
static_assert(NN_OFFSETOF(DofSettings::View, settingsMask) == 0x1d4);
static_assert(NN_OFFSETOF(DofSettings::View, indirects) == 0x1dc);
static_assert(NN_OFFSETOF(DofSettings::View, indirectMask) == 0x290);
static_assert(NN_OFFSETOF(DofSettings::View, keptVignetting) == 0x298);
static_assert(NN_OFFSETOF(DofSettings::View, nearestDistance) == 0x2d0);
static_assert(sizeof(DofSettings::View) == 0x2e0);
static_assert(NN_OFFSETOF(DofSettings, pStage) == 0x18);
static_assert(NN_OFFSETOF(DofSettings, unk26) == 0x26);

}  // namespace gsys
