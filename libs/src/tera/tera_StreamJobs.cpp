#include <atomic>

#include "nn/util/util_Hash.h"
#include "tera/tera_System.h"

namespace tera {
namespace {

constexpr f32 kPostLimit = 0.95f;   // of the queue's capacity
constexpr u32 kMinDropAge = 3;   // (of a running drop)

void SetBits(u8& value, u8 bits) { std::atomic_ref<u8>(value).fetch_or(bits); }
void ClearBits(u8& value, u8 bits) { std::atomic_ref<u8>(value).fetch_and(static_cast<u8>(~bits)); }

u32 GetMovingFlags(const StreamTexture& texture) {
    return texture.IsLocked() ? StreamNotice::Flag_Moving : 0;
}

u32 GetToldFlag(const StreamTexture& texture) {
    return (texture.told & StreamTexture::Told_Unk6) != 0 ? StreamNotice::Flag_Unk4 : 0;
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
            if ((texture->state & StreamTexture::State_Unk0) == 0 && !texture->IsLocked()) {
                const s32 answer =
                    texture->owner != nullptr ? texture->owner->Notify(texture->MakeNotice(GetToldFlag(*texture)), 0) : 0;
                if (answer == 0) SetBits(texture->state, StreamTexture::State_Unk0);
                if (answer == 1) {
                    nn::os::LockMutex(&resource_mutex);
                    nn::os::LockMutex(&heap_mutex);
                    texture->cpu.Lock();
                    texture->gpu.Lock();
                    locked_textures.pushBack(texture);
                    texture->unk_017 = 0;
                    ClearBits(texture->state, StreamTexture::State_Unk0);
                    nn::os::UnlockMutex(&heap_mutex);
                    nn::os::UnlockMutex(&resource_mutex);
                }
                SetBits(texture->told, StreamTexture::Told_Posted);
            }
        }
        post = FinishPost(job, queued);
    }
    nn::os::UnlockMutex(&mutex);
    return post;
}

void StreamManager::TellLoaded(StreamJobInfo& info, bool isChanged) {
    StreamTexture* texture = info.texture;
    if (texture == nullptr || (texture->told & StreamTexture::Told_Loaded) != 0) return;
    if (StreamListener* listener = texture->listeners[1]) {
        u32 flags = GetToldFlag(*texture);
        if ((info.flags & StreamJobInfo::Flag_LoadedNow) != 0 && (texture->told & StreamTexture::Told_Unk1) != 0) {
            flags |= StreamNotice::Flag_LoadedNow;
        }
        if ((info.flags & StreamJobInfo::Flag_Running) != 0) flags |= StreamNotice::Flag_Running;
        if (isChanged) flags |= StreamNotice::Flag_Changed;
        if (!listener->Notify(texture->MakeNotice(flags))) RetireTexture(texture, 0);
    }
    SetBits(texture->told, StreamTexture::Told_Unk1);
    SetBits(texture->told, StreamTexture::Told_Loaded);
}

void StreamManager::TellPosted(StreamJobInfo& info) {
    StreamTexture* texture = info.texture;
    if ((texture->state & StreamTexture::State_Kept) != 0) return;
    s32 answer = 0;
    if (texture->owner != nullptr) {
        u32 flags = GetToldFlag(*texture);
        if ((info.flags & StreamJobInfo::Flag_LoadedNow) != 0) flags |= StreamNotice::Flag_LoadedNow;
        if ((info.flags & StreamJobInfo::Flag_Running) != 0) flags |= StreamNotice::Flag_Running;
        answer = texture->owner->Notify(texture->MakeNotice(flags), 0);
    }
    const bool isRefused = answer == -1;
    if (isRefused) {
        ClearBits(texture->told, StreamTexture::Told_Posted);
    } else {
        if (answer == 0) SetBits(texture->state, StreamTexture::State_Unk0);
        if (answer == 1) {
            nn::os::LockMutex(&resource_mutex);
            nn::os::LockMutex(&heap_mutex);
            locked_textures.pushBack(texture);
            texture->unk_017 = 0;
            ClearBits(texture->state, StreamTexture::State_Unk0);
            nn::os::UnlockMutex(&heap_mutex);
            nn::os::UnlockMutex(&resource_mutex);
        }
        SetBits(texture->told, StreamTexture::Told_Posted);
    }
    if ((texture->state & StreamTexture::State_Unk0) != 0 && texture->listeners[3] != nullptr) {
        nn::os::LockMutex(&heap_mutex);
        texture->cpu.UnlockIfLocked();
        texture->gpu.UnlockIfLocked();
        nn::os::UnlockMutex(&heap_mutex);
    }
    if (isRefused) {
        ClearBits(texture->state, StreamTexture::State_Kept);
    } else {
        SetBits(texture->state, StreamTexture::State_Kept);
    }
}

