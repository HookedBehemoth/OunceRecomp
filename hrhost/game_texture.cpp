// The game's functions of agl_TexResMgr.h and agl_TextureData.h, and the texture manager's entry points
// (games/oot/patches/frame_spine_textures.c: texres_request at each of its calls, the TextureDataMgr's functions)
#include <atomic>
#include <cstring>

#include "agl/agl_TexResMgr.h"
#include "agl/agl_TextureRetry.h"
#include "game_call.h"
#include "game_functions.h"
#include "hr_host.h"

using hrhost::CallVirtual;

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
// (the movers' objects: their class is not known, no game code stores them, so nothing names their tables)
void CallMoverCopier(void* pCopier, u64 to, u64 from, u64 size) { CallVirtual<void>("texheap_mover_copy", 0, pCopier, to, from, size); }
s32 CallMoverComparator(void* pComparator, u64 first, u64 second) {
    return CallVirtual<s32>("texheap_mover_compare", 0, pComparator, first, second);
}
const void* GetCompactionThreadFunction() { return reinterpret_cast<const void*>(&f_texheap_compaction_thread); }
const void* GetReplaceThreadFunction() { return reinterpret_cast<const void*>(&f_texdata_replace_thread); }
const void* GetRetryThreadFunction() { return reinterpret_cast<const void*>(&f_texres_retry_thread); }
u64 GetPoolPageSize() { return g_texture_pool_page; }
void ConstructDisposer(void* pDisposer, sead::Heap* pHeap) {
    constexpr u32 DisposerKind = 3;
    hrhost::guest::ConstructDisposer(pDisposer, pHeap, DisposerKind);
}

// ---- the host's texture events (the executable's: games/oot/patches/texdata.c) ----
bool OnTextureLoad(TextureDataUnit& data, const void* pTexels, bool madeByGame) {
    return CALL_HOST(texture_load, &data, pTexels, static_cast<u32>(madeByGame)) != 0;
}
void OnTextureInitialized(TextureDataUnit& data, const void* pTexels, bool madeByGame) {
    CALL_HOST(texture_initialized, &data, pTexels, static_cast<u32>(madeByGame));
}
void OnTextureRebind(TextureDataUnit& data, const TexData& description) { CALL_HOST(texture_rebind, &data, &description); }
void SetTextureMoving(const void* pNvnTexture) { CALL_HOST(texture_moving, pNvnTexture); }
void OnTextureCached(TextureDataUnit& data, bool cached) { CALL_HOST(texture_cached, &data, static_cast<u32>(cached)); }
void OnTextureDestroyed(TextureDataUnit& data) { CALL_HOST(texture_destroyed, &data); }
u64 GetTextureEvictionThreshold(u64 heapFree, u64 threshold) { return CALL_HOST(texture_eviction_threshold, heapFree, threshold); }
void BeginTexturePools() { CALL_HOST(texture_pools_begin); }
void EndTexturePools() { CALL_HOST(texture_pools_end); }
void CopyMovedBytes(u64 to, u64 from, u64 size) { CALL_HOST(texheap_copy, to, from, size); }

}  // namespace agl

extern "C" __attribute__((visibility("default"))) void* hr_host_spine_texres_request(void* mgr, const void* req, uint32_t flags, uint32_t* status) {
    const agl::TextureRequestResult result = static_cast<agl::TexResMgr*>(mgr)->Request(*static_cast<const agl::TexRequest*>(req), flags);
    *status = result.status;
    return result.pTexture;
}

// ---- agl::TextureDataMgr ----
namespace {
agl::TextureDataMgr& Mgr(void* pMgr) { return *static_cast<agl::TextureDataMgr*>(pMgr); }
const agl::TexNameKey& Key(const void* pKey) { return *static_cast<const agl::TexNameKey*>(pKey); }
agl::TextureListener* Listener(void* pListener) { return static_cast<agl::TextureListener*>(pListener); }
}  // namespace
extern "C" __attribute__((visibility("default"))) void hr_host_spine_texdata_destruct(void* mgr) { Mgr(mgr).~TextureDataMgr(); }
extern "C" __attribute__((visibility("default"))) void* hr_host_spine_texdata_from_info(void* mgr, const void* info, const void* key, void* listener,
                                                                                       int32_t* result) {
    const auto& arg = *static_cast<const agl::TextureInfoArg*>(info);
    if (key == nullptr) return Mgr(mgr).AcquireFromInfo(arg, agl::TexNameKey::Make(arg.pName), Listener(listener), result);
    return Mgr(mgr).AcquireFromInfo(arg, Key(key), Listener(listener), result);
}

// ---- aglTextureDataMgr::CompactibleHeap (libs/src/agl/agl_CompactibleHeap.cpp): every heap's, the game's own included ----
namespace {
agl::CompactibleHeap& Heap(void* pHeap) { return *static_cast<agl::CompactibleHeap*>(pHeap); }
agl::TextureMemory& Memory(void* pMemory) { return *static_cast<agl::TextureMemory*>(pMemory); }
}  // namespace
extern "C" __attribute__((visibility("default"))) void hr_host_spine_texmem_free(void* heap, void* memory) {
    Memory(memory).FreeFrom(Heap(heap));
}
