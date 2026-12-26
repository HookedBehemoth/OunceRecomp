#include "nn/util/util_MinMax.h"
#include "tera/tera_SceneFile.h"

#include <bit>
#include <cstring>
#include <new>

#include "nn/os/os_ReaderWriterLock.h"
#include "nn/util/util_Hash.h"
#include "nn/util/util_Memory.h"
#include "sead/sead_Decompressor.h"
#include "sead/sead_Delegate1.h"
#include "sead/sead_Heap.h"
#include "tera/tera_System.h"

namespace tera {
namespace {

constexpr u8 kNoKind = 7;
constexpr u32 kResourceWaiting = 1u << 30;

template <typename CharT>
s32 GetLength(const CharT* text) {
    s32 length = 0;
    if (text != nullptr) {
        while (text[length] != 0) length++;
    }
    return length;
}

template <typename CharT, s32 N>
void SetString(InlineString<CharT, N>& string, const CharT* text) {
    if (string.top == text) return;
    const s32 length = nn::util::Min(GetLength(text), string.size - 1);
    nn::util::CopyMemory(string.top, text, static_cast<usize>(length) * sizeof(CharT));
    string.top[length] = 0;
}

void CloseString(InlineString<char, 0x10>& string, u8* length) {
    string.top[string.size - 1] = 0;
    *length = static_cast<u8>(GetLength(string.top));
}

s32 CeilLog2(u32 value) {
    return value > 1 ? static_cast<s32>(std::bit_width(value - 1)) : 0;
}

/// The bit of the descriptor's flag word a file flag sets
u32 MoveFlag(u32 fileFlags, u32 from, u32 to) {
    return (fileFlags & from) != 0 ? to : 0;
}

void ReadDescriptorFlags(Descriptor& desc, const SceneFileDescriptor& file) {
    const s32 allLevels = CeilLog2(desc.texels + desc.border * 2u);
    s32 levels = allLevels;
    if (file.levels == 1) {
        levels = 1;
    } else if (file.levels > 1) {
        levels = nn::util::Min(file.levels, allLevels);
    }

    u32 flags = desc.flags & 0x3fu;
    flags |= MoveFlag(file.flags, SceneFileDescriptor::Flag_Primary, Descriptor::Flag_LoadByPrimarySet);
    flags |= MoveFlag(file.flags, SceneFileDescriptor::Flag_Secondary, Descriptor::Flag_LoadBySecondarySet);
    flags |= (static_cast<u32>(levels) & 0xfu) << 8;
    flags |= (static_cast<u32>(file.layers - 1) & 7u) << 12;
    flags |= MoveFlag(file.flags, SceneFileDescriptor::Flag_Unk15, 1u << 15);
    desc.flags = static_cast<u16>(flags);

    u32 loadFlags = desc.load_flags & 0xcc00u;
    loadFlags |= MoveFlag(file.flags, SceneFileDescriptor::Flag_Load0, 1u << 0);
    loadFlags |= MoveFlag(file.flags, SceneFileDescriptor::Flag_Load1, 1u << 1);
    loadFlags |= MoveFlag(file.flags, SceneFileDescriptor::Flag_Load2, Descriptor::Flag_HasFile);
    loadFlags |= MoveFlag(file.flags, SceneFileDescriptor::Flag_Load3, 1u << 3);
    loadFlags |= MoveFlag(file.flags, SceneFileDescriptor::Flag_Load4, 1u << 4);
    loadFlags |= MoveFlag(file.flags, SceneFileDescriptor::Flag_Load5, 1u << 5);
    loadFlags |= MoveFlag(file.flags, SceneFileDescriptor::Flag_Load6, 1u << 6);
    loadFlags |= MoveFlag(file.flags, SceneFileDescriptor::Flag_Load7, 1u << 7);
    loadFlags |= MoveFlag(file.flags, SceneFileDescriptor::Flag_Load8, 1u << 8);
    loadFlags |= MoveFlag(file.flags, SceneFileDescriptor::Flag_Load9, 1u << 9);
    loadFlags |= (file.dependency_count & 3u) << Descriptor::kDependencyCountShift;
    desc.load_flags = static_cast<u16>(loadFlags);
}

void ReadDescriptor(Descriptor& desc, const SceneFileDescriptor& file) {
    desc.format = GetFileFormat(file.format);
    desc.texels = static_cast<u16>(file.texels);
    desc.border = static_cast<u8>(file.border);
    ReadDescriptorFlags(desc, file);

    for (u32 i = 0; i < 3; i++) {
        desc.dependency_kinds[i] = i < file.dependency_count ? FileTypeKind(file.dependencies[i]) : kNoKind;
    }
    desc.unk_28 = file.unk_40;
    desc.unk_30 = file.unk_48;
    desc.unk_34 = file.unk_4c;

    SetString(desc.name, file.name.Get());
    SetString(desc.type_name, file.type_name.Get());
    CloseString(desc.type_name, &desc.type_name_length);
    SetString(desc.path, file.path.Get());
    desc.short_name.top[0] = 0;
    desc.short_name.top[desc.short_name.size - 1] = 0;
    desc.short_name_length = 0;

    if (const char* type = file.resource_type.Get()) {
        if (desc.resource_type != nullptr) {
            desc.resource_type->Destroy();
            desc.resource_type = nullptr;
        }
        desc.resource_type = ResourceType::Create(desc.type_buffer, sizeof(desc.type_buffer), type);
    }
}

DescriptorList& GetDescriptorList(Scene& scene) {
    return *reinterpret_cast<DescriptorList*>(&scene.descriptors);
}

void FreeDescriptors(Scene& scene) {
    for (Descriptor* desc : scene.descriptors) {
        if (desc->resource_type != nullptr) {
            desc->resource_type->Destroy();
            desc->resource_type = nullptr;
        }
        nn::util::CopyMemory(desc, &scene.free_descriptors, sizeof(scene.free_descriptors));
        scene.free_descriptors = desc;
    }
    GetDescriptorList(scene).items.clear();
    scene.slots_changed = 1;
}

void ReadDescriptors(Scene& scene, const SceneFile& file) {
    FreeDescriptors(scene);
    const FilePtr<SceneFileDescriptor>* table = file.descriptors.Get();
    for (u32 i = 0; i < file.descriptor_count; i++) {
        const SceneFileDescriptor& record = *table[i];
        const u8 kind = FileTypeKind(record.type);
        if (kind == kNoKind) continue;
        ReadDescriptor(*DescriptorGetOrAdd(&GetDescriptorList(scene), kind), record);
    }
    scene.slots_changed = 0;
    scene.UpdateDescriptors();
    for (Descriptor* desc : scene.descriptors) {
        NormalMapType* type = desc->resource_type != nullptr ? NormalMapType::CastFrom(desc->resource_type) : nullptr;
        if (type != nullptr) type->scale = scene.normal_map_scale;
    }
}

void ReadMaterials(Scene& scene, const SceneFile& file) {
    const FilePtr<SceneFileMaterial>* table = file.materials.Get();
    for (u32 i = 0; i < file.material_count; i++) {
        const SceneFileMaterial& record = *table[i];
        MaterialParams& material = scene.materials[i];
        material.texture_layer = record.texture_layer;
        material.unk_04 = record.unk_10;
        material.unk_08 = record.unk_14;
        material.unk_0c = record.unk_20;
        material.unk_10 = record.unk_24;
        material.unk_18 = record.unk_2c;
    }
    if (scene.view_slots != nullptr) SetUpMaterialTextures(scene, file);
}

void SetNodeName(Node& node, const char* name) {
    node.name_end = 0;
    const s32 length = nn::util::Min(GetLength(name), static_cast<s32>(sizeof(node.name)));
    nn::util::CopyMemory(node.name, name, static_cast<usize>(length));
    if (length < static_cast<s32>(sizeof(node.name))) {
        node.name[length] = 0;
    } else {
        node.name_end = 0;
    }
    node.name_length = static_cast<u8>(length);
    node.name_hash = nn::util::CalculateCrc32(node.name, static_cast<usize>(length));
}

void ReadAreas(Scene& scene, sead::Heap* heap, const SceneFile& file) {
    const FilePtr<SceneFileArea>* table = file.areas.Get();
    for (u32 i = 0; i < file.area_count; i++) {
        const SceneFileArea& area = *table[i];
        if (area.resource_count == 0) continue;
        const nn::util::Float2 position = {
            area.x * scene.world_scale + scene.world_scale * scene.root_x + scene.offset_x,
            area.z * scene.world_scale + scene.world_scale * scene.root_z + scene.offset_z,
        };
        Node& node = *SceneGetOrCreateNode(&scene, heap, position, area.size);
        SetNodeName(node, area.name.Get());
        constexpr u8 kHasData = static_cast<u8>(NodeBits::kHasData);
        node.bits = static_cast<u8>((node.bits & ~kHasData) | (area.has_data << 7));

        const FilePtr<SceneFileResource>* records = area.resources.Get();
        AreaResourceSource source(records, scene, heap);
        NodeResourcesSet(reinterpret_cast<NodeResourceSlots*>(&node), heap, area.resource_count,
                         &GetDescriptorList(scene), &source);
        // (the tree may have grown)
        scene.root_x = file.root_x;
        scene.root_z = file.root_z;
    }
}

}  // namespace

u8 GetFileFormat(u32 format) {
    switch (format & 0xffffu) {
    case 0x10: return 0x01;
    case 0x11: return 0x03;
    case 0x20: return 0x05;
    case 0x21: return 0x07;
    case 0x22: return 0x09;
    case 0x23: return 0x0a;
    case 0x24: return 0x0c;
    case 0x25: return 0x0e;
    case 0x26: return 0x0f;
    case 0x27: return 0x11;
    case 0x28: return 0x10;
    case 0x40: return 0x14;
    case 0x41: return 0x15;
    case 0x42: return 0x17;
    case 0x43: return 0x19;
    case 0x44: return 0x1a;
    case 0x45: return 0x23;
    case 0x46: return 0x1e;
    case 0x47: return 0x20;
    case 0x48: return 0x22;
    case 0x80: return 0x27;
    case 0x81: return 0x28;
    case 0x82: return 0x2a;
    case 0x83: return 0x2c;
    case 0xa0: return 0x2f;
    case 0xc0: return 0x30;
    case 0xc1: return 0x31;
    case 0xc2: return 0x34;
    case 0xc3: return 0x35;
    case 0xc4: return 0x36;
    case 0xc5: return 0x37;
    case 0xc6: return 0x38;
    case 0xc7: return 0x39;
    case 0xc8: return 0x3a;
    case 0xc9: return 0x3b;
    case 0xca: return 0x3c;
    case 0xcb: return 0x3d;
    default: return 0;
    }
}

const void* AreaResourceSource::GetResource(s32 index) {
    const SceneFileResource& record = *m_Records[index];
    const Descriptor& desc = *m_Scene.FindDescriptor(FileTypeKind(record.type));
    if (desc.id == kNoKind) return nullptr;

    auto* resource = static_cast<Resource*>(agl::detail::AllocHeapMemory(m_Heap, sizeof(Resource), alignof(Resource)));
    nn::util::FillMemory(resource, 0, sizeof(*resource));
    resource->state = kResourceWaiting;
    resource->kind = desc.id;
    if (desc.resource_type != nullptr) desc.resource_type->ReadRecord(resource, &record);
    if ((record.flags & 1u) != 0) resource->flags |= static_cast<u32>(ResourceFlag::kUnk5);
    return resource;
}

bool SceneFile::IsSupported() const {
    const u32 minor = version & 0xffu;
    return magic == kMagic && (version & 0xff00u) == 0x100u && minor >= 0xbu && minor <= 0xdu;
}

void SceneFile::SwapHeader() {
    byte_order = __builtin_bswap32(byte_order);
    header_size = __builtin_bswap32(header_size);
    char* words = reinterpret_cast<char*>(&world_scale);
    for (u32 i = 0; i < header_size; i += sizeof(u32)) {
        u32 word;
        nn::util::CopyMemory(&word, words + i, sizeof(word));
        word = __builtin_bswap32(word);
        nn::util::CopyMemory(words + i, &word, sizeof(word));
    }
}

bool ReadSceneFile(Scene& scene, sead::Heap* heap, SceneFile& file) {
    if (!file.IsSupported()) return false;
    if (file.byte_order != SceneFile::kNativeOrder) file.SwapHeader();

    scene.flags &= ~static_cast<u32>(SceneFlag::kUnk12);
    if (scene.world_scale != file.world_scale || scene.height_scale != file.height_scale) {
        scene.world_scale = file.world_scale;
        scene.height_scale = file.height_scale;
        scene.height_lo = scene.offset_y;
        scene.height_hi = file.height_scale + scene.offset_y;
        scene.MarkViewBlocks();
    }
    scene.root_x = file.root_x;
    scene.root_z = file.root_z;
    scene.root_size = file.root_size;
    scene.unk_2db2 = static_cast<u8>(file.unk_3c);
    if (file.normal_map_scale > 0.0f) scene.SetNormalMapScale(file.normal_map_scale);

    ReadDescriptors(scene, file);
    ReadMaterials(scene, file);
    for (u32 i = 0; i < 2; i++) {
        if (const char* name = file.names[i].Get()) SetString(scene.file_names[i], name);
    }

    System& system = System::GetInstance();
    SceneListener& listener = system.GetSceneListener();
    if (listener.IsSet()) listener.OnSceneRead(scene);
    if (NN_UTIL_HAS_ANY(system.flags, SystemFlag::Polishing | SystemFlag::Unk5)) {
        for (Descriptor* desc : scene.descriptors) desc->load_flags |= Descriptor::Flag_Edited;
    }
    scene.UpdateDescriptors();

    ReadAreas(scene, heap, file);
    if (scene.slots_changed == 1) {
        Scene::SortNodeResources(scene.root, scene.descriptors);
        scene.slots_changed = 0;
    }
    scene.SelectViewDescriptors();
    return true;
}

SceneFile* DecompressSceneFile(sead::Heap* heap, const SceneFile& file, u32 size) {
    const u8* pFrame = reinterpret_cast<const u8*>(&file) + SceneFile::kPrefixSize;
    const u32 frameSize = size - SceneFile::kPrefixSize;
    const s32 fileSize = sead::GetZstdContentSize(pFrame, frameSize);
    if (fileSize < 0) return nullptr;
    constexpr s32 kFromEnd = -8;
    u8* pFile = new (heap, kFromEnd, std::nothrow) u8[fileSize];
    if (pFile == nullptr) return nullptr;
    sead::DecompressZstdFrames(System::GetInstance().streams->unpack_workspace, pFile, static_cast<usize>(fileSize), pFrame, frameSize, nullptr, 0, nullptr);
    return reinterpret_cast<SceneFile*>(pFile);
}

bool Scene::Load(sead::Heap* loadHeap, SceneFile& file, u32 size, const char* const& folder, bool isPrepared) {
    nn::os::AcquireWriteLock(&views_lock);
    Unload();
    SetFolder(folder, !isPrepared);

    SceneFile* pDecompressed = file.magic == SceneFile::kMagicCompressed ? DecompressSceneFile(loadHeap, file, size) : nullptr;
    const bool isRead = file.magic == SceneFile::kMagicCompressed ? pDecompressed != nullptr && ReadSceneFile(*this, loadHeap, *pDecompressed)
                                                                  : ReadSceneFile(*this, loadHeap, file);
    if (pDecompressed != nullptr) sead::FreeOnHeap(pDecompressed, loadHeap);
    if (isRead) {
        SetUpFolders(loadHeap, isPrepared);
        FinishLoad();
    }
    nn::os::ReleaseWriteLock(&views_lock);
    return isRead;
}

}  // namespace tera
