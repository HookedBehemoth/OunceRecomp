#pragma once

#include "engine/engine_Boundary.h"
#include "nn/gfx/gfx_ResTextureFile.h"
#include "ui2d/ui2d_GlyphTexture.h"

namespace nn::font {

/// A font file's glyphs as a texture ('TGLP')
struct FontTextureGlyph {
    u8 cellWidth = 0;             // +0x00
    u8 cellHeight = 0;            // +0x01
    u8 reserved02[2] = {};
    u16 sheetCount = 0;           // +0x04
    u8 reserved06[2] = {};
    u32 sheetSize = 0;            // +0x08
    s16 baselinePos = 0;          // +0x0c
    u16 sheetFormat = 0;          // +0x0e
    u16 sheetRow = 0;             // +0x10
    u16 sheetLine = 0;            // +0x12
    u16 sheetWidth = 0;           // +0x14
    u16 sheetHeight = 0;          // +0x16
    u32 sheetImage = 0;           // +0x18: the texture file's offset in the font file, 0: none
};
static_assert(NN_OFFSETOF(FontTextureGlyph, sheetFormat) == 0x0e);
static_assert(NN_OFFSETOF(FontTextureGlyph, sheetImage) == 0x18);

/// A font file's 'FINF'
struct FontInformation {
    u8 reserved00[0x10] = {};
    s32 glyphOffset = 0;          // +0x10: of the FontTextureGlyph in the font file
};
static_assert(NN_OFFSETOF(FontInformation, glyphOffset) == 0x10);

/// A font of a file (nn::font::ResFont)
struct ResFont {
    /// What a font is ended with
    struct FinalizeArg {
        const nn::gfx::Device* pDevice = nullptr;          // +0x00
        u8 reserved08[8] = {};
        ui2d::TextureRegistrar* pRegistrar = nullptr;      // +0x10
    };

    const void* pVirtuals = nullptr;                       // +0x00
    const u8* pResource = nullptr;                         // +0x08: the file, null: none
    const FontInformation* pInformation = nullptr;         // +0x10
    const void* pKerningTable = nullptr;                   // +0x18
    void* pSheetImage = nullptr;                           // +0x20: the texture file
    u16 sheetFormat = 0;                                   // +0x28
    u16 sheetWidth = 0;                                    // +0x2a
    u16 sheetHeight = 0;                                   // +0x2c
    u16 sheetCount = 0;                                    // +0x2e
    nn::gfx::ResTexture* pTexture = nullptr;               // +0x30
    nn::gfx::DescriptorSlot textureSlot;                   // +0x38

    /// The font's texture from its file, where it was loaded: the file's pool, its texture and view, once
    GUEST_REPLACE(font_res_texture_init) void InitializeTexture(const nn::gfx::Device* pDevice, u8* pFile);
    /// The font without its file: the slot given back, the texture, its view and the pool ended
    GUEST_REPLACE(font_res_finalize) void Finalize(const FinalizeArg& arg);
};
static_assert(NN_OFFSETOF(ResFont, pSheetImage) == 0x20);
static_assert(NN_OFFSETOF(ResFont, sheetCount) == 0x2e);
static_assert(NN_OFFSETOF(ResFont, pTexture) == 0x30);
static_assert(NN_OFFSETOF(ResFont, textureSlot) == 0x38);

}  // namespace nn::font
