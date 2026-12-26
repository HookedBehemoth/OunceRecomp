// A font file's texture (nn::font::ResFont::InitializeTexture, nn::font::ResFont::Finalize)
#include "nn/font/font_ResFont.h"

namespace nn::font {

void ResFont::InitializeTexture(const nn::gfx::Device* pDevice, u8* pFile) {
    const auto& glyph = *reinterpret_cast<const FontTextureGlyph*>(pResource + pInformation->glyphOffset);
    pSheetImage = glyph.sheetImage != 0 ? pFile + glyph.sheetImage : nullptr;
    sheetFormat = glyph.sheetFormat;
    sheetWidth = glyph.sheetWidth;
    sheetHeight = glyph.sheetHeight;
    sheetCount = glyph.sheetCount;
    nn::gfx::ResTextureFile& textureFile = *nn::gfx::ResTextureFile::ResCast(pSheetImage);
    if (!textureFile.IsInitialized()) {
        textureFile.Initialize(pDevice);
        textureFile.InitializeTexture(0, pDevice);
    }
    pTexture = textureFile.GetResTexture(0);
}

void ResFont::Finalize(const FinalizeArg& arg) {
    arg.pRegistrar->Unregister(&textureSlot, &pTexture->GetView());
    nn::gfx::ResTextureFile& textureFile = *nn::gfx::ResTextureFile::ResCast(pSheetImage);
    if (textureFile.IsInitialized()) {
        pTexture->Finalize(arg.pDevice);
        textureFile.Finalize();
    }
    pResource = nullptr;
}

}  // namespace nn::font
