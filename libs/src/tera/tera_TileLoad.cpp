#include <bit>
#include <cstring>

#include "agl/agl_TextureFormat.h"
#include "nn/util/util_Memory.h"
#include "nn/util/util_MinMax.h"
#include "ounce/ounce_Texels.h"
#include "sead/sead_Decompressor.h"
#include "tera/tera_System.h"
#include "nn/util/util_BitUtil.h"

namespace tera {
namespace {

constexpr u8 kFirstAstcFormat = static_cast<u8>(agl::TextureFormat::FirstCompressed);
constexpr u32 kAstcFormatCount = static_cast<u8>(agl::TextureFormat::EndCompressed) - kFirstAstcFormat;
constexpr u64 kPointerMask = 7;

bool Decode(u8* out, const u8* file, u32 fileSize, const Descriptor& desc) {
    if (desc.resource_type != nullptr) return desc.resource_type->DecodeTexels(out, file, fileSize, fileSize, &desc);
    return DecodeTexels(out, file, desc);
}

u8* GetCpuAddress(const agl::GPUMemAddress& memory) {
    const agl::detail::MemoryPool* pPool = memory.pBlock != nullptr ? memory.pBlock->GetMemoryPool() : nullptr;
    if (pPool == nullptr || pPool->GetCpuAddress() == nullptr) return nullptr;
    return static_cast<u8*>(pPool->GetCpuAddress()) + memory.offset;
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
    u8* out = static_cast<u8*>(unpack_memory.GetMemoryPool()->GetCpuAddress()) + unpack_memory.GetMemoryPoolOffset();
    if ((reinterpret_cast<u64>(unpack_workspace) & kPointerMask) == 0) {
        sead::InitZstdDCtx(unpack_workspace);
        sead::DecompressZstdFrames(unpack_workspace, out, unpack_size, content, file.packed_size, nullptr, 0, nullptr);
    }
    return reinterpret_cast<const TileContent*>(out);
}

bool StreamManager::LoadTile(StreamLoad& load, const char* const& /*path*/, const u8* fileData) {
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

    if (load.cpu_size == 0 && load.gpu_size == 0) {
        load.gpu_align = desc.gpu_align;
        load.gpu_size = desc.gpu_size;
        load.cpu_align = nn::util::Max(desc.cpu_align, desc.extra_align);
        load.cpu_size = nn::util::AlignUpToMultipleSaturated<u32>(desc.cpu_size, nn::util::Max<u32>(desc.extra_align, 1u)) + desc.extra_size;
        return true;
    }

    const auto& file = *reinterpret_cast<const TileFile*>(fileData);
    ResourceData& data = *load.data;
    if (std::memcmp(file.magic, "TARB", sizeof(file.magic)) != 0) {
        data.load_flags = data.load_flags | ResourceLoadFlag::BadFile;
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

    const bool isPolishing = NN_UTIL_HAS_ANY(System::GetInstance().flags, SystemFlag::Polishing);
    const bool isEncoded = NN_UTIL_HAS_ANY(content->flags, TileContentFlag::Encoded);
    const u32 alignMask = desc.extra_align != 0 ? desc.extra_align - 1 : 0;
    u8* cpuTexels = load.cpu_memory;
    u8* extra = std::bit_cast<u8*>((std::bit_cast<u64>(cpuTexels) + desc.cpu_size + alignMask) & ~static_cast<u64>(alignMask));
    const u8* texels = content->texels.Get();
    bool needsUpload = (desc.load_flags & (Descriptor::Flag_GpuTexels | Descriptor::Flag_CpuCopy)) != 0;
    bool hasExtra = false;

    if (isPolishing) {
        if (isEncoded && Decode(cpuTexels, texels, desc.cpu_size, desc)) {
            texels = cpuTexels;
        } else {
            std::memcpy(cpuTexels, texels, nn::util::Min(content->texels.size, desc.cpu_size));
        }
    } else {
        const u32 size = content->texels.size;
        if (size != 0 && ((desc.flags & Descriptor::Flag_CpuTexels) != 0 || (desc.load_flags & Descriptor::Flag_CpuCopy) != 0)) {
            if (isEncoded && Decode(cpuTexels, texels, size, desc)) {
                texels = cpuTexels;
            } else {
                std::memcpy(cpuTexels, texels, size);
            }
        }
        const bool isEditedAstc = (desc.load_flags & Descriptor::Flag_Edited) != 0 &&
                                  static_cast<u32>(desc.format - kFirstAstcFormat) < kAstcFormatCount;
        if (content->gpu_texels.size != 0 && (desc.load_flags & Descriptor::Flag_GpuTexels) != 0 && !isEditedAstc) {
            if (content->layout_version[0] == layout_version[0] && content->layout_version[1] == layout_version[1]) {
                // (the tile's own memory keeps them: each texture made over it takes them from there, ResourceData)
                std::memcpy(GetCpuAddress(*load.gpu_memory), content->gpu_texels.Get(), content->gpu_texels.size);
                ounce::MarkTileWritten(&data);
                data.load_flags = data.load_flags | ResourceLoadFlag::GpuTexels;
                needsUpload = false;
            } else {
                layout_misses[sceneIndex].slots |= 1u << (desc.slot & 0x1f);
            }
        }
        if (content->extra.size != 0) {
            const u8 version = desc.resource_type != nullptr ? desc.resource_type->GetExtraVersion() : 0;
            if (content->extra_version == version) {
                std::memcpy(extra, content->extra.Get(), content->extra.size);
                data.load_flags = data.load_flags | ResourceLoadFlag::Extra;
                hasExtra = true;
            }
        }
    }
    if (!hasExtra && desc.extra_size != 0) {
        if (desc.resource_type != nullptr) {
            desc.resource_type->MakeExtra(extra, desc.extra_size, texels, desc.cpu_size, &desc);
        }
        data.load_flags = data.load_flags | ResourceLoadFlag::Extra | ResourceLoadFlag::ExtraMade;
    }
    if (needsUpload) UploadTexels(load, desc, texels);
    if (unpackLock != nullptr) nn::os::UnlockMutex(unpackLock);
    return true;
}

}  // namespace tera
