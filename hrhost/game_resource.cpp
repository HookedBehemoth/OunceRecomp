// The engine's resource system: its entry points that are libs code (games/oot/patches/resource.c) and the game's
// functions libs still calls (a job's virtual functions, its listeners and picker, the per-thread tables, the making
// of the resource);
// work/handover/asset-loading.md
#include "engine/engine_Resource.h"
#include "engine/engine_Virtual.h"
#include "game_call.h"
#include "game_functions.h"
#include "hr_host.h"
#include "nn/gfx/gfx_ResTextureFile.h"
#include "sead/sead_Decompressor.h"
#include "sead/sead_Delegate1.h"
#include "sead/sead_FileDevice.h"
#include "sead/sead_Heap.h"
#include "sead/sead_SafeString.h"

#include <atomic>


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

BinaryResource* CastUnitResource(Resource* pResource) {
    const u64* pClass = GetClassDescription(g_unit_resource_class, g_unit_resource_class_guard, g_pack_resource_class_virtuals);
    return engine::CallVirtual<BinaryResource*>("unit_resource_cast", 0, pResource, pClass);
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
        hrhost::guest::UpdateResourceMgr(pMgr);
        return true;
    }
    if (pFunction == reinterpret_cast<const void*>(f_resource_unit_release_run)) {
        return hrhost::guest::RunUnitRelease(pObject, &info);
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

void* TryAlloc(Heap* pHeap, usize size, s32 alignment) {
    constexpr usize kVirtual_TryAlloc = 0x30 / sizeof(void*);
    return engine::CallVirtual<void*>("sead_heap_try_alloc", kVirtual_TryAlloc, pHeap, size, alignment);
}
void SendDecompJob(void* pSender, void* pJob) {
    engine::CallVirtual<void>("sead_decomp_job_send", 0, pSender, pJob);
}

}  // namespace sead

void* operator new[](std::size_t size, sead::Heap* pHeap, s32 alignment, const std::nothrow_t&) noexcept {
    return hrhost::guest::NewArray(size, pHeap, alignment);
}



extern "C" __attribute__((visibility("default"))) uint32_t hr_host_resource_count_ring_drain(void* info) {
    return engine::res::s_pResourceMgr->DrainCountRing(*static_cast<engine::JobRunMessage::Info*>(info)) ? 1 : 0;
}

extern "C" __attribute__((visibility("default"))) uint32_t hr_host_res_unit_change_holders(void* unit, int32_t count) {
    engine::res::ChangeUnitHolders(*static_cast<engine::res::ResourceUnit*>(unit), count);
    return 1;
}

extern "C" __attribute__((visibility("default"))) uint32_t hr_host_res_mgr_prepare_unit_load(void* info) {
    return engine::res::s_pResourceMgr->PrepareUnitLoad(*static_cast<engine::JobRunMessage::Info*>(info)) ? 1 : 0;
}
extern "C" __attribute__((visibility("default"))) int32_t hr_host_res_file_size_table_find(void* table, void* path) {
    return static_cast<const engine::res::FileSizeTable*>(table)->Find(static_cast<const char* const*>(path));
}
extern "C" __attribute__((visibility("default"))) void* hr_host_res_extension_find(void* table, void* pack_name, void* extension) {
    return engine::res::FindExtension(static_cast<engine::res::ExtensionTable*>(table), static_cast<const sead::SafeString*>(pack_name),
                                      static_cast<const sead::SafeString*>(extension));
}
extern "C" __attribute__((visibility("default"))) int32_t hr_host_sead_string_find_index(void* string, void* other) {
    return static_cast<const sead::SafeString*>(string)->findIndex(*static_cast<const sead::SafeString*>(other));
}
extern "C" __attribute__((visibility("default"))) uint32_t hr_host_job_member_group_tell(void* group, void* info) {
    return static_cast<engine::JobMemberGroup*>(group)->Tell(*static_cast<engine::JobRunMessage::Info*>(info)) ? 1 : 0;
}
extern "C" __attribute__((visibility("default"))) void hr_host_res_unit_tree_insert(void* root, void* node, void* tree) {
    engine::res::InsertUnitNode(static_cast<sead::TreeNode**>(root), static_cast<engine::res::UnitTreeNode*>(node),
                                static_cast<engine::res::UnitTree**>(tree));
}
