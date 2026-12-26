#pragma once

#include "engine/engine_Boundary.h"
#include "engine/engine_Calls.h"
#include "agl/agl_DrawContext.h"
#include "agl/agl_TexData.h"
#include "agl/agl_GPUMemBlock.h"
#include "agl/agl_TextureSampling.h"
#include "nn/os/os_Mutex.h"
#include "nn/os/os_ReaderWriterLock.h"
#include "nn/types.h"
#include "nn/util/util_EnumFlags.h"
#include "nn/util/util_Float16.h"
#include "nn/util/util_MathTypes.h"
#include "sead/sead_BoundBox.h"
#include "sead/sead_Buffer.h"
#include "sead/sead_Heap.h"
#include "sead/sead_ObjArray.h"
#include "sead/sead_OffsetList.h"
#include "sead/sead_PtrArray.h"
#include "vk/vk_Assets.h"

namespace agl {
struct DrawHolder;
struct TextureData;
struct TextureSamplerData;
}  // namespace agl

namespace gsys {
struct ModelGroup;   // gsys_ModelGroup.h
}

namespace tera {

struct SceneFile;           // tera_SceneFile.h
struct SceneFileResource;   // tera_SceneFile.h

/// The binary16 floats of the terrain patch UV placements.
using Float16 = nn::util::Float16;

/// View over a 2-bit-per-node interleaved residency bitset.
struct ResidencyBitset {
    const u64* words;

    bool IsResident(u16 nodeId) const {
        return ((words[(nodeId >> 6) * 2] >> (nodeId & 63u)) & 1u) != 0;
    }

    bool IsResidentSecond(u16 nodeId) const {
        return ((words[(nodeId >> 6) * 2 + 1] >> (nodeId & 63u)) & 1u) != 0;
    }
};

/// View over a 2-bit-per-record visibility mask (bit 0: visible, bit 1: hidden).
struct RecordMask {
    const u64* words;

    bool IsVisible(u16 recordIndex) const {
        return ((words[recordIndex >> 5] >> ((recordIndex & 31u) * 2u)) & 1u) != 0;
    }

    bool IsHidden(u16 recordIndex) const {
        return ((words[recordIndex >> 5] >> ((recordIndex & 31u) * 2u + 1u)) & 1u) != 0;
    }
};

/// Capacity-first fixed array used by tera residency and descriptor lists (capacity, count, data, 0x10 bytes).
template <typename T>
struct Array {
    s32 capacity;
    s32 count;
    T* data;

    s32 size() const { return count; }
    bool empty() const { return count <= 0; }
    void clear() { count = 0; }

    void setBuffer(s32 cap, T* ptr) {
        capacity = cap;
        count = 0;
        data = ptr;
    }

    void setView(s32 n, T* ptr) {
        capacity = n;
        count = n;
        data = ptr;
    }

    void pushBack(const T& value) { data[count++] = value; }

    T& operator[](s32 index) { return data[index]; }
    const T& operator[](s32 index) const { return data[index]; }

    T* begin() { return data; }
    T* end() { return data + count; }
    const T* begin() const { return data; }
    const T* end() const { return data + count; }
};
static_assert(sizeof(Array<void*>) == 0x10);
static_assert(NN_OFFSETOF(Array<void*>, count) == 0x04);
static_assert(NN_OFFSETOF(Array<void*>, data) == 0x08);

enum class NodeBits : u8 {
    kLevelMask = 0x0f,
    kChildShift = 4,
    kChildMask = 0x70,
    kHasData = 0x80,
};

enum class RecordFlag : u8 {
    kClassMask = 0x03,
    kHalf = 0x04,
    kLeaf = 0x08,
};

enum class StageFlag : u8 {
    kActive = 0x02,
    kHeapWork = 0x04,
};

enum class ResourceFlag : u32 {
    kPosted = 1u << 1,  // its load is posted
    kUnk5 = 1u << 5,    // from the scene file
    kReady = 1u << 2,
    kLoaded = 1u << 3,
    kSecondFolder = 1u << 8,   // its file is in the scene's second folder (fourth with kFourthFolder)
    kThirdFolder = 1u << 9,
    kFourthFolder = 1u << 10,
    kHeld = 1u << 11,          // not ready though it is loaded
    kNoFile = 1u << 14,        // no file is asked for
    kInvalidate = 1u << 12,
    kUnk13 = 1u << 13,         // a normal map is made from it
};

enum class SceneFlag : u32 {
    kCreated = 1u << 0,
    kStreaming = 1u << 1,
    kResident = 1u << 2,       // the views keep their nodes loaded
    kDraw = 1u << 3,
    kResetPending = 1u << 4,
    kUpdateAlways = 1u << 8,
    kSizedViews = 1u << 6,     // a loaded scene sets its views' sizes
    kSecondFolderPlain = 1u << 18,  // its path has no '%' (and it exists, when it was looked for)
    kThirdFolderPlain = 1u << 19,
    kMaterialMismatch = 1u << 17,  // the file has not the materials that there are textures of
    kUnk12 = 1u << 12,
    kNodesChanged = 1u << 10,
    kClassify = 1u << 9,
    kFrameBegun = 1u << 15,   // cleared by the frame's begin
};

struct HeightBoundsLevel {
    const u8* texels;
    u32 size;
    u16 format;
    u8 texel_stride;
    u8 unk_0f;
    u16 dim_x;
    u16 dim_z;
    u16 scale_x;
    u16 scale_z;
    f32 offset_x;
    f32 offset_z;
};
static_assert(sizeof(HeightBoundsLevel) == 0x20);

// A CPU image: the height texture (level 0) and its bounds levels.
struct CpuImage {
    u8 layer_count;                // +0x00
    u8 level_count;                // +0x01
    u16 level_mask;                // +0x02
    u8 unk_04[0x4];
    HeightBoundsLevel levels[15];  // +0x08
};
static_assert(NN_OFFSETOF(CpuImage, levels) == 0x08);
static_assert(sizeof(CpuImage) == 0x1e8);

/// ResourceData::load_flags
enum class ResourceLoadFlag : u32 {
    None = 0,
    GpuTexels = 1u << 0,   // load_flags: from the file
    Extra = 1u << 1,
    Uploaded = 1u << 2,
    ExtraMade = 1u << 3,
    BadFile = 1u << 4,
    FromParent = 1u << 5,   // the polish begins with the parent's texture
    ParentCopied = 1u << 6,   // the polish copied it
    ReadBack = 1u << 7,   // the polish read the texels back
    TexelsWritten = 1u << 31,   // DEVIATION(texture-storage-handed-over): the load wrote the file's texels into the tile's memory, and no texture took them yet
};
NN_UTIL_ENUM_FLAGS(ResourceLoadFlag)

struct Descriptor;

/// What a resource's texture is: the textures it is drawn with, over the memory its stream texture has, and the CPU's
/// copy. It lies behind the stream texture (StreamTexture::GetData), which owns the memory
struct ResourceData {
    const void* virtuals;                 // +0x000: the game's (its two destructors)
    agl::TexData texture;                 // +0x008: a description that shares the sampler's descriptor
    struct {
        u16 length;
        char text[6];
    } texture_name;                       // +0x0a8: its name (a ResString), empty
    vk::TileImage tile_image;             // +0x0b0: DEVIATION(texture-storage-handed-over): in the name's room, from the tile's load until its memory is freed
    u8 name_room[0x1b0 - 0xb8];
    nn::gfx::TextureObject gfx_texture;         // +0x1b0: its objects, not initialized
    nn::gfx::TextureViewObject gfx_view;  // +0x288
    agl::TextureSampler sampler;          // +0x2d0: the texture, filtered
    agl::TextureSampler point_sampler;    // +0x3c8: the same, not filtered

