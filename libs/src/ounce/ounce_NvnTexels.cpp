// ounce_StorageTexels.h, ounce_Texels.h: bytes in the layout of a texture's storage to its image
#include "ounce_StorageTexels.h"

#include "agl/agl_TextureRegistry.h"
#include "ounce/ounce_Texels.h"
#include "ounce/ounce_Settings.h"
#include "ounce/ounce_TextureStore.h"
#include "hos.h"
#include "os.h"
#include "renderer.h"
#include "gpu_object_api.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <unordered_set>
#include <vector>

namespace ounce {

bool UploadStorage(u32 source, const vk::Texture& texture, const u8* pStorage, u64 size, StorageTexelCounts& counts) {
    const vk::TextureShape& shape = texture.GetShape();
    const vk::FormatBlock block = vk::GetFormatBlock(shape.format);
    if (block.bytes <= 0 || size != texture.GetStorageSize()) return false;
    NVNcopyRegion region = {0, 0, 0, static_cast<int>(shape.width), static_cast<int>(shape.height), 1};
    if (vk::IsLinear(shape)) {
        if (shape.target != nvn::TextureTarget::Target2d || shape.stride == 0) return false;
        vk::UploadTexels(source, texture, 0, 0, region, pStorage, shape.stride, 0);
        ++counts.uploads;
        counts.bytes += static_cast<s64>(size);
        return true;
    }
    const u32 depth = shape.target == nvn::TextureTarget::Target3d ? (shape.depth != 0 ? shape.depth : 1) : texture.GetLayout().layers;
    const u64 rows = static_cast<u64>((shape.width + block.width - 1) / block.width) * ((shape.height + block.height - 1) / block.height) *
                     static_cast<u64>(block.bytes) * depth;
    static thread_local std::vector<u8> t_Rows;
    if (t_Rows.size() < rows) t_Rows.resize(rows);
    const s64 begin = os_now_ns();
    if (vk::CopyLevelToRows(shape, pStorage, size, t_Rows.data()) != rows) return false;
    const s64 ns = os_now_ns() - begin;
    region.depth = static_cast<int>(depth);
    vk::UploadTexels(source, texture, 0, 0, region, t_Rows.data(), 0, 0);
    counts.bytes += static_cast<s64>(size);
    counts.ns += ns;
    if (++counts.uploads <= 3) {
        hos_log("texels: deswizzled %ux%ux%u format %#x (%llu bytes, block height %u) in %.3f ms on thread %s", shape.width, shape.height, depth,
                static_cast<u32>(shape.format), static_cast<unsigned long long>(size), texture.GetLayout().blockHeight, static_cast<f64>(ns) / 1e6,
                hos_thread_name(hos_self()));
    }
    return true;
}

void UploadGameMade(const vk::Texture& texture, u64 storage) {
    static StorageTexelCounts s_Counts;
    if (storage == 0) return;
    const u64 size = texture.GetStorageSize();
    const char* pWhy = texture.GetLevels() > 1 ? "more than one level"
                     : !hos_guest_range(storage, size) ? "its data outside guest memory"
                     : !UploadStorage(GPU_TEXELS_CPU, texture, reinterpret_cast<const u8*>(storage), size, s_Counts) ? "a layout not deswizzled" : nullptr;
    if (pWhy == nullptr) return;
    char line[200];
    std::snprintf(line, sizeof line, "texture %dx%d format %#x at %#llx: %s", texture.GetWidth(), texture.GetHeight(), static_cast<u32>(texture.GetFormat()),
                  static_cast<unsigned long long>(texture.GetGpuAddress()), pWhy);
    hos_log("texels: ERROR: a texture the game's code made, not handed over: %s", line);
    gpu_host_event("a texture the game's code made, not handed over", line);
}

void ReportNotUploaded(const char* pWhat, u64 address, u64 size, const vk::Texture* pTexture) {
    static std::atomic<s32> s_Told;
    char line[240];
    std::snprintf(line, sizeof line, "%s: %#llx (%llu bytes) is no live texture's whole storage (%s %llu bytes)", pWhat,
                  static_cast<unsigned long long>(address), static_cast<unsigned long long>(size),
                  pTexture != nullptr ? "the texture there has" : "no texture there",
                  static_cast<unsigned long long>(pTexture != nullptr ? pTexture->GetStorageSize() : 0));
    if (++s_Told <= 16) hos_log("texels: ERROR: a CPU texel write not handed over: %s", line);
    gpu_host_event("a CPU texel write not handed over", line);
}

namespace {

const vk::Texture* GetRegistered(const agl::TextureData& texture) {
    if (texture.textureId == agl::TextureData::NoTexture) return nullptr;
    return agl::GetRenderManager().GetTexture(texture.textureId).pNvnTexture;
}

}  // namespace

bool HandOverStorageTexels(const agl::TextureData& texture, const void* pTexels, u64 size) {
    static StorageTexelCounts s_Counts;
    static volatile int64_t s_Refused = 0;
    if (setting_bool(SET_DBG_NOASSETS)) return false;
    const vk::Texture* pNvnTexture = GetRegistered(texture);
    if (pNvnTexture != nullptr && UploadStorage(GPU_TEXELS_CPU, *pNvnTexture, static_cast<const u8*>(pTexels), size, s_Counts)) {
        return true;
    }
    if (os_atomic_inc(&s_Refused) <= 5) {
        hos_log("texels: %llu bytes for a texture %ux%u, format %#x: %s", static_cast<unsigned long long>(size), texture.shape.width,
                texture.shape.height, texture.shape.nvnFormat, pNvnTexture != nullptr ? "a layout not made into rows" : "it is not registered");
    }
    return false;
}

namespace {
StorageTexelCounts s_LoadedTiles, s_KeptTiles;
std::atomic<s64> s_RefusedTiles;
std::mutex s_WrittenMutex;
std::unordered_set<const tera::ResourceData*> s_WrittenTiles;   // (under s_WrittenMutex)
}  // namespace

void MarkTileWritten(const tera::ResourceData* pTile) {
    const std::lock_guard lock(s_WrittenMutex);
    s_WrittenTiles.insert(pTile);
}

bool TakeTileWritten(const tera::ResourceData* pTile) {
    const std::lock_guard lock(s_WrittenMutex);
    return s_WrittenTiles.erase(pTile) != 0;
}

TileCounts GetTileCounts() {
    return {s_LoadedTiles.uploads, s_KeptTiles.uploads, s_LoadedTiles.bytes + s_KeptTiles.bytes, s_RefusedTiles,
            static_cast<f64>(s_LoadedTiles.ns + s_KeptTiles.ns) / 1e6};
}

void HandOverTile(const agl::TextureData& tile, TileEvent event) {
    if (!IsTextureStoreOn()) return;
    const bool isLoaded = event == TileEvent::Loaded;
    const vk::Texture* pNvnTexture = GetRegistered(tile);
    const auto* pTexels = tile.GetCpuAddress();
    if (pNvnTexture != nullptr && pTexels != nullptr &&
        UploadStorage(isLoaded ? GPU_TEXELS_TERRAIN : GPU_TEXELS_TERRAIN_KEPT, *pNvnTexture, pTexels, tile.shape.size,
                      isLoaded ? s_LoadedTiles : s_KeptTiles)) {
        return;
    }
    ++s_RefusedTiles;
    ReportNotUploaded("a terrain tile", reinterpret_cast<uintptr_t>(pTexels), tile.shape.size, pNvnTexture);
}

void HandOverWrittenStorage(const agl::TextureData& texture) {
    if (setting_bool(SET_DBG_NOASSETS)) return;
    const void* pStorage = texture.GetCpuAddress();
    if (pStorage == nullptr || HandOverStorageTexels(texture, pStorage, texture.shape.size)) return;
    ReportNotUploaded("a texture's written storage", static_cast<uint64_t>(reinterpret_cast<uintptr_t>(pStorage)), texture.shape.size,
                          GetRegistered(texture));
}

}  // namespace ounce
