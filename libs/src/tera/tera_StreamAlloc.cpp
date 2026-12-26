#include <cstdlib>

#include "agl/agl_TextureData.h"
#include "engine/engine_Calls.h"
#include "nn/os/os_Atomic.h"
#include "nn/os/os_Tick.h"
#include "nn/util/util_Math.h"
#include "nn/util/util_MinMax.h"
#include "sead/sead_Heap.h"
#include "tera/tera_System.h"

namespace tera {
namespace {

constexpr s32 kTextureAlign = 8;

// What an allocation is for
struct Wanted {
    u64 texture_size;
    u32 cpu_size;
    s32 cpu_align;
    u32 gpu_size;
    s32 gpu_align;

    bool NeedsCpu(const StreamAllocation& got) const { return cpu_size != 0 && got.cpu_heaps == nullptr; }
    bool NeedsGpu(const StreamAllocation& got) const { return gpu_size != 0 && got.gpu_heaps == nullptr; }
    bool NeedsTexture(const StreamAllocation& got) const { return texture_size != 0 && got.heaps == nullptr; }

    void AllocTexture(StreamAllocation* out, StreamHeaps* heaps) const {
        if (!NeedsTexture(*out)) return;
        out->texture = static_cast<StreamTexture*>(heaps->frame->Alloc(texture_size, kTextureAlign, 0, 1, 1));
        out->heaps = heaps;
    }