    const u8* height_texels;     // +0x4c0: the height texture's CPU copy
    u8* height_bounds;           // +0x4c8: its bounds pyramid (HeightBoundsTexel levels)
    u32 height_texels_size;      // +0x4d0
    ResourceLoadFlag load_flags;              // +0x4d4
    CpuImage height_image;       // +0x4d8

    const agl::TextureData& GetGpuTexture() const { return sampler; }

    /// Made on memory that holds nothing but the tile's image, by a load that has filled the texture's memory
    GUEST_REPLACE()
    static ResourceData* Construct(void* memory, const Descriptor& desc, const agl::GPUMemAddress& gpu_memory, const u8* texels,
                                   u8* extra, ResourceLoadFlag flags);
    /// The textures over the memory (without a pool: as they are), and the CPU's copy
    GUEST_REPLACE()
    void Setup(const Descriptor& desc, const agl::GPUMemAddress& gpu_memory, const u8* texels, u8* extra);
};
static_assert(NN_OFFSETOF(ResourceData, texture_name) == 0xa8);
static_assert(NN_OFFSETOF(ResourceData, tile_image) == 0xb0);
static_assert(NN_OFFSETOF(ResourceData, gfx_texture) == 0x1b0);
static_assert(NN_OFFSETOF(ResourceData, gfx_view) == 0x288);
static_assert(NN_OFFSETOF(ResourceData, sampler) == 0x2d0);
static_assert(NN_OFFSETOF(ResourceData, point_sampler) == 0x3c8);
static_assert(sizeof(ResourceData) == 0x6c0);
extern const u8 s_ResourceDataVirtuals[];
static_assert(NN_OFFSETOF(ResourceData, texture) == 0x08);
static_assert(NN_OFFSETOF(ResourceData, height_texels) == 0x4c0);
static_assert(NN_OFFSETOF(ResourceData, height_bounds) == 0x4c8);
static_assert(NN_OFFSETOF(ResourceData, height_image) == 0x4d8);

struct Resource {
    SEAD_HEAP_OBJECT()

    u8 unk_00[0x8];
    ResourceData* data;
    u8 kind;   // +0x10: its descriptor's
    u8 unk_11[0x3];
    u32 flags;
    u32 state;
    s16 height_lo;
    s16 height_hi;

    static constexpr u32 kRequestShift = 16;  // flags: the upper half counts the requests
    static constexpr u32 kStateShift = 30;    // state: what is done with it, 0 for nothing
    static constexpr u32 State_Claimed = 1u << kStateShift;   // nothing loads it any more

    u32 GetRequestCount() const { return flags >> kRequestShift; }
    bool IsReady() const {
        if ((flags & static_cast<u32>(ResourceFlag::kReady)) != 0) return true;
        return data != nullptr && state != 0 && (state >> 30) == 0;
    }

    // Makes the CPU see what the GPU wrote into its memory
    void InvalidateMemory();
    bool NeedsInvalidate() const { return (flags & static_cast<u32>(ResourceFlag::kInvalidate)) != 0; }
};
static_assert(sizeof(Resource) == 0x20);

struct Descriptor;

struct Node {
    SEAD_HEAP_OBJECT()

    u8 bits;
    u8 unk_01;   // +0x01: 0 (no reader known)
    u16 id;
    u32 serial;
    u32 path;
    u32 resource_mask;
    Resource** resources;
    Node* parent;
    Node* children[4];
    char name[10];
    u8 name_end;
    u8 name_length;
    u32 name_hash;
    u64 unk_50;   // +0x50: 0 (no reader known)

    u32 GetLevel() const { return bits & static_cast<u8>(NodeBits::kLevelMask); }
    u32 GetChildIndex() const { return (bits >> 4) & 7u; }
    bool HasData() const { return (bits & static_cast<u8>(NodeBits::kHasData)) != 0; }
    bool HasSlot(u8 slot) const { return ((resource_mask >> (slot & 31u)) & 1u) != 0; }
    Resource* FindResource(u8 slot) const;
    void SortResources(const sead::Buffer<Descriptor*>& descriptors);
    void AscendUvToParent(f32& u, f32& v, f32& scale) const;
};
static_assert(NN_OFFSETOF(Node, name) == 0x40);
static_assert(NN_OFFSETOF(Node, name_hash) == 0x4c);
static_assert(sizeof(Node) == 0x58);

// A fixed-capacity string: its text pointer (at its own buffer), the buffer's size and the buffer.
template <typename CharT, s32 N>
struct InlineString {
    CharT* top;
    s32 size;
    CharT buffer[N];

