// The engine's resource system: its entry points that are libs code (GUEST_REPLACE on libs' declarations; the replace
// rows of the boundary's inventory) and what libs
// still asks of the game here: the class checks against the engine's guarded class descriptions and the job groups'
// functions libs has no port of
#include "engine/engine_Resource.h"
#include "engine/engine_Calls.h"
#include "game_functions.h"
#include "hr_host.h"
#include "image_symbols.h"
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

// (the class checks: each root's run-time cast, Resource::Cast, sead::HeapRoot::Cast, Factory::Cast,
// sead::FileDevice::Cast, Job::Cast, the object itself or null)

/// The game's function's code (what a group holds, compared before libs runs its port)
engine::GuestCode CodeOf(void (*pFunction)(struct GuestContext*)) {
    return engine::GuestCode{reinterpret_cast<u64>(pFunction)};
}

}  // namespace

namespace engine::res {

BinaryResource* CastUnitResource(Resource* pResource) {
    const u64* pClass = GetClassDescription(g_unit_resource_class, g_unit_resource_class_guard, g_pack_resource_class_virtuals);
    return static_cast<BinaryResource*>(pResource->Cast(pClass));
}
BinaryResource* CastBinaryResource(Resource* pResource) {
    const u64* pClass = GetClassDescription(g_binary_resource_class, g_binary_resource_class_guard, g_binary_resource_class_virtuals);
    return static_cast<BinaryResource*>(pResource->Cast(pClass));
}
PagedHeap* CastPagedHeap(sead::Heap* pHeap) {
    const u64* pClass = GetClassDescription(g_paged_heap_class, g_paged_heap_class_guard, g_paged_heap_class_virtuals);
    return static_cast<PagedHeap*>(pHeap->Cast(pClass));
}
PagedHeap* CastSourcePagedHeap(sead::Heap* pHeap) {
    const u64* pClass = GetClassDescription(g_source_paged_heap_class, g_source_paged_heap_class_guard, g_paged_heap_class_virtuals);
    return static_cast<PagedHeap*>(pHeap->Cast(pClass));
}
const ResourceFactory* CastFactory(const Factory* pFactory) {
    const u64* pClass = GetClassDescription(g_resource_factory_class, g_resource_factory_class_guard, g_resource_factory_class_virtuals);
    return static_cast<const ResourceFactory*>(pFactory->Cast(pClass));
}
PackResource* CastPackResource(Resource* pResource) {
    const u64* pClass = GetClassDescription(g_pack_resource_class, g_pack_resource_class_guard, g_pack_resource_class_virtuals);
    return static_cast<PackResource*>(pResource->Cast(pClass));
}
bool IsMarkedDevice(sead::FileDevice* pDevice) {
    const u64* pClass = GetClassDescription(g_unit_mark_class, g_unit_mark_class_guard, g_unit_mark_class_virtuals);
    return pDevice->Cast(pClass) != nullptr;
}
sead::Heap* CastSourceHeap(sead::Heap* pHeap) {
    const u64* pClass = GetClassDescription(g_source_heap_class, g_source_heap_class_guard, g_source_heap_class_virtuals);
    if (pHeap == nullptr) return nullptr;
    return static_cast<sead::Heap*>(pHeap->Cast(pClass));
}

}  // namespace engine::res

namespace engine {

PoolJob* CastPoolJob(Job* pJob) {
    const u64* pClass = GetClassDescription(g_pool_job_class, g_pool_job_class_guard, g_pool_job_class_virtuals);
    return static_cast<PoolJob*>(pJob->Cast(pClass));
}
bool CallJobGroupFunction(GuestCode function, JobRunMessage::Info& info) {
    if (function == CodeOf(f_engine_res_DrainResourceCountRing)) return res::s_pResourceMgr->DrainCountRing(info);
    if (function == CodeOf(f_engine_res_PrepareResourceUnitLoad)) return res::s_pResourceMgr->PrepareUnitLoad(info);
    if (function == CodeOf(f_engine_res_RunSecondJobOfTag)) return res::RunSecondJobOfTag(info);
    if (function == CodeOf(f_resource_unit_load_of_tag)) return reinterpret_cast<res::ResourceUnit*>(info.tag)->Load(nullptr);
    return RunGroupFunction(function, info);
}
bool CallJobGroupMember(GuestCode function, void* pObject, JobRunMessage::Info& info) {
    res::ResourceMgr* pMgr = static_cast<res::ResourceMgr*>(pObject);
    if (function == CodeOf(f_engine_res_ResourceMgr_RunLoadJob)) return pMgr->RunLoadJob(info);
    if (function == CodeOf(f_engine_res_ResourceMgr_ClearCaches)) return pMgr->ClearCaches(info);
    if (function == CodeOf(f_engine_res_ResourceMgr_CountQueuedUnits)) return pMgr->CountQueuedUnits();
    if (function == CodeOf(f_hrhost_guest_UpdateResourceMgr)) {
        hrhost::guest::UpdateResourceMgr(pMgr);
        return true;
    }
    return RunGroupMember(function, pObject, info);
}

}  // namespace engine

void* operator new(std::size_t size, sead::Heap* pHeap, s32 alignment) { return engine::heap_new(size, pHeap, alignment); }

void* operator new[](std::size_t size, sead::Heap* pHeap, s32 alignment, const std::nothrow_t&) noexcept {
    return hrhost::guest::NewArray(size, pHeap, alignment);
}

