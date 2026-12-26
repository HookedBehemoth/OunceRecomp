// The textures' texels: from the prepared store, whose record a load names before its texture is made, or from the CPU
// (libs/src/vk/vk_assets.cpp; docs/direct/texture-streaming.md). Any thread
#pragma once

#include <string_view>

#include "nn/types.h"
#include "nn/gfx/gfx_Enum.h"

namespace vk {

class Texture;
class TextureView;
struct Image;

/// What a load does to a texture
enum class AssetLoad : u32 {
    File,         ///< its data comes from its file's
    InPlace,      ///< its data is its file's, where the file was read to
    Rebind,       ///< a live texture gets another file's data: a record found replaces the one it had, else that stays
    Alias,        ///< it has the texels of another texture, which was loaded before, and no data
    MadeByGame,   ///< the game's code made its texels: they are not in the store, and UploadTexels brings them
};

/// The texture that a load makes next, as its file describes it
struct AssetKey {
    const Texture* pRebound = nullptr;   ///< (Rebind) the texture as it was
    AssetLoad load = AssetLoad::File;
    std::string_view name;   ///< its name in the file (null: the data is not from a file)
    u32 format = 0;          ///< and its description there: an nn::gfx ImageFormat
    u32 width = 0;
    u32 height = 0;
    u32 layers = 0;
    u32 mips = 0;
    u32 imageSize = 0;
    u32 index = 0;        ///< (InPlace) its number in the file
    u32 dataOffset = 0;   ///< (InPlace) where its first level lies in the file
    /// (else) its first level where the file was read to: the record is the one whose file's header lies that far before it.
    /// Null: it has no data, and its name and description tell
    const void* pData = nullptr;
    const Texture* pAliased = nullptr;   ///< (Alias)
};

/// The store's folder (index.bin, pack_NNN.bin), once
void OpenAssets(const char* pFolder);
/// The image of a terrain tile, which the tile's data holds. What the GPU put into it stays while no texture is over the tile's
/// memory, and is there for the next one: a tile's normal map is drawn once, and its texture is made again
struct TileImage {
    Image* pImage = nullptr;   ///< (the back end's)
};
/// The tile's memory is freed
void ReleaseTile(TileImage& tile);

/// What a texture is made of, which its maker passes to vk::Texture::Initialize. None: the storage it lies in
struct TextureContent {
    u32 record = 0;              ///< the store's record (0: none), whose image all textures of one content share
    Image* pImage = nullptr;     ///< another texture's image, which lives
    const Texture* pOver = nullptr;   ///< the texture whose storage it lies in: they share the image when they have one shape
    TileImage* pTile = nullptr;       ///< the terrain tile whose memory it lies in
    bool isOwn = false;          ///< an image of its own, empty, wherever its storage lies
    const char* pMiss = nullptr; ///< it is the store's, which has no record of it: why. Making it is fatal
};
TextureContent FindContent(const AssetKey& key);
/// The pool of the game's texture heap: a texture there needs a content
void SetAssetHeap(u64 begin, u64 end);

/// Where the texels that the CPU brings are from
enum class TexelSource : u32 {
    Game,        ///< written by the game's code
    Tile,        ///< a terrain tile's, loaded
    KeptTile,    ///< a terrain tile's that its memory still held when a texture was made there again: only into an image that
                 ///< nothing has written
};
/// A region of the texture's level and first layer (rows and layers of so many bytes; 0: packed)
void UploadTexels(TexelSource source, const Texture& texture, u32 level, u32 firstLayer, const nn::gfx::CopyRegion& region, const u8* pTexels,
                  u64 rowSize, u64 layerSize);

/// The region's texels, tightly packed, into the image or out of it. The view gives the level and the first layer (null: the
/// first ones); its format is the texture's. A read is fatal: agl reads a texture with
/// a copy into a buffer, which it waits for (agl::ReadTexels), and nothing else reads one
void WriteTexels(const Texture* pTexture, const TextureView* pView, const nn::gfx::CopyRegion& region, const u8* pTexels);
void ReadTexels(const Texture* pTexture, const TextureView* pView, const nn::gfx::CopyRegion& region, u8* pTexels);

}  // namespace vk