    void Init() {
        top = buffer;
        size = N;
        buffer[0] = 0;
        buffer[N - 1] = 0;
    }
};

struct Descriptor;

// The engine's object for a kind of texture (Basis, Height, Normal, Material, ... by name). Its objects are the game's
// (tera::ResourceType::Create makes them in a descriptor's buffer), so its vtable's slots hold the game's functions: libs
// calls them through the boundary, never as C++ virtual functions. (Its vtables are several and not labelled yet.)
struct GUEST_CLASS() ResourceType {
    // The object as the class of the type object, else null
    GUEST_VIRTUAL(0x0) void* Cast(const void* pType);
    GUEST_VIRTUAL(0x10) void Destroy();
    GUEST_VIRTUAL(0x28) ResourceType* Clone(void* buffer, u32 size);
    // +0x30: the image of the CPU's copy
    GUEST_VIRTUAL(0x30) void MakeImage(CpuImage* image, const ResourceData* data, const Descriptor* desc);
    // +0x40: the polish of a resource with dependencies (the GPU texture drawn from the node's resources, a null ends
    // them; NormalMapResource::Draw for the normal maps); false: not yet
    GUEST_VIRTUAL(0x40) bool Polish(agl::DrawHolder& holder, const agl::TextureData& texture, Resource** resources);
    GUEST_VIRTUAL(0x48) void GetExtraSize(u32* sizes, Descriptor* desc);   // the descriptor's +0x20 and +0x24
    // +0x50: makes the extra data from the texels
    GUEST_VIRTUAL(0x50) void MakeExtra(void* out, u32 size, const void* texels, u32 texelSize, const Descriptor* desc);
    GUEST_VIRTUAL(0x58) u8 GetExtraVersion();                           // the extra data's in a file must be the same
    // +0x60: decodes a file's texels
    GUEST_VIRTUAL(0x60) bool DecodeTexels(void* out, const void* file, u32 fileSize, u32 size, const Descriptor* desc);
    GUEST_VIRTUAL(0xa0) void ReadRecord(Resource* resource, const SceneFileResource* record);

    // The engine's: the type of a name, made in a buffer
    GUEST_CALL() static ResourceType* Create(void* buffer, u32 size, const char* const& name);
};

// A texture descriptor of the scene's resource slot list. A free entry's first word links the next free one.
struct Descriptor {
    static constexpr u16 Flag_LoadByPrimarySet = 1u << 6;         // flags: a view's residency loads it with the first set
    static constexpr u16 Flag_LoadBySecondarySet = 1u << 7;       // flags: ... with the second set
    static constexpr u16 Flag_DependsWhenPolishing = 1u << 3;     // load_flags: the dependencies are loaded only then
    static constexpr u16 Flag_HasFile = 1u << 2;                  // load_flags
    static constexpr u16 Flag_GpuTexels = 1u << 0;                // load_flags: the GPU has the texels
    static constexpr u16 Flag_CpuCopy = 1u << 7;                  // load_flags: the CPU has them too
    static constexpr u16 Flag_CpuTexels = 1u << 15;               // flags: the CPU has them
    static constexpr u16 Flag_MinimalLayout = 1u << 6;            // load_flags: the GPU texture's layout is the smallest
    static constexpr u16 Flag_Edited = 1u << 10;                  // load_flags: its format can change
    static constexpr u16 Flag_NoVariant = 1u << 11;               // load_flags: its files have no variant
    static constexpr u32 kDependencyCountShift = 12;              // load_flags: bits 12 and 13

    u8 id;                              // +0x000: its kind
    u8 slot;                            // +0x001
    u16 texels;                         // +0x002: the texture's size without its border
    u8 border;                          // +0x004
    u8 format;                          // +0x005
    u16 flags;                          // +0x006: bits 0..5 the load priority (signed), bits 12..14 the layer count - 1
    u16 load_flags;                     // +0x008
    u8 dependency_kinds[3];             // +0x00a
    u8 dependency_slots[3];             // +0x00d
    u32 gpu_align;                      // +0x010: the texture's memory
    u32 gpu_size;                       // +0x014
    u32 cpu_align;                      // +0x018
    u32 cpu_size;                       // +0x01c
    u32 extra_align;                    // +0x020
    u32 extra_size;                     // +0x024
    u64 unk_28;                         // +0x028: the file's
    u32 unk_30;                         // (as unk_28)
    u32 unk_34;                         // (as unk_28)
    ResourceType* resource_type;        // +0x038
    InlineString<char, 0x10> name;      // +0x040
    InlineString<char, 0x10> type_name; // +0x060
    InlineString<char, 0x8> short_name; // +0x080
    u8 type_name_length;                // +0x098
    u8 short_name_length;               // +0x099
    u8 unk_9a[0x6];                     // +0x09a
    u8 type_buffer[0x100];              // +0x0a0: the resource type's memory
    InlineString<char16_t, 0x10> path;  // +0x1a0

    u32 GetDependencyCount() const { return (load_flags >> kDependencyCountShift) & 3u; }
    s32 GetLoadPriority() const { return static_cast<s32>(static_cast<u32>(flags) << 26) >> 26; }

    // Takes its fields, strings and resource type (but not the slot)
    void CopyFrom(const Descriptor& other);
    // Finds the texture's memory sizes
    void UpdateTextureSize();

    static Descriptor* Default();
};
/// The engine's default descriptor
extern Descriptor s_TerrainDescriptor;
static_assert(NN_OFFSETOF(Descriptor, dependency_kinds) == 0x0a);
static_assert(NN_OFFSETOF(Descriptor, dependency_slots) == 0x0d);
static_assert(NN_OFFSETOF(Descriptor, name) == 0x40);
static_assert(NN_OFFSETOF(Descriptor, type_name) == 0x60);
static_assert(NN_OFFSETOF(Descriptor, short_name) == 0x80);
static_assert(NN_OFFSETOF(Descriptor, type_name_length) == 0x98);
static_assert(NN_OFFSETOF(Descriptor, type_buffer) == 0xa0);
static_assert(NN_OFFSETOF(Descriptor, path) == 0x1a0);
static_assert(sizeof(Descriptor) == 0x1d0);

struct Scene;

// The engine's object for the normal map textures.
struct NormalMapType {
    u8 unk_00[0x8];
    f32 scale;  // +0x08

    // The engine's run-time cast: null for another kind's object
    static NormalMapType* CastFrom(ResourceType* type);
};
static_assert(NN_OFFSETOF(NormalMapType, scale) == 0x08);

struct DrawView;

// What fills a residency's current bitset: the nodes the eye needs (a sead delegate; the terrain's own fills by
// ResidencyFill, the only one known).
struct GUEST_CLASS(vt_tera_residency_filler) ResidencyFiller {
    const void* vtable;
    const DrawView* view;

    /// Whether it fills (+0x8: the terrain's own is set)
    GUEST_VIRTUAL(0x8) bool IsSet() const;
    /// The nodes the eye needs into the bitset (+0x0: the terrain's own, tera::ResidencyFiller::FillOwn, is ResidencyFill)
    GUEST_VIRTUAL_DEFAULT(0x0, FillOwn) void Fill(u64* bits, const Scene* scene, const f32* eye);
    void FillOwn(u64* bits, const Scene* scene, const f32* eye);
};

// The nodes one tera view keeps loaded: two bits per node (the two sets), this update's and the last one's. A node
// that enters or leaves a set requests or releases the textures of that set.
struct Residency {
    static constexpr u8 Flag_Second = 1u << 1;  // bitsets[1] is the current one

