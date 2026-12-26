#pragma once

#include "engine/engine_Boundary.h"
#include "nn/gfx/gfx_GpuAddress.h"
#include "nn/types.h"
#include "ui2d/ui2d_Pane.h"

namespace ui2d {

struct ConstantRing;
struct GraphicsBuffer;
struct GraphicsResource;

/// A font of the game: a font of sheets, or one sheet (each the game's class; only their virtual functions are used)
class GUEST_CLASS(vt_ui_font, vt_ui_font_sheet) Font {
public:
    /// The font's sheets: their count (+0xe0), one (+0xa8)
    GUEST_VIRTUAL(0xe0) s32 GetSheetCount() const;
    GUEST_VIRTUAL(0xa8) const Font* GetSheet(s32 index) const;
    /// A sheet's colors, as a block (+0xb8), and its texture's unit (+0xc0)
    GUEST_VIRTUAL(0xb8) const GraphicsBuffer* GetBlock(const GraphicsResource& resource) const;
    GUEST_VIRTUAL(0xc0) s32 GetTextureUnit() const;
};

/// The characters of a text box, as the shaders read them: kept in pieces
struct TextGlyphs {
    static constexpr s32 RecordsInPiece = 1024;
    struct Record {
        u8 values[0xe0] = {};
    };

    u8 reserved00[0x30] = {};
    const Record* const* ppPieces = nullptr;   // +0x30
    u8 reserved38[0x30] = {};
    nn::gfx::GpuAddress address;               // +0x68: where they were written
    u64 alignment = 0;                         // +0x78
    u8 reserved80[0x1c] = {};
    s32 count = 0;                             // +0x9c

    const Record& GetRecord(s32 index) const { return ppPieces[index / RecordsInPiece][index % RecordsInPiece]; }
    GUEST_REPLACE() void Write(ConstantRing& ring);
};
static_assert(NN_OFFSETOF(TextGlyphs, ppPieces) == 0x30);
static_assert(NN_OFFSETOF(TextGlyphs, address) == 0x68);
static_assert(NN_OFFSETOF(TextGlyphs, count) == 0x9c);

/// A pane's text: its characters as quads, sorted by the font's texture they are in
struct TextBox {
    static constexpr u8 Flag17c_Hidden = 1u << 2;   // drawn only when its glyphs are there
    static constexpr u32 Flag17c_TwoColors = 1u << 4;
    static constexpr u32 BorderMask = 3u << 9;
    static constexpr u32 Border_Drawn = 1u << 9;
    static constexpr u32 ShadowMask = 3u << 11;
    static constexpr u32 Shadow_Drawn = 2u << 11;
    static constexpr u8 Flag182_IsReady = 1u << 0;
    static constexpr u32 PaneChanged_Text = 0x36u << 16;

    u8 reserved000[0x08] = {};
    const Pane* pPane = nullptr;          // +0x008
    TextGlyphs glyphs;                    // +0x010
    u8 reserved0b0[0x38] = {};
    Font* pFont = nullptr;                // +0x0e8
    u8 reserved0f0[0x20] = {};
    const nn::gfx::DescriptorSlot* const* ppSheetTextures = nullptr;   // +0x110
    const nn::gfx::GpuAddress* pGlyphsAddress = nullptr;   // +0x118: of the characters drawn
    u32 glyphsSize = 0;                   // +0x120
    u8 reserved124[0x58] = {};
    u32 flags17c = 0;                     // +0x17c
    u8 reserved180[2] = {};
    u8 flags182 = 0;                      // +0x182
    u8 reserved183[0x1bc - 0x183] = {};
    f32 letterSpacing = 0.0f;             // +0x1bc
    u8 reserved1c0[0x248 - 0x1c0] = {};
    const u16* pSheetCounts = nullptr;    // +0x248: how many characters are in a texture

    bool IsWithGlyphs() const { return (flags17c & Flag17c_Hidden) != 0; }
    /// Its glyphs are made and its pane did not change since
    bool IsReady() const;
    /// The quads drawn for the number of characters: a shadow or a border doubles them
    s32 GetInstanceCount(s32 characterCount) const;
};
static_assert(NN_OFFSETOF(TextBox, pFont) == 0xe8);
static_assert(NN_OFFSETOF(TextBox, ppSheetTextures) == 0x110);
static_assert(NN_OFFSETOF(TextBox, glyphsSize) == 0x120);
static_assert(NN_OFFSETOF(TextBox, flags17c) == 0x17c);
static_assert(NN_OFFSETOF(TextBox, flags182) == 0x182);
static_assert(NN_OFFSETOF(TextBox, letterSpacing) == 0x1bc);
static_assert(NN_OFFSETOF(TextBox, pSheetCounts) == 0x248);

}  // namespace ui2d
