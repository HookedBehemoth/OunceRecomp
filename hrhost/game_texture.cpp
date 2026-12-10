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

bool IsMemberCallSet(const TextureMemberCall& call) { return CallVirtual<bool>("texres_call_is_set", 1, &call); }
void ResolveTextureName(const TextureNameResolverCall& call, sead::BufferedSafeString& name, const char** ppFileName,
                        const char** ppTextureName, const ResFileTex* pFile) {
    CallVirtual<void>("texres_name_resolver", 0, &call, &name, ppFileName, ppTextureName, pFile);
}
void SendThreadMessage(void* pThread, s32 message, s32 blockType) { CallVirtual<void>("thread_send_message", 2, pThread, message, blockType); }

// (the engine's helper, f_8005ea70, ends in the heap's tryAlloc, its virtual function 6; the manager's heaps are never null)
void* TryAllocate(sead::Heap* pHeap, u64 size, s32 alignment) {
    return CallVirtual<void*>("sead_heap_try_alloc", 6, pHeap, size, alignment);
}
void StartThread(void* pThread) { CallVirtual<void>("sead_thread_start", 5, pThread); }
void AdjustHeap(sead::Heap* pHeap) { CallVirtual<void>("sead_heap_adjust", 5, pHeap); }
void ResetOwner(TexResOwner& owner) { CallVirtual<void>("texres_owner_reset", 3, &owner); }

// ---- agl_TextureData.h ----
void NotifyTextureUser(const TextureListener& listener, TexData& texture) {
    CallVirtual<void>("texture_user_notify", 0, listener.pUser, &texture, listener.pArg);
}
void NotifyReplaceOwner(void* pOwner, const u32& hash, TexData& texture, bool finished) {
    CallVirtual<void>("texture_replace_owner_notify", 0, pOwner, &hash, &texture, static_cast<u32>(finished));
}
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
void FreeToHeap(sead::Heap* pHeap, void* pMemory) { CallVirtual<void>("sead_heap_free", 7, pHeap, pMemory); }
void DestroyHeap(sead::Heap* pHeap) { CallVirtual<void>("sead_heap_destroy", 4, pHeap); }
void DestroyThread(void* pThread) {
    CallVirtual<void>("sead_thread_quit_and_wait", 8, pThread, 0u);
    CallVirtual<void>("sead_thread_delete", 1, pThread);
}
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
