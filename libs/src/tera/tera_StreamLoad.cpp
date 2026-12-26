#include <cstring>

#include "nn/util/util_Hash.h"
#include "tera/tera_System.h"
#include "vk/vk_address_map.h"
#include "vk/vk_Storage.h"

namespace tera {
namespace {

constexpr u32 ToStatus(StreamLoadResult result) { return static_cast<u32>(result); }

// (1 and 3)
bool IsGood(u32 status) { return (status & 0xfdu) == 1; }

/// Where the texture's GPU memory is
agl::GPUMemAddress GetGpuPlace(const StreamTexture& texture) {
    if (texture.gpu.pAddress == nullptr) return {};
    const agl::ResourceHeapMemory& memory = texture.gpu_heaps->memory;
    // (the difference's low 32 bits)
    const s64 offset = static_cast<s32>(texture.gpu.GetAddress() - memory.start);
    return agl::GetGPUMemAddress(memory.block, static_cast<u64>(offset));
}

bool ReadFile(StreamManager& streams, StreamFile* out, const StreamJobInfo& info, const char* path, u32* status) {
    const System& system = System::GetInstance();
    StreamFileDevice* device = &s_DefaultFileDevice;
    StreamFileRequest request{};
    // (a path with a ':' names its device itself)
    if (NN_UTIL_HAS_ANY(system.flags, SystemFlag::Polishing) || std::strchr(path, ':') != nullptr) {
        request.editor = system.editor;
    } else if (streams.file_device != nullptr) {
        device = streams.file_device;
    }
    request.path = path;
    request.name_hash = info.name_hash;
    request.no_variant = NN_UTIL_HAS_ANY(info.flags, StreamJobFlag::NoVariant);
    *status = device->Read(out, request);
    return IsGood(*status);
}

}  // namespace

// ---- A texture ----

void StreamMemory::LockIfUnlocked() {
    if (pAddress == nullptr) return;
    if (GetHeap() != nullptr) {
        if (GetHeap()->IsLocked(GetAddress())) return;
        GetHeap()->SetLocked(GetAddress(), true);
    }
    Set(Flag::Locked);
}

void StreamTexture::ClearMemory() {
    if (cpu.pAddress != nullptr) std::memset(cpu.pAddress, 0, static_cast<usize>(cpu.size));
    if (gpu.pAddress != nullptr && !NN_UTIL_HAS_ANY(gpu_heaps->memory.flags, agl::ResourceHeapMemoryFlag::NoPool)) {   // (no pool: the CPU cannot write the GPU memory)
        std::memset(gpu.pAddress, 0, static_cast<usize>(gpu.size));
    }
}

StreamTexture* StreamManager::MakeTexture(const StreamAllocation& allocation, const StreamJobInfo& info) {
    StreamTexture* texture = allocation.texture;
    std::memset(static_cast<void*>(texture), 0, sizeof(StreamTexture) + info.data_size + info.data_align);

    nn::os::LockMutex(&heap_mutex);
    texture->owner_type = info.owner_type;
    texture->heaps = allocation.heaps;
    if (allocation.cpu_memory != nullptr) {
        texture->cpu_heaps = allocation.cpu_heaps;
        allocation.cpu_heaps->cpu->Describe(texture->cpu, reinterpret_cast<u64>(allocation.cpu_memory));
    }
    if (allocation.gpu_memory != nullptr) {
        texture->gpu_heaps = allocation.gpu_heaps;
        allocation.gpu_heaps->gpu->Describe(texture->gpu, reinterpret_cast<u64>(allocation.gpu_memory));
        vk::HoldTile(vk::GetGpuAddress(texture->gpu.GetAddress()), static_cast<u64>(texture->gpu.size));
    }
    texture->cpu_align = static_cast<u16>(info.cpu_align);
    texture->gpu_align = static_cast<u16>(info.gpu_align);
    const auto offsetFrom = [texture](const StreamHeaps* heaps) {
        return static_cast<u32>((reinterpret_cast<u64>(texture) - reinterpret_cast<u64>(heaps)) >> 3);
    };
    if (allocation.cpu_heaps != nullptr) texture->cpu.SetOwner(offsetFrom(allocation.cpu_heaps));
    if (allocation.gpu_heaps != nullptr) texture->gpu.SetOwner(offsetFrom(allocation.gpu_heaps));
    texture->name = AcquireName(info.name, info.name_hash);
    texture->name_hash = info.name_hash;
    texture->file = info.file != nullptr ? AcquireName(info.file, nn::util::CalculateCrc32(info.file)) : nullptr;
    nn::os::UnlockMutex(&heap_mutex);

    texture->data_size = info.data_size;
    texture->data_align = info.data_align;
    if (info.listeners[4] == nullptr) {
        SetBits(texture->state, StreamTextureState::Movable);
    } else {
        ClearBits(texture->state, StreamTextureState::Movable);
    }
    ClearBits(texture->state, StreamTextureState::Moving);
    texture->unk_017 = 0;
    ClearBits(texture->state, StreamTextureState::Present);
    ClearBits(texture->state, StreamTextureState::Released);
    if (texture->data_size != 0) std::memset(texture->GetData(), 0, texture->data_size);
    return texture;
}

StreamTexture* StreamManager::ReuseTexture(const StreamJobInfo& info) {
    StreamTexture* texture = FindTexture(textures, info.name, info.name_hash);
    if (texture == nullptr) return nullptr;
    all_textures.erase(texture);
    textures[texture->name_hash & 0xffu].erase(texture);
    ClearBits(texture->state, StreamTextureState::Released);
    return texture;
}

// ---- The load ----

StreamAllocation StreamManager::AllocateFor(const StreamJobInfo& info) {
    return Allocate(sizeof(StreamTexture) + info.data_size + info.data_align, info.cpu_size,
                    static_cast<s32>(info.cpu_align), info.gpu_size, static_cast<s32>(info.gpu_align));
}

// The texture of a file that was read (or of none); out is null when none was made.
u32 StreamManager::FillTexture(StreamJobInfo& info, StreamAllocation* allocation, const StreamFile& file, u32 status,
                               StreamTexture** out) {
    const char* path = info.file != nullptr ? info.file : info.name;
    StreamLoad load{};
    load.name = info.name;
    load.key = &info.key;
    if (info.cpu_size == 0 && info.gpu_size == 0) {
        // The loader tells from the file how much memory it needs
        if (file.data == nullptr) return ToStatus(StreamLoadResult::Blank);
        if (!info.GetLoader()->Load(load, path, file.data, file.size)) return ToStatus(StreamLoadResult::Refused);
        info.cpu_align = load.cpu_align;
        info.cpu_size = load.cpu_size;
        info.gpu_align = load.gpu_align;
        info.gpu_size = load.gpu_size;
    } else {
        load.cpu_align = info.cpu_align;
        load.cpu_size = info.cpu_size;
        load.gpu_align = info.gpu_align;
        load.gpu_size = info.gpu_size;
    }
    if (allocation->heaps == nullptr) {
        *allocation = AllocateFor(info);
        if (allocation->heaps == nullptr) return ToStatus(StreamLoadResult::NoMemory);
    }

    StreamTexture* texture = MakeTexture(*allocation, info);
    *out = texture;
    if (file.data == nullptr) {
        texture->ClearMemory();
        return ToStatus(*path != '\0' ? StreamLoadResult::Blank : StreamLoadResult::Loaded);
    }

    const agl::GPUMemAddress place = GetGpuPlace(*texture);
    load.cpu_memory = static_cast<u8*>(texture->cpu.pAddress);
    load.cpu_memory_size = texture->cpu.size;
    load.gpu_memory = &place;
    load.gpu_memory_size = texture->gpu.size;
    load.data_size = texture->data_size;
    load.data = texture->data_size != 0 ? reinterpret_cast<ResourceData*>(texture->GetData()) : nullptr;
    if (info.GetLoader()->Load(load, path, file.data, file.size)) {
        status = ToStatus(StreamLoadResult::Loaded);
    } else if (load.failed == 1 && NN_UTIL_HAS_ANY(System::GetInstance().flags, SystemFlag::KeepBlank)) {
        texture->ClearMemory();
        SetBits(texture->flags, StreamTextureFlag::Blank);
    } else {
        return ToStatus(StreamLoadResult::Refused);
    }
    SetBits(texture->told, StreamTextureTold::Unk0);
    return status;
}

// Makes a texture one of the present ones
void StreamManager::AddPresent(StreamJobInfo& info, StreamTexture* texture, bool isNew) {
    const auto setFlag = [texture](StreamTextureFlag flag, bool isSet) {
        texture->flags = isSet ? texture->flags | flag : texture->flags & ~flag;
    };
    texture->key = info.key;
    texture->retire_order = info.priority;
    for (u32 i = 0; i < 5; i++) texture->listeners[i] = info.listeners[i];
    texture->owner = reinterpret_cast<StreamOwner*>(info.listeners[5]);
    setFlag(StreamTextureFlag::ReplaceSame, NN_UTIL_HAS_ANY(info.flags, StreamJobFlag::ReplaceSame));
    setFlag(StreamTextureFlag::ReplaceOther, NN_UTIL_HAS_ANY(info.flags, StreamJobFlag::ReplaceOther));
    setFlag(StreamTextureFlag::NoVariant, NN_UTIL_HAS_ANY(info.flags, StreamJobFlag::NoVariant));
    setFlag(StreamTextureFlag::Unk4, NN_UTIL_HAS_ANY(info.flags, StreamJobFlag::Unk3));
    ClearBits(texture->state, StreamTextureState::Kept);
    info.texture = texture;
    info.flags = info.flags & ~StreamJobFlag::LoadedNow;
    if (!isNew) info.flags = info.flags | StreamJobFlag::LoadedNow;
    ClearBits(texture->told, StreamTextureTold::Loaded);
    ClearBits(texture->told, StreamTextureTold::Dropped);
    ClearBits(texture->told, StreamTextureTold::Retired);

    nn::os::LockMutex(&mutex);
    if (isNew) {
        texture->gpu_place = GetGpuPlace(*texture);
        texture->gpu_memory = &texture->gpu_place;
    }
    present_textures[texture->name_hash & 0xffu].pushBack(texture);
    SetBits(texture->state, StreamTextureState::Present);
    present_queue.Push(texture);
    nn::os::UnlockMutex(&mutex);
}

u32 StreamManager::LoadTexture(StreamJobInfo& info) {
    nn::os::LockMutex(&mutex);
    if (FindTexture(present_textures, info.name, info.name_hash) != nullptr) {
        nn::os::UnlockMutex(&mutex);
        return ToStatus(StreamLoadResult::Present);
    }
    StreamTexture* texture = ReuseTexture(info);
    nn::os::UnlockMutex(&mutex);
    if (texture != nullptr) {
        if (!NN_UTIL_HAS_ANY(texture->state, StreamTextureState::Movable)) {
            texture->cpu.LockIfUnlocked();
            texture->gpu.LockIfUnlocked();
        }
        AddPresent(info, texture, false);
        return ToStatus(StreamLoadResult::Loaded);
    }

    // When memory is short it is taken before the file is read
    StreamAllocation allocation{};
    if (info.cpu_size != 0 && info.gpu_size != 0) {
        u64 cpuFree, gpuFree;
        GetLargestFree(&cpuFree, &gpuFree);
        if (cpuFree < info.cpu_size || gpuFree < info.gpu_size) {
            allocation = AllocateFor(info);
            if (allocation.heaps == nullptr) return ToStatus(StreamLoadResult::NoMemory);
        }
    }

    StreamFile file{};
    u32 status = 0;
    const char* path = info.file != nullptr ? info.file : info.name;
    if (*path == '\0' || ReadFile(*this, &file, info, path, &status)) {
        status = FillTexture(info, &allocation, file, status, &texture);
        if (file.owner != nullptr) file.owner->Release(&file);
    }
    if (texture == nullptr || status == ToStatus(StreamLoadResult::Refused)) {
        if (allocation.heaps != nullptr) {
            nn::os::LockMutex(&heap_mutex);
            if (texture != nullptr) {
                if (texture->gpu.pAddress != nullptr) vk::ReleaseTile(vk::GetGpuAddress(texture->gpu.GetAddress()));
                ReleaseName(texture->name, texture->name_hash);
                if (texture->file != nullptr) ReleaseName(texture->file, nn::util::CalculateCrc32(texture->file));
            }
            FreeAllocation(&allocation);
            nn::os::UnlockMutex(&heap_mutex);
        }
        return status;
    }
    AddPresent(info, texture, true);
    return status;
}

}  // namespace tera
