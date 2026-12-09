// The engine's resource system: its entry points that are libs code (games/oot/patches/resource.c) and the game's
// functions libs still calls (a job's virtual functions, its listeners and picker, the per-thread tables, the making
// of the resource);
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

PoolJob* CastPoolJob(Job* pJob) {
    const u64* pClass = GetClassDescription(g_pool_job_class, g_pool_job_class_guard, g_pool_job_class_virtuals);
    return engine::CallVirtual<PoolJob*>("pool_job_cast", 0, pJob, pClass);
}
void Job::Fill(const JobArg& arg) {
    constexpr usize kVirtual_Fill = 0x28 / sizeof(void*);
    engine::CallVirtual<void>("job_fill", kVirtual_Fill, this, &arg);
}
bool JobThread::SendMessage(u64 message, s32 blockType) {
    constexpr usize kVirtual_SendMessage = 0x10 / sizeof(void*);
    return engine::CallVirtual<bool>("job_thread_send", kVirtual_SendMessage, this, message, blockType);
}
void Job::Invoke() {
    constexpr usize kVirtual_Invoke = 0x30 / sizeof(void*);
    engine::CallVirtual<void>("job_invoke", kVirtual_Invoke, this);
}
void Job::OnInvoked() {
    constexpr usize kVirtual_OnInvoked = 0x38 / sizeof(void*);
    engine::CallVirtual<void>("job_on_invoked", kVirtual_OnInvoked, this);
}
void Job::Finish() {
    constexpr usize kVirtual_Finish = 0x40 / sizeof(void*);
    engine::CallVirtual<void>("job_finish", kVirtual_Finish, this);
}
void TellDoneListener(void* pListener, JobDoneResult& result, JobDoneMessage& message) {
    engine::CallVirtual<void>("job_done_listener", 0, pListener, &result, &message);
}
Job* JobPicker::Pick(const JobPickArg& arg) { return engine::CallVirtual<Job*>("job_picker_pick", 0, this, &arg); }
void TellPhysicsMember(void* pMember) {
    constexpr usize kVirtual_Tell = 0x20 / sizeof(void*);
    engine::CallVirtual<void>("physics_member_resource_thread", kVirtual_Tell, pMember);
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
extern "C" __attribute__((visibility("default"))) void hr_host_job_submit(void* pool, void* submit) {
    engine::SubmitJob(static_cast<engine::JobPool*>(pool), *static_cast<engine::JobSubmit*>(submit));
}
extern "C" __attribute__((visibility("default"))) uint32_t hr_host_job_queue_push(void* queue, void* push) {
    return static_cast<engine::JobQueue*>(queue)->Push(*static_cast<const engine::JobPush*>(push)) ? 1 : 0;
}
extern "C" __attribute__((visibility("default"))) void hr_host_job_queue_move_level(void* queue, void* moved, uint32_t direction) {
    static_cast<engine::JobQueue*>(queue)->MoveLevel(static_cast<bool*>(moved), static_cast<s32>(direction));
}
extern "C" __attribute__((visibility("default"))) void hr_host_job_queue_wake_threads(void* queue, uint32_t level, void* thread) {
    static_cast<engine::JobQueue*>(queue)->WakeThreads(static_cast<s8>(level), static_cast<const engine::JobThread*>(thread));
}
extern "C" __attribute__((visibility("default"))) void hr_host_job_queue_signal(void* queue) { static_cast<engine::JobQueue*>(queue)->Signal(); }
extern "C" __attribute__((visibility("default"))) uint32_t hr_host_job_thread_is_wakeable(void* thread) {
    return static_cast<const engine::JobThread*>(thread)->IsWakeable() ? 1 : 0;
}
extern "C" __attribute__((visibility("default"))) uint32_t hr_host_job_event_timed_wait(void* event, int64_t ticks) {
    return static_cast<engine::JobEvent*>(event)->TimedWait(ticks) ? 1 : 0;
}
extern "C" __attribute__((visibility("default"))) void hr_host_job_thread_calc(void* thread, uint64_t message) {
    static_cast<engine::JobThread*>(thread)->Calc(message);
}
extern "C" __attribute__((visibility("default"))) void hr_host_resource_thread_calc(void* thread, uint64_t message) {
    static_cast<engine::ResourceThread*>(thread)->Calc(message);
}
extern "C" __attribute__((visibility("default"))) void hr_host_job_queue_take(void* queue, void* job, void* thread) {
    static_cast<engine::JobQueue*>(queue)->TakeJob(static_cast<engine::Job**>(job), static_cast<const engine::JobThread*>(thread));
}
extern "C" __attribute__((visibility("default"))) void hr_host_job_queue_on_taken(void* queue, void* moved, void* partner, void* job, void* thread) {
    static_cast<engine::JobQueue*>(queue)->OnJobTaken(static_cast<bool*>(moved), static_cast<s32*>(partner), static_cast<engine::Job*>(job),
                                                      static_cast<const engine::JobThread*>(thread));
}
extern "C" __attribute__((visibility("default"))) void hr_host_job_queue_on_ran(void* queue, void* moved, uint32_t priority, void* thread) {
    static_cast<engine::JobQueue*>(queue)->OnJobRan(static_cast<bool*>(moved), static_cast<u8>(priority), static_cast<const engine::JobThread*>(thread));
}
extern "C" __attribute__((visibility("default"))) void hr_host_job_queue_wake_thread_at(void* queue, uint32_t index, void* thread) {
    static_cast<engine::JobQueue*>(queue)->WakeThreadAt(index, static_cast<const engine::JobThread*>(thread));
}
extern "C" __attribute__((visibility("default"))) void hr_host_job_queue_wake_thread(void* queue, void* thread, uint32_t index, void* except) {
    static_cast<engine::JobQueue*>(queue)->WakeThread(static_cast<engine::JobThread*>(thread), static_cast<s32>(index),
                                                      static_cast<const engine::JobThread*>(except));
}
extern "C" __attribute__((visibility("default"))) void hr_host_job_execute(void* job) { static_cast<engine::Job*>(job)->Execute(); }
extern "C" __attribute__((visibility("default"))) void hr_host_job_complete(void* job, void* result) {
    static_cast<engine::Job*>(job)->Complete(*static_cast<engine::JobDoneResult*>(result));
}
extern "C" __attribute__((visibility("default"))) void hr_host_job_settle(void* job) { static_cast<engine::Job*>(job)->Settle(); }
extern "C" __attribute__((visibility("default"))) void hr_host_job_settle_ticket(void* job) { static_cast<engine::PoolJob*>(job)->SettleTicket(); }
extern "C" __attribute__((visibility("default"))) void hr_host_job_run_on_thread(void* job, void* thread) {
    engine::RunJobOnThread(*static_cast<engine::Job*>(job), *static_cast<engine::JobThread*>(thread));
}
