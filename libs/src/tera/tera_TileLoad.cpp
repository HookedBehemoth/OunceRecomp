#include <algorithm>
#include <bit>
#include <cstring>

#include "nn/util/util_Memory.h"
#include "tera/tera_System.h"

namespace tera {
namespace {

constexpr u8 kFirstAstcFormat = 0x30;   // (formats 0x30 to 0x59)
constexpr u32 kAstcFormatCount = 0x2a;
constexpr u16 kFlagCpuTexels = 1u << 15;      // Descriptor::flags
constexpr u16 kLoadFlagGpuTexels = 1u << 0;   // Descriptor::load_flags
constexpr u16 kLoadFlagCpuTexels = 1u << 7;
constexpr u64 kPointerMask = 7;

u32 AlignUp(u32 size, u32 align) {
    align = std::max(align, 1u);
    u32 count = size / align;
    if (size == count * align) return size;
    count++;
    if ((static_cast<u64>(count) * align >> 32) != 0) count = 0xffffffffu / align;
    return count * align;
}

bool Decode(u8* out, const u8* file, u32 fileSize, const Descriptor& desc) {
    if (desc.resource_type != nullptr) return desc.resource_type->DecodeTexels(out, file, fileSize, fileSize, &desc);
    return DecodeTexels(out, file, fileSize, fileSize, desc);
}

/// A descriptor of its own, with a resource type of its own
struct DescriptorCopy : Descriptor {
    DescriptorCopy() : Descriptor{} {
        name.Init();
        type_name.Init();
        short_name.Init();
        path.Init();
    }
    ~DescriptorCopy() {
        if (resource_type != nullptr) resource_type->Destroy();
    }
};

/// The scene, node and descriptor of a key are still the ones it was made for.
bool IsCurrent(const StreamManager& manager, const TerrainTextureKey& key) {
    if (key.manager_serial != manager.serial) return false;
    Scene* scene = manager.scenes[key.scene_id & 0xf];
    if (key.scene_again != scene || key.scene_id != scene->id) return false;
    const u32 index = key.node_id < static_cast<u32>(scene->node_table.size()) ? key.node_id : 0u;
    if (scene->node_table.data()[index] == key.node) return true;
    return scene->FindNodeBySerial(key.serial) == key.node;
}

}  // namespace

const TileContent* StreamManager::Unpack(const TileFile& file) {
    const u8* content = reinterpret_cast<const u8*>(&file) + file.content_offset;
    const u64 offset = unpack_block->pool != nullptr ? unpack_address - unpack_block->pool->address : 0;
    u8* out = unpack_block->cpu_address + offset;
    if ((reinterpret_cast<u64>(unpack_workspace) & kPointerMask) == 0) {
        DecompressFrames(unpack_workspace, out, unpack_size, content, file.packed_size);
    }
    return reinterpret_cast<const TileContent*>(out);
}

bool StreamManager::LoadTile(TileLoad& load, const u8* fileData) {
    const TerrainTextureKey& key = *load.key;
    DescriptorCopy desc;
    nn::os::LockMutex(&mutex);
    const bool isCurrent = IsCurrent(*this, key);
    if (isCurrent) {
        desc.CopyFrom(*key.desc);
        desc.slot = key.desc->slot;
    }
    const u32 sceneIndex = isCurrent ? key.scene->id & 0xfu : 0u;
    nn::os::UnlockMutex(&mutex);
    if (!isCurrent) {
        return false;
    }

    if (load.size == 0 && load.gpu_request[1] == 0) {
        load.gpu_request[0] = desc.file_request[0];
        load.gpu_request[1] = desc.file_request[1];
        load.align = std::max(desc.cpu_size, desc.gpu_align);
        load.size = AlignUp(desc.gpu_size, desc.gpu_align) + desc.extra_size;
        return true;
    }

    const auto& file = *reinterpret_cast<const TileFile*>(fileData);
    ResourceData& data = *load.data;
    if (std::memcmp(file.magic, "TARB", sizeof(file.magic)) != 0) {
        data.load_flags |= ResourceData::LoadFlag_BadFile;
        load.failed = 1;
        return false;
    }

    nn::os::MutexType* unpackLock = nullptr;
    const auto* content = reinterpret_cast<const TileContent*>(fileData + file.content_offset);
    if (file.packed_size != 0) {
        unpackLock = &unpack_mutex;
        nn::os::LockMutex(unpackLock);
        content = Unpack(file);
    }

    const bool isPolishing = (System::s_pInstance->flags & System::Flag_Polishing) != 0;
    const bool isEncoded = (content->flags & TileContent::Flag_Encoded) != 0;
    const u32 alignMask = desc.gpu_align != 0 ? desc.gpu_align - 1 : 0;
    u8* cpuTexels = load.cpu_memory;
    u8* extra = std::bit_cast<u8*>((std::bit_cast<u64>(cpuTexels) + desc.gpu_size + alignMask) & ~static_cast<u64>(alignMask));
    const u8* texels = content->texels.Get();
    bool needsUpload = (desc.load_flags & (kLoadFlagGpuTexels | kLoadFlagCpuTexels)) != 0;
    bool hasExtra = false;

    if (isPolishing) {
        if (isEncoded && Decode(cpuTexels, texels, desc.gpu_size, desc)) {
            texels = cpuTexels;
        } else {
            std::memcpy(cpuTexels, texels, std::min(content->texels.size, desc.gpu_size));
        }
    } else {
        const u32 size = content->texels.size;
        if (size != 0 && ((desc.flags & kFlagCpuTexels) != 0 || (desc.load_flags & kLoadFlagCpuTexels) != 0)) {
            if (isEncoded && Decode(cpuTexels, texels, size, desc)) {
                texels = cpuTexels;
            } else {
                std::memcpy(cpuTexels, texels, size);
            }
        }
        const bool isEditedAstc = (desc.load_flags & Descriptor::Flag_Edited) != 0 &&
                                  static_cast<u32>(desc.format - kFirstAstcFormat) < kAstcFormatCount;
        if (content->gpu_texels.size != 0 && (desc.load_flags & kLoadFlagGpuTexels) != 0 && !isEditedAstc) {
            if (content->layout_version[0] == layout_version[0] && content->layout_version[1] == layout_version[1]) {
                std::memcpy(load.gpu_memory->GetCpuAddress(), content->gpu_texels.Get(), content->gpu_texels.size);
                data.load_flags |= ResourceData::LoadFlag_GpuTexels;
                needsUpload = false;
            } else {
                layout_misses[sceneIndex].slots |= 1u << (desc.slot & 0x1f);
            }
        }
        if (content->extra.size != 0) {
            const u8 version = desc.resource_type != nullptr ? desc.resource_type->GetExtraVersion() : 0;
            if (content->extra_version == version) {
                std::memcpy(extra, content->extra.Get(), content->extra.size);
                data.load_flags |= ResourceData::LoadFlag_Extra;
                hasExtra = true;
            }
        }
    }
    if (!hasExtra && desc.extra_size != 0) {
        if (desc.resource_type != nullptr) {
            desc.resource_type->MakeExtra(extra, desc.extra_size, texels, desc.gpu_size, &desc);
        }
        data.load_flags |= ResourceData::LoadFlag_Extra | ResourceData::LoadFlag_ExtraMade;
    }
    if (needsUpload) UploadTexels(load, desc, texels);
    if (unpackLock != nullptr) nn::os::UnlockMutex(unpackLock);
    return true;
}

}  // namespace tera
