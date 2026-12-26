#pragma once

#include "engine/engine_Boundary.h"
#include "nn/gfx/gfx_GpuAddress.h"
#include "nn/types.h"

// The 2D library of the game: layouts of panes (libs/docs/ui2d.md). The image has no name for it and its classes: the
// names here are plain ones

namespace ui2d {

class Layout;
struct CapturePicture;
struct DrawOrder;
struct EmbeddedPart;
struct LayoutWrapper;
struct Material;
struct Picture;
struct TextBox;

struct Rect {
    f32 x = 0.0f;
    f32 y = 0.0f;
    f32 width = 0.0f;
    f32 height = 0.0f;
};

/// Columns: the x and y axes, the z axis, the place
struct PaneMatrix {
    f32 axisX[3] = {};
    f32 axisY[3] = {};
    f32 axisZ[3] = {};
    f32 translation[3] = {};
};
static_assert(sizeof(PaneMatrix) == 0x30);

enum class PaneKind : u32 {
    Null = 0,
    Picture = 1,
    Text = 2,
    Group = 3,
    Unk4 = 4,
    Capture = 5,
    Part = 6,
    Embedded = 7,
};

/// Where a pane's constants are in the frame's buffer: the block of 0x40 bytes, and a storage block after it
struct ConstantsRef {
    static constexpr u32 UniformSize = 0x40;

    nn::gfx::GpuAddress address;   // +0x00
    s32 storageOffset = 0;         // +0x10
    s32 storageSize = 0;           // +0x14
};
static_assert(sizeof(ConstantsRef) == 0x18);

/// What a group draws, in which order
struct DrawOrder {
    struct Pane* pOwner = nullptr;
    void* unk08 = nullptr;
    const u16* pIndices = nullptr;   // +0x10: of panes
    u16 count = 0;                   // +0x18

    s32 GetIndex(s32 place) const { return place < count ? static_cast<s16>(pIndices[place]) : -1; }
};
static_assert(NN_OFFSETOF(DrawOrder, count) == 0x18);

struct Group {
    u8 reserved00[0x10] = {};
    const DrawOrder* pOrder = nullptr;   // +0x10
};

struct PaneConstantsInfo;

/// What a pane shows, by its kind: the game's classes (a pane's own, a picture's, a text box's)
struct GUEST_CLASS(vt_ui_pane_content, vt_ui_picture_content, vt_ui_text_content) PaneContent {
    /// Its constants written, as the layout is drawn (ui2d_LayoutDrawer.h)
    GUEST_VIRTUAL(0x20) void WriteConstants(const PaneConstantsInfo& info);

    void* pVtable = nullptr;       // +0x00
    union {
        void* pObject = nullptr;   // +0x08
        Picture* pPicture;
        TextBox* pTextBox;
        CapturePicture* pCapture;
        const Group* pGroup;
        const EmbeddedPart* pEmbedded;
        LayoutWrapper* const* ppPart;
    };
    u8 reserved10[0x20] = {};
    Material* pMaterial = nullptr;   // +0x30 (of kinds that draw)
    u8 reserved38[0x10] = {};
    ConstantsRef constants;          // +0x48
};
static_assert(NN_OFFSETOF(PaneContent, pMaterial) == 0x30);
static_assert(NN_OFFSETOF(PaneContent, constants) == 0x48);

struct Pane {
    static constexpr u32 Flag_Visible = 1u << 0;
    static constexpr u32 Flag_Drawn = 1u << 1;
    static constexpr u32 Flag_Clips = 1u << 7;
    static constexpr u32 Flag_ExtendsWidth = 1u << 9;
    static constexpr u32 Flag_Extends = 1u << 10;
    static constexpr u32 Flag_HasChildLayouts = 1u << 19;
    static constexpr u32 Flag_FullShadingRate = 1u << 28;
    static constexpr s32 BasePositionShift = 11;
    static constexpr u32 BasePositionMask = 0x7f;
    static constexpr s32 KindShift = 22;
    static constexpr u32 KindMask = 0xf;

    u32 changed = 0;               // +0x00
    u32 watched = 0;
    PaneContent* pContent = nullptr;   // +0x08
    void* pCapture = nullptr;      // +0x10: an agl capture that draws its texture
    Layout* pLayout = nullptr;     // +0x18
    void* pExtensions = nullptr;   // +0x20
    PaneMatrix globalMatrix;       // +0x28
    f32 size[2] = {};              // +0x58
    u8 reserved60[0x0c] = {};
    f32 translate[2] = {};         // +0x6c
    f32 alpha = 0.0f;              // +0x74
    f32 globalAlpha = 0.0f;        // +0x78
    u32 reserved7c = 0;
    f32 extension = 0.0f;          // +0x80
    u8 reserved84[0x20] = {};
    s32 indexa4 = -1;              // +0xa4: (-1 until its content is made)
    u32 flags = 0;                 // +0xa8
    u32 reservedac = 0;

    PaneKind GetKind() const { return static_cast<PaneKind>(flags >> KindShift & KindMask); }
    bool IsDrawn() const { return (flags & (Flag_Visible | Flag_Drawn)) == (Flag_Visible | Flag_Drawn); }
    /// The material of a picture, a text box or a capture
    Material* GetMaterial() const;
    s32 GetIndex() const;
    /// The index after the last pane under it, -1: no more
    s32 GetEnd() const;
    Pane* GetParent() const;
    /// Its rectangle in its own space
    Rect GetRect() const;
    /// The rectangle around its four corners in the layout's space
    Rect GetGlobalRect() const;
};
static_assert(sizeof(Pane) == 0xb0);
static_assert(NN_OFFSETOF(Pane, globalMatrix) == 0x28);
static_assert(NN_OFFSETOF(Pane, size) == 0x58);
static_assert(NN_OFFSETOF(Pane, globalAlpha) == 0x78);
static_assert(NN_OFFSETOF(Pane, extension) == 0x80);
static_assert(NN_OFFSETOF(Pane, flags) == 0xa8);
static_assert(NN_OFFSETOF(Pane, translate) == 0x6c);
static_assert(NN_OFFSETOF(Pane, indexa4) == 0xa4);

}  // namespace ui2d
