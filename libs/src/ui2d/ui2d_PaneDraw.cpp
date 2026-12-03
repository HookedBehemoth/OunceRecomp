#include "engine/engine_Calls.h"
#include "nvn/nvn_Procs.h"
#include "ui2d/ui2d_LayoutDrawer.h"
#include "ui2d/ui2d_Picture.h"
#include "ui2d/ui2d_TextBox.h"

namespace ui2d {

namespace {

using nn::gfx::ShaderStage_Pixel;
using nn::gfx::ShaderStage_Vertex;

constexpr s32 kProgram = 0;

/// A font and its textures (the game's classes: only their virtual functions are used here)
class FontSheet {
public:
    /// The font's colors, as a block
    const GraphicsBuffer& GetBlock(const GraphicsResource& resource) const {
        constexpr usize kVirtual = 0xb8 / 8;
        return *static_cast<const GraphicsBuffer*>(
            engine::GetCalls().font_sheet_block(engine::GetVirtual(this, kVirtual), this, &resource));
    }
    s32 GetTextureUnit() const {
        constexpr usize kVirtual = 0xc0 / 8;
        return engine::GetCalls().font_sheet_unit(engine::GetVirtual(this, kVirtual), this);
    }
};

const FontSheet& GetSheet(const Font& font, s32 index) {
    constexpr usize kVirtual = 0xa8 / 8;
    return *static_cast<const FontSheet*>(engine::GetCalls().font_sheet(engine::GetVirtual(&font, kVirtual), &font, index));
}

s32 GetSheetCount(const Font& font) {
    constexpr usize kVirtual = 0xe0 / 8;
    return engine::GetCalls().font_sheet_count(engine::GetVirtual(&font, kVirtual), &font);
}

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
    const s32 sheetCount = GetSheetCount(*text.pFont);
    for (s32 i = 0; i < sheetCount; ++i) {
        const s32 characterCount = text.pSheetCounts != nullptr ? text.pSheetCounts[i] : 0;
        if (characterCount == 0 || text.ppSheetTextures == nullptr) continue;
        const nn::gfx::DescriptorSlot* pTexture = text.ppSheetTextures[i];
        if (pTexture == nullptr || !pTexture->IsValid()) continue;
        const FontSheet& sheet = GetSheet(*text.pFont, i);
        constexpr usize kBlockSize = 0x10;
        commands.SetConstantBuffer(UniformSlot::FontSheet, ShaderStage_Pixel, sheet.GetBlock(info.resource).address, kBlockSize);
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
    const nvn::Procs& nvn = nvn::GetProcs();
    constexpr u32 kPaletteMode = 1;
    constexpr u32 kFullRate = 0xb;
    nvn.CommandBufferBindShadingRateImage(info.state.GetNvn(), nullptr, 0);
    nvn.CommandBufferSetShadingRatePaletteMode(info.state.GetNvn(), kPaletteMode);
    nvn.CommandBufferShadingRateImagePalette(info.state.GetNvn(), 0, 1, &kFullRate);
    DrawContent(pane, info);
    nvn.CommandBufferSetShadingRatePaletteMode(info.state.GetNvn(), kPaletteMode);
    nvn.CommandBufferShadingRateImagePalette(info.state.GetNvn(), 0, 0, nullptr);
}

}  // namespace ui2d
