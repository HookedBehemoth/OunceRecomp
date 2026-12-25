#include <cstring>

#include "agl/agl_CompactibleHeap.h"
#include "agl/agl_TexResMgr.h"
#include "engine/engine_Resource.h"
#include "nn/os/os_Atomic.h"
#include "nn/util/util_BitUtil.h"
#include "nn/util/util_MinMax.h"
#include "sead/sead_Heap.h"
#include "sead/sead_SafeString.h"
#include "sead/sead_Thread.h"
#include "tera/tera_System.h"

namespace tera {
namespace {

constexpr s32 kAlignment = 8;
constexpr s32 kHeapDirection = 1;

constexpr const char* kManagerName = "tera::FileResourceMgr";
/// The manager's heap beside what the argument asks for
constexpr u64 kHeapExtra = 0x800000;
constexpr u64 kSharcHeapSize = 0x1000;

constexpr s32 kUnpackAlignment = 0x2000;
constexpr u64 kUnpackWorkspaceSize = 0x271f8;
/// Names beside two for each texture
constexpr u32 kExtraNames = 0x10;

constexpr s32 kDefaultThreadPriority = 0x12;
constexpr s32 kThreadBlockType = 0;
constexpr s64 kThreadQuitMessage = 0x7fffffff;
constexpr s32 kThreadStackSize = 0x10000;
constexpr s32 kThreadQueueSize = 0x20;

constexpr u64 kMoveWorkPage = 0x1000;
constexpr s32 kMoveWorkCpuAlignment = 0x100;
constexpr s32 kMoveWorkGpuAlignment = 0x2000;

/// The items all free, in their order
template <typename T>
T* ChainFree(T* pItems, s32 count) {
    for (s32 i = 0; i < count; ++i) pItems[i].next_free = i + 1 < count ? &pItems[i + 1] : nullptr;
    return pItems;
}

/// Room for a queue's items, unless it has some
template <typename T>
void AllocateQueue(StreamQueue<T>& queue, sead::Heap* pHeap, s32 capacity) {
    if (capacity < 1 || queue.items != nullptr) return;
    queue.items = static_cast<T**>(agl::detail::AllocHeapMemory(pHeap, static_cast<u64>(capacity) * sizeof(T*), kAlignment));
    if (queue.items != nullptr) queue.capacity = capacity;
}

/// A compaction's mover, with room for the jobs and the work area
agl::HeapMover* MakeMover(sead::Heap* pHeap, s32 jobCount) {
    auto* pMover = static_cast<agl::HeapMover*>(agl::AllocateObject(sizeof(agl::HeapMover), pHeap, kAlignment));
    pMover->Construct(pHeap, jobCount);
    return pMover;
}

}  // namespace

void StreamManager::AllocateJobs(const StreamManagerArg& arg) {
    const s32 count = arg.job_count;
    job_storage = ChainFree(
        static_cast<StreamJob*>(heap->TryAlloc(static_cast<u64>(static_cast<u32>(count)) * sizeof(StreamJob), kAlignment)), count);
    free_jobs = job_storage;
    AllocateQueue(queue, heap, count);
    if (count >= 1) {
        const u64 size = static_cast<u64>(count) * sizeof(StreamPriorityChange);
        if (auto* pItems = static_cast<StreamPriorityChange*>(agl::detail::AllocHeapMemory(heap, size, kAlignment))) {
            priority_changes.items = pItems;
            priority_changes.first = 0;
            priority_changes.count = 0;
            priority_changes.capacity = count;
        }
    }

    const u32 nameCount = static_cast<u32>(arg.texture_count) * 2 + kExtraNames;
    const u64 nameBytes = static_cast<u64>(nameCount) * sizeof(StreamName);
    auto* pNames = static_cast<StreamName*>(heap->TryAlloc(nameBytes, kAlignment));
    nn::os::LockMutex(&name_mutex);
    free_names = ChainFree(pNames, static_cast<s32>(nameCount));
    name_storage = pNames;
    pooled_names = reinterpret_cast<const char*>(pNames);
    pooled_names_end = pooled_names + nameBytes;
    nn::os::UnlockMutex(&name_mutex);
}

void StreamManager::StartThread(const StreamManagerArg& arg) {
    const s32 priority = arg.thread_priority != -1 ? arg.thread_priority : kDefaultThreadPriority;
    void* pMemory = agl::AllocateObject(sizeof(sead::Thread), heap, kAlignment);
    agl::ConstructThread(pMemory, sead::SafeString(kManagerName), heap, priority, kThreadBlockType, kThreadQuitMessage,
                         kThreadStackSize, kThreadQueueSize);
    auto* pThread = static_cast<sead::Thread*>(pMemory);
    pThread->pCall = &thread_call;
    pThread->pVtable = agl::s_DelegateThreadVirtuals;
    thread = pThread;
    agl::SetThreadAffinity(pThread, arg.thread_cores);
    thread->Start();
}

void StreamManager::InitCompaction(const StreamManagerArg& arg) {
    const u64 size = nn::util::AlignUp(arg.move_work_size, kMoveWorkPage);
    move_work_size = static_cast<u32>(size);
    move_work_gpu = static_cast<u8*>(heap->TryAlloc(size, kMoveWorkGpuAlignment));
    move_work_cpu = static_cast<u8*>(heap->TryAlloc(size, kMoveWorkCpuAlignment));
    // (never bound: the host reads it alone)
    move_work_block.CreateOwnPool(size, move_work_gpu, move_work_pool_place, nn::util::ToUnderlying(agl::detail::MemoryAttribute::CpuCached),
                                  {nn::gfx::PoolRole::Host, "tera::StreamManager's work area"});
    move_work_block.AttachPoolTo(move_work_pool);

    move_order.pVirtuals = s_MoveOrderVirtuals;   // (over the constructor's, whose end does nothing)
    auto* pOrder = reinterpret_cast<agl::HeapMoveComparator*>(&move_order);
    compaction_cpu = MakeMover(heap, arg.move_job_count);
    compaction_cpu->SetWork(reinterpret_cast<u64>(move_work_cpu), size);
    compaction_cpu->pComparator = pOrder;
    compaction_cpu->readyAtStart = 1;
    compaction_cpu->minFrames = 0;
    compaction_gpu = MakeMover(heap, arg.move_job_count);
    compaction_gpu->SetWork(reinterpret_cast<u64>(move_work_gpu), size);
    compaction_gpu->pComparator = pOrder;
    compaction_gpu->readyAtStart = 1;
    compaction_gpu->minFrames = 0;
    release_free_share = arg.release_free_share;
    release_max_textures = arg.release_max_textures;
    flags |= StreamManagerFlag::Compacts;
}

// stream_manager_init
void StreamManager::Initialize(const StreamManagerArg& arg) {
    nn::os::LockMutex(&drop_mutex);
    nn::os::LockMutex(&mutex);
    nn::os::LockMutex(&priority_mutex);
    file_device = arg.file_device;
    timing_heap = arg.timing_heap;

    const sead::SafeString heapName(kManagerName);
    const u64 wanted = arg.unpack_size + arg.move_work_size * 2 + (arg.move_work_size >> 4) + kHeapExtra;
    heap = engine::res::MakeExpHeap(nn::util::Min(wanted, arg.heap->GetMaxAllocatableSize(kAlignment)), &heapName, arg.heap,
                                    kAlignment, kHeapDirection, false);
    sharc_heap = sead::CreateExpHeap(kSharcHeapSize, sead::SafeString("tera::FileResourceMgr - resource sharc deploy work"), heap,
                                     kAlignment, kHeapDirection, false);

    unpack_size = static_cast<u32>(arg.unpack_size);
    agl::GPUMemBlockDesc unpackDesc;
    unpackDesc.size = unpack_size;
    unpackDesc.pHeap = heap;
    unpackDesc.alignment = kUnpackAlignment;
    unpackDesc.kind = nn::util::ToUnderlying(agl::detail::MemoryAttribute::CpuCached);
    unpackDesc.pName = "Unknown";
    agl::AllocGPUMemBlockOfKind(unpack_memory, unpackDesc, 1);
    unpack_workspace = heap->TryAlloc(kUnpackWorkspaceSize, kAlignment);

    if (arg.job_count != 0) AllocateJobs(arg);
    if (free_jobs != nullptr) StartThread(arg);
    AllocateQueue(present_queue, heap, arg.texture_count);
    if (const s32 count = arg.owner_type_count; count >= 1) {
        using Node = decltype(owner_listeners)::Node;
        if (void* pNodes = agl::detail::AllocHeapMemory(heap, static_cast<u64>(count) * sizeof(Node), kAlignment)) {
            owner_listeners.capacity = count;
            owner_listeners.freeNodes.setWork(pNodes, sizeof(Node), count);
        }
    }
    if (arg.move_work_size != 0 && arg.move_job_count != 0) InitCompaction(arg);
    if (heap->IsAdjustable() && heap->GetParent()->IsResizable()) heap->Adjust();

    if (timing_heap != nullptr) {
        void* pTiming = agl::detail::AllocHeapMemory(timing_heap, sizeof(StreamHeapsTiming), kAlignment);
        std::memset(pTiming, 0, sizeof(StreamHeapsTiming));
        timing = static_cast<StreamHeapsTiming*>(pTiming);
    }
    // (the map was given nodes)
    if (owner_listeners.freeNodes.mWork != nullptr) {
        const StreamOwnerType tera{StreamJobInfo::kOwnerTera};
        auto* pNode = owner_listeners.Find(tera);
        if (pNode == nullptr) pNode = owner_listeners.Insert(tera);
        if (pNode != nullptr) pNode->value = reinterpret_cast<StreamListener*>(terrain_listener);
    }
    std::memset(scenes, 0, sizeof(scenes));
    nn::os::AtomicRef<u32>(failed_allocations).store(0, nn::os::MemoryOrder_Relaxed);
    ++serial;
    nn::os::UnlockMutex(&priority_mutex);
    nn::os::UnlockMutex(&mutex);
    nn::os::UnlockMutex(&drop_mutex);
}

}  // namespace tera
