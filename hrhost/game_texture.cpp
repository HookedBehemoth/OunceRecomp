// The game's functions of agl_TexResMgr.h and agl_TextureData.h, and the texture manager's entry points
// (games/oot/patches/frame_spine_textures.c: texres_request at each of its calls, the TextureDataMgr's functions)
#include <atomic>
#include <cstring>

#include "agl/agl_TexResMgr.h"
#include "agl/agl_TextureRetry.h"
#include "game_call.h"
#include "hr_host.h"

using hrhost::CallGame;
using hrhost::CallVirtual;

namespace agl {

void* LoadResource(TextureFileHandle& handle, const sead::SafeString& path, const TextureFileLoadArg& arg, s32& error) {
    return CallGame<void*>(GAME_FUNCTION(texres_load_file), &handle, &path, &arg, &error);
}
// The class description the cast checks against: the engine makes it at its first use (a guarded static), and so
// does this
const void* CastTextureFileResource(void* pResource) {
    std::atomic_ref<u64> guard(g_texture_file_class_guard);
    if ((guard.load(std::memory_order_acquire) & 1) == 0) {
        g_texture_file_class = reinterpret_cast<u64>(g_texture_file_class_virtuals) + 0x10;
        guard.fetch_or(1, std::memory_order_release);
    }
    return CallVirtual<const void*>("texture_file_cast", 0, pResource, &g_texture_file_class);
}
const void* GetResTextureFile(const void* pFileData) { return CallGame<const void*>(GAME_FUNCTION(gfx_res_texture_file), pFileData); }
void ReleaseTextureFile(TextureFileHandle& handle) { CallGame<void>(GAME_FUNCTION(texres_handle_release), &handle); }
bool IsMemberCallSet(const TextureMemberCall& call) { return CallVirtual<bool>("texres_call_is_set", 1, &call); }
void ResolveTextureName(const TextureNameResolverCall& call, sead::BufferedSafeString& name, const char** ppFileName,
                        const char** ppTextureName, const ResFileTex* pFile) {
    CallVirtual<void>("texres_name_resolver", 0, &call, &name, ppFileName, ppTextureName, pFile);
}
void SendThreadMessage(void* pThread, s32 message, s32 blockType) { CallVirtual<void>("thread_send_message", 2, pThread, message, blockType); }
void NoteRequestedPath(const sead::SafeString& path) { CallGame<void>(GAME_FUNCTION(texres_note_requested_path), &path); }

sead::Heap* CreateExpHeap(u64 size, const sead::SafeString& name, sead::Heap* pParent, s32 alignment, s32 direction, bool lock) {
    return CallGame<sead::Heap*>(GAME_FUNCTION(sead_exp_heap_create), size, &name, pParent, alignment, direction, static_cast<u32>(lock));
}
// (the engine's helper, f_8005ea70, ends in the heap's tryAlloc, its virtual function 6; the manager's heaps are never null)
void* TryAllocate(sead::Heap* pHeap, u64 size, s32 alignment) {
    return CallVirtual<void*>("sead_heap_try_alloc", 6, pHeap, size, alignment);
}
void* AllocateObject(u64 size, sead::Heap* pHeap, s32 alignment) {
    return CallGame<void*>(GAME_FUNCTION(heap_alloc_ptr), size, pHeap, alignment);
}
void ConstructThread(void* pThread, const sead::SafeString& name, sead::Heap* pHeap, s32 priority, s32 blockType, s64 quitMessage,
                     s32 stackSize, s32 messageQueueSize) {
    CallGame<void>(GAME_FUNCTION(thread_sead_construct), pThread, &name, pHeap, priority, blockType, quitMessage, stackSize,
                   messageQueueSize);
}
void SetThreadAffinity(void* pThread, const u32& cores) { CallGame<void>(GAME_FUNCTION(sead_thread_set_affinity), pThread, &cores); }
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
void InitializeGfxTexture(nn::gfx::Texture& texture, void* pDevice, const void* pInfo, void* pPool, s64 offset, u32 size) {
    CallGame<void>(GAME_FUNCTION(gfx_texture_initialize), &texture, pDevice, pInfo, pPool, offset, size);
}
void InitializeGfxTextureView(nn::gfx::TextureView& view, void* pDevice, const void* pViewInfo) {
    CallGame<void>(GAME_FUNCTION(gfx_texture_view_initialize), &view, pDevice, pViewInfo);
}
// (nn::gfx's MemoryPool is plain memory until its Initialize; agl's has a constructor)
void ConstructPoolContext(TexturePoolContext& pool) {
    std::memset(pool.gfxPool, 0, sizeof(pool.gfxPool));
    CallGame<void>(GAME_FUNCTION(agl_memory_pool_construct), pool.aglPool);
}
void InitializePoolContext(TexturePoolContext& pool, u64 size, void* pMemory) {
    constexpr u32 PoolProperty = 8;
    CallGame<void>(GAME_FUNCTION(agl_memory_pool_create), pool.aglPool, size, pMemory, pool.aglPool + 0x40, PoolProperty);
    CallGame<void>(GAME_FUNCTION(agl_memory_pool_bind_context), pool.aglPool, pool.gfxPool);
}
void FinalizePoolContext(TexturePoolContext& pool) { CallGame<void>(GAME_FUNCTION(gfx_memory_pool_finalize_b), pool.aglPool); }
void DestroyPoolContext(TexturePoolContext& pool) { CallGame<void>(GAME_FUNCTION(agl_memory_pool_destruct), pool.aglPool); }
void FreeToHeap(sead::Heap* pHeap, void* pMemory) { CallVirtual<void>("sead_heap_free", 7, pHeap, pMemory); }
void DestroyHeap(sead::Heap* pHeap) { CallVirtual<void>("sead_heap_destroy", 4, pHeap); }
void DestroyThread(void* pThread) {
    CallVirtual<void>("sead_thread_quit_and_wait", 8, pThread, 0u);
    CallVirtual<void>("sead_thread_delete", 1, pThread);
}
u64 GetPoolPageSize() { return g_texture_pool_page; }
void ConstructDisposer(void* pDisposer, sead::Heap* pHeap) {
    constexpr u32 DisposerKind = 3;
    CallGame<void>(GAME_FUNCTION(sead_disposer_construct), pDisposer, pHeap, DisposerKind);
}
void DestroyDisposer(void* pDisposer) { CallGame<void>(GAME_FUNCTION(sead_disposer_destruct), pDisposer); }

// ---- the host's texture events (the executable's: games/oot/patches/texdata.c) ----
bool OnTextureLoad(TextureData& data, const void* pTexels, bool madeByGame) {
    return CALL_HOST(texture_load, &data, pTexels, static_cast<u32>(madeByGame)) != 0;
}
void OnTextureInitialized(TextureData& data, const void* pTexels, bool madeByGame) {
    CALL_HOST(texture_initialized, &data, pTexels, static_cast<u32>(madeByGame));
}
void OnTextureRebind(TextureData& data, const TexData& description) { CALL_HOST(texture_rebind, &data, &description); }
void SetTextureMoving(const void* pNvnTexture) { CALL_HOST(texture_moving, pNvnTexture); }
void OnTextureCached(TextureData& data, bool cached) { CALL_HOST(texture_cached, &data, static_cast<u32>(cached)); }
void OnTextureDestroyed(TextureData& data) { CALL_HOST(texture_destroyed, &data); }
u64 GetTextureEvictionThreshold(u64 heapFree, u64 threshold) { return CALL_HOST(texture_eviction_threshold, heapFree, threshold); }
void BeginTexturePools() { CALL_HOST(texture_pools_begin); }
void EndTexturePools() { CALL_HOST(texture_pools_end); }

}  // namespace agl