    u64* bitsets[2];                // +0x000
    u32 node_count;                 // +0x010
    u32 node_capacity;              // +0x014
    Array<u8> primary_ids;          // +0x018: the descriptors of each set by kind
    u8 unk_028[0x10];               // +0x028
    Array<u8> secondary_ids;        // +0x038
    u8 unk_048[0x10];               // +0x048
    Array<u8> extra_ids;            // +0x058: (as the second set's)
    u8 unk_068[0x10];               // +0x068
    Array<Descriptor*> list_a;      // +0x078: the first set's
    u8 unk_088[0x108 - 0x88];       // +0x088
    Array<Descriptor*> list_b;      // +0x108: the second set's
    u8 unk_118[0x198 - 0x118];      // +0x118
    Array<Descriptor*> list_extra;  // +0x198
    u8 unk_1a8[0x228 - 0x1a8];      // +0x1a8
    void* filler[0x40];             // +0x228: the ResidencyFiller
    nn::os::MutexType mutex;        // +0x428
    u8 flags;                       // +0x448

    ResidencyBitset GetActiveBitset() const { return {bitsets[(flags >> 1) & 1u]}; }
    ResidencyBitset GetPreviousBitset() const { return {bitsets[((flags >> 1) & 1u) ^ 1u]}; }
    ResidencyFiller* GetFiller() { return reinterpret_cast<ResidencyFiller*>(filler); }

    void CollectDescriptors(const Scene& scene);
    void SelectDescriptors(const Scene& scene);
    void Update(Scene& scene, const f32 eye[3], bool fill);
    void ReleaseAll(Scene& scene);
    void ChangeNodes(Scene& scene, u32 firstNode, u64 nodes, u32 set, bool request);
};
static_assert(NN_OFFSETOF(Residency, primary_ids) == 0x18);
static_assert(NN_OFFSETOF(Residency, secondary_ids) == 0x38);
static_assert(NN_OFFSETOF(Residency, extra_ids) == 0x58);
static_assert(NN_OFFSETOF(Residency, list_a) == 0x78);
static_assert(NN_OFFSETOF(Residency, list_b) == 0x108);
static_assert(NN_OFFSETOF(Residency, list_extra) == 0x198);
static_assert(NN_OFFSETOF(Residency, filler) == 0x228);
static_assert(NN_OFFSETOF(Residency, mutex) == 0x428);
static_assert(NN_OFFSETOF(Residency, flags) == 0x448);

// What a DirtySet::Visit calls for each set bit; a bit it returns false for stays set and ends the visit.
class DirtySetVisitor {
public:
    virtual bool Visit(u32 index) = 0;
};

// A set of indices as a tree of bit words: a bit of a level is set while its word in the level below may hold bits.
struct DirtySet {
    u32 bit_count;  // +0x00
    u8 unk_04[0x4];
    sead::Buffer<sead::Buffer<u32>> levels;  // +0x08: the root first

    void Add(u32 index);
    bool Visit(DirtySetVisitor& visitor, u32 level, u32 word);
    /// Its levels for that many bits, from the heap (the scene's: tera::Scene::Init)
    GUEST_CALL() void Init(sead::Heap* pHeap, u32 bits);
};
static_assert(NN_OFFSETOF(DirtySet, levels) == 0x08);

// The layer of the material texture array that each material has
struct MaterialLayers {
    u8 unk_00[0x8];
    const u32* items;  // +0x08
};

struct MaterialTexture {
    u8 unk_00[0x40];
    const agl::TexData* data;   // +0x40
};
static_assert(NN_OFFSETOF(MaterialTexture, data) == 0x40);

// Says which texture holds the materials
struct MaterialTextureRef {
    struct Textures {
        u8 unk_00[0x18];
        const MaterialTexture* const* items;  // +0x18
    };
    const Textures* textures;  // +0x00
    s32 index;                 // +0x08

    const MaterialTexture* Get() const { return textures->items[index]; }
};
static_assert(NN_OFFSETOF(MaterialTextureRef::Textures, items) == 0x18);

// A scene view slot: active when its +0x10 is set.
struct GUEST_CLASS(vt_tera_drawer_unit) SceneView {
    u8 unk_00[0x10];
    const void* active;  // +0x10
    u8 unk_18[0x568 - 0x18];
    u32 material_count;  // +0x568: the materials it has textures of
    u8 unk_56c[0x588 - 0x56c];
    const MaterialLayers* layers;  // +0x588

    GUEST_VIRTUAL(0x70) void SetMaterialCount(u32 count);
    /// Its sampler of the index (the drawer's: its +0x40 array; 0: the materials' texture)
    GUEST_VIRTUAL(0x50) agl::TextureSamplerData* GetSampler(s32 index);
    GUEST_VIRTUAL(0x58) const MaterialTextureRef* GetMaterialTexture(u32 index);
    /// The run-time cast (sead's RuntimeTypeInfo): the view itself when it is of the class of the type object, else null
    GUEST_VIRTUAL(0x0) void* Cast(const void* pType) const;
};
static_assert(NN_OFFSETOF(SceneView, layers) == 0x588);
static_assert(NN_OFFSETOF(SceneView, material_count) == 0x568);
static_assert(NN_OFFSETOF(SceneView, active) == 0x10);

struct Drawable;
struct DrawViewEntry;
struct MaskCamera;
struct Deformable;

// The terrain settings of the scene.
struct TerrainActor;

struct SceneSettings {
    u8 unk_00[0x18];
    const TerrainActor* actor;  // +0x18
    u8 unk_20;
    u8 flags;            // +0x21 (TerrainSceneFlag)
    u8 unk_22[0x2];
    f32 distance_scale;  // +0x24
};
static_assert(NN_OFFSETOF(SceneSettings, distance_scale) == 0x24);

// A terrain material's shader values.
struct MaterialParams {
    u32 texture_layer;  // +0x00
    f32 unk_04;         // +0x04: the view block's material x (System::material_default without a file)
    f32 unk_08;         // +0x08: its y, likewise
    f32 unk_0c;         // +0x0c: the fraction of its w (below 1)
    f32 unk_10;         // +0x10: the integer part of its w, times 4096
    f32 unk_14;         // +0x14: the larger of unk_04 and unk_08 times the material texture's width
    f32 unk_18;         // +0x18: the file's unk_2c (no reader known)
};
static_assert(sizeof(MaterialParams) == 0x1c);

// Writes more into a view block after the scene's own values: the terrain module's (whose function does nothing)
struct GUEST_CLASS(vt_tera_view_block_writer) ViewBlockWriter {
    /// index: the view's, from the frame's write; the copy's, from a refresh
    GUEST_VIRTUAL(0x0) void Write(const Scene& scene, u32 index, agl::UniformBlock& block);
};

// What the scene's load gives its init (tera::Scene::Init)
struct SceneInitArgs {
    sead::Heap* heap;              // +0x00: the scene's own heap is made in it
    const sead::Heap* load_heap;   // +0x08: when the heap is this one, the scene's heap may be larger
    SceneView** views;             // +0x10
    s32 node_capacity;             // +0x18: of the node table, the list and the dirty set
    u32 request_levels;            // +0x1c
    s32 view_count;                // +0x20
    u32 unk_24;                    // +0x24: its low byte into the scene's +0x2db0
    u64 view_block_extra;          // +0x28
    const void* stage_makers;      // +0x30: what makes the views' residency stages
};
static_assert(NN_OFFSETOF(SceneInitArgs, view_count) == 0x20);
static_assert(NN_OFFSETOF(SceneInitArgs, stage_makers) == 0x30);

struct Scene {
    static constexpr u32 kMaterialCount = 128;
    static constexpr u32 kLevelModeCount = 16;
    static constexpr u32 Flag_FolderHasDevice = 1u << 14;   // its first folder names its device

