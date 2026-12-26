#pragma once

#include "engine/engine_Boundary.h"
#include "nn/gfx/gfx_GpuAddress.h"
#include "nn/gfx/gfx_Texture.h"
#include "nn/types.h"

namespace ui2d {

/// One character's picture, as the font gives it: a byte for each texel
struct GlyphPicture {
    s32 width = 0;                     // +0x00
    s32 ascent = 0;                    // +0x04: the rows above the line
    s32 descent = 0;                   // +0x08: the rows below it
    u8 reserved0c[0x0c] = {};
    const u8* pTexels = nullptr;       // +0x18

    s32 GetHeight() const { return ascent + descent; }
};
static_assert(NN_OFFSETOF(GlyphPicture, pTexels) == 0x18);

/// How the texts of a box are drawn
struct GlyphStyle {
    static constexpr u32 WeightMask = 3u << 4;
    static constexpr u32 Weight_Bold = 1u << 4;
    static constexpr u32 MissingShift = 10;

    /// What is drawn for a character that the font does not have
    enum Missing : u32 {
        Missing_Frame = 0,
        Missing_Box = 1,
    };

    u8 reserved00[0x38] = {};
    f32 boldWidth = 0.0f;              // +0x38
    u8 reserved3c[0x34] = {};
    f32 frameWidth = 0.0f;             // +0x70: of the size of the character
    u32 flags = 0;                     // +0x74

    s32 GetBoldWidth() const { return (flags & WeightMask) == Weight_Bold ? static_cast<s32>(boldWidth) : 0; }
    u32 GetMissing() const { return (flags >> MissingShift) & 3; }
};
static_assert(NN_OFFSETOF(GlyphStyle, boldWidth) == 0x38);
static_assert(NN_OFFSETOF(GlyphStyle, frameWidth) == 0x70);

/// The sizes of a box's characters, kept in pieces
struct CharacterSizes {
    static constexpr s32 RecordsInPiece = 1024;
    struct Record {
        u8 reserved00[0x1c] = {};
        f32 width = 0.0f;              // +0x1c
        u8 reserved20[0x80] = {};
    };
    static_assert(sizeof(Record) == 0xa0);
    struct Common {
        u8 reserved00[0x04] = {};
        f32 width = 0.0f;              // +0x04
    };

    u8 reserved00[0x20] = {};
    const Record* const* ppPieces = nullptr;   // +0x20
    u8 reserved28[0x38] = {};
    const Common* pCommon = nullptr;           // +0x60
    u8 reserved68[0x5d] = {};
    u8 isCommon = 0;                           // +0xc5: one size for all

    f32 GetWidth(s32 index) const {
        return isCommon == 1 ? pCommon->width : ppPieces[index / RecordsInPiece][index % RecordsInPiece].width;
    }
};
static_assert(NN_OFFSETOF(CharacterSizes, pCommon) == 0x60);
static_assert(NN_OFFSETOF(CharacterSizes, isCommon) == 0xc5);

/// Where a character is in its texture, from 0 to 1; a character's record has it
struct GlyphPlace {
    f32 left = 0.0f;
    f32 top = 0.0f;
    f32 width = 0.0f;
    f32 height = 0.0f;
};

/// A plotted character's record
struct GlyphRecord {
    u8 reserved00[0x10] = {};
    GlyphPlace place;                  // +0x10
};

/// The memory of the 2D library's textures (the game's: a number line of pool pages)
struct GUEST_CLASS(vt_ui_texture_allocator) TextureAllocator {
    /// The pool's memory for a texture: its offset in the pool (negative: none), the pool put in *ppPool. (The game calls
    /// +0x18, which only tail-calls this slot through the table: the lift does not follow that call to its result)
    GUEST_VIRTUAL(0x10) s64 Allocate(void** ppPool, s32 kind, u64 size, u64 alignment, u64 argument0, u64 argument1);
    /// The memory given back
    GUEST_VIRTUAL(0x28) void Free(void* pPool, s64 offset, s32 kind, u64 argument0, u64 argument1);
};

/// What gives the 2D library's textures their descriptor slots (the game's: the texture descriptor pool's)
struct GUEST_CLASS(vt_ui_texture_registrar) TextureRegistrar {
    /// The view's slot; whether it has one
    GUEST_VIRTUAL(0x10) bool Register(nn::gfx::DescriptorSlot* pSlot, const nn::gfx::TextureViewObject* pView);
    GUEST_VIRTUAL(0x18) void Unregister(nn::gfx::DescriptorSlot* pSlot, const nn::gfx::TextureViewObject* pView);
};

/// The texture of a text box's characters (an R8 one). They are plotted all anew when the box changes: in rows, from left
/// to right. The texels are libs' and go to the texture as an NVN copy; the texture's memory is not written
struct GlyphTexture {
    static constexpr s32 CellMargin = 4;   // of a cell; two cells share two texels
    static constexpr s32 Overlap = 2;