bool StreamManager::TellDropped(StreamJobInfo& info) {
    if ((info.flags & StreamJobInfo::Flag_Drop) == 0) return true;

    if ((info.flags & StreamJobInfo::Flag_Waiting) != 0) {
        u32 flags = (info.flags & StreamJobInfo::Flag_Running) != 0 ? StreamNotice::Flag_Running : 0;
        StreamTexture* texture = FindTexture(present_textures, info.name, info.name_hash);
        if (texture != nullptr && (texture->told & StreamTexture::Told_Loaded) != 0) {
            flags |= GetMovingFlags(*texture);
            if (!texture->listeners[2]->Notify(texture->MakeNotice(flags))) return false;
            SetBits(texture->told, StreamTexture::Told_Dropped);
        } else if (StreamListener* listener = info.listeners[2]) {
            StreamNotice notice{};
            notice.name = info.name;
            notice.flags = flags;
            notice.texture = &info.key;
            if (!listener->Notify(notice)) return false;
        }
        if ((info.flags & StreamJobInfo::Flag_Running) != 0) info.other_time = job_clock;
        info.flags &= static_cast<u16>(~StreamJobInfo::Flag_Waiting);
    }

    if (StreamTexture* texture = FindTexture(present_textures, info.name, info.name_hash)) {
        if (texture->IsLocked()) {
            nn::os::LockMutex(&resource_mutex);
            if (texture->IsLocked()) {
                if ((texture->state & StreamTexture::State_Moving) != 0) {
                    nn::os::UnlockMutex(&resource_mutex);
                    return false;
                }
                locked_textures.erase(texture);
                nn::os::LockMutex(&heap_mutex);
                texture->cpu.Unlock();
                texture->gpu.Unlock();
                nn::os::UnlockMutex(&heap_mutex);
                info.flags &= static_cast<u16>(~StreamJobInfo::Flag_Waiting);
            }
            nn::os::UnlockMutex(&resource_mutex);
        }
    }

    if ((System::s_pInstance->flags & System::Flag_Polishing) == 0) {
        u32 age = job_clock - info.other_time;
        if (info.other_time > job_clock) age += 0x80000001u;
        if (age < kMinDropAge) return false;
    }
    info.flags &= static_cast<u16>(~StreamJobInfo::Flag_Waiting);
    return true;
}

void StreamManager::RetireByName(const StreamJobInfo& info) {
    nn::os::LockMutex(&mutex);
    if (StreamTexture* texture = FindTexture(present_textures, info.name, info.name_hash)) {
        u32 flags = GetMovingFlags(*texture);
        if ((info.flags & StreamJobInfo::Flag_Running) != 0) flags |= StreamNotice::Flag_Running;
        if ((texture->flags & StreamTexture::Flag_Shared) != 0) flags |= StreamNotice::Flag_Shared;
        RetireTexture(texture, flags);
    }
    nn::os::UnlockMutex(&mutex);
}

void StreamManager::Drop(const StreamDrop& drop) {
    StreamJobInfo info{};
    nn::os::LockMutex(&drop_mutex);
    nn::os::LockMutex(&mutex);
    MakeInfo(&info, drop);
    TakeWaitingJob(&info, (info.flags & StreamJobInfo::Flag_ReplaceOther) != 0);
    nn::os::UnlockMutex(&mutex);
    nn::os::UnlockMutex(&drop_mutex);

    TellDropped(info);
    RetireByName(info);
    nn::os::LockMutex(&mutex);
    info.texture = nullptr;
    nn::os::UnlockMutex(&mutex);
    ReleaseName(info.name, info.name_hash);
}

