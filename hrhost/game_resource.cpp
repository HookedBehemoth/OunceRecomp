// The engine's resource system: its entry points that are libs code (games/oot/patches/resource.c) and the game's
// functions libs still calls (the job queue's, the per-thread tables, the making of the resource);
// work/handover/asset-loading.md
#include "engine/engine_Resource.h"
#include "engine/engine_Virtual.h"
#include "game_call.h"
#include "hr_host.h"
#include "nn/gfx/gfx_ResTextureFile.h"
#include "sead/sead_SafeString.h"

#include <atomic>

using hrhost::CallGame;

namespace {

/// A class description the engine makes at its first use (a guarded static): made the same way here
const u64* GetClassDescription(u64& description, u64& guard, const uint8_t* pVirtuals) {
    std::atomic_ref<u64> guardWord(guard);
    if ((guardWord.load(std::memory_order_acquire) & 1) == 0) {
        description = reinterpret_cast<u64>(pVirtuals) + 0x10;
        guardWord.fetch_or(1, std::memory_order_release);
    }
    return &description;
}

}  // namespace

namespace engine::res {

void* GetThreadContext(ThreadContextTable* pTable) { return CallGame<void*>(GAME_FUNCTION(thread_context_get), pTable); }
BinaryResource* CastBinaryResource(Resource* pResource) {
    const u64* pClass = GetClassDescription(g_binary_resource_class, g_binary_resource_class_guard, g_binary_resource_class_virtuals);
    return engine::CallVirtual<BinaryResource*>("binary_file_resource_cast", 0, pResource, pClass);
}
PagedHeap* CastPagedHeap(void* pHeap) {
    constexpr usize kVirtual_Cast = 0x10 / sizeof(void*);
    const u64* pClass = GetClassDescription(g_paged_heap_class, g_paged_heap_class_guard, g_paged_heap_class_virtuals);
    return engine::CallVirtual<PagedHeap*>("paged_heap_cast", kVirtual_Cast, pHeap, pClass);
}
u64 GetAllocatorSize(void* pAllocator) {
    constexpr usize kVirtual_GetSize = 0x78 / sizeof(void*);
    return engine::CallVirtual<u64>("resource_allocator_size", kVirtual_GetSize, pAllocator);
}
bool Resource::SetUp() {
    constexpr usize kVirtual_SetUp = 0x58 / sizeof(void*);
    return engine::CallVirtual<bool>("resource_set_up", kVirtual_SetUp, this);
}
bool BinaryResource::Create(void* pFileData, u32 fileSize, void* pAllocator) {
    constexpr usize kVirtual_Create = 0x48 / sizeof(void*);
    return engine::CallVirtual<bool>("binary_resource_create", kVirtual_Create, this, pFileData, fileSize, pAllocator);
}

void ResourceListener::OnStatus(s32 status, const char* const* ppPath, s32 unk) {
    constexpr usize kVirtual_OnStatus = 0xa8 / sizeof(void*);
    engine::CallVirtual<void>("resource_listener_status", kVirtual_OnStatus, this, status, ppPath, unk);
}

void ResourceListener::OnRequest(const sead::SafeString& path, const FileLoadArg& request) {
    constexpr usize kVirtual_OnRequest = 0xb0 / sizeof(void*);
    engine::CallVirtual<void>("resource_listener_request", kVirtual_OnRequest, this, &path, &request);
}

}  // namespace engine::res

namespace engine {

void SubmitJob(JobPool* pPool, JobSubmit& submit) { CallGame<void>(GAME_FUNCTION(job_queue_submit), pPool, &submit); }
void JobQueue::Signal() { CallGame<void>(GAME_FUNCTION(job_queue_signal), this); }
void JobQueue::MoveLevel(bool* pMoved, s32 direction) { CallGame<void>(GAME_FUNCTION(job_queue_move_level), this, pMoved, direction); }
void JobQueue::WakeThreads(u8 threadLevel, uintptr_t thread) {
    CallGame<void>(GAME_FUNCTION(job_queue_wake_threads), this, threadLevel, thread);
}
void RunJob(Job& job) {
    constexpr usize kVirtual_Run = 0x48 / sizeof(void*);
    engine::CallVirtual<void>("job_run", kVirtual_Run, &job);
}
void TellRunListener(void* pListener, JobRunMessage& message) {
    engine::CallVirtual<void>("job_run_listener", 0, pListener, &message);
}

void JobQueue::Lock() {
    constexpr usize kVirtual_Lock = 0x20 / sizeof(void*);
    engine::CallVirtual<void>("job_queue_lock", kVirtual_Lock, this);
}
void JobQueue::Unlock() {
    constexpr usize kVirtual_Unlock = 0x28 / sizeof(void*);
    engine::CallVirtual<void>("job_queue_unlock", kVirtual_Unlock, this);
}

}  // namespace engine

namespace {

engine::res::Handle& AsHandle(void* handle) { return *static_cast<engine::res::Handle*>(handle); }

}  // namespace

