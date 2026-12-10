#include <cstdlib>

#include "nn/os/os_Atomic.h"
#include "nn/util/util_Math.h"
#include "nn/util/util_MinMax.h"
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
            if (void* memory = heaps->cpu->Alloc(cpu_size, cpu_align, 0, 1, 1)) {
                out->cpu_memory = memory;
                out->cpu_heaps = heaps;
                AllocTexture(out, heaps);
            }
        }
        if (NeedsGpu(*out)) {
            if (void* memory = heaps->gpu->Alloc(gpu_size, gpu_align, 0, 1, 1)) {
                out->gpu_memory = memory;
                out->gpu_heaps = heaps;
                AllocTexture(out, heaps);
            }
        } else if (!isCpuTried) {
            AllocTexture(out, heaps);
        }
        return !NeedsCpu(*out) && !NeedsGpu(*out) && !NeedsTexture(*out);
    }
};

}  // namespace

u64 StreamHeap::GetLargestFree() {
    const bool isLocked = nn::os::IsWriteLockHeldByCurrentThread(&lock);
    if (!isLocked) nn::os::AcquireReadLock(&lock);
    u64 size = 0;
    FindFree(8, &size, 0);
    if (!isLocked) nn::os::ReleaseReadLock(&lock);
    return size;
}

void StreamManager::GetLargestFree(u64* cpu, u64* gpu) {
    nn::os::LockMutex(&heap_mutex);
    *gpu = 0;
    *cpu = 0;
    for (StreamHeaps* group : heaps) {
        *cpu = nn::util::Max(*cpu, group->cpu->GetLargestFree());
        *gpu = nn::util::Max(*gpu, group->gpu->GetLargestFree());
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
        used_gpu = 0;
        used_cpu = 0;
        bool isDone = false;
        for (StreamHeaps* group : heaps) {
            used_cpu += group->cpu->used;
            used_gpu += group->gpu->used;
            if (!isDone) isDone = wanted.AllocFrom(&got, group);
        }
        nn::os::UnlockMutex(&heap_mutex);

        // Released textures go, the oldest first
        bool isMore = wanted.NeedsCpu(got) || wanted.NeedsGpu(got);
        while (isMore) {
            isMore = false;
            nn::os::LockMutex(&mutex);
            nn::os::LockMutex(&heap_mutex);
            for (sead::ListNode* node = all_textures.head.prev; node != &all_textures.head; node = node->prev) {
                StreamTexture* texture = all_textures.itemOf(node);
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

}  // namespace tera
