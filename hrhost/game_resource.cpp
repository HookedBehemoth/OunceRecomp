// The engine's resource system: its entry points that are libs code (games/oot/patches/resource.c) and the game's
// functions libs still calls (a job's virtual functions, its listeners and picker, the per-thread tables, the making
// of the resource);
// work/handover/asset-loading.md
#include "engine/engine_Resource.h"
#include "engine/engine_Virtual.h"
#include "game_call.h"
#include "hr_host.h"
#include "nn/gfx/gfx_ResTextureFile.h"
#include "sead/sead_Decompressor.h"
#include "sead/sead_Delegate1.h"
#include "sead/sead_FileDevice.h"
#include "sead/sead_Heap.h"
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

void* MakeThreadContext(ThreadContextTable* pTable, uintptr_t thread, bool caches) {
    return CallGame<void*>(GAME_FUNCTION(thread_context_make), pTable, thread, static_cast<u32>(caches));
}
s32 CancelJob(engine::JobQueue* pQueue, engine::Job* pJob, bool waits) {
    return static_cast<s32>(CallGame<u32>(GAME_FUNCTION(job_queue_cancel), pQueue, pJob, static_cast<u32>(waits)));
}
BinaryResource* CastUnitResource(Resource* pResource) {
    const u64* pClass = GetClassDescription(g_unit_resource_class, g_unit_resource_class_guard, g_pack_resource_class_virtuals);
    return engine::CallVirtual<BinaryResource*>("unit_resource_cast", 0, pResource, pClass);
}
void* MakeExpHeap(u64 size, const sead::SafeString* pName, void* pParent, s32 alignment, s32 direction, bool enableLock) {
    return CallGame<void*>(GAME_FUNCTION(sead_exp_heap_create_b), size, pName, pParent, alignment, direction,
                           static_cast<u32>(enableLock));
}
void* MakeFrameHeap(u64 size, const sead::SafeString* pName, void* pParent, s32 alignment, s32 direction, bool enableLock) {
    return CallGame<void*>(GAME_FUNCTION(sead_frame_heap_create_b), size, pName, pParent, alignment, direction,
                           static_cast<u32>(enableLock));
}
bool UnitPathCall::Invoke(bool inPack, const char* pPath, s32 compression) {
    return engine::CallVirtual<bool>("unit_path_call", 0, this, static_cast<u32>(inPack), pPath, compression, 0);
}
ResourceSource* ResourceListener::FindSource(const SourceQuery& query) {
    constexpr usize kVirtual_FindSource = 0x70 / sizeof(void*);
    if (engine::GetVirtual(this, kVirtual_FindSource) == reinterpret_cast<const void*>(f_resource_listener_find_source)) {
        return FindOwnSource(query);
    }
    return engine::CallVirtual<ResourceSource*>("resource_listener_find_source", kVirtual_FindSource, this, &query);
}
BinaryResource* CastBinaryResource(Resource* pResource) {
    const u64* pClass = GetClassDescription(g_binary_resource_class, g_binary_resource_class_guard, g_binary_resource_class_virtuals);
    return engine::CallVirtual<BinaryResource*>("binary_file_resource_cast", 0, pResource, pClass);
}
PagedHeap* CastPagedHeap(void* pHeap) {
    constexpr usize kVirtual_Cast = 0x10 / sizeof(void*);
    const u64* pClass = GetClassDescription(g_paged_heap_class, g_paged_heap_class_guard, g_paged_heap_class_virtuals);
    return engine::CallVirtual<PagedHeap*>("paged_heap_cast", kVirtual_Cast, pHeap, pClass);
}
PagedHeap* CastSourcePagedHeap(void* pHeap) {
    constexpr usize kVirtual_Cast = 0x10 / sizeof(void*);
    const u64* pClass = GetClassDescription(g_source_paged_heap_class, g_source_paged_heap_class_guard, g_paged_heap_class_virtuals);
    return engine::CallVirtual<PagedHeap*>("source_paged_heap_cast", kVirtual_Cast, pHeap, pClass);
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
s32 BinaryResource::GetLoadDataAlignment() {
    constexpr usize kVirtual_GetLoadDataAlignment = 0x20 / sizeof(void*);
    return engine::CallVirtual<s32>("binary_resource_load_data_alignment", kVirtual_GetLoadDataAlignment, this);
}

void* Resource::FindFile(const sead::SafeString& name, void* pUnk) {
    constexpr usize kVirtual_FindFile = 0x30 / sizeof(void*);
    return engine::CallVirtual<void*>("pack_resource_find_file", kVirtual_FindFile, this, &name, pUnk);
}
void CheckPackSkip(void* pUnk50, PackSkip* pSkip, const sead::SafeString* pPath) {
    CallGame<void>(GAME_FUNCTION(res_pack_skip_check), pUnk50, pSkip, pPath);
}
bool GetPackName(sead::SafeString* pName, const Handle* pPack) {
    return (CallGame<u32>(GAME_FUNCTION(res_pack_name_get), pName, pPack) & 1) != 0;
}
void MakePackPath(ResourceMgr* pMgr, PathBuffer* pPath, const sead::SafeString* pPackName) {
    CallGame<void>(GAME_FUNCTION(res_pack_path_make), pMgr, pPath, pPackName);
}
void MoveJob(engine::JobQueue* pQueue, engine::Job* pJob, u8 priority) {
    CallGame<void>(GAME_FUNCTION(job_queue_move_job), pQueue, pJob, static_cast<u32>(priority));
}
const ResourceFactory* CastFactory(const void* pFactory) {
    constexpr usize kVirtual_Cast = 0x10 / sizeof(void*);
    const u64* pClass = GetClassDescription(g_resource_factory_class, g_resource_factory_class_guard, g_resource_factory_class_virtuals);
    return engine::CallVirtual<const ResourceFactory*>("resource_factory_cast", kVirtual_Cast, const_cast<void*>(pFactory), pClass);
}
Resource* CastPackResource(void* pResource) {
    const u64* pClass = GetClassDescription(g_pack_resource_class, g_pack_resource_class_guard, g_pack_resource_class_virtuals);
    return engine::CallVirtual<Resource*>("pack_resource_cast", 0, pResource, pClass);
}
bool IsUnk80Marked(void* pUnk38) {
    const u64* pClass = GetClassDescription(g_unit_mark_class, g_unit_mark_class_guard, g_unit_mark_class_virtuals);
    return engine::CallVirtual<void*>("resource_unit_mark_cast", 0, pUnk38, pClass) != nullptr;
}
s32 GetHeapAlignment(sead::Heap* pHeap) {
    constexpr usize kVirtual_GetAlignment = 0x20 / sizeof(void*);
    return engine::CallVirtual<s32>("resource_heap_alignment", kVirtual_GetAlignment, pHeap);
}
sead::Heap* MakeOwnHeap(sead::Heap* pHeap, sead::Heap* pOwnHeap, s32 alignment) {
    constexpr usize kVirtual_MakeOwn = 0x28 / sizeof(void*);
    return engine::CallVirtual<sead::Heap*>("resource_heap_make_own", kVirtual_MakeOwn, pHeap, pOwnHeap, alignment);
}
void DestroyPoolObject(sead::Heap* pObject) {
    constexpr usize kVirtual_Destroy = 0x10 / sizeof(void*);
    engine::CallVirtual<void>("resource_heap_pool_destroy", kVirtual_Destroy, pObject);
}
bool Resource::CleanUp() {
    constexpr usize kVirtual_CleanUp = 0x60 / sizeof(void*);
    return engine::CallVirtual<bool>("resource_clean_up", kVirtual_CleanUp, this);
}
void Resource::Finalize() {
    constexpr usize kVirtual_Finalize = 0x50 / sizeof(void*);
    engine::CallVirtual<void>("resource_finalize", kVirtual_Finalize, this);
}
void Resource::Destroy() {
    constexpr usize kVirtual_Destroy = 0x18 / sizeof(void*);
    engine::CallVirtual<void>("resource_destroy", kVirtual_Destroy, this);
}
void* CastSourceHeap(void* pHeap) {
    const u64* pClass = GetClassDescription(g_source_heap_class, g_source_heap_class_guard, g_source_heap_class_virtuals);
    if (pHeap == nullptr) return nullptr;
    constexpr usize kVirtual_Cast = 0x10 / sizeof(void*);
    return engine::CallVirtual<void*>("source_heap_cast", kVirtual_Cast, pHeap, pClass);
}
u64 GetAllocatableSize(void* pHeap, s32 alignment) {
    constexpr usize kVirtual_GetAllocatableSize = 0x90 / sizeof(void*);
    return engine::CallVirtual<u64>("source_heap_allocatable_size", kVirtual_GetAllocatableSize, pHeap, alignment);
}
bool HeapHolds(void* pHeap, void* pAllocator) {
    constexpr usize kVirtual_Holds = 0xa0 / sizeof(void*);
    return engine::CallVirtual<bool>("source_heap_holds", kVirtual_Holds, pHeap, pAllocator);
}
u64 HeapRelease(void* pAllocator, s32 alignment) {
    constexpr usize kVirtual_Release = 0xf0 / sizeof(void*);
    return engine::CallVirtual<u64>("resource_allocator_release", kVirtual_Release, pAllocator, alignment);
}
void DestroyHeap(sead::Heap* pHeap) {
    constexpr usize kVirtual_Destroy = 0x18 / sizeof(void*);
    engine::CallVirtual<void>("resource_own_heap_destroy", kVirtual_Destroy, pHeap);
}
void SettleAllocator(void* pAllocator) {
    constexpr usize kVirtual_Settle = 0x28 / sizeof(void*);
    engine::CallVirtual<void>("resource_allocator_settle", kVirtual_Settle, pAllocator);
}
bool PrepareUnitJob(engine::Job& job, void* pScratch) {
    constexpr usize kVirtual_Prepare = 0x20 / sizeof(void*);
    return engine::CallVirtual<bool>("resource_unit_job_prepare", kVirtual_Prepare, &job, pScratch);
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
namespace {

/// Whether the object's table has the engine's function at the index (what the engine's code compares before it runs
/// that function inline)
bool HasVirtual(const void* pObject, usize index, void (*pDefault)(struct GuestContext*)) {
    return engine::GetVirtual(pObject, index) == reinterpret_cast<const void*>(pDefault);
}

}  // namespace

void Job::Fill(const JobArg& arg) {
    constexpr usize kVirtual_Fill = 0x28 / sizeof(void*);
    engine::CallVirtual<void>("job_fill", kVirtual_Fill, this, &arg);
}
bool JobThread::SendMessage(u64 message, s32 blockType) {
    constexpr usize kVirtual_SendMessage = 0x10 / sizeof(void*);
    if (HasVirtual(this, kVirtual_SendMessage, f_sead_thread_send_message)) return SendThreadMessage(message, blockType);
    return engine::CallVirtual<bool>("job_thread_send", kVirtual_SendMessage, this, message, blockType);
}
void Job::Invoke() {
    constexpr usize kVirtual_Invoke = 0x30 / sizeof(void*);
    if (HasVirtual(this, kVirtual_Invoke, f_job_pool_run)) return static_cast<PoolJob*>(this)->Run();
    if (HasVirtual(this, kVirtual_Invoke, f_job_tell_group)) return TellGroup();
    engine::CallVirtual<void>("job_invoke", kVirtual_Invoke, this);
}
void PoolJob::OnRun() {
    constexpr usize kVirtual_OnRun = 0x50 / sizeof(void*);
    if (HasVirtual(this, kVirtual_OnRun, f_job_release_handle)) return static_cast<res::HandleJob*>(this)->ReleaseHandle();
    if (HasVirtual(this, kVirtual_OnRun, f_job_on_run_none)) return;
    engine::CallVirtual<void>("pool_job_on_run", kVirtual_OnRun, this);
}
void TellJobGroup(void* pGroup, JobRunMessage::Info& info) {
    if (HasVirtual(pGroup, 0, f_job_function_group_tell)) {
        static_cast<JobFunctionGroup*>(pGroup)->Tell(info);
        return;
    }
    if (HasVirtual(pGroup, 0, f_job_member_group_tell)) {
        static_cast<JobMemberGroup*>(pGroup)->Tell(info);
        return;
    }
    // (the resource manager's groups: the engine's code calls their function, resource_load_group_tell, which is the
    // member group's with the manager's members inlined)
    if (HasVirtual(pGroup, 0, f_resource_load_group_tell)) {
        static_cast<JobMemberGroup*>(pGroup)->Tell(info);
        return;
    }
    engine::CallVirtual<void>("job_group_tell", 0, pGroup, &info);
}
bool CallJobGroupFunction(void* pFunction, JobRunMessage::Info& info) {
    if (pFunction == reinterpret_cast<const void*>(f_resource_count_ring_drain)) return res::s_pResourceMgr->DrainCountRing(info);
    if (pFunction == reinterpret_cast<const void*>(f_resource_mgr_prepare_unit_load)) return res::s_pResourceMgr->PrepareUnitLoad(info);
    if (pFunction == reinterpret_cast<const void*>(f_resource_second_job_of_tag)) return res::RunSecondJobOfTag(info);
    if (pFunction == reinterpret_cast<const void*>(f_resource_unit_load_of_tag)) {
        return reinterpret_cast<res::ResourceUnit*>(info.tag)->Load(nullptr);
    }
    return engine::CallCode<bool>("job_group_function", pFunction, &info);
}
bool CallJobGroupMember(const void* pFunction, void* pObject, JobRunMessage::Info& info) {
    res::ResourceMgr* pMgr = static_cast<res::ResourceMgr*>(pObject);
    if (pFunction == reinterpret_cast<const void*>(f_resource_mgr_run_load_job)) return pMgr->RunLoadJob(info);
    if (pFunction == reinterpret_cast<const void*>(f_resource_mgr_clear_caches)) return pMgr->ClearCaches(info);
    if (pFunction == reinterpret_cast<const void*>(f_resource_mgr_count_queued)) return pMgr->CountQueuedUnits();
    if (pFunction == reinterpret_cast<const void*>(f_resource_mgr_update)) {
        CallGame<u32>(GAME_FUNCTION(resource_mgr_update), pMgr);
        return true;
    }
    if (pFunction == reinterpret_cast<const void*>(f_resource_unit_release_run)) {
        return (CallGame<u32>(GAME_FUNCTION(resource_unit_release_run), pObject, &info) & 1) != 0;
    }
    return engine::CallCode<bool>("job_group_member", pFunction, pObject, &info);
}
void Job::OnInvoked() {
    constexpr usize kVirtual_OnInvoked = 0x38 / sizeof(void*);
    engine::CallVirtual<void>("job_on_invoked", kVirtual_OnInvoked, this);
}
void Job::Finish() {
    constexpr usize kVirtual_Finish = 0x40 / sizeof(void*);
    if (HasVirtual(this, kVirtual_Finish, f_job_settle_ticket)) return static_cast<PoolJob*>(this)->SettleTicket();
    if (HasVirtual(this, kVirtual_Finish, f_job_finish_none)) return;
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
    if (HasVirtual(this, kVirtual_Lock, f_job_queue_lock_own)) return LockOwn();
    engine::CallVirtual<void>("job_queue_lock", kVirtual_Lock, this);
}
void JobQueue::Unlock() {
    constexpr usize kVirtual_Unlock = 0x28 / sizeof(void*);
    if (HasVirtual(this, kVirtual_Unlock, f_job_queue_unlock_own)) return UnlockOwn();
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

namespace {

engine::res::ResourceUnit& AsUnit(void* unit) { return *static_cast<engine::res::ResourceUnit*>(unit); }

}  // namespace

extern "C" __attribute__((visibility("default"))) uint32_t hr_host_job_queue_from_arg(void* job, void* arg) {
    return engine::QueueJob(*static_cast<engine::Job*>(job), *static_cast<engine::JobArg*>(arg)) ? 1 : 0;
}
extern "C" __attribute__((visibility("default"))) uint32_t hr_host_job_is_running_here(void* job) {
    return static_cast<const engine::Job*>(job)->IsRunningHere() ? 1 : 0;
}
extern "C" __attribute__((visibility("default"))) uint64_t hr_host_res_unit_ring_pop(void* ring, void* remaining, uint32_t stops) {
    return static_cast<engine::res::UnitRing*>(ring)->Pop(static_cast<s32*>(remaining), (stops & 1) != 0);
}
extern "C" __attribute__((visibility("default"))) void* hr_host_res_unit_pool_take(void* pool) {
    return static_cast<engine::res::UnitPool*>(pool)->Take();
}
extern "C" __attribute__((visibility("default"))) void hr_host_res_mgr_release_unit_of(void* mgr, void* unit) {
    static_cast<engine::res::ResourceMgr*>(mgr)->ReleaseUnit(AsUnit(unit));
}
extern "C" __attribute__((visibility("default"))) void* hr_host_res_mgr_allocate_unit(void* mgr, void* arg) {
    return static_cast<engine::res::ResourceMgr*>(mgr)->AllocateUnit(*static_cast<const engine::res::UnitAllocArg*>(arg));
}
extern "C" __attribute__((visibility("default"))) uint32_t hr_host_res_unit_take_back(void* unit) { return AsUnit(unit).TakeBack() ? 1 : 0; }
extern "C" __attribute__((visibility("default"))) void hr_host_res_unit_release(void* unit) { AsUnit(unit).Release(); }
extern "C" __attribute__((visibility("default"))) void hr_host_res_unit_queue_release(void* unit, void* result, void* message) {
    AsUnit(unit).QueueRelease(*static_cast<engine::JobDoneResult*>(result), *static_cast<const engine::JobDoneMessage*>(message));
}
extern "C" __attribute__((visibility("default"))) void hr_host_res_unit_raise_priority(void* unit, void* load_queue, void* queue,
                                                                                     uint32_t priority) {
    AsUnit(unit).RaisePriority(static_cast<engine::JobQueue*>(load_queue), static_cast<engine::JobQueue*>(queue),
                               static_cast<u8>(priority));
}
extern "C" __attribute__((visibility("default"))) void hr_host_res_unit_take_heap(void* unit, uint32_t priority, void* heap, void* pack) {
    AsUnit(unit).TakeHeap(static_cast<u8>(priority), static_cast<sead::Heap*>(heap), static_cast<const engine::res::Handle*>(pack));
}
extern "C" __attribute__((visibility("default"))) void hr_host_res_unit_submit_second(void* unit, uint32_t priority, uint32_t loaded, void* pack) {
    AsUnit(unit).SubmitSecondJob(static_cast<u8>(priority), (loaded & 1) != 0, static_cast<const engine::res::Handle*>(pack));
}
extern "C" __attribute__((visibility("default"))) uint32_t hr_host_res_unit_table_find_or_allocate(void* table, void* request) {
    return static_cast<uint32_t>(
        static_cast<engine::res::UnitTable*>(table)->FindOrAllocate(*static_cast<engine::res::UnitRequest*>(request)));
}
extern "C" __attribute__((visibility("default"))) void hr_host_res_unit_tree_insert(void* root, void* node, void* tree) {
    engine::res::InsertUnitNode(static_cast<sead::TreeNode**>(root), static_cast<engine::res::UnitTreeNode*>(node),
                                static_cast<engine::res::UnitTree**>(tree));
}
extern "C" __attribute__((visibility("default"))) void* hr_host_res_extension_find(void* table, void* pack_name, void* extension) {
    return engine::res::FindExtension(static_cast<engine::res::ExtensionTable*>(table), static_cast<const sead::SafeString*>(pack_name),
                                      static_cast<const sead::SafeString*>(extension));
}
extern "C" __attribute__((visibility("default"))) void* hr_host_res_pack_resource_load(void* handle, void* path, void* arg, void* status) {
    return engine::res::LoadPackResource(AsHandle(handle), *static_cast<const sead::SafeString*>(path),
                                         static_cast<const engine::res::LoadArg*>(arg), static_cast<s32*>(status));
}

// ---- sead's files, heaps and zstd (sead_FileDevice.h, sead_Heap.h, sead_Decompressor.h): the game's ----

namespace sead {

bool FileDevice::IsWritable() {
    constexpr usize kVirtual_IsWritable = 0x20 / sizeof(void*);
    return engine::CallVirtual<bool>("sead_file_device_is_writable", kVirtual_IsWritable, this);
}
bool FileDevice::IsMatchDevice(const FileHandle* pHandle) {
    constexpr usize kVirtual_IsMatchDevice = 0x48 / sizeof(void*);
    return engine::CallVirtual<bool>("sead_file_device_is_match", kVirtual_IsMatchDevice, this, pHandle);
}
FileDevice* FileDevice::DoOpen(FileHandle* pHandle, const SafeString& path, s32 flag) {
    constexpr usize kVirtual_DoOpen = 0x68 / sizeof(void*);
    return engine::CallVirtual<FileDevice*>("sead_file_device_do_open", kVirtual_DoOpen, this, pHandle, &path, flag);
}
bool FileDevice::DoRead(u32* pReadSize, FileHandle* pHandle, u8* pBuffer, u32 size) {
    constexpr usize kVirtual_DoRead = 0x90 / sizeof(void*);
    return engine::CallVirtual<bool>("sead_file_device_do_read", kVirtual_DoRead, this, pReadSize, pHandle, pBuffer, size);
}
bool FileDevice::DoGetFileSize(u32* pSize, FileHandle* pHandle) {
    constexpr usize kVirtual_DoGetFileSize = 0xb8 / sizeof(void*);
    return engine::CallVirtual<bool>("sead_file_device_do_get_file_size", kVirtual_DoGetFileSize, this, pSize, pHandle);
}
bool FileDevice::TryClose(FileHandle* pHandle) { return CallGame<bool>(GAME_FUNCTION(sead_file_device_try_close), this, pHandle); }

void* TryAlloc(Heap* pHeap, usize size, s32 alignment) {
    constexpr usize kVirtual_TryAlloc = 0x30 / sizeof(void*);
    return engine::CallVirtual<void*>("sead_heap_try_alloc", kVirtual_TryAlloc, pHeap, size, alignment);
}
void* AlignedAlloc(s64 alignment, usize size) { return CallGame<void*>(GAME_FUNCTION(heap_aligned_alloc), alignment, size); }
void DeleteArray(void* pMemory) { CallGame<void>(GAME_FUNCTION(heap_operator_delete_array), pMemory); }

usize GetZstdFrameHeader(ZstdFrameHeader* pHeader, const void* pSource, usize size, s32 format) {
    return CallGame<usize>(GAME_FUNCTION(zstd_get_frame_header), pHeader, pSource, size, format);
}
const void* FindZstdDictionary(ZstdDecompressor* pDecompressor, u32 dictID) {
    return CallGame<const void*>(GAME_FUNCTION(zstd_ddict_lookup), pDecompressor, dictID);
}
usize DecompressZstdFrames(void* pDCtx, void* pDestination, usize capacity, const void* pSource, usize size,
                           const void* pDict, usize dictSize, const void* pDDict) {
    return CallGame<usize>(GAME_FUNCTION(zstd_decompress_multi_frame), pDCtx, pDestination, capacity, pSource, size, pDict,
                           dictSize, pDDict);
}
s32 GetZstdErrorCode(usize result) { return CallGame<s32>(GAME_FUNCTION(zstd_get_error_code), result); }
void SendDecompJob(void* pSender, void* pJob) {
    engine::CallVirtual<void>("sead_decomp_job_send", 0, pSender, pJob);
}

}  // namespace sead

void* operator new[](std::size_t size, sead::Heap* pHeap, s32 alignment, const std::nothrow_t&) noexcept {
    return CallGame<void*>(GAME_FUNCTION(heap_operator_new_array_heap_nothrow), size, pHeap, alignment);
}

extern "C" __attribute__((visibility("default"))) int32_t hr_host_sead_string_find_index(void* string, void* other) {
    return static_cast<const sead::SafeString*>(string)->findIndex(*static_cast<const sead::SafeString*>(other));
}
extern "C" __attribute__((visibility("default"))) void* hr_host_sead_file_device_try_open(void* device, void* handle, void* path,
                                                                                        uint32_t flag, uint32_t div_size) {
    return static_cast<sead::FileDevice*>(device)->TryOpen(static_cast<sead::FileHandle*>(handle),
                                                            *static_cast<const sead::SafeString*>(path), static_cast<s32>(flag),
                                                            div_size);
}
extern "C" __attribute__((visibility("default"))) void* hr_host_sead_file_device_mgr_try_open(void* mgr, void* handle, void* path,
                                                                                            uint32_t flag, uint32_t div_size) {
    return static_cast<sead::FileDeviceMgr*>(mgr)->TryOpen(static_cast<sead::FileHandle*>(handle),
                                                           *static_cast<const sead::SafeString*>(path), static_cast<s32>(flag),
                                                           div_size);
}
extern "C" __attribute__((visibility("default"))) void* hr_host_sead_file_device_mgr_find_device(void* mgr, void* path, void* no_drive_path) {
    return static_cast<sead::FileDeviceMgr*>(mgr)->FindDeviceFromPath(*static_cast<const sead::SafeString*>(path),
                                                                      static_cast<sead::BufferedSafeString*>(no_drive_path));
}
extern "C" __attribute__((visibility("default"))) uint32_t hr_host_sead_file_device_mgr_get_drive_name(void* drive_name, void* path) {
    return sead::FileDeviceMgr::GetDriveName(static_cast<sead::BufferedSafeString*>(drive_name),
                                             *static_cast<const sead::SafeString*>(path));
}
extern "C" __attribute__((visibility("default"))) void hr_host_sead_file_device_mgr_get_path_without_drive(void* no_drive_path, void* path) {
    sead::FileDeviceMgr::GetPathWithoutDrive(static_cast<sead::BufferedSafeString*>(no_drive_path),
                                             *static_cast<const sead::SafeString*>(path));
}

extern "C" __attribute__((visibility("default"))) void hr_host_res_factories_rebuild(void* table) {
    engine::res::RebuildFactories(static_cast<engine::res::FactoryTable*>(table));
}
extern "C" __attribute__((visibility("default"))) const void* hr_host_res_factory_find(void* table, void* path) {
    return engine::res::FindFactory(static_cast<engine::res::FactoryTable*>(table), static_cast<const sead::SafeString*>(path));
}

extern "C" __attribute__((visibility("default"))) uint32_t hr_host_sead_file_handle_get_file_size(void* handle) {
    return static_cast<sead::FileHandle*>(handle)->GetFileSize();
}
extern "C" __attribute__((visibility("default"))) void* hr_host_sead_szs_decomp_from_device(void* decompressor, void* arg, void* resource,
                                                                                          void* out_size, void* out_alloc_size,
                                                                                          void* out_allocated) {
    return static_cast<sead::SzsDecompressor*>(decompressor)
        ->TryDecompFromDevice(*static_cast<const sead::ResourceLoadArg*>(arg), static_cast<engine::res::Resource*>(resource),
                              static_cast<u32*>(out_size), static_cast<u32*>(out_alloc_size), static_cast<bool*>(out_allocated));
}
extern "C" __attribute__((visibility("default"))) void* hr_host_sead_zstd_decomp_from_device(void* decompressor, void* arg, void* resource,
                                                                                           void* out_size, void* out_alloc_size,
                                                                                           void* out_allocated) {
    return static_cast<sead::ZstdDecompressor*>(decompressor)
        ->TryDecompFromDevice(*static_cast<const sead::ResourceLoadArg*>(arg), static_cast<engine::res::Resource*>(resource),
                              static_cast<u32*>(out_size), static_cast<u32*>(out_alloc_size), static_cast<bool*>(out_allocated));
}
extern "C" __attribute__((visibility("default"))) void hr_host_job_queue_lock_own(void* queue) {
    static_cast<engine::JobQueue*>(queue)->LockOwn();
}
extern "C" __attribute__((visibility("default"))) void hr_host_job_queue_unlock_own(void* queue) {
    static_cast<engine::JobQueue*>(queue)->UnlockOwn();
}
extern "C" __attribute__((visibility("default"))) uint32_t hr_host_sead_thread_send_message(void* thread, uint64_t message, uint32_t block_type) {
    return static_cast<engine::JobThread*>(thread)->SendThreadMessage(message, static_cast<s32>(block_type)) ? 1 : 0;
}
extern "C" __attribute__((visibility("default"))) void hr_host_job_pool_run(void* job) { static_cast<engine::PoolJob*>(job)->Run(); }
extern "C" __attribute__((visibility("default"))) void hr_host_job_tell_group(void* job) { static_cast<engine::Job*>(job)->TellGroup(); }
extern "C" __attribute__((visibility("default"))) void hr_host_job_release_handle(void* job) {
    static_cast<engine::res::HandleJob*>(job)->ReleaseHandle();
}
extern "C" __attribute__((visibility("default"))) uint32_t hr_host_job_function_group_tell(void* group, void* info) {
    return static_cast<engine::JobFunctionGroup*>(group)->Tell(*static_cast<engine::JobRunMessage::Info*>(info)) ? 1 : 0;
}
extern "C" __attribute__((visibility("default"))) uint32_t hr_host_job_member_group_tell(void* group, void* info) {
    return static_cast<engine::JobMemberGroup*>(group)->Tell(*static_cast<engine::JobRunMessage::Info*>(info)) ? 1 : 0;
}
extern "C" __attribute__((visibility("default"))) uint32_t hr_host_resource_count_ring_drain(void* info) {
    return engine::res::s_pResourceMgr->DrainCountRing(*static_cast<engine::JobRunMessage::Info*>(info)) ? 1 : 0;
}
extern "C" __attribute__((visibility("default"))) uint32_t hr_host_resource_unit_count_queued(void* unit) {
    return static_cast<engine::res::ResourceUnit*>(unit)->CountQueued() ? 1 : 0;
}
extern "C" __attribute__((visibility("default"))) uint32_t hr_host_resource_second_job_of_tag(void* info) {
    return engine::res::RunSecondJobOfTag(*static_cast<engine::JobRunMessage::Info*>(info)) ? 1 : 0;
}
extern "C" __attribute__((visibility("default"))) uint32_t hr_host_resource_unit_run_second_job(void* unit) {
    return static_cast<engine::res::ResourceUnit*>(unit)->RunSecondJob() ? 1 : 0;
}
extern "C" __attribute__((visibility("default"))) uint32_t hr_host_resource_unit_make(void* unit, void* heap) {
    return static_cast<engine::res::ResourceUnit*>(unit)->Make(static_cast<sead::Heap*>(heap)) ? 1 : 0;
}
extern "C" __attribute__((visibility("default"))) void hr_host_thread_pack_scope_enter(void* scope, const void* pack) {
    static_cast<engine::res::ThreadPackScope*>(scope)->Enter(static_cast<const engine::res::Handle*>(pack));
}
extern "C" __attribute__((visibility("default"))) void hr_host_thread_pack_scope_leave(void* scope) {
    static_cast<engine::res::ThreadPackScope*>(scope)->Leave();
}
extern "C" __attribute__((visibility("default"))) void hr_host_thread_pack_release(void* packs) {
    engine::res::ReleaseThreadPack(static_cast<engine::res::ThreadContextTable* const*>(packs));
}

extern "C" __attribute__((visibility("default"))) uint32_t hr_host_res_mgr_run_load_job(void* mgr, void* info) {
    return static_cast<engine::res::ResourceMgr*>(mgr)->RunLoadJob(*static_cast<engine::JobRunMessage::Info*>(info)) ? 1 : 0;
}
extern "C" __attribute__((visibility("default"))) uint32_t hr_host_res_mgr_clear_caches(void* mgr, void* info) {
    return static_cast<engine::res::ResourceMgr*>(mgr)->ClearCaches(*static_cast<engine::JobRunMessage::Info*>(info)) ? 1 : 0;
}
extern "C" __attribute__((visibility("default"))) uint32_t hr_host_res_mgr_count_queued(void* mgr) {
    return static_cast<engine::res::ResourceMgr*>(mgr)->CountQueuedUnits() ? 1 : 0;
}
extern "C" __attribute__((visibility("default"))) void hr_host_res_mgr_drain_free_units(void* mgr) {
    static_cast<engine::res::ResourceMgr*>(mgr)->DrainFreeUnits();
}
extern "C" __attribute__((visibility("default"))) void hr_host_res_mgr_submit_unloads(void* mgr) {
    static_cast<engine::res::ResourceMgr*>(mgr)->SubmitUnloads();
}
extern "C" __attribute__((visibility("default"))) int32_t hr_host_res_mgr_find_unit_table(void* mgr, void* path) {
    return static_cast<const engine::res::ResourceMgr*>(mgr)->FindUnitTableIndex(static_cast<const char* const*>(path));
}
extern "C" __attribute__((visibility("default"))) uint32_t hr_host_res_unit_ring_push(void* ring, uint64_t value, uint32_t fails_when_full) {
    return static_cast<engine::res::UnitRing*>(ring)->Push(value, (fails_when_full & 1) != 0) ? 1 : 0;
}
extern "C" __attribute__((visibility("default"))) void hr_host_unit_tree_erase(void* root, void* node, void* tree) {
    engine::res::EraseUnitNode(static_cast<sead::TreeNode**>(root), static_cast<engine::res::UnitTreeNode*>(node),
                               static_cast<engine::res::UnitTree**>(tree));
}
extern "C" __attribute__((visibility("default"))) uint32_t hr_host_res_unit_change_holders(void* unit, int32_t count) {
    engine::res::ChangeUnitHolders(*static_cast<engine::res::ResourceUnit*>(unit), count);
    return 1;
}
extern "C" __attribute__((visibility("default"))) void hr_host_res_mgr_queue_unit_release(void* mgr, void* unit) {
    engine::res::QueueUnitRelease(*static_cast<engine::res::ResourceMgr*>(mgr), *static_cast<engine::res::ResourceUnit*>(unit));
}
extern "C" __attribute__((visibility("default"))) void* hr_host_thread_context_get(void* table) {
    return engine::res::GetThreadContext(static_cast<engine::res::ThreadContextTable*>(table));
}
extern "C" __attribute__((visibility("default"))) int32_t hr_host_res_source_clear_cache(void* source, int32_t count) {
    return static_cast<engine::res::ResourceSource*>(source)->ClearCache(count);
}
extern "C" __attribute__((visibility("default"))) void hr_host_res_mgr_discard_unit(void* mgr, void* unit_ref) {
    static_cast<engine::res::ResourceMgr*>(mgr)->DiscardUnit(static_cast<engine::res::ResourceUnit**>(unit_ref));
}
extern "C" __attribute__((visibility("default"))) uint32_t hr_host_res_unit_leave_tree_if_unheld(void* unit) {
    return static_cast<engine::res::ResourceUnit*>(unit)->LeaveTreeIfUnheld() ? 1 : 0;
}
extern "C" __attribute__((visibility("default"))) uint32_t hr_host_res_unit_unload_resource(void* unit) {
    return static_cast<engine::res::ResourceUnit*>(unit)->UnloadResource() ? 1 : 0;
}
extern "C" __attribute__((visibility("default"))) uint32_t hr_host_res_unit_teardown(void* unit) {
    return static_cast<engine::res::ResourceUnit*>(unit)->Teardown() ? 1 : 0;
}
extern "C" __attribute__((visibility("default"))) void hr_host_res_mgr_cache_unit(void* mgr, void* unit) {
    static_cast<engine::res::ResourceMgr*>(mgr)->CacheUnit(*static_cast<engine::res::ResourceUnit*>(unit));
}
extern "C" __attribute__((visibility("default"))) void hr_host_res_source_release_allocator(void* source, void* allocator_ref, void* unit) {
    static_cast<engine::res::ResourceSource*>(source)->ReleaseAllocator(static_cast<void**>(allocator_ref),
                                                                        static_cast<engine::res::ResourceUnit*>(unit));
}

extern "C" __attribute__((visibility("default"))) uint32_t hr_host_res_mgr_prepare_unit_load(void* info) {
    return engine::res::s_pResourceMgr->PrepareUnitLoad(*static_cast<engine::JobRunMessage::Info*>(info)) ? 1 : 0;
}
extern "C" __attribute__((visibility("default"))) void hr_host_res_mgr_find_file_size(void* mgr, void* hit, void* query) {
    static_cast<engine::res::ResourceMgr*>(mgr)->FindFileSize(static_cast<engine::res::FileSizeHit*>(hit),
                                                               *static_cast<const engine::res::FileSizeQuery*>(query));
}
extern "C" __attribute__((visibility("default"))) int32_t hr_host_res_file_size_table_find(void* table, void* path) {
    return static_cast<const engine::res::FileSizeTable*>(table)->Find(static_cast<const char* const*>(path));
}
extern "C" __attribute__((visibility("default"))) void* hr_host_res_mgr_allocate_unit_memory(void* mgr, void* desc) {
    return static_cast<engine::res::ResourceMgr*>(mgr)->AllocateUnitMemory(*static_cast<const engine::res::UnitMemoryDesc*>(desc));
}
extern "C" __attribute__((visibility("default"))) void* hr_host_res_source_make_allocator(void* source, uint32_t heap_kind, uint64_t size,
                                                                                        void* name, int32_t direction, void* unit) {
    return static_cast<engine::res::ResourceSource*>(source)->MakeAllocator(static_cast<u8>(heap_kind), size,
                                                                            static_cast<const sead::SafeString*>(name), direction,
                                                                            static_cast<engine::res::ResourceUnit*>(unit));
}
extern "C" __attribute__((visibility("default"))) uint32_t hr_host_res_source_reclaim(void* source, uint64_t size) {
    return static_cast<engine::res::ResourceSource*>(source)->Reclaim(size) ? 1 : 0;
}
extern "C" __attribute__((visibility("default"))) uint64_t hr_host_res_unit_read_file_size(void* unit) {
    return static_cast<engine::res::ResourceUnit*>(unit)->ReadFileSize();
}
extern "C" __attribute__((visibility("default"))) uint32_t hr_host_res_unit_find_file(void* unit) {
    return static_cast<engine::res::ResourceUnit*>(unit)->FindFile() ? 1 : 0;
}
extern "C" __attribute__((visibility("default"))) void hr_host_res_unit_try_paths(void* unit, void* path, uint32_t in_pack, void* call) {
    static_cast<engine::res::ResourceUnit*>(unit)->TryPaths(*static_cast<engine::res::PathString*>(path), (in_pack & 1) != 0,
                                                            *static_cast<engine::res::UnitPathCall*>(call));
}
extern "C" __attribute__((visibility("default"))) uint32_t hr_host_res_unit_load(void* unit, void* arg) {
    return static_cast<engine::res::ResourceUnit*>(unit)->Load(static_cast<const engine::res::LoadArg*>(arg)) ? 1 : 0;
}
extern "C" __attribute__((visibility("default"))) void* hr_host_res_listener_find_own_source(void* listener, void* query) {
    return static_cast<const engine::res::ResourceListener*>(listener)->FindOwnSource(*static_cast<const engine::res::SourceQuery*>(query));
}
