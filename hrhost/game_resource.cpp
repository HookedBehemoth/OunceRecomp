// The engine's resource system: its entry points that are libs code (games/oot/patches/resource.c) and what libs
// still asks of the game here: the class checks against the engine's guarded class descriptions, the job groups'
// functions libs has no port of, and a queue's job picker;
// work/handover/asset-loading.md
#include "engine/engine_Resource.h"
#include "engine/engine_Virtual.h"
#include "game_call.h"
#include "game_functions.h"
#include "hr_host.h"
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

// The class checks (the engine's checkDerivedRuntimeTypeInfo: the object itself or null), which the boundary cannot
// declare: they return the object in the register it came in (no result written on that path)
constexpr usize kVirtual_ResourceCast = 0, kVirtual_HeapCast = 0x10 / 8, kVirtual_FactoryCast = 0x10 / 8;
constexpr usize kVirtual_DeviceCast = 0, kVirtual_JobCast = 0;

/// The game's function's code (what a group holds, compared before libs runs its port)
engine::GuestCode CodeOf(void (*pFunction)(struct GuestContext*)) {
    return engine::GuestCode{reinterpret_cast<u64>(pFunction)};
}

}  // namespace

namespace engine::res {

BinaryResource* CastUnitResource(Resource* pResource) {
    const u64* pClass = GetClassDescription(g_unit_resource_class, g_unit_resource_class_guard, g_pack_resource_class_virtuals);
    return engine::CallVirtual<BinaryResource*>("unit_resource_cast", kVirtual_ResourceCast, pResource, pClass);
}
BinaryResource* CastBinaryResource(Resource* pResource) {
    const u64* pClass = GetClassDescription(g_binary_resource_class, g_binary_resource_class_guard, g_binary_resource_class_virtuals);
    return engine::CallVirtual<BinaryResource*>("binary_file_resource_cast", kVirtual_ResourceCast, pResource, pClass);
}
PagedHeap* CastPagedHeap(sead::Heap* pHeap) {
    const u64* pClass = GetClassDescription(g_paged_heap_class, g_paged_heap_class_guard, g_paged_heap_class_virtuals);
    return engine::CallVirtual<PagedHeap*>("paged_heap_cast", kVirtual_HeapCast, pHeap, pClass);
}
PagedHeap* CastSourcePagedHeap(sead::Heap* pHeap) {
    const u64* pClass = GetClassDescription(g_source_paged_heap_class, g_source_paged_heap_class_guard, g_paged_heap_class_virtuals);
    return engine::CallVirtual<PagedHeap*>("source_paged_heap_cast", kVirtual_HeapCast, pHeap, pClass);
}
const ResourceFactory* CastFactory(const Factory* pFactory) {
    const u64* pClass = GetClassDescription(g_resource_factory_class, g_resource_factory_class_guard, g_resource_factory_class_virtuals);
    return engine::CallVirtual<const ResourceFactory*>("resource_factory_cast", kVirtual_FactoryCast, const_cast<Factory*>(pFactory), pClass);
}
PackResource* CastPackResource(Resource* pResource) {
    const u64* pClass = GetClassDescription(g_pack_resource_class, g_pack_resource_class_guard, g_pack_resource_class_virtuals);
    return engine::CallVirtual<PackResource*>("pack_resource_cast", kVirtual_ResourceCast, pResource, pClass);
}
bool IsUnk80Marked(sead::FileDevice* pDevice) {
    const u64* pClass = GetClassDescription(g_unit_mark_class, g_unit_mark_class_guard, g_unit_mark_class_virtuals);
    return engine::CallVirtual<sead::FileDevice*>("resource_unit_mark_cast", kVirtual_DeviceCast, pDevice, pClass) != nullptr;
}
sead::Heap* CastSourceHeap(sead::Heap* pHeap) {
    const u64* pClass = GetClassDescription(g_source_heap_class, g_source_heap_class_guard, g_source_heap_class_virtuals);
    if (pHeap == nullptr) return nullptr;
    return engine::CallVirtual<sead::Heap*>("source_heap_cast", kVirtual_HeapCast, pHeap, pClass);
}

}  // namespace engine::res

namespace engine {

PoolJob* CastPoolJob(Job* pJob) {
    const u64* pClass = GetClassDescription(g_pool_job_class, g_pool_job_class_guard, g_pool_job_class_virtuals);
    return engine::CallVirtual<PoolJob*>("pool_job_cast", kVirtual_JobCast, pJob, pClass);
}
bool CallJobGroupFunction(GuestCode function, JobRunMessage::Info& info) {
    if (function == CodeOf(f_resource_count_ring_drain)) return res::s_pResourceMgr->DrainCountRing(info);
    if (function == CodeOf(f_resource_mgr_prepare_unit_load)) return res::s_pResourceMgr->PrepareUnitLoad(info);
    if (function == CodeOf(f_resource_second_job_of_tag)) return res::RunSecondJobOfTag(info);
    if (function == CodeOf(f_resource_unit_load_of_tag)) return reinterpret_cast<res::ResourceUnit*>(info.tag)->Load(nullptr);
    return RunGroupFunction(function, info);
}
bool CallJobGroupMember(GuestCode function, void* pObject, JobRunMessage::Info& info) {
    res::ResourceMgr* pMgr = static_cast<res::ResourceMgr*>(pObject);
    if (function == CodeOf(f_resource_mgr_run_load_job)) return pMgr->RunLoadJob(info);
    if (function == CodeOf(f_resource_mgr_clear_caches)) return pMgr->ClearCaches(info);
    if (function == CodeOf(f_resource_mgr_count_queued)) return pMgr->CountQueuedUnits();
    if (function == CodeOf(f_resource_mgr_update)) {
        hrhost::guest::UpdateResourceMgr(pMgr);
        return true;
    }
    return RunGroupMember(function, pObject, info);
}
Job* JobPicker::Pick(const JobPickArg& arg) { return engine::CallVirtual<Job*>("job_picker_pick", 0, this, &arg); }

}  // namespace engine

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
