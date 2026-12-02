#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>

#include "nn/util/util_Hash.h"
#include "nn/util/util_Memory.h"
#include "tera/tera_System.h"

namespace tera {
namespace {

constexpr u32 kStateWaiting = 3u << 30;      // the two top bits of a resource's state
constexpr u32 kStateWaitingOne = 1u << 30;
constexpr u32 kResourceDataSize = 0x6c0;

void SetFlag(Resource& resource, ResourceFlag flag) {
    std::atomic_ref<u32>(resource.flags).fetch_or(static_cast<u32>(flag));
}

void ClearFlag(Resource& resource, ResourceFlag flag) {
    std::atomic_ref<u32>(resource.flags).fetch_and(~static_cast<u32>(flag));
}

// ---- Paths ----

class PathWriter {
public:
    PathWriter(char* top, s32 size) : m_pTop(top), m_Size(size) {}

    void Append(const char* text, s32 length) {
        length = std::min(length, m_Size - 1 - m_Length);
        std::memcpy(m_pTop + m_Length, text, static_cast<usize>(length));
        m_Length += length;
        m_pTop[m_Length] = 0;
    }
    void Append(const char* text) { Append(text, static_cast<s32>(std::strlen(text))); }

private:
    char* m_pTop;
    s32 m_Size;
    s32 m_Length = 0;
};

/// "<node>[.<variant>].<type>"
void AppendFileName(PathWriter& path, const Node& node, const Descriptor& desc) {
    path.Append(node.name, node.name_length);
    if (desc.short_name_length != 0) {
        path.Append(".");
        path.Append(desc.short_name.top, desc.short_name_length);
    }
    path.Append(".");
    path.Append(desc.type_name.top, desc.type_name_length);
}

/// The name of a texture: "[<scene's index>]<folder>/<file name>"
void MakeTextureName(char* top, s32 size, const Scene& scene, const Node& node, const Descriptor& desc) {
    char index[8];
    std::snprintf(index, sizeof(index), "[%X]", scene.id >> 8);
    PathWriter path(top, size);
    path.Append(index);
    path.Append(scene.folders[0].top);
    path.Append("/");
    AppendFileName(path, node, desc);
}

u32 GetFolder(u32 resourceFlags) {
    const auto has = [&](ResourceFlag flag) { return (resourceFlags & static_cast<u32>(flag)) != 0; };
    if (has(ResourceFlag::kSecondFolder)) return has(ResourceFlag::kFourthFolder) ? 3 : 1;
    return has(ResourceFlag::kThirdFolder) ? 2 : 0;
}

void MakeFileName(char* top, s32 size, const Scene& scene, const Node& node, const Descriptor& desc, u32 folder) {
    PathWriter path(top, size);
    path.Append(scene.folders[folder].top);
    path.Append("/");
    AppendFileName(path, node, desc);
}

// ---- Requests ----

u32 AlignUp(u32 size, u32 align) {
    align = std::max(align, 1u);
    u32 count = size / align;
    if (size == count * align) return size;
    count++;
    if ((static_cast<u64>(count) * align >> 32) != 0) count = 0xffffffffu / align;
    return count * align;
}

TerrainTextureKey MakeKey(const StreamManager& manager, Scene& scene, Node& node, const Descriptor& desc) {
    TerrainTextureKey key{};
    key.scene = &scene;
    key.node = &node;
    key.desc = &desc;
    key.scene_again = &scene;
    key.scene_id = scene.id;
    key.manager_serial = manager.serial;
    key.serial = node.serial & 0x3fffffffu;
    key.node_id = node.id;
    key.kind = desc.id;
    return key;
}

/// Lets a waiting resource be used: waits until it exists.
void SettleState(const Node& node, const Descriptor& desc) {
    for (;;) {
        Resource* resource = node.FindResource(desc.slot);
        if (resource == nullptr) continue;
        std::atomic_ref<u32> state(resource->state);
        u32 seen = state.load();
        if ((seen & kStateWaiting) == 0) return;
        if (state.compare_exchange_strong(seen, seen - kStateWaitingOne)) return;
    }
}

}  // namespace

StreamTexture* StreamManager::FindTexture(TextureLists& lists, const char* name, u32 hash) const {
    const bool isPooled = pooled_names <= name && name < pooled_names_end;
    for (StreamTexture* texture : lists[hash & 0xffu]) {
        if (texture->name_hash != hash) continue;
        if (texture->name == name) return texture;
        if (!isPooled && std::strcmp(texture->name, name) == 0) return texture;
    }
    return nullptr;
}

StreamNotice StreamTexture::MakeNotice(u32 noticeFlags) const {
    StreamNotice notice{};
    notice.name = name;
    notice.flags = noticeFlags | ((flags & Flag_Shared) != 0 ? StreamNotice::Flag_Shared : 0);
    notice.texture = texture;
    notice.data_size = data_size;
    if (data_size != 0) {
        const u64 start = reinterpret_cast<u64>(this + 1);
        const u64 align = data_align;
        const u64 aligned = align != 0 ? (start + align - 1) / align * align : 0;
        notice.data = reinterpret_cast<const void*>(aligned);
    }
    notice.cpu_memory = cpu.memory;
    notice.cpu_size = cpu.memory != nullptr ? cpu.size : 0;
    notice.gpu_size = gpu.memory != nullptr ? gpu.size : 0;
    notice.scene = scene;
    return notice;
}

void StreamTexture::NotifyRelease() {
    if (owner != nullptr) owner->Notify(MakeNotice(0), 1);
}

void StreamManager::MakeRequest(StreamRequest* out, PathBuffer& name, PathBuffer& file, Scene& scene, Node& node,
                                const Descriptor& desc, u32 priority) {
    MakeFileName(file.top, file.size, scene, node, desc, GetFolder(node.FindResource(desc.slot)->flags));
    MakeTextureName(name.top, name.size, scene, node, desc);
    out->name = name.top;
    out->owner_type = StreamJobInfo::kOwnerTera;
    out->file = "";
    if ((desc.load_flags & Descriptor::Flag_HasFile) != 0) {
        const Resource* resource = node.FindResource(desc.slot);
        if (resource == nullptr || (resource->flags & static_cast<u32>(ResourceFlag::kNoFile)) == 0) out->file = file.top;
    }
    out->priority = priority;
    out->unk_18 = 1;
    out->unk_19 = 1;
    out->unk_1a = 1;
    out->no_variant = (desc.load_flags & Descriptor::Flag_NoVariant) != 0;
    for (u32 i = 0; i < 6; i++) out->listeners[i] = GetRequestListener(i);
    out->file_request[0] = desc.file_request[0];
    out->file_request[1] = desc.file_request[1];
    out->cpu_size = std::max(desc.cpu_size, desc.gpu_align);
    out->gpu_size = AlignUp(desc.gpu_size, desc.gpu_align) + desc.extra_size;
    out->unk_30 = 8;
    out->unk_38 = kResourceDataSize;
    out->key = MakeKey(*this, scene, node, desc);
}

void StreamManager::MakeDrop(StreamDrop* out, const char* name, Scene& scene, Node& node, const Descriptor& desc) {
    out->name = name;
    out->owner_type = StreamJobInfo::kOwnerTera;
    out->unk_0c = 1;
    out->unk_0d = 1;
    out->key = MakeKey(*this, scene, node, desc);
    out->listener = GetRequestListener(2);
}

bool StreamManager::ReleaseTexture(Scene& scene, Node& node, const u8& descriptorId, bool notify) {
    nn::os::LockMutex(&drop_mutex);
    nn::os::LockMutex(&mutex);

    const Descriptor& desc = *scene.FindDescriptor(descriptorId);
    char name[0x100];
    MakeTextureName(name, sizeof(name), scene, node, desc);
    nn::os::LockMutex(&drop_mutex);
    nn::os::LockMutex(&mutex);
    StreamDrop drop{};
    MakeDrop(&drop, name, scene, node, desc);
    nn::os::LockMutex(&resource_mutex);
    if (Resource* resource = node.FindResource(desc.slot)) {
        ClearFlag(*resource, ResourceFlag::kReady);
        ClearFlag(*resource, ResourceFlag::kPosted);
        ClearFlag(*resource, ResourceFlag::kHeld);
    }
    nn::os::UnlockMutex(&resource_mutex);
    Drop(drop);
    nn::os::UnlockMutex(&mutex);
    nn::os::UnlockMutex(&drop_mutex);

    StreamTexture* texture = FindTexture(textures, name, nn::util::CalculateCrc32(name));
    if (texture != nullptr) {
        if (notify) texture->NotifyRelease();
        DestroyTexture(texture);
    }
    nn::os::UnlockMutex(&mutex);
    nn::os::UnlockMutex(&drop_mutex);
    return texture != nullptr;
}

StreamResult StreamManager::CancelLoad(Scene& scene, Node& node, const u8& descriptorId) {
    const Descriptor& desc = *scene.FindDescriptor(descriptorId);
    nn::os::LockMutex(&mutex);
    StreamResult result = StreamResult::NotNeeded;
    Resource* resource = node.FindResource(desc.slot);
    if (resource != nullptr && (resource->flags & static_cast<u32>(ResourceFlag::kPosted)) != 0) {
        std::atomic_ref<u32> state(resource->state);
        u32 seen = state.load();
        if ((seen & kStateWaiting) == 0) {
            // Not while someone uses it
            seen = 0;
            if (!state.compare_exchange_strong(seen, kStateWaitingOne)) {
                nn::os::UnlockMutex(&mutex);
                return StreamResult::Busy;
            }
        }
        char name[0x100];
        MakeTextureName(name, sizeof(name), scene, node, desc);
        StreamDrop drop{};
        MakeDrop(&drop, name, scene, node, desc);
        result = Cancel(drop).result;

        if (result == StreamResult::Busy) {
            seen = state.load();
            if ((seen & kStateWaiting) != 0) state.compare_exchange_strong(seen, seen - kStateWaitingOne);
        } else {
            ClearFlag(*resource, ResourceFlag::kPosted);
            if (result == StreamResult::Queued) ClearFlag(*resource, ResourceFlag::kReady);
        }
    }
    nn::os::UnlockMutex(&mutex);
    return result;
}

StreamResult StreamManager::PostLoad(Scene& scene, Node& node, const u8& descriptorId, u32 priority, bool notify) {
    const Descriptor& desc = *scene.FindDescriptor(descriptorId);
    nn::os::LockMutex(&mutex);
    StreamResult result = StreamResult::NotNeeded;
    Resource* resource = node.FindResource(desc.slot);
    if (resource == nullptr || (resource->flags & static_cast<u32>(ResourceFlag::kPosted)) == 0) {
        PathBuffer name;
        PathBuffer file;
        StreamRequest request{};
        MakeRequest(&request, name, file, scene, node, desc, priority);
        result = Post(request, notify).result;

        if (result == StreamResult::Present || result == StreamResult::PresentToo) {
            if (resource != nullptr) SetFlag(*resource, ResourceFlag::kPosted);
            nn::os::LockMutex(&resource_mutex);
            if (resource != nullptr) {
                if ((resource->flags & static_cast<u32>(ResourceFlag::kLoaded)) == 0) {
                    ClearFlag(*resource, ResourceFlag::kReady);
                } else {
                    SettleState(node, desc);
                    if ((resource->flags & static_cast<u32>(ResourceFlag::kHeld)) != 0) {
                        ClearFlag(*resource, ResourceFlag::kReady);
                    } else {
                        SetFlag(*resource, ResourceFlag::kReady);
                    }
                }
            }
            nn::os::UnlockMutex(&resource_mutex);
        } else if (result == StreamResult::Queued) {
            if (resource != nullptr) SetFlag(*resource, ResourceFlag::kPosted);
        }
    }
    nn::os::UnlockMutex(&mutex);
    return result;
}

u32 StreamManager::Load(Scene& scene, Node& node, const u8& descriptorId, u32 priority, bool notify) {
    const Descriptor& desc = *scene.FindDescriptor(descriptorId);
    nn::os::LockMutex(&drop_mutex);
    nn::os::LockMutex(&mutex);
    PathBuffer name;
    PathBuffer file;
    StreamRequest request{};
    MakeRequest(&request, name, file, scene, node, desc, priority);
    if (Resource* resource = node.FindResource(desc.slot)) SetFlag(*resource, ResourceFlag::kPosted);

    StreamJobInfo info{};
    nn::os::LockMutex(&drop_mutex);
    nn::os::LockMutex(&mutex);
    MakeInfo(&info, request);
    TakeWaitingJob(&info, (info.flags & StreamJobInfo::Flag_ReplaceOther) != 0);
    nn::os::UnlockMutex(&mutex);
    nn::os::UnlockMutex(&drop_mutex);

    const u32 result = LoadTexture(info);
    const u8 kind = static_cast<u8>(result);
    const bool isPolishing = (System::s_pInstance->flags & System::Flag_Polishing) != 0;
    if (kind == 1 || kind == 3 || (kind == 9 && isPolishing)) {
        TellLoaded(info, kind == 3);
        if (notify) {
            nn::os::LockMutex(&mutex);
            TellPosted(info);
            nn::os::UnlockMutex(&mutex);
        }
    }
    ReleaseNames(info);
    nn::os::UnlockMutex(&mutex);
    nn::os::UnlockMutex(&drop_mutex);
    return result;
}

}  // namespace tera
