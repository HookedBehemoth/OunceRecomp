// The game's functions of agl_TexResMgr.h and agl_TextureData.h, and the texture manager's entry points
// (games/oot/patches/frame_spine_textures.c: texres_request at each of its calls, the TextureDataMgr's functions)
#include <atomic>
#include <cstring>

#include "agl/agl_TexResMgr.h"
#include "agl/agl_TextureRetry.h"
#include "nn/gfx/gfx_Texture.h"
#include "game_call.h"
#include "game_functions.h"
#include "hr_host.h"

namespace agl {

// ---- agl_TextureData.h ----
// (nn::gfx's MemoryPool is plain memory until its Initialize; agl's has a constructor)
void ConstructPoolContext(TexturePoolContext& pool) {
    std::memset(pool.gfxPool, 0, sizeof(pool.gfxPool));
    hrhost::guest::ConstructMemoryPool(pool.aglPool);
}
void InitializePoolContext(TexturePoolContext& pool, u64 size, void* pMemory) {
    constexpr u32 PoolProperty = 8;
    hrhost::guest::CreateMemoryPool(pool.aglPool, size, pMemory, pool.aglPool + 0x40, PoolProperty);
    hrhost::guest::BindMemoryPool(pool.aglPool, pool.gfxPool);
}
void FinalizePoolContext(TexturePoolContext& pool) { hrhost::guest::FinalizeMemoryPool(pool.aglPool); }
void DestroyPoolContext(TexturePoolContext& pool) { hrhost::guest::DestroyMemoryPool(pool.aglPool); }
const void* GetCompactionThreadFunction() { return reinterpret_cast<const void*>(&f_texheap_compaction_thread); }
const void* GetReplaceThreadFunction() { return reinterpret_cast<const void*>(&f_texdata_replace_thread); }
const void* GetRetryThreadFunction() { return reinterpret_cast<const void*>(&f_texres_retry_thread); }
u64 GetPoolPageSize() { return g_texture_pool_page; }
void ConstructDisposer(void* pDisposer, sead::Heap* pHeap) {
    constexpr u32 DisposerKind = 3;
    hrhost::guest::ConstructDisposer(pDisposer, pHeap, DisposerKind);
}

// ---- the host's texture events (the game's patches: games/oot/patches/texdata.c, assets.c) ----
bool OnTextureLoad(TextureDataUnit& data, const void* pTexels, bool madeByGame) {
    return CALL_HOST(hr_host_texture_load, &data, pTexels, static_cast<u32>(madeByGame)) != 0;
}
void OnTextureInitialized(TextureDataUnit& data, const void* pTexels, bool madeByGame) {
    CALL_HOST(hr_host_texture_initialized, &data, pTexels, static_cast<u32>(madeByGame));
}
void OnTextureRebind(TextureDataUnit& data, const TexData& description) { CALL_HOST(hr_host_texture_rebind, &data, &description); }
void SetTextureMoving(const void* pNvnTexture) { CALL_HOST(hr_host_texture_moving, pNvnTexture); }
void OnTextureCached(TextureDataUnit& data, bool cached) { CALL_HOST(hr_host_texture_cached, &data, static_cast<u32>(cached)); }
void OnTextureDestroyed(TextureDataUnit& data) { CALL_HOST(hr_host_texture_destroyed, &data); }
u64 GetTextureEvictionThreshold(u64 heapFree, u64 threshold) { return CALL_HOST(hr_host_texture_eviction_threshold, heapFree, threshold); }
void BeginTexturePools() { CALL_HOST(hr_host_texture_pools_begin); }
void EndTexturePools() { CALL_HOST(hr_host_texture_pools_end); }
void CopyMovedBytes(u64 to, u64 from, u64 size) { CALL_HOST(hr_host_texheap_copy, to, from, size); }

}  // namespace agl

namespace nn::gfx {
void OnTextureInitialize(const Texture* pTexture, const TextureInfoData& info) {
    CALL_HOST(hr_host_texture_object_init, const_cast<Texture*>(pTexture), &info);
}
}  // namespace nn::gfx

void* hr_host_spine_texres_request(void* mgr, const void* req, uint32_t flags, uint32_t* status) {
    const agl::TextureRequestResult result = static_cast<agl::TexResMgr*>(mgr)->Request(*static_cast<const agl::TexRequest*>(req), flags);
    *status = result.status;
    return result.pTexture;
}