    u32 flags;
    u16 id;                // +0x04: its high byte is the scene's index
    u8 block_copy;
    u8 max_level;
    Node* root;
    Node* last_node;  // +0x10: the node the last search by position ended at
    f32 root_x;
    f32 root_z;
    f32 root_size;
    f32 world_scale;
    f32 height_scale;      // +0x28
    f32 normal_map_scale;  // +0x2c
    f32 offset_x;
    f32 offset_y;
    f32 offset_z;
    f32 height_lo;  // +0x3c: the terrain's height range
    f32 height_hi;
    u8 unk_44[0x4];
    const char* folder_name;  // +0x48: the first folder's last part
    sead::Buffer<Node*> node_table;
    sead::PtrArray<Node> list;
    DirtySet* dirty_resources;  // +0x070: node id x 16 + descriptor slot of the resources whose requests changed
    SceneView** view_slots;
    sead::Buffer<Descriptor*> descriptors;
    Descriptor* free_descriptors;  // +0x090
    u8 unk_98[0x1e20 - 0x98];
    u8 descriptor_version;  // +0x1e20: counts the changes of the descriptors (never 0)
    u8 slots_changed;  // +0x1e21: the descriptors' slots changed: the nodes' resources are to be put in order again
    u8 unk_1e22[0x6];
    sead::Buffer<DrawViewEntry> views;
    u64 view_block_extra;  // +0x1e38: the size of the raw member that ends the view blocks (0: none)
    ViewBlockWriter* view_block_writer;  // +0x1e40
    u16 level_ends[16];
    MaterialParams materials[kMaterialCount];  // +0x1e68
    u8 unk_2c68[0x2c90 - 0x2c68];
    sead::OffsetList<Drawable> drawables;
    gsys::ModelGroup* models;  // +0x2ca8: of its shapes
    nn::os::MutexType stream_mutex;
    nn::os::ReaderWriterLockType views_lock;  // +0x2cd0
    u8 unk_2d00[0x10];
    u8 unk_2d10[0x2d38 - 0x2d10];
    nn::os::MutexType deformables_mutex;      // +0x2d38
    sead::OffsetList<Deformable> deformables;
    u8 unk_2d70[0x2db0 - 0x2d70];
    u8 unk_2db0;           // +0x2db0: the init's
    u8 request_levels;
    u8 unk_2db2;  // +0x2db2: the file's
    u8 unk_2db3;
    u32 serial;
    InlineString<char, 0x100> folders[4];  // +0x2db8: of the texture files
    InlineString<char, 0x100> file_names[2];  // +0x31f8: that the scene file names
    sead::Heap* heap;  // +0x3418: what the load got
    u8 unk_3420[0x3430 - 0x3420];
    sead::Heap* own_heap;  // +0x3430: an expanding heap of its own, made by the init
    const SceneSettings* settings;

    Node* FindNodeBySerial(u32 serial);
    const Descriptor* FindDescriptor(u8 id) const;
    bool HasViewBlocks() const;
    /// The frame's values of a view's block under the views' read lock, and the whole block when it is out of date
    GUEST_REPLACE() void WriteViewFrame(u32 viewIndex);
    /// The frame's turn: each view's block takes the frame's copy, each deformable its next record
    /// (tera_scene_frame_begin)
    void BeginFrame();
    u32 GetNodeCount() const { return level_ends[max_level]; }
    /// The levels' modes (3, 2, 1 or 0 by the system's level counts): they lie where the last material's values would
    /// (the init gives the first 127 materials their defaults, and a view block's refresh writes all 128)
    u32* GetLevelModes() { return reinterpret_cast<u32*>(&materials[kMaterialCount - 1]); }

    /// Its heap, the views (their entries, blocks and residencies), the materials' defaults, the node tables and the
    /// levels' modes
    GUEST_REPLACE() void Init(const SceneInitArgs& args);
    /// The scene's views, and their materials' values; refreshes the view blocks
    GUEST_CALL() void SetViews(SceneView** ppViews);