    struct Memory {
        TextureAllocator* pAllocator = nullptr;
        TextureRegistrar* pRegistrar = nullptr;   // what gives textures their ids
        u64 arguments[2] = {};
    };
    struct MakeInfo {
        const nn::gfx::Device* pDevice = nullptr;
        u64 reserved08 = 0;
        Memory memory;                // +0x10
        s64 poolOffset = -1;          // +0x30: with pPool, memory that is there already
        void* pPool = nullptr;        // +0x38
        s32 width = 0;                // +0x40
        s32 height = 0;
        s32 x = 0;                    // +0x48
        s32 y = 0;
        s32 rowHeight = 0;
    };
    static_assert(NN_OFFSETOF(MakeInfo, poolOffset) == 0x30);
    static_assert(NN_OFFSETOF(MakeInfo, x) == 0x48);
    struct EndInfo {
        const nn::gfx::Device* pDevice = nullptr;
        Memory memory;                // +0x08
    };
    /// The texels, and what is in the texture
    struct Texels;

    nn::gfx::DescriptorSlot slot;     // +0x000
    nn::gfx::TextureObject texture;   // +0x008
    void* pPool = nullptr;            // +0x0e0: its first word is NVN's pool
    s64 poolOffset = -1;              // +0x0e8
    Texels* pTexels = nullptr;        // +0x0f0: the game keeps the mapped memory here, while it plots
    nn::gfx::TextureViewObject view;  // +0x0f8
    s32 width = 0;                    // +0x140
    s32 height = 0;
    s32 x = 0;                        // +0x148: where the next cell is
    s32 y = 0;
    s32 rowHeight = 0;                // +0x150

    bool IsMade() const { return texture.IsInitialized(); }
    GUEST_REPLACE() void Make(const MakeInfo& info);
    GUEST_REPLACE() void End(const EndInfo& info);

    /// All characters are plotted after it
    GUEST_REPLACE() void BeginPlots();
    /// A character's picture, or with `isMissing` the box in its place
    GUEST_REPLACE() void Plot(const GlyphPicture& picture, GlyphRecord& record, bool isMissing, const GlyphStyle& style,
                              const CharacterSizes& sizes, s32 character);
    /// The texture gets the texels, if they are other ones
    GUEST_REPLACE() void EndPlots();
    /// (checks) the texels since BeginPlots; null: none
    const u8* GetPlotted() const;

private:
    bool TakeCell(s32& outX, s32& outY, s32 cellWidth, s32 cellHeight);
};
static_assert(NN_OFFSETOF(GlyphTexture, pPool) == 0xe0);
static_assert(NN_OFFSETOF(GlyphTexture, view) == 0xf8);
static_assert(NN_OFFSETOF(GlyphTexture, width) == 0x140);
static_assert(NN_OFFSETOF(GlyphTexture, rowHeight) == 0x150);

}  // namespace ui2d