extern "C" __attribute__((visibility("default"))) void* hr_host_spine_texres_request(void* mgr, const void* req, uint32_t flags, uint32_t* status) {
    const agl::TextureRequestResult result = static_cast<agl::TexResMgr*>(mgr)->Request(*static_cast<const agl::TexRequest*>(req), flags);
    *status = result.status;
    return result.pTexture;
}
extern "C" __attribute__((visibility("default"))) void* hr_host_spine_texres_acquire(void* textures, const void* description, const void* key,
                                                                                     void* listener, int32_t* result) {
    return static_cast<agl::TextureDataMgr*>(textures)->Acquire(*static_cast<const agl::TexFileData*>(description),
                                                                 *static_cast<const agl::TexNameKey*>(key),
                                                                 static_cast<agl::TextureListener*>(listener), result);
}
extern "C" __attribute__((visibility("default"))) int32_t hr_host_spine_texres_release(void* textures, const void* key, void* listener) {
    return static_cast<agl::TextureDataMgr*>(textures)->Release(*static_cast<const agl::TexNameKey*>(key),
                                                                 static_cast<agl::TextureListener*>(listener));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_texres_init(void* mgr, const void* arg) {
    static_cast<agl::TexResMgr*>(mgr)->Initialize(*static_cast<const agl::TexResMgrArg*>(arg));
}
extern "C" __attribute__((visibility("default"))) uint32_t hr_host_spine_texres_bind(void* mgr, const void* arg) {
    return static_cast<agl::TexResMgr*>(mgr)->BindResTextures(*static_cast<const agl::BindTexturesArg*>(arg));
}
extern "C" __attribute__((visibility("default"))) uint32_t hr_host_spine_texres_bind_anim(void* mgr, const void* anim, int32_t index, const void* file,
                                                                                         void* listener, uint32_t second, uint64_t arg40,
                                                                                         uint64_t dummyOwner) {
    return static_cast<agl::TexResMgr*>(mgr)->BindMaterialAnimTexture(static_cast<const agl::ResMaterialAnim*>(anim), index,
                                                                      static_cast<const agl::ResFileTex*>(file),
                                                                      static_cast<agl::TextureListener*>(listener),
                                                                      static_cast<u8>(second), arg40, dummyOwner);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_texres_unbind(void* mgr, const void* arg, uint32_t bound) {
    static_cast<agl::TexResMgr*>(mgr)->Rollback(*static_cast<const agl::BindTexturesArg*>(arg), bound);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_texres_anim_release(void* mgr, const void* anim, int32_t index, const void* file,
                                                                                         void* listener) {
    static_cast<agl::TexResMgr*>(mgr)->ReleaseMaterialAnimTexture(static_cast<const agl::ResMaterialAnim*>(anim), index,
                                                                  static_cast<const agl::ResFileTex*>(file),
                                                                  static_cast<agl::TextureListener*>(listener));
}

// ---- agl::TextureDataMgr ----
namespace {
agl::TextureDataMgr& Mgr(void* pMgr) { return *static_cast<agl::TextureDataMgr*>(pMgr); }
const agl::TexNameKey& Key(const void* pKey) { return *static_cast<const agl::TexNameKey*>(pKey); }
agl::TextureListener* Listener(void* pListener) { return static_cast<agl::TextureListener*>(pListener); }
}  // namespace
extern "C" __attribute__((visibility("default"))) void* hr_host_spine_texdata_create_instance(void* heap) {
    return agl::CreateTextureDataMgr(static_cast<sead::Heap*>(heap));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_texdata_delete_instance(void) { agl::DeleteTextureDataMgr(); }
extern "C" __attribute__((visibility("default"))) void hr_host_spine_texdata_holder_destruct(void* holder) {
    agl::DestroyTextureDataMgrHolder(holder);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_texdata_destruct(void* mgr) { Mgr(mgr).~TextureDataMgr(); }
extern "C" __attribute__((visibility("default"))) void hr_host_spine_texdata_heap_create(void* mgr, const void* arg) {
    Mgr(mgr).InitializeHeap(*static_cast<const agl::TextureDataMgrArg*>(arg));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_texdata_shutdown(void* mgr) { Mgr(mgr).Shutdown(); }
extern "C" __attribute__((visibility("default"))) void hr_host_spine_texdata_update(void* mgr) { Mgr(mgr).Update(); }
extern "C" __attribute__((visibility("default"))) void hr_host_spine_texdata_evict_all(void* mgr) { Mgr(mgr).EvictAll(); }
extern "C" __attribute__((visibility("default"))) uint32_t hr_host_spine_texdata_pin(void* mgr, const void* key, uint32_t pin) {
    return pin ? Mgr(mgr).Pin(Key(key)) : Mgr(mgr).Unpin(Key(key));
}
extern "C" __attribute__((visibility("default"))) void* hr_host_spine_texdata_take(void* mgr, const void* key, void* listener) {
    return Mgr(mgr).TakeTexture(Key(key), Listener(listener));
}
extern "C" __attribute__((visibility("default"))) void* hr_host_spine_texdata_from_info(void* mgr, const void* info, const void* key, void* listener,
                                                                                       int32_t* result) {
    const auto& arg = *static_cast<const agl::TextureInfoArg*>(info);
    if (key == nullptr) return Mgr(mgr).AcquireFromInfo(arg, agl::TexNameKey::Make(arg.pName), Listener(listener), result);
    return Mgr(mgr).AcquireFromInfo(arg, Key(key), Listener(listener), result);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_texdata_replace_message(void* mgr, int64_t message) {
    Mgr(mgr).OnReplaceMessage(message);
}
extern "C" __attribute__((visibility("default"))) void* hr_host_spine_texdata_make_alias(void* mgr, const void* alias, const void* target,
                                                                                        void* listener, int32_t* result) {
    return Mgr(mgr).MakeAlias(Key(alias), Key(target), Listener(listener), result);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_texres_retry_message(void* mgr, int64_t message) {
    static_cast<agl::TexResMgr*>(mgr)->OnRetryMessage(message);
}
