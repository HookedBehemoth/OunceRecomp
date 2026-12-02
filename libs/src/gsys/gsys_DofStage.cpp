// The depth of field's two versions: the first one's set-up and the other one's draw.
#include "agl/agl_OcclusionDepth.h"
#include "agl/agl_RenderTarget.h"
#include "gsys/gsys_Foliage.h"
#include "gsys/gsys_PostStage.h"

namespace gsys {

namespace {

constexpr u32 kFormatCoc = 0x2c;
constexpr u32 kFormatTile = 0x19;
constexpr u32 kTiledCacheTileSize = 0x40;
constexpr u32 kTiledCacheEnable = 1;
constexpr u32 kTiledCacheDisable = 2;
constexpr s32 kBlurSizes[3] = {3, 4, 7};
constexpr s32 kFillSizes[3] = {2, 2, 3};

u32 Max1(u32 size) {
    return size > 1 ? size : 1;
}

s32 GetLevelHeight(const agl::RenderTarget& target) {
    // (a 2D array's height is taken as it is)
    const u32 height = target.GetHeight();
    return static_cast<s32>(target.GetImageDimension() == 3 ? height : Max1(height));
}

agl::TextureData* AllocTexture(agl::JobHolder& holder, const char* pName, u32 format, u32 width, u32 height) {
    agl::DynamicTextureDesc desc;
    desc.pName = pName;
    desc.format = format;
    desc.width = width;
    desc.height = height;
    return agl::AllocDynamicTexture(agl::GetDynamicTextureAllocator(), holder, desc, 1);
}

/// A tile map `level` halvings smaller than the texture
agl::TextureData* AllocTileMap(agl::JobHolder& holder, const agl::TextureData& source, u32 level) {
    const u32 width = Max1(static_cast<u32>(source.GetWidth()) >> level);
    const u32 height = static_cast<u32>(source.GetHeight()) >> level;
    return AllocTexture(holder, "tmp_tile", kFormatTile, width, height > source.GetMinHeight() ? height : source.GetMinHeight());
}

void FreeTexture(agl::TextureData* pTexture) {
    if (pTexture != nullptr) agl::FreeDynamicTexture(agl::GetDynamicTextureAllocator(), pTexture);
}

void BeginTiledCache(agl::JobHolder& holder) {
    const TiledCacheSettings& settings = GetTiledCacheSettings();
    if ((settings.flags & 3) != 0) return;
    const bool ownSize = (settings.flags & 4) == 0;
    holder.commandBuffer.SetTiledCacheAction(kTiledCacheEnable);
    holder.commandBuffer.SetTiledCacheTileSize(ownSize ? kTiledCacheTileSize : settings.tileWidth,
                                               ownSize ? kTiledCacheTileSize : settings.tileHeight);
}

void EndTiledCache(agl::JobHolder& holder) {
    if ((GetTiledCacheSettings().flags & 3) == 0) holder.commandBuffer.SetTiledCacheAction(kTiledCacheDisable);
}

}  // namespace

void DofStage::InitDraw(DofDraw* pDraw, u32 view, DofViewParam& param, DofContext* pContext, const agl::RenderBuffer& buffer,
                        const ShadowViewSource& texture, bool flagA, bool flagB, bool flagC, f32 nearZ, f32 farZ) {
    pDraw->view = view;
    pDraw->pass = DofDraw::Pass_Mipmap;
    pDraw->pParam = &param;
    pDraw->pContext = pContext;
    pDraw->pBuffer = &buffer;
    pDraw->nearZ = nearZ;
    pDraw->farZ = farZ;
    pDraw->width = static_cast<s32>(Max1(buffer.GetRenderTargetColor(0)->GetWidth()));
    pDraw->height = GetLevelHeight(*buffer.GetRenderTargetColor(0));
    pDraw->flagA = flagA;
    pDraw->flagB = flagB;
    pDraw->flagC = flagC;
    param.color.ApplyTextureData(GetTargetTexture(*buffer.GetRenderTargetColor(0)));
    param.texture.ApplyTextureData(texture);
}

void DofOther::Draw(agl::JobHolder& holder, u32 view, const agl::RenderBuffer& buffer, bool flipDepth, f32 nearZ, f32 farZ) {
    const f32 first = flipDepth ? farZ : nearZ;
    const f32 second = flipDepth ? nearZ : farZ;
    if (useTiledCache == 1) BeginTiledCache(holder);

    // The circle of confusion of the near and the far field and their map, two textures each
    const agl::RenderTarget& color = *buffer.GetRenderTargetColor(0);
    const u32 minHeight = color.GetImageDimension() == 3 ? color.GetHeight() : 1;
    const u32 width = static_cast<u32>(scale * static_cast<f32>(Max1(color.GetWidth())));
    const u32 height = static_cast<u32>(scale * static_cast<f32>(color.GetHeight() > minHeight ? color.GetHeight() : minHeight));
    DofTexturePair nearCoc;
    DofTexturePair farCoc;
    DofTexturePair cocMap;
    for (s32 i = 0; i < 2; ++i) {
        nearCoc.textures[i] = AllocTexture(holder, "near_coc_tex", kFormatCoc, width, height);
        farCoc.textures[i] = AllocTexture(holder, "far_coc_tex", kFormatCoc, width, height);
        cocMap.textures[i] = AllocTexture(holder, "coc_map_tex", kFormatTile, width, height);
    }
    DrawCocMap(holder, view, buffer, nearCoc, farCoc, cocMap, first, second);

    // The map's maxima by tiles, each step half the size
    agl::TextureData* pTiles = cocMap.GetOther();
    agl::TextureData* pOwnTiles = nullptr;
    const agl::TextureData& map = *cocMap.textures[0];
    for (s32 level = 0; level < tileLevelCount;) {
        ++level;
        agl::TextureData* pNext = AllocTileMap(holder, map, static_cast<u32>(level));
        DrawTileReduce(holder, view, pNext, pTiles);
        FreeTexture(pOwnTiles);
        pTiles = pNext;
        pOwnTiles = pNext;
    }
    if (useNear == 1) {
        agl::TextureData* pVertical = AllocTileMap(holder, *pTiles, 0);
        DrawTileBlur(holder, view, pVertical, pTiles, 0.0f, 1.0f);
        FreeTexture(pOwnTiles);
        pOwnTiles = AllocTileMap(holder, *pVertical, 0);
        DrawTileBlur(holder, view, pOwnTiles, pVertical, 1.0f, 0.0f);
        FreeTexture(pVertical);
        pTiles = pOwnTiles;
    }

    DrawBlur(holder, view, nearCoc, farCoc, cocMap, pTiles, quality == Quality_Custom ? customBlurSize : kBlurSizes[quality], false);
    DrawBlur(holder, view, nearCoc, farCoc, cocMap, pTiles, quality == Quality_Custom ? customFillSize : kFillSizes[quality], true);
    DrawComposite(holder, view, buffer, nearCoc, farCoc, first, second);

    for (s32 i = 0; i < 2; ++i) {
        FreeTexture(nearCoc.textures[i]);
        FreeTexture(farCoc.textures[i]);
        FreeTexture(cocMap.textures[i]);
    }
    FreeTexture(pOwnTiles);
    if ((useTiledCache & 1) != 0) EndTiledCache(holder);
}

}  // namespace gsys
