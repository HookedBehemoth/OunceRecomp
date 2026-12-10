#include "engine/engine_Calls.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "ui2d/ui2d_LayoutDrawer.h"
#include "ui2d/ui2d_Picture.h"
#include "ui2d/ui2d_TextBox.h"

namespace ui2d {

namespace {

using nn::gfx::ShaderStage_Pixel;
using nn::gfx::ShaderStage_Vertex;

constexpr s32 kProgram = 0;

void SetUpMaterial(const PaneContent& content, const PaneDrawInfo& info) {
    const Material& material = *content.pMaterial;
    material.SetUp(info.state, info.resource, kProgram, info.view.address, info.bufferIndex, content.constants);
    info.state.SetRasterizer(info.resource.rasterizers[material.GetRasterizer()]);
}

void DrawPicture(const PaneContent& content, const PaneDrawInfo& info) {
    const Picture& picture = *content.pPicture;
    SetUpMaterial(content, info);
    const Mask* pMask = picture.GetMask();
    if (pMask != nullptr && pMask->HasOwnDraw()) {
        info.state.SetBlend(&info.resource.blends[pMask->GetBlend()]);
        BindMask(info.state, picture.ownDrawMask.address);
        info.state.DrawQuads(info.resource);
    }
    info.state.SetBlend(info.pBlend);
    BindMask(info.state, pMask != nullptr && pMask->IsUsed() ? picture.mask.address : info.resource.emptyMask.address);
    info.state.DrawQuads(info.resource);
}

void DrawText(const PaneContent& content, const PaneDrawInfo& info) {
    const TextBox& text = *content.pTextBox;
    if (text.IsWithGlyphs() && !text.IsReady()) return;
    nn::gfx::CommandBuffer& commands = info.state.GetCommands();
    if (text.pGlyphsAddress != nullptr && text.glyphsSize != 0) {
        commands.SetUnorderedAccessBuffer(StorageSlot::Glyphs, ShaderStage_Vertex, *text.pGlyphsAddress, text.glyphsSize);
    }
    SetUpMaterial(content, info);
    info.state.SetBlend(info.pBlend);
    BindMask(info.state, info.resource.emptyMask.address);
    if (text.pFont == nullptr) return;
    s32 first = 0;
    const s32 sheetCount = text.pFont->GetSheetCount();
    for (s32 i = 0; i < sheetCount; ++i) {
        const s32 characterCount = text.pSheetCounts != nullptr ? text.pSheetCounts[i] : 0;
        if (characterCount == 0 || text.ppSheetTextures == nullptr) continue;
        const nn::gfx::DescriptorSlot* pTexture = text.ppSheetTextures[i];
        if (pTexture == nullptr || !pTexture->IsValid()) continue;
        const Font& sheet = *text.pFont->GetSheet(i);
        constexpr usize kBlockSize = 0x10;
        commands.SetConstantBuffer(UniformSlot::FontSheet, ShaderStage_Pixel, sheet.GetBlock(info.resource)->address, kBlockSize);
        commands.SetTextureAndSampler(sheet.GetTextureUnit(), ShaderStage_Pixel, *pTexture, info.resource.GetTextSampler());
        info.state.DrawQuads(info.resource, text.GetInstanceCount(characterCount), first);
        first += characterCount;
    }
}

void DrawCapture(const PaneContent& content, const PaneDrawInfo& info) {
    SetUpMaterial(content, info);
    info.state.SetBlend(info.pBlend);
    BindMask(info.state, info.resource.emptyMask.address);
    info.state.DrawQuads(info.resource);
}

void DrawContent(const Pane& pane, const PaneDrawInfo& info) {
    switch (pane.GetKind()) {
    case PaneKind::Picture: DrawPicture(*pane.pContent, info); break;
    case PaneKind::Text: DrawText(*pane.pContent, info); break;
    case PaneKind::Capture: DrawCapture(*pane.pContent, info); break;
    default: break;
    }
}

}  // namespace

bool TextBox::IsReady() const {
    return (flags182 & Flag182_IsReady) != 0 && pPane != nullptr && (pPane->changed & PaneChanged_Text) == 0;
}

s32 TextBox::GetInstanceCount(s32 characterCount) const {
    const bool isDoubled = (flags17c & ShadowMask) == Shadow_Drawn && (flags17c & BorderMask) != Border_Drawn;
    s32 count = isDoubled ? characterCount * 2 : characterCount;
    if ((flags17c & Flag17c_TwoColors) != 0) count += characterCount;
    return count;
}

void DrawPane(const Pane& pane, const PaneDrawInfo& info) {
    if ((pane.flags & Pane::Flag_FullShadingRate) == 0) {
        DrawContent(pane, info);
        return;
    }
    nn::gfx::CommandBuffer cmd(info.state.GetNvn());
    constexpr u32 kPaletteMode = 1;
    constexpr u32 kFullRate = 0xb;
    cmd.BindShadingRateImage(nullptr, 0);
    cmd.SetShadingRatePaletteMode(kPaletteMode);
    cmd.ShadingRateImagePalette(0, 1, &kFullRate);
    DrawContent(pane, info);
    cmd.SetShadingRatePaletteMode(kPaletteMode);
    cmd.ShadingRateImagePalette(0, 0, nullptr);
}

}  // namespace ui2d
