#pragma once

#include "agl/agl_DrawHolder.h"
#include "gsys/gsys_RenderPipeline.h"
#include "nn/os/os_Thread.h"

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
    static constexpr s16 NoEvent = -1;

    /// The textures of one of the parts, by the view; given back at the end
    struct TexturePart {
        struct View {
            u8 reserved000[0x1f8] = {};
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
        u8 reserved00[0x22] = {};
        u8 isOn = 0;                         // +0x22: 1
    };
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
    u8 reserved0b18[0xb60 - 0xb18] = {};
    TexturePart* pTexturePart = nullptr;               // +0x0b60
    u8 reserved0b68[0x10] = {};
    StatePart* pState = nullptr;                      // +0x0b78: a state is set before the draws
    u8 reserved0b80[8] = {};
    Values* pValues = nullptr;                         // +0x0b88
    u8 reserved0b90[8] = {};
    Result* pResult = nullptr;                         // +0x0b98
    void* pLayerDraw = nullptr;                        // +0x0ba0
    u8 reserved0ba8[0x10] = {};
    TexturePairs* pPairs = nullptr;                    // +0x0bb8
    u8 reserved0bc0[0xc10 - 0xbc0] = {};
    OptionalPart* pOptional = nullptr;                 // +0x0c10: null: none
    void* pLast = nullptr;                             // +0x0c18: drawn last
    u8 reserved0c20[0x20] = {};
    EndObject* pEnd = nullptr;                         // +0x0c40
    u8 reserved0c48[0x18] = {};
    void* pMiddle = nullptr;                           // +0x0c60
    void* pTextures = nullptr;                         // +0x0c68
    u8 reserved0c70[0x18] = {};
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
    u8 reserved0e28[8] = {};
    u32 captureFlags = 0;                              // +0x0e30: the debug capture's
    u32 debugFlags = 0;                                // +0x0e34
    u8 reserved0e38[0x1484 - 0xe38] = {};
    u32 eventValue = 0;                                // +0x1484
    s16 eventIndex = 0;                                // +0x1488: NoEvent: none taken yet
    u8 reserved148a[6] = {};
    nn::os::MutexType eventMutex;                      // +0x1490
    u8 reserved14b0[0x1568 - 0x14b0] = {};
    f32 settingsEnd[4] = {};                           // +0x1568: the results' settings 4 to 7
    f32 settingsStart[4] = {};                         // +0x1578: and 0 to 3
    u8 settingsOn = 0;                                 // +0x1588

    /// A debug capture of the picture is on (it stays the game's)
    bool IsCapturing() const;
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
    void WaitForEvent(agl::DrawHolder& holder);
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
static_assert(NN_OFFSETOF(ColorCopyPass, eventValue) == 0x1484);
static_assert(NN_OFFSETOF(ColorCopyPass, eventMutex) == 0x1490);
static_assert(NN_OFFSETOF(ColorCopyPass, settingsEnd) == 0x1568);
static_assert(NN_OFFSETOF(ColorCopyPass, settingsStart) == 0x1578);
static_assert(NN_OFFSETOF(ColorCopyPass, settingsOn) == 0x1588);

}  // namespace gsys
