#pragma once

#include "engine/engine_Boundary.h"
#include "tera/tera_Node.h"

namespace tera {

// A pointer in a file: the distance from itself (0: null).
template <typename T>
struct FilePtr {
    s32 offset;

    const T* Get() const {
        return offset != 0 ? reinterpret_cast<const T*>(reinterpret_cast<const char*>(this) + offset) : nullptr;
    }
    const T& operator*() const { return *Get(); }
    const T* operator->() const { return Get(); }
};

// A kind of texture in the scene file.
struct SceneFileDescriptor {
    enum Flag : u32 {
        Flag_Load4 = 1u << 0,   // (named by the descriptor's load flag they set)
        Flag_Load5 = 1u << 1,
        Flag_Load2 = 1u << 2,
        Flag_Load3 = 1u << 3,
        Flag_Load6 = 1u << 4,
        Flag_Load9 = 1u << 6,
        Flag_Load8 = 1u << 7,
        Flag_Load7 = 1u << 8,
        Flag_Primary = 1u << 9,
        Flag_Secondary = 1u << 10,
        Flag_Unk15 = 1u << 11,
        Flag_Load0 = 1u << 12,
        Flag_Load1 = 1u << 13,
    };

    u32 type;                        // +0x00: FileTypeKind
    u8 unk_04[0xc];
    u32 texels;                      // +0x10
    u32 border;                      // +0x14
    s32 layers;                      // +0x18
    s32 levels;                      // +0x1c: below 1: all
    u32 format;                      // +0x20
    u8 unk_24[0xc];
    u32 dependency_count;            // +0x30
    u32 dependencies[3];             // +0x34
    u64 unk_40;
    u32 unk_48;
    u32 unk_4c;
    u32 flags;                       // +0x50
    u8 unk_54[0xc];
    FilePtr<char> name;              // +0x60
    FilePtr<char> type_name;         // +0x64
    FilePtr<char16_t> path;          // +0x68
    FilePtr<char> resource_type;     // +0x6c
};
static_assert(NN_OFFSETOF(SceneFileDescriptor, dependencies) == 0x34);
static_assert(NN_OFFSETOF(SceneFileDescriptor, flags) == 0x50);
static_assert(NN_OFFSETOF(SceneFileDescriptor, resource_type) == 0x6c);

// A ground material.
struct SceneFileMaterial {
    u32 texture_layer;   // +0x00
    u8 unk_04[0xc];
    f32 unk_10;
    f32 unk_14;
    u8 unk_18[0x8];
    f32 unk_20;
    f32 unk_24;
    u8 unk_28[0x4];
    f32 unk_2c;
    f32 tint[3];         // +0x30
};
static_assert(NN_OFFSETOF(SceneFileMaterial, unk_2c) == 0x2c);

// A texture file of a node (its first bytes; the rest is the resource type's).
struct SceneFileResource {
    u32 type;            // +0x00: FileTypeKind
    u8 unk_04[0x2];
    u8 flags;            // +0x06: bit 0: ResourceFlag::kUnk5
};

// A node.
struct SceneFileArea {
    f32 x;                                           // +0x00
    f32 z;
    f32 size;                                        // +0x08
    u8 unk_0c[0x14];
    u32 resource_count;                              // +0x20: 0: no node
    u8 unk_24[0x1c];
    u8 has_data;                                     // +0x40
    u8 unk_41[0x1f];
    FilePtr<char> name;                              // +0x60
    FilePtr<FilePtr<SceneFileResource>> resources;   // +0x64
};
static_assert(NN_OFFSETOF(SceneFileArea, resource_count) == 0x20);
static_assert(NN_OFFSETOF(SceneFileArea, has_data) == 0x40);
static_assert(NN_OFFSETOF(SceneFileArea, resources) == 0x64);

// A terrain scene's file (.tscb).
struct SceneFile {
    static constexpr u32 kMagic = 0x42435354;             // "TSCB"
    static constexpr u32 kMagicCompressed = 0x5a435354;   // "TSCZ": a zstd frame follows the first 0x10 bytes
    static constexpr u32 kPrefixSize = 0x10;
    static constexpr u32 kNativeOrder = 1;

    u32 magic;                                       // +0x00
    u32 version;                                     // +0x04
    u32 byte_order;                                  // +0x08
    u32 header_size;                                 // +0x0c: of the words from +0x10 on
    f32 world_scale;                                 // +0x10
    f32 height_scale;                                // +0x14
    u8 unk_18[0x18];
    u32 descriptor_count;                            // +0x30
    u32 material_count;                              // +0x34
    u32 area_count;                                  // +0x38
    u32 unk_3c;
    f32 normal_map_scale;                            // +0x40: 0: the scene's stays
    u8 unk_44[0xc];
    f32 root_x;                                      // +0x50
    f32 root_z;
    f32 root_size;                                   // +0x58
    FilePtr<char> names[2];                          // +0x5c
    u8 unk_64[0xc];
    FilePtr<FilePtr<SceneFileDescriptor>> descriptors;  // +0x70
    FilePtr<FilePtr<SceneFileMaterial>> materials;      // +0x74
    FilePtr<FilePtr<SceneFileArea>> areas;              // +0x78

    bool IsSupported() const;
    void SwapHeader();
};
static_assert(NN_OFFSETOF(SceneFile, descriptor_count) == 0x30);
static_assert(NN_OFFSETOF(SceneFile, root_x) == 0x50);
static_assert(NN_OFFSETOF(SceneFile, descriptors) == 0x70);

// The resources of a node of the scene file.
class AreaResourceSource : public ResourceSource {
public:
    AreaResourceSource(const FilePtr<SceneFileResource>* const& records, const Scene& scene, sead::Heap* const& heap)
        : m_Records(records), m_Scene(scene), m_Heap(heap) {}

    const void* GetResource(s32 index) override;

private:
    const FilePtr<SceneFileResource>* const& m_Records;
    const Scene& m_Scene;
    sead::Heap* const& m_Heap;
};

// Told when a scene's file is read.
struct GUEST_CLASS() SceneListener {
    GUEST_VIRTUAL(0x0) void OnSceneRead(Scene& scene);
    GUEST_VIRTUAL(0x8) bool IsSet();
};

// The texture format (TextureFormatInfo's index) of a format in the file; 0 for the others
u8 GetFileFormat(u32 format);

// A compressed scene file ("TSCZ") in memory of the heap's; null when it does not decode
SceneFile* DecompressSceneFile(sead::Heap* heap, const SceneFile& file, u32 size);
// Takes a scene file in: the scene's values, its kinds of textures, materials and nodes. False when it is not one of
// the versions read here.
bool ReadSceneFile(Scene& scene, sead::Heap* heap, SceneFile& file);
// The materials' colours into the scene's first view; notes when the file does not fit the textures
void SetUpMaterialTextures(Scene& scene, const SceneFile& file);

}  // namespace tera
