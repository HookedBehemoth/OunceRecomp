// The game's functions of agl_TexResMgr.h and agl_TextureData.h, and the texture manager's entry points
// (games/oot/patches/frame_spine.c: texres_request at each of its calls, texres_acquire, texres_release)
#include <atomic>
#include <cstdio>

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

TextureData* AllocateTextureData(TextureDataMgr& mgr, u64 resourceSize) {
    return CallGame<TextureData*>(GAME_FUNCTION(texdata_alloc), &mgr, resourceSize);
}
s32 CreateTexture(TextureDataMgr& mgr, TextureData*& pData, const TexData& description, const void* pTexels, const TexNameKey& key,
                  TextureListener* pListener) {
    return CallGame<s32>(GAME_FUNCTION(texdata_create), &mgr, &pData, &description, pTexels, &key, pListener);
}
void DestroyTexture(TextureData& data, bool unk) { CallGame<void>(GAME_FUNCTION(texdata_destroy), &data, static_cast<u32>(unk)); }
void DropTextureReplace(TextureDataMgr& mgr, TextureData& data) { CallGame<void>(GAME_FUNCTION(texdata_drop_replace), &mgr, &data); }
void FreeTextureMemoryLater(TextureDataMgr& mgr, TextureData& data) { CallGame<void>(GAME_FUNCTION(texdata_slot_delayed_free), &mgr, &data); }
void MarkTextureMemoryEvictable(TextureMemory& memory, bool evictable) {
    CallGame<void>(GAME_FUNCTION(texheap_mark_evictable), &memory, static_cast<u32>(evictable));
}
void EvictTexture(TextureDataMgr& mgr, TextureData& data) { CallGame<void>(GAME_FUNCTION(texdata_evict), &mgr, &data); }
bool StartTextureReplace(TextureDataMgr& mgr, void* pDevice, const TexNameKey& key, const TexFileData& description, u64 owner) {
    return CallGame<bool>(GAME_FUNCTION(texdata_replace_start), &mgr, pDevice, &key, &description, owner);
}

s32 CreateTextureFromInfo(TextureDataMgr& mgr, TextureData*& pData, const TextureInfoArg& info, const void* pTexels, const TexNameKey& key,
                          TextureListener* pListener) {
    return CallGame<s32>(GAME_FUNCTION(texdata_from_texture_info), &mgr, &pData, &info, pTexels, &key, pListener);
}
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
extern "C" void (*g_texdiag)(const char*);
static void TexDiagLog(const char* line) { CALL_HOST(log, line); }
extern "C" __attribute__((visibility("default"))) void hr_host_spine_texres_init(void* mgr, const void* arg) {
    g_texdiag = TexDiagLog;
    { char l[128]; std::snprintf(l, sizeof l, "TEXDIAG texresmgr %p", mgr); TexDiagLog(l); }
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