extern "C" __attribute__((visibility("default"))) void* hr_host_res_texture_file_cast(void* file) {
    return nn::gfx::ResTextureFile::ResCast(file);
}
extern "C" __attribute__((visibility("default"))) void hr_host_res_handle_finalize(void* handle) { AsHandle(handle).Finalize(); }
extern "C" __attribute__((visibility("default"))) void hr_host_res_handle_unload(void* handle) { AsHandle(handle).Unload(); }
extern "C" __attribute__((visibility("default"))) void* hr_host_res_handle_load(void* handle, void* path, void* arg, void* status) {
    return AsHandle(handle).Load(*static_cast<const sead::SafeString*>(path), static_cast<const engine::res::LoadArg*>(arg),
                                 static_cast<s32*>(status));
}
extern "C" __attribute__((visibility("default"))) uint32_t hr_host_res_handle_update(void* handle, void* heap) {
    return AsHandle(handle).Update(static_cast<sead::Heap*>(heap)) ? 1 : 0;
}
extern "C" __attribute__((visibility("default"))) uint32_t hr_host_res_handle_is_load_done(void* handle) { return AsHandle(handle).IsLoadDone() ? 1 : 0; }
extern "C" __attribute__((visibility("default"))) uint32_t hr_host_res_handle_is_failed(void* handle) { return AsHandle(handle).IsFailed() ? 1 : 0; }
extern "C" __attribute__((visibility("default"))) uint32_t hr_host_res_handle_is_ready(void* handle) { return AsHandle(handle).IsReady() ? 1 : 0; }
extern "C" __attribute__((visibility("default"))) void hr_host_res_handle_report(void* handle) { AsHandle(handle).ReportStatus(); }
extern "C" __attribute__((visibility("default"))) void hr_host_res_handle_take_failure(void* handle) { AsHandle(handle).TakeFailure(); }
extern "C" __attribute__((visibility("default"))) void hr_host_res_mgr_release_unit(void* mgr, void* handle) {
    static_cast<engine::res::ResourceMgr*>(mgr)->ReleaseUnit(AsHandle(handle));
}
extern "C" __attribute__((visibility("default"))) uint32_t hr_host_res_mgr_request(void* mgr, void* handle, void* path, void* arg) {
    return static_cast<uint32_t>(static_cast<engine::res::ResourceMgr*>(mgr)->RequestLoad(
        AsHandle(handle), *static_cast<const sead::SafeString*>(path), static_cast<const engine::res::LoadArg*>(arg)));
}
extern "C" __attribute__((visibility("default"))) void hr_host_res_mgr_fill_request(void* mgr, void* request, void* packOwner, void* path,
                                                                                  void* arg, uint32_t checksLoaderThread) {
    static_cast<engine::res::ResourceMgr*>(mgr)->FillRequest(
        *static_cast<engine::res::FileLoadArg*>(request), static_cast<engine::res::ResourceMgr**>(packOwner),
        *static_cast<const sead::SafeString*>(path), static_cast<const engine::res::LoadArg*>(arg), (checksLoaderThread & 1) != 0);
}
extern "C" __attribute__((visibility("default"))) uint32_t hr_host_res_handle_wait_load(void* handle) { return AsHandle(handle).WaitLoad() ? 1 : 0; }
extern "C" __attribute__((visibility("default"))) void hr_host_res_handle_finish(void* handle, void* heap) {
    AsHandle(handle).FinishUnit(static_cast<sead::Heap*>(heap));
}
extern "C" __attribute__((visibility("default"))) void hr_host_res_mgr_queue_count(void* mgr, void* unit) {
    static_cast<engine::res::ResourceMgr*>(mgr)->QueueCount(*static_cast<engine::res::ResourceUnit*>(unit));
}
extern "C" __attribute__((visibility("default"))) void hr_host_res_unit_count_memory(void* unit) {
    static_cast<engine::res::ResourceUnit*>(unit)->CountMemory();
}
extern "C" __attribute__((visibility("default"))) void hr_host_job_ticket_wait(void* ticket) {
    static_cast<engine::JobTicket*>(ticket)->Wait();
}
extern "C" __attribute__((visibility("default"))) uint32_t hr_host_job_ticket_wait_done(void* ticket) {
    return static_cast<engine::JobTicket*>(ticket)->WaitDone();
}
extern "C" __attribute__((visibility("default"))) void hr_host_job_ticket_release(void* ticket) {
    static_cast<engine::JobTicket*>(ticket)->Release();
}
extern "C" __attribute__((visibility("default"))) void hr_host_job_release(void* job) {
    static_cast<engine::PoolJob*>(job)->Release();
}
extern "C" __attribute__((visibility("default"))) void hr_host_job_pool_return(void* pool, void* job) {
    static_cast<engine::JobPool*>(pool)->Return(*static_cast<engine::PoolJob*>(job));
}
extern "C" __attribute__((visibility("default"))) void hr_host_job_wait(void* job) { engine::WaitJob(*static_cast<engine::Job*>(job)); }