    void RequestResource(Node& node, const Descriptor& desc);
    void ReleaseResource(Node& node, const Descriptor& desc);
    bool RequestLevels(u32 levels, bool request);
    void StreamRefresh(bool wait, bool notify);
    void UpdateView(f32 rangeScale, u32 viewIndex, u32 changeMask);
    void ResetViews(bool locked);
    /// The residencies of the views not drawn, let go; then a stream refresh
    GUEST_REPLACE() void ResetHiddenViews();
    /// Each drawable's ground mask for a camera of a view
    GUEST_REPLACE() void Precull(u32 drawerView, u32 teraView, u32 cameraIndex, const u32* pStamp,
                                 const MaskCamera* pCamera);
    void SelectViewDescriptors();
    void MarkViewBlocks();
    // The descriptors' texture sizes and their dependencies' slots, after a change
    void UpdateDescriptors();
    void SetHeightRange(f32 range);
    void SetOffset(const nn::util::Float3& offset);
    void SetNormalMapScale(f32 scale);
    // The folder of the texture files
    GUEST_REPLACE() void SetFolder(const char* const& path, bool normalize);
    void SetSecondFolder(const char* path);
    // The path of a texture's file in the folder that its resource's flags say
    void MakeFileName(char* top, s32 size, const Node& node, const Descriptor& desc) const;
    // A part of a load: the second and third folder, and which files are in the second one (unless `isMarked`)
    void SetUpFolders(sead::Heap* heap, bool isMarked);
    void MarkSecondFolder();
    void MarkSecondFolder(Node& node, bool ifAnyChild);
    // Puts the resources of a node and the nodes below in the order of their descriptors' slots
    static void SortNodeResources(Node* root, const sead::Buffer<Descriptor*>& descriptors);
    // The end of a load: the materials' texture values, the node ids, the views' sizes
    void FinishLoad();
    void UpdateMaterials();
    // Takes all nodes away
    GUEST_REPLACE() void Unload();
    // A scene's file (.tscb) in place of the scene's: its nodes and what they need are the heap's. isPrepared: the folder
    // has no variables to put in, and the second folder's textures are marked already
    GUEST_REPLACE() bool Load(sead::Heap* heap, SceneFile& file, u32 size, const char* const& folder, bool isPrepared);
    // The tree's root, with the node table and the list by serial
    void SetRoot(Node* newRoot, u32 maxLevel);
    void UpdateNodeTable();
    // Deletes a node and the nodes below; waits until nothing loads their resources
    void DeleteNode(Node* node, bool isStreaming);
    // Makes sure that nothing loads a node's resources any more
    void WaitForLoads(const Node& node);
    /// Writes a view's block: both copies, or the current one
    GUEST_REPLACE() void ViewRefresh(u32 viewIndex, bool allCopies);
};
static_assert(NN_OFFSETOF(Scene, offset_z) == 0x38);
static_assert(NN_OFFSETOF(Scene, node_table) == 0x50);
static_assert(NN_OFFSETOF(Scene, list) == 0x60);
static_assert(NN_OFFSETOF(Scene, view_slots) == 0x78);
static_assert(NN_OFFSETOF(Scene, descriptors) == 0x80);
static_assert(NN_OFFSETOF(Scene, normal_map_scale) == 0x2c);
static_assert(NN_OFFSETOF(Scene, view_block_writer) == 0x1e40);
static_assert(NN_OFFSETOF(Scene, materials) == 0x1e68);
static_assert(NN_OFFSETOF(Scene, dirty_resources) == 0x70);
static_assert(NN_OFFSETOF(Scene, height_lo) == 0x3c);
static_assert(NN_OFFSETOF(Scene, stream_mutex) == 0x2cb0);
static_assert(NN_OFFSETOF(Scene, last_node) == 0x10);
static_assert(NN_OFFSETOF(Scene, views_lock) == 0x2cd0);
static_assert(NN_OFFSETOF(Scene, deformables_mutex) == 0x2d38);
static_assert(NN_OFFSETOF(Scene, views) == 0x1e28);
static_assert(NN_OFFSETOF(Scene, level_ends) == 0x1e48);
static_assert(NN_OFFSETOF(Scene, request_levels) == 0x2db1);
static_assert(NN_OFFSETOF(Scene, drawables) == 0x2c90);
static_assert(NN_OFFSETOF(Scene, deformables) == 0x2d58);
static_assert(NN_OFFSETOF(Scene, serial) == 0x2db4);
static_assert(NN_OFFSETOF(Scene, folders) == 0x2db8);
static_assert(NN_OFFSETOF(Scene, settings) == 0x3438);
static_assert(NN_OFFSETOF(Scene, own_heap) == 0x3430);
static_assert(NN_OFFSETOF(Scene, view_block_extra) == 0x1e38);
static_assert(NN_OFFSETOF(Scene, materials) + (Scene::kMaterialCount - 1) * sizeof(MaterialParams) == 0x2c4c);

struct ClassRange {
    f32 start;
    f32 end;
};

struct ViewParams {
    u8 resolution;               // +0x00: the grid mesh resolution index
    u8 unk_01[0x3];
    f32 cull_distance;           // +0x04
    ClassRange class_ranges[3];  // +0x08
    f32 height_lo;               // +0x20: the terrain's height range
    f32 height_hi;               // +0x24
    s8 child_ascend;             // +0x28: the levels the residency keeps below the drawn one
    s8 child_ascend_second;      // +0x29: the same for the second set
    s8 min_level_cap;            // +0x2a
    s8 max_level_cap;            // +0x2b
    u8 unk_2c;
    u8 min_class;                // +0x2d
    u8 mode_3d;                  // +0x2e: distances are to the node's box or surface, not in x / z only
};
static_assert(NN_OFFSETOF(ViewParams, mode_3d) == 0x2e);
static_assert(sizeof(ViewParams) == 0x30);

struct ViewContext {
    ViewParams* view;
    f32 eye[3];
    u32 resolution;
    u32 record_base;
};

struct LodRange {
    f32 start;
    f32 end;
};
static_assert(sizeof(LodRange) == 0x08);

struct LodRanges {
    f32 base;       // the range scale: 2 x the root tile size x the world scale
    f32 leaf_size;
    LodRange levels[16];
};
static_assert(sizeof(LodRanges) == 0x88);

struct TexturePlacement {
    Float16 u_half;
    Float16 v_half;
    f32 uv_scale;
    Node* node;
};
static_assert(sizeof(TexturePlacement) == 0x10);

struct TextureEntry {
    TexturePlacement main;
    TexturePlacement extras[5];
};
static_assert(sizeof(TextureEntry) == 0x60);

struct SeamPair {
    TextureEntry* first;
    TextureEntry* second;
};
static_assert(sizeof(SeamPair) == 0x10);

enum class NeighbourSide : u32 {
    kMinusZ = 0,
    kMinusX = 1,
    kPlusX = 2,
    kPlusZ = 3,
};

struct Record {
    u16 index;
    u16 parent_index;
    u8 level;
    u8 flags;
    u8 unk_06[0x2];
    nn::util::Float2 centre;
    f32 size;
    f32 height_min;
    f32 height_max;
    u8 unk_1c[0x4];
    TexturePlacement texture;
    TexturePlacement placement;
    f32 distance;
    f32 far_distance;
    f32 corner_heights[4];
    Record* neighbours[4];
    TextureEntry* entry;