void StreamManager::RetireTexture(StreamTexture* texture, u32 noticeFlags) {
    if ((texture->told & StreamTexture::Told_Loaded) != 0 && (texture->told & StreamTexture::Told_Retired) == 0) {
        if (texture->owner != nullptr) {
            StreamNotice notice = texture->MakeNotice(0);
            notice.flags = noticeFlags;
            texture->owner->Notify(notice, 2);
        }
        SetBits(texture->told, StreamTexture::Told_Retired);
    }

    nn::os::LockMutex(&mutex);
    if ((texture->state & StreamTexture::State_Kept) == 0) {
        sead::OffsetList<StreamJob>& list = second_jobs_by_name[texture->name_hash & 0xffu];
        for (sead::ListNode* node = list.head.next; node != &list.head;) {
            StreamJob* job = list.itemOf(node);
            node = node->next;
            if ((job->info.flags & StreamJobInfo::Flag_Drop) != 0 || job->info.texture != texture) continue;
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
            ClearBits(texture->state, StreamTexture::State_Moving);
            ClearBits(texture->state, StreamTexture::State_Unk0);
            locked_textures.erase(texture);
            nn::os::LockMutex(&heap_mutex);
            texture->cpu.Unlock();
            texture->gpu.Unlock();
            nn::os::UnlockMutex(&heap_mutex);
        }
        nn::os::UnlockMutex(&resource_mutex);
    }

    present_textures[texture->name_hash & 0xffu].erase(texture);
    ClearBits(texture->state, StreamTexture::State_Present);
    textures[texture->name_hash & 0xffu].pushBack(texture);
    SetBits(texture->state, StreamTexture::State_Released);
    all_textures.pushFront(texture);
    if (StreamTexture** at = present_queue.Find(*texture)) present_queue.Erase(at);
    std::atomic_ref<u32>(unk_7a48).exchange(0);
    nn::os::UnlockMutex(&mutex);
}

// ---- A texture's memory ----

void StreamMemory::Lock() {
    if (memory == nullptr) return;
    if (GetBlock() != nullptr) SetBlockLocked(GetBlock(), memory, true);
    block |= Block_Locked;
}

void StreamMemory::Unlock() {
    if (GetBlock() != nullptr) SetBlockLocked(GetBlock(), memory, false);
    block &= ~Block_Locked;
}

void StreamMemory::UnlockIfLocked() {
    if (GetBlock() != nullptr) {
        if (!IsBlockLocked(GetBlock(), memory)) return;
        SetBlockLocked(GetBlock(), memory, false);
    }
    block &= ~Block_Locked;
}

void StreamMemory::Free(StreamHeap& heap) {
    if (memory == nullptr) return;
    nn::os::AcquireWriteLock(&heap.lock);
    heap.Free(reinterpret_cast<u64>(memory));
    size = 0;
    memory = nullptr;
    nn::os::ReleaseWriteLock(&heap.lock);
    block = 0;
}

void StreamManager::DestroyTexture(StreamTexture* texture) {
    const auto freeMemory = [&] {
        if (texture->cpu.memory != nullptr) texture->cpu.Free(*texture->cpu_heaps->cpu);
        if (texture->gpu.memory != nullptr) texture->gpu.Free(*texture->gpu_heaps->gpu);
    };
    freeMemory();
    ReleaseName(texture->name, texture->name_hash);
    if (texture->file != nullptr) ReleaseName(texture->file, nn::util::CalculateCrc32(texture->file));

    nn::os::LockMutex(&mutex);
    StreamHeaps* heaps = texture->heaps;
    all_textures.erase(texture);
    textures[texture->name_hash & 0xffu].erase(texture);
    ClearBits(texture->state, StreamTexture::State_Released);
    texture->scene = nullptr;
    freeMemory();
    heaps->frame->FreeBlock(reinterpret_cast<u64>(texture));
    nn::os::UnlockMutex(&mutex);
}

}  // namespace tera