    // Takes what is still missing from a group of heaps; true when nothing is missing any more
    bool AllocFrom(StreamAllocation* out, StreamHeaps* heaps) const {
        const bool isCpuTried = NeedsCpu(*out);
        if (isCpuTried) {
            if (const u64 memory = heaps->cpu->Allocate(cpu_size, cpu_align, 0, agl::CompactibleHeap::Search::BySize, true)) {
                out->cpu_memory = reinterpret_cast<void*>(memory);
                out->cpu_heaps = heaps;
                AllocTexture(out, heaps);
            }
        }
        if (NeedsGpu(*out)) {
            if (const u64 memory = heaps->gpu->Allocate(gpu_size, gpu_align, 0, agl::CompactibleHeap::Search::BySize, true)) {
                out->gpu_memory = reinterpret_cast<void*>(memory);
                out->gpu_heaps = heaps;
                AllocTexture(out, heaps);
            }
        } else if (!isCpuTried) {
            AllocTexture(out, heaps);
        }
        return !NeedsCpu(*out) && !NeedsGpu(*out) && !NeedsTexture(*out);
    }
};

/// A heap's largest free part
u64 GetLargestFreeOf(agl::CompactibleHeap& heap) {
    nn::os::ReaderWriterLockType& lock = heap.GetLock();
    const bool isLocked = nn::os::IsWriteLockHeldByCurrentThread(&lock);
    if (!isLocked) nn::os::AcquireReadLock(&lock);
    u64 size = 0;
    heap.FindFree(8, &size, 0);
    if (!isLocked) nn::os::ReleaseReadLock(&lock);
    return size;
}

}  // namespace

void StreamManager::GetLargestFree(u64* cpu, u64* gpu) {
    nn::os::LockMutex(&heap_mutex);
    *gpu = 0;
    *cpu = 0;
    for (StreamHeaps* group : heaps) {
        *cpu = nn::util::Max(*cpu, GetLargestFreeOf(*group->cpu));
        *gpu = nn::util::Max(*gpu, GetLargestFreeOf(*group->gpu));
    }
    nn::os::UnlockMutex(&heap_mutex);
}

StreamAllocation StreamManager::Allocate(u64 textureSize, u32 cpuSize, s32 cpuAlign, u32 gpuSize, s32 gpuAlign) {
    const Wanted wanted{textureSize, cpuSize, cpuAlign, gpuSize, gpuAlign};
    StreamAllocation got{};
    asked_cpu += cpuSize + static_cast<u64>(nn::util::math::abs(cpuAlign));
    asked_gpu += gpuSize + static_cast<u64>(nn::util::math::abs(gpuAlign));

    // (after a failure nothing is tried until a texture is retired)
    if (failed_allocations == 0) {
        nn::os::LockMutex(&heap_mutex);
        free_gpu = 0;
        free_cpu = 0;
        bool isDone = false;
        for (StreamHeaps* group : heaps) {
            free_cpu += group->cpu->GetFreeSize();
            free_gpu += group->gpu->GetFreeSize();
            if (!isDone) isDone = wanted.AllocFrom(&got, group);
        }
        nn::os::UnlockMutex(&heap_mutex);

        // Released textures go, the oldest first
        bool isMore = wanted.NeedsCpu(got) || wanted.NeedsGpu(got);
        while (isMore) {
            isMore = false;
            nn::os::LockMutex(&mutex);
            nn::os::LockMutex(&heap_mutex);
            for (StreamTexture* texture : all_textures.reversed()) {
                StreamHeaps* group = got.cpu_heaps == nullptr ? texture->cpu_heaps : texture->gpu_heaps;
                if (group == nullptr) continue;
                texture->NotifyRelease();
                DestroyTexture(texture);
                const bool isAll = wanted.AllocFrom(&got, group);
                isDone |= isAll;
                isMore = !isAll;
                break;
            }
            nn::os::UnlockMutex(&heap_mutex);
            nn::os::UnlockMutex(&mutex);
        }
        if (isDone) return got;
    }

    nn::os::AtomicRef<u32>(failed_allocations).fetch_add(1);
    const auto hasHeaps = [&](const StreamHeaps* wantedGroup) {
        for (StreamHeaps* group : heaps) {
            if (group == wantedGroup) return true;
        }
        return false;
    };
    nn::os::LockMutex(&heap_mutex);
    if (got.cpu_heaps != nullptr && hasHeaps(got.cpu_heaps)) {
        got.cpu_heaps->cpu->Free(reinterpret_cast<u64>(got.cpu_memory));
    }
    if (got.gpu_heaps != nullptr && hasHeaps(got.gpu_heaps)) {
        got.gpu_heaps->gpu->Free(reinterpret_cast<u64>(got.gpu_memory));
    }
    if (got.heaps != nullptr && hasHeaps(got.heaps)) got.heaps->frame->Free(reinterpret_cast<u64>(got.texture));
    nn::os::UnlockMutex(&heap_mutex);
    return {};
}

void StreamManager::FreeAllocation(StreamAllocation* allocation) {
    if (allocation->texture != nullptr) allocation->heaps->frame->Free(reinterpret_cast<u64>(allocation->texture));
    if (allocation->cpu_memory != nullptr) {
        allocation->cpu_heaps->cpu->Free(reinterpret_cast<u64>(allocation->cpu_memory));
    }
    if (allocation->gpu_memory != nullptr) {
        allocation->gpu_heaps->gpu->Free(reinterpret_cast<u64>(allocation->gpu_memory));
    }
}

// ---- A group of heaps taken away ----

namespace {

// How long the removal sleeps between its tries of the drop lock: a 60th of a second (the game's constant)
constexpr f32 kDropLockSleep = 1.0f / 60.0f;

// Whether the mover compacts the heap now
bool IsCompacted(const agl::HeapMover& mover, const agl::CompactibleHeap* heap) { return mover.pHeap == heap; }

// The share of the timing's span, at most 1
f64 ClampShare(f64 share) { return share > 1.0 ? 1.0 : share; }

}  // namespace

bool StreamManager::RemoveHeaps(StreamHeaps* group) {
    if (!nn::os::TryLockMutex(&drop_mutex)) {
        do {
            static const s64 s_Frequency = nn::os::GetSystemTickFrequency();
            nn::os::SleepThread(nn::os::ConvertToTimeSpan(static_cast<s64>(static_cast<f32>(s_Frequency) * kDropLockSleep)));
        } while (!nn::os::TryLockMutex(&drop_mutex));
    }
    nn::os::LockMutex(&drop_mutex);
    nn::os::UnlockMutex(&drop_mutex);

    // (the game's arithmetic: with a start the shares are scaled by 0, without one the end lands in +0x28)
    if (StreamHeapsTiming* record = timing; record != nullptr && record->heaps == group) {
        const u64 start = record->start;
        f64 scale;
        f64 share20;
        f64 share28;
        f64 share40;
        f64 share30;
        if (start == 0) {
            scale = static_cast<f64>(record->end);
            share28 = 1.0;
            share40 = 0.0;
            share30 = 0.0;
            share20 = 0.0;
        } else {
            const u64 span = record->end - start;
            record->unk_08 = 0;
            record->start = 0;
            record->end = 0;
            const f64 length = static_cast<f64>(span);
            share20 = ClampShare(static_cast<f64>(record->unk_20 - start) / length);
            share28 = ClampShare(static_cast<f64>(record->unk_28 - start) / length);
            share40 = ClampShare(static_cast<f64>(record->unk_40 - start) / length);
            share30 = ClampShare(static_cast<f64>(record->unk_30 - start) / length);
            scale = 0.0;
        }
        record->heaps = nullptr;
        record->unk_20 = static_cast<u64>(scale * share20);
        record->unk_28 = static_cast<u64>(scale * share28);
        record->unk_40 = static_cast<u64>(scale * share40);
        record->unk_30 = static_cast<u64>(scale * share30);
    }

    nn::os::LockMutex(&heap_mutex);
    if ((compaction_cpu != nullptr && IsCompacted(*compaction_cpu, group->cpu)) ||
        (compaction_gpu != nullptr && IsCompacted(*compaction_gpu, group->gpu))) {
        DrainCompaction();
    }
    DropTexturesOf(group);
    DestroyReleased(group, true);
    heaps.erase(group);
    if (group != nullptr) {
        if (group->whole != nullptr) {
            agl::ResourceHeapMemory& memory = group->memory;
            if (NN_UTIL_HAS_ANY(memory.flags, agl::ResourceHeapMemory::Flag::PoolMade)) {
                memory.block.Release();
                memory.flags = memory.flags & ~(agl::ResourceHeapMemory::Flag::PoolMade | agl::ResourceHeapMemory::Flag::NoPool);
            }
            group->frame->unk_20();
            group->whole->Free(group->frame);
            group->frame = nullptr;
            void* cpuStorage = reinterpret_cast<void*>(group->cpu->GetStart());
            group->cpu->Finalize();
            group->whole->Free(cpuStorage);
            group->cpu = nullptr;
            void* gpuStorage = reinterpret_cast<void*>(group->gpu->GetStart());
            group->gpu->Finalize();
            group->whole->Free(gpuStorage);
            group->gpu = nullptr;
            memory.start = 0;
            memory.size = 0;
        }
        group->whole = nullptr;
        group->memory.block.Destruct();
        // (the nn::gfx pool's destructor, f_8021d670, is empty)
        engine::heap_delete(group, sizeof(StreamHeaps));
    }
    nn::os::UnlockMutex(&heap_mutex);

    nn::os::LockMutex(&heap_mutex);
    range_gpu = 0;
    range_cpu = 0;
    free_gpu = 0;
    free_cpu = 0;
    for (StreamHeaps* other : heaps) {
        free_cpu += other->cpu->GetFreeSize();
        free_gpu += other->gpu->GetFreeSize();
        range_cpu += other->cpu->GetEnd() - other->cpu->GetStart();
        range_gpu += other->gpu->GetEnd() - other->gpu->GetStart();
    }
    nn::os::UnlockMutex(&heap_mutex);

    if (GraphicsConfig* pGraphics = System::GetInstance().graphics) InvalidateShownScenes(pGraphics, false);
    nn::os::UnlockMutex(&drop_mutex);
    return true;
}

}  // namespace tera