    bool IsLeaf() const { return (flags & static_cast<u8>(RecordFlag::kLeaf)) != 0; }
    bool IsHalfRes() const { return (flags & static_cast<u8>(RecordFlag::kHalf)) != 0; }
    u32 GetDistanceClass() const { return flags & static_cast<u8>(RecordFlag::kClassMask); }
    Record*& Neighbour(NeighbourSide side) { return neighbours[static_cast<u32>(side)]; }
    Record* Neighbour(NeighbourSide side) const { return neighbours[static_cast<u32>(side)]; }
};
static_assert(sizeof(Record) == 0x80);
static_assert(NN_OFFSETOF(Record, centre) == 0x08);
static_assert(NN_OFFSETOF(Record, texture) == 0x20);
static_assert(NN_OFFSETOF(Record, placement) == 0x30);
static_assert(NN_OFFSETOF(Record, neighbours) == 0x58);
static_assert(NN_OFFSETOF(Record, entry) == 0x78);

struct Seam {
    NeighbourSide side;
    u16 index;
    u8 unk_06[0x2];
    Record* record;
    Record* neighbour;
    SeamPair* pair;
};
static_assert(sizeof(Seam) == 0x20);

struct LodRow {
    f32 start;
    f32 end;
    f32 inv_span;
    f32 start_over_span;
};
static_assert(sizeof(LodRow) == 0x10);

struct ClassRangeParams {
    f32 unk_00;
    f32 unk_04;
    f32 scale;
    f32 bias;
};
static_assert(sizeof(ClassRangeParams) == 0x10);

struct ResolutionParams {
    f32 resolution;
    f32 half;
    f32 inv;
    f32 two_over;
};
static_assert(sizeof(ResolutionParams) == 0x10);

struct TileFractions {
    f32 inner[2];
    f32 border[2];
};
static_assert(sizeof(TileFractions) == 0x10);

struct Bucket {
    Record** pages[32];
    s32 page_index;
    s32 page_count;
};
static_assert(sizeof(Bucket) == 0x108);

struct BucketStore {
    sead::Buffer<Record*> pages;
    BucketStore* pool;
    s32 pages_used;
    u8 unk_1c[0x4];
    sead::Buffer<Bucket> buckets;
    void* allocator;
};
static_assert(sizeof(BucketStore) == 0x38);
static_assert(NN_OFFSETOF(BucketStore, pages) == 0x00);
static_assert(NN_OFFSETOF(BucketStore, buckets) == 0x20);

struct WorkItem {
    Node* node;
    Node* ancestor;
    u32 parent_index;
    u32 level;
    f32 centre[2];
    f32 size;
    f32 uv[3];
    f32 height_uv[3];
};
static_assert(sizeof(WorkItem) == 0x40);

using WorkList = sead::ObjArray<WorkItem>;
static_assert(sizeof(WorkList) == 0x20);

// The leaf records of one level on a grid of the level's patch size, for the neighbour links.
struct NeighbourLevel {
    Record* cells[0x640];
    sead::BoundBox2f bounds;
    f32 cell_size;
    u32 level;
    s32 width;
    s32 height;
};
static_assert(sizeof(NeighbourLevel) == 0x3220);
static_assert(NN_OFFSETOF(NeighbourLevel, bounds) == 0x3200);
static_assert(NN_OFFSETOF(NeighbourLevel, width) == 0x3218);

// One grid per quadtree level (16).
struct NeighbourGrid {
    sead::Buffer<NeighbourLevel> levels;
};
static_assert(sizeof(NeighbourGrid) == 0x10);

struct WorkState {
    BucketStore* buckets;
    WorkList lists[2];
    NeighbourGrid grid;
};
static_assert(NN_OFFSETOF(WorkState, grid) == 0x48);

struct WorkParts {
    BucketStore* buckets;
    WorkList* lists[2];
};

struct GroundStage {
    void** vtable;                           // +0x000
    u8 unk_008[0x10];                        // +0x008
    LodRanges lod_ranges;                    // +0x018
    sead::PtrArray<Record> records;          // +0x0a0
    sead::PtrArray<Seam> seams_z;            // +0x0b0
    sead::PtrArray<Seam> seams_x;            // +0x0c0
    sead::Buffer<Record> record_pool;        // +0x0d0
    sead::Buffer<Seam> seam_pool;            // +0x0e0
    WorkState* work;                         // +0x0f0
    sead::Buffer<TextureEntry> entries;      // +0x0f8
    sead::Buffer<SeamPair> pairs;            // +0x108
    u32 entry_count;                         // +0x118
    u32 pair_count;                          // +0x11c
    agl::UniformBlock buffers[2];            // +0x120, +0x1a8: the records' and the seams' blocks, one element each
    LodRow lod_rows[16];                     // +0x230
    ClassRangeParams class_params[3];        // +0x330
    f32 tile_size;                           // +0x360
    f32 inv_tile_size;                       // +0x364
    f32 one_minus_inv_tile_size;             // +0x368
    f32 half_texel;                          // +0x36c
    f32 world_size;                          // +0x370
    u32 stage_index;                         // +0x374
    ResolutionParams full_resolution;        // +0x378
    ResolutionParams half_resolution;        // +0x388
    TileFractions tile_fractions[6];         // +0x398
    u32 output_extra_count;                  // +0x3f8
    u8 unk_3fc[0x4];                         // +0x3fc
    Array<u8> extra_ids;                     // +0x400
    u8 unk_410[0x8];                         // +0x410
    Residency* residency;                    // +0x418
    u8 descriptor_id;                        // +0x420
    u8 unk_421[0x7];                         // +0x421
    Descriptor* descriptor;                  // +0x428
    Array<Descriptor*> extra_descriptors;    // +0x430
    u8 unk_440[0x468 - 0x440];               // +0x440
    u8 flags;                                // +0x468
    u8 pad_469[0x7];                         // +0x469

