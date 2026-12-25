// The textures' texels from the prepared store: a load is tied to its record there before the texture's NVN object is
// made, and that makes the image. The texture's own storage is never written: the host's back end does not read it
// (docs/direct/texture-streaming.md)
#include "ounce/ounce_TextureStore.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <vector>

#include "agl/agl_TextureData.h"
#include "hos.h"
#include "nn/gfx/gfx_ResTextureFile.h"
#include "nn/util/util_ContainerOf.h"
#include "nvn_texels.h"
#include "ounce/ounce_Texels.h"
#include "os.h"
#include "rx_nvn.h"
#include "ounce/ounce_Settings.h"
#include "vk_list_api.h"
#include "vk_address_map.h"

namespace ounce {

namespace {

using nn::gfx::ResTexture;

std::atomic<s64> s_Loads, s_SkippedCopies, s_SkippedBytes, s_InPlace, s_Rebinds;
std::atomic<u64> s_HeapBegin, s_HeapEnd;   // the texture heap's CPU range

/// The store's folder: the setting, else prepared/ in the game's folder (ounce build makes it)
void FindStore(char (&path)[1024]) {
    if (const char* pSetting = setting_str(SET_PREPARED); *pSetting != '\0') {
        std::snprintf(path, sizeof(path), "%s", pSetting);
    } else {
        char exe[1024];
        char* pSlash = os_exe_path(exe, sizeof(exe)) != 0 ? std::strrchr(exe, '/') : nullptr;
        if (pSlash != nullptr) *pSlash = '\0';
        std::snprintf(path, sizeof(path), "%s/prepared", pSlash != nullptr ? exe : ".");
    }
    char real[1024];
    if (realpath(path, real) != nullptr) std::snprintf(path, sizeof(path), "%s", real);
}

/// The bytes of [begin, end) with memory behind them
u64 CountResident(u64 begin, u64 end) {
    const u64 page = os_page_size();
    begin &= ~(page - 1);
    if (begin >= end) return 0;
    std::vector<unsigned char> pages((end - begin) / page + 1);
    if (os_mem_resident(reinterpret_cast<const void*>(begin), end - begin, pages.data()) != 0) return 0;
    u64 count = 0;
    for (const unsigned char bits : pages) count += bits & 1u;
    return count * page;
}

long long Megabytes(u64 bytes) { return static_cast<long long>(bytes >> 20); }

/// Every ten seconds: the memory, the loads and the events
void Report(void*) {
    constexpr s64 kInterval = 10'000'000'000;
    for (;;) {
        os_sleep_ns(kInterval);
        const u64 begin = s_HeapBegin, end = s_HeapEnd;
        hos_log("assets: resident: the asset heap %lld of %lld MB, guest memory %lld MB; copies skipped: loads %lld of %lld (%lld MB); "
                "in-place textures %lld, rebinds %lld%s",
                Megabytes(CountResident(begin, end)), Megabytes(end - begin), Megabytes(hos_mem_resident()),
                static_cast<long long>(s_SkippedCopies), static_cast<long long>(s_Loads), Megabytes(static_cast<u64>(s_SkippedBytes.load())),
                static_cast<long long>(s_InPlace), static_cast<long long>(s_Rebinds),
                IsTextureStoreOn() ? "" : " (debug.noassets: the store is off)");
        if (!IsTextureStoreOn()) continue;
        const TileCounts tiles = GetTileCounts();
        hos_log("assets: terrain tiles: %lld loaded, %lld from memory kept (%lld MB, %.1f ms), %lld not handed over", (long long)tiles.loaded,
                (long long)tiles.kept, Megabytes(static_cast<u64>(tiles.bytes)), tiles.milliseconds, (long long)tiles.refused);
        const TextureEventCounts events = GetTextureEventCounts();
        const HeapCopyCounts copies = GetHeapCopyCounts();
        hos_log("assets: texture events: created %lld, aliases %lld, moved %lld, released to the cache %lld, taken back %lld, "
                "destroyed %lld; in the cache now %lld (unknown textures %lld); the heap's compaction copied %lld blocks (%lld MB): pages "
                "copied %lld, left unbacked or zero %lld, released %lld, zeroed %lld; checked %lld, of them differing %lld",
                (long long)events.created, (long long)events.aliases, (long long)events.moved, (long long)events.cached,
                (long long)events.takenBack, (long long)events.destroyed, (long long)events.inCache, (long long)events.unknown,
                (long long)copies.blocks, Megabytes(static_cast<u64>(copies.bytes)), (long long)copies.copiedPages, (long long)copies.leftPages,
                (long long)copies.releasedPages, (long long)copies.zeroedPages, (long long)copies.checkedBlocks, (long long)copies.badBlocks);
    }
}

bool OpenStore() {
    os_thread_release(os_thread_start(Report, nullptr, 0, "assets mem"));
    if (setting_bool(SET_DBG_NOASSETS) != 0) return false;
    char folder[1024];
    FindStore(folder);
    hos_log("assets: the prepared store: %s (prepared)", folder);
    char textures[1100];
    std::snprintf(textures, sizeof(textures), "%s/tex", folder);
    gpu_assets_open(textures);
    return true;
}

/// The texture heap's range, from the first block in it: its textures need a load
void FindHeap(u64 block) {
    static std::once_flag s_Once;
    std::call_once(s_Once, [block] {
        vk::AddressRange pool;
        if (!vk::FindAddressRange(block, &pool)) {
            hos_log("assets: the asset heap's pool not found (block %#llx)", static_cast<unsigned long long>(block));
            return;
        }
        s_HeapBegin = pool.cpu;
        s_HeapEnd = pool.cpu + pool.size;
        if (IsTextureStoreOn()) gpu_asset_pool(pool.gpu, pool.gpu + pool.size);
    });
}

/// NVN's object in a texture's, whether it is made yet or not
const NvnTextureObject* GetNvnObject(const ResTexture& texture) {
    return static_cast<nn::gfx::TextureObject*>(texture.pTexture)->GetStorage();
}

/// What the store is asked for: the texture's name and description, for that object
gpu_asset_key MakeKey(const ResTexture& texture, const NvnTextureObject* pObject, u32 path) {
    gpu_asset_key key = {};
    key.tex = pObject;
    key.path = path;
    key.format = texture.info.format;
    key.width = static_cast<u32>(texture.info.width);
    key.height = static_cast<u32>(texture.info.height);
    key.layers = static_cast<u32>(texture.info.arrayLength);
    key.mips = texture.info.mipCount;
    key.image_size = texture.imageSize;
    if (texture.pName != nullptr) {
        key.name = texture.pName->text;
        key.name_len = texture.pName->length;
    }
    return key;
}

}  // namespace

bool IsTextureStoreOn() {
    static const bool s_IsOn = OpenStore();
    return s_IsOn;
}

}  // namespace ounce

