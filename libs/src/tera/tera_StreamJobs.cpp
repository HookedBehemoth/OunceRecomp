
#include "nn/os/os_Atomic.h"
#include "nn/util/util_Hash.h"
#include "tera/tera_System.h"
#include "vk/vk_address_map.h"
#include "vk/vk_storage.h"

namespace tera {
namespace {

constexpr f32 kPostLimit = 0.95f;   // of the queue's capacity
constexpr u32 kMinDropAge = 3;   // (of a running drop)

StreamNoticeFlag GetMovingFlags(const StreamTexture& texture) {
    return texture.IsLocked() ? StreamNoticeFlag::Moving : StreamNoticeFlag::None;
}

StreamNoticeFlag GetToldFlag(const StreamTexture& texture) {
    return NN_UTIL_HAS_ANY(texture.told, StreamTextureTold::Unk6) ? StreamNoticeFlag::Unk4 : StreamNoticeFlag::None;
}

}  // namespace

StreamPost StreamManager::FinishPost(StreamJob* job, StreamResult queued) {
    switch (queued) {
        case StreamResult::Queued:
        case StreamResult::Unchanged2:
            FreeJob(job);
            return {queued == StreamResult::Queued ? StreamResult::Unchanged2 : StreamResult::Unchanged3, nullptr};
        case StreamResult::Unchanged3:
        case StreamResult::Present:
            FreeJob(job);
            return {queued == StreamResult::Unchanged3 ? StreamResult::Present : StreamResult::PresentToo, nullptr};
        default: return {StreamResult::Queued, job};
    }
}

StreamPost StreamManager::Cancel(const StreamDrop& drop) {
    nn::os::LockMutex(&mutex);
    StreamPost post{StreamResult::Busy, nullptr};
    if (StreamJob* job = AllocJob()) {
        job_clock = clock;
        MakeInfo(&job->info, drop);
        post = FinishPost(job, QueueJob(job));
    }
    nn::os::UnlockMutex(&mutex);
    return post;
}

StreamPost StreamManager::Post(const StreamRequest& request, bool limited) {
    nn::os::LockMutex(&mutex);
    StreamPost post{StreamResult::Busy, nullptr};
    const bool isFull = limited && static_cast<s32>(static_cast<f32>(queue.capacity) * kPostLimit) <= queue.count;
    StreamJob* job = isFull ? nullptr : AllocJob();
    if (job != nullptr) {
        job_clock = clock;
        MakeInfo(&job->info, request);
        const StreamResult queued = QueueJob(job);
        if (queued == StreamResult::Unchanged3 || queued == StreamResult::Present) {
            // The texture was to be dropped: it stays
            StreamTexture* texture = FindTexture(present_textures, job->info.name, job->info.name_hash);
            if (!NN_UTIL_HAS_ANY(texture->state, StreamTextureState::Movable) && !texture->IsLocked()) {
                const s32 answer =
                    texture->owner != nullptr ? texture->owner->Notify(texture->MakeNotice(GetToldFlag(*texture)), 0) : 0;
                if (answer == 0) SetBits(texture->state, StreamTextureState::Movable);
                if (answer == 1) {
                    nn::os::LockMutex(&resource_mutex);
                    nn::os::LockMutex(&heap_mutex);
                    texture->cpu.Lock();
                    texture->gpu.Lock();
                    locked_textures.pushBack(texture);
                    texture->unk_017 = 0;
                    ClearBits(texture->state, StreamTextureState::Movable);
                    nn::os::UnlockMutex(&heap_mutex);
                    nn::os::UnlockMutex(&resource_mutex);
                }
                SetBits(texture->told, StreamTextureTold::Posted);
            }
        }
        post = FinishPost(job, queued);
    }
    nn::os::UnlockMutex(&mutex);
    return post;
}

void StreamManager::TellLoaded(StreamJobInfo& info, bool isChanged) {
    StreamTexture* texture = info.texture;
    if (texture == nullptr || NN_UTIL_HAS_ANY(texture->told, StreamTextureTold::Loaded)) return;
    if (StreamListener* listener = texture->listeners[1]) {
        StreamNoticeFlag flags = GetToldFlag(*texture);
        if (NN_UTIL_HAS_ANY(info.flags, StreamJobFlag::LoadedNow) && NN_UTIL_HAS_ANY(texture->told, StreamTextureTold::LoadedBefore)) {
            flags = flags | StreamNoticeFlag::LoadedNow;
        }
        if (NN_UTIL_HAS_ANY(info.flags, StreamJobFlag::Running)) flags = flags | StreamNoticeFlag::Running;
        if (isChanged) flags = flags | StreamNoticeFlag::Changed;
        if (!listener->Notify(texture->MakeNotice(flags))) RetireTexture(texture, StreamNoticeFlag::None);
    }
    SetBits(texture->told, StreamTextureTold::LoadedBefore);
    SetBits(texture->told, StreamTextureTold::Loaded);
}

void StreamManager::TellPosted(StreamJobInfo& info) {
    StreamTexture* texture = info.texture;
    if (NN_UTIL_HAS_ANY(texture->state, StreamTextureState::Kept)) return;
    s32 answer = 0;
    if (texture->owner != nullptr) {
        StreamNoticeFlag flags = GetToldFlag(*texture);
        if (NN_UTIL_HAS_ANY(info.flags, StreamJobFlag::LoadedNow)) flags = flags | StreamNoticeFlag::LoadedNow;
        if (NN_UTIL_HAS_ANY(info.flags, StreamJobFlag::Running)) flags = flags | StreamNoticeFlag::Running;
        answer = texture->owner->Notify(texture->MakeNotice(flags), 0);
    }
    const bool isRefused = answer == -1;
    if (isRefused) {
        ClearBits(texture->told, StreamTextureTold::Posted);
    } else {
        if (answer == 0) SetBits(texture->state, StreamTextureState::Movable);
        if (answer == 1) {
            nn::os::LockMutex(&resource_mutex);
            nn::os::LockMutex(&heap_mutex);
            locked_textures.pushBack(texture);
            texture->unk_017 = 0;
            ClearBits(texture->state, StreamTextureState::Movable);
            nn::os::UnlockMutex(&heap_mutex);
            nn::os::UnlockMutex(&resource_mutex);
        }
        SetBits(texture->told, StreamTextureTold::Posted);
    }
    if (NN_UTIL_HAS_ANY(texture->state, StreamTextureState::Movable) && texture->listeners[3] != nullptr) {
        nn::os::LockMutex(&heap_mutex);
        texture->cpu.UnlockIfLocked();
        texture->gpu.UnlockIfLocked();
        nn::os::UnlockMutex(&heap_mutex);
    }
    if (isRefused) {
        ClearBits(texture->state, StreamTextureState::Kept);
    } else {
        SetBits(texture->state, StreamTextureState::Kept);
    }
}

bool StreamManager::TellDropped(StreamJobInfo& info) {
    if (!NN_UTIL_HAS_ANY(info.flags, StreamJobFlag::Drop)) return true;

    if (NN_UTIL_HAS_ANY(info.flags, StreamJobFlag::Waiting)) {
        StreamNoticeFlag flags = NN_UTIL_HAS_ANY(info.flags, StreamJobFlag::Running) ? StreamNoticeFlag::Running : StreamNoticeFlag::None;
        StreamTexture* texture = FindTexture(present_textures, info.name, info.name_hash);
        if (texture != nullptr && NN_UTIL_HAS_ANY(texture->told, StreamTextureTold::Loaded)) {
            flags = flags | GetMovingFlags(*texture);
            if (!texture->listeners[2]->Notify(texture->MakeNotice(flags))) return false;
            SetBits(texture->told, StreamTextureTold::Dropped);
        } else if (StreamListener* listener = info.listeners[2]) {
            StreamNotice notice{};
            notice.name = info.name;
            notice.flags = flags;
            notice.texture = &info.key;
            if (!listener->Notify(notice)) return false;
        }
        if (NN_UTIL_HAS_ANY(info.flags, StreamJobFlag::Running)) info.other_time = job_clock;
        info.flags = info.flags & ~StreamJobFlag::Waiting;
    }

    if (StreamTexture* texture = FindTexture(present_textures, info.name, info.name_hash)) {
        if (texture->IsLocked()) {
            nn::os::LockMutex(&resource_mutex);
            if (texture->IsLocked()) {
                if (NN_UTIL_HAS_ANY(texture->state, StreamTextureState::Moving)) {
                    nn::os::UnlockMutex(&resource_mutex);
                    return false;
                }
                locked_textures.erase(texture);
                nn::os::LockMutex(&heap_mutex);
                texture->cpu.Unlock();
                texture->gpu.Unlock();
                nn::os::UnlockMutex(&heap_mutex);
                info.flags = info.flags & ~StreamJobFlag::Waiting;
            }
            nn::os::UnlockMutex(&resource_mutex);
        }
    }

    if (!NN_UTIL_HAS_ANY(System::GetInstance().flags, SystemFlag::Polishing)) {
        u32 age = job_clock - info.other_time;
        if (info.other_time > job_clock) age += 0x80000001u;
        if (age < kMinDropAge) return false;
    }
    info.flags = info.flags & ~StreamJobFlag::Waiting;
    return true;
}

void StreamManager::RetireByName(const StreamJobInfo& info) {
    nn::os::LockMutex(&mutex);
    if (StreamTexture* texture = FindTexture(present_textures, info.name, info.name_hash)) {
        StreamNoticeFlag flags = GetMovingFlags(*texture);
        if (NN_UTIL_HAS_ANY(info.flags, StreamJobFlag::Running)) flags = flags | StreamNoticeFlag::Running;
        if (NN_UTIL_HAS_ANY(texture->flags, StreamTextureFlag::Blank)) flags = flags | StreamNoticeFlag::Blank;
        RetireTexture(texture, flags);
    }
    nn::os::UnlockMutex(&mutex);
}

void StreamManager::Drop(const StreamDrop& drop) {
    StreamJobInfo info{};
    nn::os::LockMutex(&drop_mutex);
    nn::os::LockMutex(&mutex);
    MakeInfo(&info, drop);
    TakeWaitingJob(&info, NN_UTIL_HAS_ANY(info.flags, StreamJobFlag::ReplaceOther));
    nn::os::UnlockMutex(&mutex);
    nn::os::UnlockMutex(&drop_mutex);

    TellDropped(info);
    RetireByName(info);
    nn::os::LockMutex(&mutex);
    info.texture = nullptr;
    nn::os::UnlockMutex(&mutex);
    ReleaseName(info.name, info.name_hash);
}

void StreamManager::RetireTexture(StreamTexture* texture, StreamNoticeFlag noticeFlags) {
    if (NN_UTIL_HAS_ANY(texture->told, StreamTextureTold::Loaded) && !NN_UTIL_HAS_ANY(texture->told, StreamTextureTold::Retired)) {
        if (texture->owner != nullptr) {
            StreamNotice notice = texture->MakeNotice(StreamNoticeFlag::None);
            notice.flags = noticeFlags;
            texture->owner->Notify(notice, 2);
        }
        SetBits(texture->told, StreamTextureTold::Retired);
    }

    nn::os::LockMutex(&mutex);
    if (!NN_UTIL_HAS_ANY(texture->state, StreamTextureState::Kept)) {
        sead::OffsetList<StreamJob>& list = second_jobs_by_name[texture->name_hash & 0xffu];
        for (StreamJob* job : list.robust()) {
            if (NN_UTIL_HAS_ANY(job->info.flags, StreamJobFlag::Drop) || job->info.texture != texture) continue;
            second_jobs.erase(job);
            second_jobs_by_name[job->info.name_hash & 0xffu].erase(job);
            FreeJob(job);
        }
        nn::os::LockMutex(&heap_mutex);
        texture->cpu.UnlockIfLocked();
        texture->gpu.UnlockIfLocked();
        nn::os::UnlockMutex(&heap_mutex);
    }
    if (texture->IsLocked()) {
        nn::os::LockMutex(&resource_mutex);
        if (texture->IsLocked()) {
            ClearBits(texture->state, StreamTextureState::Moving);
            ClearBits(texture->state, StreamTextureState::Movable);
            locked_textures.erase(texture);
            nn::os::LockMutex(&heap_mutex);
            texture->cpu.Unlock();
            texture->gpu.Unlock();
            nn::os::UnlockMutex(&heap_mutex);
        }
        nn::os::UnlockMutex(&resource_mutex);
    }

    present_textures[texture->name_hash & 0xffu].erase(texture);
    ClearBits(texture->state, StreamTextureState::Present);
    textures[texture->name_hash & 0xffu].pushBack(texture);
    SetBits(texture->state, StreamTextureState::Released);
    all_textures.pushFront(texture);
    if (StreamTexture** at = present_queue.Find(*texture)) present_queue.Erase(at);
    nn::os::AtomicRef<u32>(failed_allocations).exchange(0);
    nn::os::UnlockMutex(&mutex);
}

// ---- A texture's memory ----

void StreamMemory::Lock() {
    if (pAddress == nullptr) return;
    if (GetHeap() != nullptr) GetHeap()->SetLocked(GetAddress(), true);
    Set(Flag::Locked);
}

void StreamMemory::Unlock() {
    if (GetHeap() != nullptr) GetHeap()->SetLocked(GetAddress(), false);
    Clear(Flag::Locked);
}

void StreamMemory::UnlockIfLocked() {
    if (GetHeap() != nullptr) {
        if (!GetHeap()->IsLocked(GetAddress())) return;
        GetHeap()->SetLocked(GetAddress(), false);
    }
    Clear(Flag::Locked);
}

void StreamMemory::Free(agl::CompactibleHeap& from) {
    if (pAddress == nullptr) return;
    nn::os::AcquireWriteLock(&from.GetLock());
    from.Free(GetAddress());
    size = 0;
    pAddress = nullptr;
    nn::os::ReleaseWriteLock(&from.GetLock());
    heapAndFlags = 0;
}

void StreamManager::DestroyTexture(StreamTexture* texture) {
    if (texture->gpu.pAddress != nullptr) vk::ReleaseTile(vk::GetGpuAddress(texture->gpu.GetAddress()));
    const auto freeMemory = [&] {
        if (texture->cpu.pAddress != nullptr) texture->cpu.Free(*texture->cpu_heaps->cpu);
        if (texture->gpu.pAddress != nullptr) texture->gpu.Free(*texture->gpu_heaps->gpu);
    };
    freeMemory();
    ReleaseName(texture->name, texture->name_hash);
    if (texture->file != nullptr) ReleaseName(texture->file, nn::util::CalculateCrc32(texture->file));

    nn::os::LockMutex(&mutex);
    StreamHeaps* heaps = texture->heaps;
    all_textures.erase(texture);
    textures[texture->name_hash & 0xffu].erase(texture);
    ClearBits(texture->state, StreamTextureState::Released);
    texture->gpu_memory = nullptr;
    freeMemory();
    heaps->frame->Free(reinterpret_cast<u64>(texture));
    nn::os::UnlockMutex(&mutex);
}

}  // namespace tera