    LodRanges* GetLodRanges() { return &lod_ranges; }
    static GroundStage* CastFrom(void* stage);
    static LodRanges* GetStageRanges(void* stage);
};
static_assert(sizeof(GroundStage) == 0x470);
static_assert(NN_OFFSETOF(GroundStage, stage_index) == 0x374);
static_assert(NN_OFFSETOF(GroundStage, lod_ranges) == 0x018);
static_assert(NN_OFFSETOF(GroundStage, records) == 0x0a0);
static_assert(NN_OFFSETOF(GroundStage, seams_z) == 0x0b0);
static_assert(NN_OFFSETOF(GroundStage, seams_x) == 0x0c0);
static_assert(NN_OFFSETOF(GroundStage, record_pool) == 0x0d0);
static_assert(NN_OFFSETOF(GroundStage, seam_pool) == 0x0e0);
static_assert(NN_OFFSETOF(GroundStage, work) == 0x0f0);
static_assert(NN_OFFSETOF(GroundStage, entries) == 0x0f8);
static_assert(NN_OFFSETOF(GroundStage, pairs) == 0x108);
static_assert(NN_OFFSETOF(GroundStage, entry_count) == 0x118);
static_assert(NN_OFFSETOF(GroundStage, buffers) == 0x120);
static_assert(NN_OFFSETOF(GroundStage, lod_rows) == 0x230);
static_assert(NN_OFFSETOF(GroundStage, class_params) == 0x330);
static_assert(NN_OFFSETOF(GroundStage, tile_size) == 0x360);
static_assert(NN_OFFSETOF(GroundStage, full_resolution) == 0x378);
static_assert(NN_OFFSETOF(GroundStage, half_resolution) == 0x388);
static_assert(NN_OFFSETOF(GroundStage, tile_fractions) == 0x398);
static_assert(NN_OFFSETOF(GroundStage, output_extra_count) == 0x3f8);
static_assert(NN_OFFSETOF(GroundStage, extra_ids) == 0x400);
static_assert(NN_OFFSETOF(GroundStage, residency) == 0x418);
static_assert(NN_OFFSETOF(GroundStage, descriptor) == 0x428);
static_assert(NN_OFFSETOF(GroundStage, extra_descriptors) == 0x430);
static_assert(NN_OFFSETOF(GroundStage, flags) == 0x468);

// ---- Node IDs ----

void SceneNodeIds(Scene* scene);
void NodeLevels(Node* node, u32* maxLevel, u32 path);
void NodeIdsAtLevel(Node* node, u32 level, u32* counter);
void NodeTableFill(Scene* scene, Node* node);
s32 NodeSerialCompare(const Node* a, const Node* b);
void NodeHeapSort(s32 count, Node** entries, s32 (*compare)(const Node*, const Node*));

// ---- Node Init ----

struct NodeInitArgs {
    Node* parent;
    s32 child_index;
    u32 size_lz;
    u32 serial;
    u8 level;
};
static_assert(NN_OFFSETOF(NodeInitArgs, child_index) == 0x08);
static_assert(NN_OFFSETOF(NodeInitArgs, serial) == 0x10);
static_assert(NN_OFFSETOF(NodeInitArgs, level) == 0x14);

// The node of a size that holds a position, made (with the nodes above it) when the tree lacks it. The tree grows until
// its root holds the position. Null when the node would lie above the root.
Node* SceneGetOrCreateNode(Scene* scene, sead::Heap* heap, const nn::util::Float2& position, f32 size);
u32 NodeInit(Node* node, const NodeInitArgs* args);
u32 NodeAttach(Node* parent, s32 index, Node* child);

// ---- Node Residency ----

struct ResidencyContext {
    u64* bits;
    s32 max_level;
    f32 min_size;
    const LodRange* ranges;
    const Descriptor* descriptor;
    f32 height_lo;
    f32 height_hi;
    f32 eye[3];
    s32 span;
    s32 span_second;
    s32 unk_3c;   // +0x3c: the view's level offset + 1, at least 0
    f32 distance_bias;
    u8 vertical_clamp;
};
static_assert(NN_OFFSETOF(ResidencyContext, max_level) == 0x08);
static_assert(NN_OFFSETOF(ResidencyContext, ranges) == 0x10);
static_assert(NN_OFFSETOF(ResidencyContext, descriptor) == 0x18);
static_assert(NN_OFFSETOF(ResidencyContext, height_lo) == 0x20);
static_assert(NN_OFFSETOF(ResidencyContext, eye) == 0x28);
static_assert(NN_OFFSETOF(ResidencyContext, span) == 0x34);
static_assert(NN_OFFSETOF(ResidencyContext, span_second) == 0x38);
static_assert(NN_OFFSETOF(ResidencyContext, distance_bias) == 0x40);
static_assert(NN_OFFSETOF(ResidencyContext, vertical_clamp) == 0x44);
static_assert(sizeof(ResidencyContext) == 0x48);

struct DrawView;

ResidencyContext ResidencyBuildContext(const DrawView* view, u64* bits, const Scene* scene, const f32 eye[3]);
void ResidencyFill(const DrawView* view, u64* bits, const Scene* scene, const f32 eye[3]);
void ResidencyMark(f32 size, const ResidencyContext* ctx, const Node* node, const f32 centre[2], s32 index);

// ---- Texture Format ----

struct TextureFormatInfo {
    u8 unk_00[8];
    u8 texel_bytes;
    u8 unk_09;
    u8 block_compressed;
    u8 unk_0b;
    u8 unk_0c;
    u8 float_texels;
    u8 unk_0e[7];
};
static_assert(sizeof(TextureFormatInfo) == 21);
static_assert(NN_OFFSETOF(TextureFormatInfo, texel_bytes) == 0x08);
static_assert(NN_OFFSETOF(TextureFormatInfo, block_compressed) == 0x0a);
static_assert(NN_OFFSETOF(TextureFormatInfo, float_texels) == 0x0d);
static_assert(NN_OFFSETOF(TextureFormatInfo, unk_0e) == 0x0e);

inline constexpr u32 kTextureFormatCount = 95;
extern const TextureFormatInfo kTextureFormats[kTextureFormatCount];

u64 TextureFormatOffset(u32 format);
const TextureFormatInfo* TextureFormatEntry(u32 format);
// The format a compressed one (0x30 to 0x59) is made from; others are their own
u32 BaseFormat(u32 format);

// ---- Resource Slots ----

inline u8 FileTypeKind(u32 type) {
    const u32 b = (type >> 8) & 0xffu;
    return static_cast<u8>((b >> 5) | (b << 3));
}

struct DescriptorList {
    sead::PtrArray<Descriptor> items;
    Descriptor* free_list;
};
static_assert(NN_OFFSETOF(DescriptorList, items) == 0x00);
static_assert(NN_OFFSETOF(DescriptorList, free_list) == 0x10);

Descriptor* DescriptorGetOrAdd(DescriptorList* list, u8 kind);

// A node resource file: its descriptor kind at +0x10.
struct ResourceFileHeader {
    u8 unk_00[0x10];
    u8 kind;  // +0x10
};

// The source of a node's resources: the resource of the area's file record i, or null (the engine's callback object,
// vfunc +0x00).
class ResourceSource {
public:
    virtual const void* GetResource(s32 index) = 0;
};

struct NodeResourceSlots {
    u8 unk_00[0xc];
    u32 resource_mask;
    const void** resources;
};
static_assert(NN_OFFSETOF(NodeResourceSlots, resource_mask) == 0x0c);
static_assert(NN_OFFSETOF(NodeResourceSlots, resources) == 0x10);

// The resources of records 0 .. n-1, by descriptor slot: the slot mask and the packed array (count(mask) + 1 entries,
// the last null).
void NodeResourcesSet(NodeResourceSlots* node, sead::Heap* heap, u32 n, const DescriptorList* list, ResourceSource* source);

// ---- Work Heap ----

WorkParts GroundWorkCreate(GroundStage* stage);
void GroundWorkDestroy(WorkParts work);

}  // namespace tera