namespace agl {

using namespace ounce;

bool OnTextureLoad(TextureDataUnit& data, const void* pTexels, bool madeByGame) {   // DEVIATION(texture-texels-host-store)
    if (data.memory.pAddress != nullptr) FindHeap(data.memory.GetAddress() + TextureMemory::HeaderSize);
    if (!IsTextureStoreOn() || data.texture.pTexture == nullptr) return false;
    gpu_asset_key key = MakeKey(data.texture, GetNvnObject(data.texture), madeByGame ? GPU_ASSET_CPU : GPU_ASSET_LOAD);
    // (the record is found by where its texels lie in their file: the one whose file header is that far before them)
    key.data = pTexels;
    // (without texels: an alias, whose image is that of the texture it has its memory from)
    TextureDataUnit& owner = data.GetMemoryOwner();
    const bool isAlias = pTexels == nullptr && &owner != &data && owner.texture.pTexture != nullptr;
    if (isAlias) {
        key.path = GPU_ASSET_SAME;
        key.same_as = GetNvnObject(owner.texture);
    }
    gpu_asset_load(&key);
    NoteTextureMade(&data, isAlias);
    ++s_Loads;
    if (pTexels == nullptr) return false;
    ++s_SkippedCopies;
    s_SkippedBytes += data.texture.imageSize;
    return true;
}

void OnTextureInitialized(TextureDataUnit& data, const void* pTexels, bool madeByGame) {
    if (madeByGame && IsTextureStoreOn()) nvn_texels_cpu_made(GetNvnObject(data.texture), reinterpret_cast<u64>(pTexels));
}

void OnTextureRebind(TextureDataUnit& data, const TexData& description) {
    if (!IsTextureStoreOn() || data.texture.pTexture == nullptr) return;
    ++s_Rebinds;
    gpu_asset_key key = MakeKey(description, GetNvnObject(data.texture), GPU_ASSET_REBIND);
    key.data = description.ppMips != nullptr ? description.ppMips[0] : nullptr;
    gpu_asset_load(&key);
}

}  // namespace agl

namespace nn::gfx {

void OnFileTextureInitialize(const ResTexture& texture) {
    if (!ounce::IsTextureStoreOn()) return;
    const auto& file = *util::ContainerOf(texture.pContainer, &ResTextureFile::container);
    gpu_asset_key key = ounce::MakeKey(texture, ounce::GetNvnObject(texture), GPU_ASSET_INPLACE);
    s32 index = 0;
    while (index < file.container.textureCount && file.GetResTexture(index) != &texture) ++index;
    key.index = static_cast<u32>(index);
    key.data_offset = static_cast<u32>(texture.ppMips[0] - reinterpret_cast<const u8*>(&file));
    if (index == file.container.textureCount) key.name = nullptr;   // (a description made outside its file: no record)
    gpu_asset_load(&key);
    ++ounce::s_InPlace;
}

}  // namespace nn::gfx
