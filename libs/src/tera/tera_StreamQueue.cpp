#include <cstring>
#include <utility>

#include "nn/util/util_Hash.h"
#include "nn/util/util_Memory.h"
#include "tera/tera_System.h"

namespace tera {

// ---- The queue ----

bool StreamJob::IsBefore(const StreamJob& other) const {
    if (info.priority != other.info.priority) return info.priority > other.info.priority;
    const u32 age = info.GetAge();
    const u32 otherAge = other.info.GetAge();
    if (age != otherAge) return age > otherAge;
    return this < &other;
}

bool StreamTexture::IsBefore(const StreamTexture& other) const {
    if (retire_order != other.retire_order) return retire_order < other.retire_order;
    return this > &other;
}

template <typename T>
T** StreamQueue<T>::Find(const T& job) {
    // Depth first, left first; not below a job that comes after the one searched
    s32 at = 0;
    if (count == 0) return nullptr;
    for (;;) {
        if (items[at] == &job) return &items[at];
        const s32 left = at * 2 + 1;
        if (items[at]->IsBefore(job) && left < count) {
            at = left;
            continue;
        }
        for (;;) {
            if (at == 0) return nullptr;
            const bool isLeft = at % 2 == 1;
            if (isLeft && at + 1 < count) break;
            at = (at + 1) / 2 - 1;
        }
        at++;
    }
}

template <typename T>
T** StreamQueue<T>::SiftUp(T** at) {
    s32 i = static_cast<s32>(at - items);
    T* job = items[i];
    while (i > 0) {
        const s32 parent = (i - 1) / 2;
        if (!job->IsBefore(*items[parent])) break;
        items[i] = items[parent];
        i = parent;
    }
    items[i] = job;
    return &items[i];
}

template <typename T>
void StreamQueue<T>::SiftDown(T** at) {
    s32 i = static_cast<s32>(at - items);
    T* job = items[i];
    for (;;) {
        s32 child = i * 2 + 1;
        if (child >= count) break;
        if (child + 1 < count && items[child + 1]->IsBefore(*items[child])) child++;
        if (!items[child]->IsBefore(*job)) break;
        items[i] = items[child];
        i = child;
    }
    items[i] = job;
}

template <typename T>
void StreamQueue<T>::Push(T* job) {
    if (count == capacity) return;
    items[count] = job;
    count++;
    SiftUp(&items[count - 1]);
}

template <typename T>
void StreamQueue<T>::Erase(T** at) {
    count--;
    if (at == &items[count]) return;
    *at = items[count];
    if (SiftUp(at) == at) SiftDown(at);
}

template struct StreamQueue<StreamJob>;
template struct StreamQueue<StreamTexture>;

// ---- The names ----

const char* StreamManager::AcquireName(const char* text, u32 hash) {
    nn::os::LockMutex(&name_mutex);
    sead::OffsetList<StreamName>& list = names[hash & 0xffu];
    const bool isPooled = pooled_names <= text && text < pooled_names_end;
    StreamName* found = nullptr;
    for (StreamName* name : list) {
        if (name->hash != hash) continue;
        if (name->text == text || (!isPooled && std::strcmp(name->text, text) == 0)) {
            found = name;
            break;
        }
    }
    if (found == nullptr) {
        found = std::exchange(free_names, free_names->next_free);
        const u32 length = text != nullptr ? static_cast<u32>(std::strlen(text)) : 0;
        std::memset(found, 0, sizeof(*found));
        found->hash = hash;
        found->length = static_cast<u8>(length);
        std::memcpy(found->text, text, length);
        found->text[length] = 0;
        list.pushBack(found);
    }
    found->uses++;
    nn::os::UnlockMutex(&name_mutex);
    return found->text;
}

void StreamManager::ReleaseName(const char* text, u32 hash) {
    nn::os::LockMutex(&name_mutex);
    sead::OffsetList<StreamName>& list = names[hash & 0xffu];
    const bool isPooled = pooled_names <= text && text < pooled_names_end;
    for (StreamName* name : list) {
        if (name->hash != hash) continue;
        if (name->text != text && (isPooled || std::strcmp(name->text, text) != 0)) continue;
        name->uses--;
        if (name->uses == 0) {
            list.erase(name);
            name->next_free = free_names;
            free_names = name;
        }
        break;
    }
    nn::os::UnlockMutex(&name_mutex);
}

void StreamManager::ReleaseNames(const StreamJobInfo& info) {
    ReleaseName(info.name, info.name_hash);
    if (info.file != nullptr) ReleaseName(info.file, nn::util::CalculateCrc32(info.file));
}

// ---- The jobs ----

void StreamManager::MakeInfo(StreamJobInfo* out, const StreamRequest& request) {
    out->flags &= static_cast<u16>(~StreamJobInfo::Flag_Drop);
    out->owner_type = request.owner_type;
    out->name_hash = nn::util::CalculateCrc32(request.name);
    out->name = AcquireName(request.name, out->name_hash);
    out->file = request.file != nullptr ? AcquireName(request.file, nn::util::CalculateCrc32(request.file)) : nullptr;
    out->priority = request.priority;
    out->cpu_size = request.cpu_size;
    out->gpu_size = request.gpu_size;
    out->file_request[0] = request.file_request[0];
    out->file_request[1] = request.file_request[1];
    out->key = request.key;
    out->unk_20 = 0;
    out->unk_24 = static_cast<u16>(request.unk_30);
    out->data_size = static_cast<u16>(request.unk_38);
    u16 flags = out->flags & static_cast<u16>(~StreamJobInfo::kMadeFlagsClear);
    flags |= StreamJobInfo::Flag_Waiting;
    if ((request.unk_18 & 1) != 0) flags |= StreamJobInfo::Flag_ReplaceSame;
    if ((request.unk_19 & 1) != 0) flags |= StreamJobInfo::Flag_ReplaceOther;
    if ((request.unk_1a & 1) != 0) flags |= StreamJobInfo::Flag_Unk3;
    if (request.no_variant != 0) flags |= StreamJobInfo::Flag_NoVariant;
    out->flags = flags;
    out->now = &job_clock;
    out->texture = nullptr;
    out->time = job_clock;
    out->other_time = job_clock;
    for (u32 i = 0; i < 6; i++) out->listeners[i] = request.listeners[i];
}

void StreamManager::MakeInfo(StreamJobInfo* out, const StreamDrop& drop) {
    out->owner_type = drop.owner_type;
    out->name_hash = nn::util::CalculateCrc32(drop.name);
    out->name = AcquireName(drop.name, out->name_hash);
    out->file = nullptr;
    out->priority = 0xffffffff;
    out->key = drop.key;
    out->unk_20 = 0;
    out->unk_24 = 0;
    out->data_size = 0;
    u16 flags = out->flags & static_cast<u16>(~StreamJobInfo::kMadeFlagsClear);
    flags |= StreamJobInfo::Flag_Drop | StreamJobInfo::Flag_Waiting | StreamJobInfo::Flag_NoVariant;
    if ((drop.unk_0c & 1) != 0) flags |= StreamJobInfo::Flag_ReplaceSame;
    if ((drop.unk_0d & 1) != 0) flags |= StreamJobInfo::Flag_ReplaceOther;
    out->flags = flags;
    out->now = &job_clock;
    out->texture = nullptr;
    out->time = job_clock;
    out->other_time = job_clock;
    for (StreamListener*& listener : out->listeners) listener = nullptr;
    out->listeners[2] = drop.listener;
}

StreamJob* StreamManager::AllocJob() {
    nn::os::LockMutex(&mutex);
    StreamJob* job = free_jobs;
    if (job != nullptr) {
        free_jobs = job->next_free;
        std::memset(static_cast<void*>(job), 0, sizeof(*job));
        job->info = StreamJobInfo{};
    }
    nn::os::UnlockMutex(&mutex);
    return job;
}

void StreamManager::FreeJob(StreamJob* job) {
    nn::os::LockMutex(&mutex);
    ReleaseNames(job->info);
    job->next_free = free_jobs;
    free_jobs = job;
    nn::os::UnlockMutex(&mutex);
}

StreamJob* StreamManager::FindJob(const StreamJobInfo& info) {
    sead::OffsetList<StreamJob>& list = jobs_by_name[info.name_hash & 0xffu];
    for (sead::ListNode* node = list.head.prev; node != &list.head; node = node->prev) {
        StreamJob* job = list.itemOf(node);
        if (job->info.IsSameTexture(info)) return job;
    }
    return nullptr;
}

StreamResult StreamManager::QueueJob(StreamJob* job) {
    StreamJobInfo& info = job->info;
    if (StreamJob* waiting = FindJob(info)) {
        const u16 waitingFlags = waiting->info.flags;
        const bool isOther = ((waitingFlags ^ info.flags) & StreamJobInfo::Flag_Drop) != 0;
        const bool isRunning = (waitingFlags & StreamJobInfo::Flag_Running) != 0;
        const StreamResult otherResult = isRunning ? StreamResult::Present : StreamResult::Unchanged3;
        const StreamResult sameResult = isRunning ? StreamResult::Unchanged2 : StreamResult::Queued;
        if (waiting->info.priority < info.priority) info.priority = waiting->info.priority;
        const u16 replaceFlag = isOther ? StreamJobInfo::Flag_ReplaceOther : StreamJobInfo::Flag_ReplaceSame;
        if ((info.flags & replaceFlag) != 0 && (waitingFlags & StreamJobInfo::Flag_Waiting) != 0) {
            RemoveJob(waiting);
            if (isOther) return otherResult;
        } else if (!isOther) {
            return sameResult;
        }
    }

    jobs_by_name[info.name_hash & 0xffu].pushBack(job);
    if ((info.flags & StreamJobInfo::Flag_Drop) == 0) {
        loads.pushBack(job);
    } else {
        loads.pushFront(job);
    }
    queue.Push(job);

    const u32 count = job_signal != nullptr ? loads.count : 0;
    const u32 before = std::exchange(signaled_jobs, count);
    if (before == 0 && signaled_jobs != 0) job_signal->Signal(1, 1);
    return StreamResult::Busy;
}

void StreamManager::RemoveJob(StreamJob* job) {
    if (current_job == job) current_job = nullptr;
    if (StreamJob** at = queue.Find(*job)) {
        queue.Erase(at);
    } else {
        RebuildQueue();
    }
    loads.erase(job);
    jobs_by_name[job->info.name_hash & 0xffu].erase(job);
    FreeJob(job);
}

void StreamManager::RebuildQueue() {
    nn::os::LockMutex(&mutex);
    if (queue.items != nullptr) queue.count = 0;
    for (StreamJob* job : loads) queue.Push(job);
    nn::os::UnlockMutex(&mutex);
}

void StreamManager::TakeWaitingJob(StreamJobInfo* info, bool anyKind) {
    StreamJob* waiting = FindJob(*info);
    if (waiting == nullptr) return;
    const u16 flags = waiting->info.flags;
    if (waiting->info.priority < info->priority) info->priority = waiting->info.priority;
    if (!anyKind && ((flags ^ info->flags) & StreamJobInfo::Flag_Drop) != 0) return;
    if ((waiting->info.flags & StreamJobInfo::Flag_Waiting) != 0) RemoveJob(waiting);
}

}  // namespace tera
