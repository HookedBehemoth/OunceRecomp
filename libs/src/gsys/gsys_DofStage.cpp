// The depth of field's two versions: the first one's set-up and the other one's draw.
#include "agl/agl_OcclusionDepth.h"
#include "agl/agl_RecordTexture.h"
#include "agl/agl_RenderTarget.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_Foliage.h"
#include "gsys/gsys_PostStage.h"
#include "nn/gfx/gfx_CommandBuffer.h"

namespace gsys {

namespace {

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

agl::DynamicTexture* AllocTexture(agl::DrawHolder& holder, const char* pName, agl::TextureFormat format, u32 width, u32 height,
                                  engine::TexturePlace place) {
    agl::DynamicTextureDesc desc;
    desc.pName = pName;
    desc.format = format;
    desc.width = width;
    desc.height = height;
    return &agl::record::AllocateTexture(holder, desc, place);
}

/// A tile map `level` halvings smaller than the texture
agl::DynamicTexture* AllocTileMap(agl::DrawHolder& holder, const agl::DynamicTexture& source, u32 level, engine::TexturePlace place) {
    constexpr u16 k2dArray = 3;
    const u32 least = source.shape.type == k2dArray ? source.shape.height : 1u;
    const u32 height = static_cast<u32>(source.shape.height) >> level;
    return AllocTexture(holder, "tmp_tile", agl::TextureFormat::R16_G16_Float, Max1(static_cast<u32>(source.shape.width) >> level), height > least ? height : least, place);
}

void FreeTexture(agl::DynamicTexture* pTexture) {
    void* pOld = pTexture;
    agl::record::FreeTexture(pOld);
}

const TiledCacheSettings& GetTiledCache() { return *static_cast<const TiledCacheSettings*>(hr_pTiledCache); }

void BeginTiledCache(agl::DrawHolder& holder) {
    const TiledCacheSettings& settings = GetTiledCache();
    if ((settings.flags & 3) != 0) return;
    const bool ownSize = (settings.flags & 4) == 0;
    nn::gfx::CommandBuffer(holder.pCommands).SetTiledCacheAction(kTiledCacheEnable);
    nn::gfx::CommandBuffer(holder.pCommands).SetTiledCacheTileSize(ownSize ? kTiledCacheTileSize : settings.tileWidth,
                                               ownSize ? kTiledCacheTileSize : settings.tileHeight);
}

void EndTiledCache(agl::DrawHolder& holder) {
    if ((GetTiledCache().flags & 3) == 0) nn::gfx::CommandBuffer(holder.pCommands).SetTiledCacheAction(kTiledCacheDisable);
}

}  // namespace

void DofStage::InitDraw(DofDraw* pDraw, u32 view, DofViewParam& param, DofContext* pContext, agl::RenderBuffer& buffer,
                        const agl::RegisteredTextureData& texture, bool flagA, bool flagB, bool flagC, f32 nearZ, f32 farZ) {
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
    reinterpret_cast<agl::TextureSamplerData&>(param.color).Show(agl::record::GetShown(*buffer.GetRenderTargetColor(0)));
    reinterpret_cast<agl::TextureSamplerData&>(param.texture).Show(texture);
}

void DofOther::Draw(agl::DrawHolder& holder, u32 view, agl::RenderBuffer& buffer, bool flipDepth, f32 nearZ, f32 farZ) {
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
    using engine::TexturePlace;
    constexpr TexturePlace kPlaces[2][3] = {{TexturePlace::DofNearCoc0, TexturePlace::DofFarCoc0, TexturePlace::DofCocMap0},
                                            {TexturePlace::DofNearCoc1, TexturePlace::DofFarCoc1, TexturePlace::DofCocMap1}};
    for (s32 i = 0; i < 2; ++i) {
        nearCoc.textures[i] = AllocTexture(holder, "near_coc_tex", agl::TextureFormat::R16_G16_B16_A16_Float, width, height, kPlaces[i][0]);
        farCoc.textures[i] = AllocTexture(holder, "far_coc_tex", agl::TextureFormat::R16_G16_B16_A16_Float, width, height, kPlaces[i][1]);
        cocMap.textures[i] = AllocTexture(holder, "coc_map_tex", agl::TextureFormat::R16_G16_Float, width, height, kPlaces[i][2]);
    }
    DrawCocMap(holder, view, buffer, nearCoc, farCoc, cocMap, first, second);

    // The map's maxima by tiles, each step half the size
    agl::DynamicTexture* pTiles = cocMap.GetOther();
    agl::DynamicTexture* pOwnTiles = nullptr;
    const agl::DynamicTexture& map = *cocMap.textures[0];
    for (s32 level = 0; level < tileLevelCount;) {
        ++level;
        agl::DynamicTexture* pNext = AllocTileMap(holder, map, static_cast<u32>(level), TexturePlace::DofTiles);
        DrawTileReduce(holder, view, pNext, pTiles);
        FreeTexture(pOwnTiles);
        pTiles = pNext;
        pOwnTiles = pNext;
    }
    if (useNear == 1) {
        agl::DynamicTexture* pVertical = AllocTileMap(holder, *pTiles, 0, TexturePlace::DofTilesVertical);
        DrawTileBlur(holder, view, pVertical, pTiles, 0.0f, 1.0f);
        FreeTexture(pOwnTiles);
        pOwnTiles = AllocTileMap(holder, *pVertical, 0, TexturePlace::DofTilesHorizontal);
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
