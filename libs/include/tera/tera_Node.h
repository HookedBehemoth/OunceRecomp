#pragma once

#include "nn/types.h"

namespace tera {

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
    kReady = 1u << 2,
    kInvalidate = 1u << 12,
};

enum class SceneFlag : u32 {
    kClassify = 1u << 9,
};

struct MemoryPool;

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

struct ResourceData {
    u8 unk_000[0x2d0];
    u64 map0_offset;
    u8 unk_2d8[0x8];
    MemoryPool* map0_pool;
    u8 unk_2e8[0x8];
    u64 map1_offset;
    u8 unk_2f8[0x8];
    MemoryPool* map1_pool;
    u8 unk_308[0x18];
    u64 map0_size;
    u8 unk_328[0x4];
    u32 map1_size;
    u8 unk_330[0x4d8 - 0x330];
    u8 bounds_layer_count;
    u8 bounds_level_count;
    u8 unk_4da[0x6];
    HeightBoundsLevel bounds[16];
};
static_assert(NN_OFFSETOF(ResourceData, bounds_layer_count) == 0x4d8);
static_assert(NN_OFFSETOF(ResourceData, bounds) == 0x4e0);

struct Resource {
    u8 unk_00[0x8];
    ResourceData* data;
    u8 unk_10[0x4];
    u32 flags;
    u32 state;
    s16 height_lo;
    s16 height_hi;
};
static_assert(sizeof(Resource) == 0x20);

struct Node {
    u8 bits;
    u8 unk_01;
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
    u8 unk_50[0x8];
};
static_assert(NN_OFFSETOF(Node, name) == 0x40);
static_assert(NN_OFFSETOF(Node, name_hash) == 0x4c);
static_assert(sizeof(Node) == 0x58);

struct Descriptor {
    u8 id;
    u8 slot;
    u16 texels;
    u8 border;

    static Descriptor* Default();
};

struct Residency {
    const u64* bitsets[2];
    u8 unk_010[0x7c - 0x10];
    s32 list_a_count;
    Descriptor** list_a;
    u8 unk_088[0x10c - 0x88];
    s32 list_b_count;
    Descriptor** list_b;
    u8 unk_118[0x448 - 0x118];
    u8 flags;

    static u32 IsResident(u64 address);
};
static_assert(NN_OFFSETOF(Residency, list_a) == 0x80);
static_assert(NN_OFFSETOF(Residency, list_b) == 0x110);
static_assert(NN_OFFSETOF(Residency, flags) == 0x448);

struct Scene {
    u32 flags;
    u8 unk_04[0x3];
    u8 max_level;
    Node* root;
    u8 unk_10[0x8];
    f32 root_x;
    f32 root_z;
    f32 root_size;
    f32 world_scale;
    u8 unk_28[0x8];
    f32 offset_x;
    u8 unk_34[0x4];
    f32 offset_z;
    u8 unk_3c[0x50 - 0x3c];
    s32 node_count;
    u8 unk_54[0x4];
    Node** node_table;
    s32 list_count;
    s32 list_capacity;
    Node** list;
    u8 unk_70[0x8];
    void** views;
    s32 descriptor_count;
    Descriptor** descriptors;
    u8 unk_90[0x1e28 - 0x90];
    u32 view_count;
    u8 unk_1e2c[0x1e48 - 0x1e2c];
    u16 level_ends[16];
    u8 unk_1e68[0x2db1 - 0x1e68];
    u8 request_levels;
    u8 unk_2db2[0x2];
    u32 serial;

    u32 RequestLevels(u32 levels, u32 request);
    void StreamRefresh(u32 a, u32 b);
    void ViewRefresh(u32 view, u32 flag);
};
static_assert(NN_OFFSETOF(Scene, offset_z) == 0x38);
static_assert(NN_OFFSETOF(Scene, node_table) == 0x58);
static_assert(NN_OFFSETOF(Scene, list) == 0x68);
static_assert(NN_OFFSETOF(Scene, views) == 0x78);
static_assert(NN_OFFSETOF(Scene, descriptors) == 0x88);
static_assert(NN_OFFSETOF(Scene, view_count) == 0x1e28);
static_assert(NN_OFFSETOF(Scene, level_ends) == 0x1e48);
static_assert(NN_OFFSETOF(Scene, request_levels) == 0x2db1);
static_assert(NN_OFFSETOF(Scene, serial) == 0x2db4);

struct ClassRange {
    f32 start;
    f32 end;
};

struct ViewParams {
    u8 unk_00[0x4];
    f32 cull_distance;
    ClassRange class_ranges[3];
    f32 height_lo;
    f32 height_hi;
    s8 child_ascend;
    u8 unk_29;
    s8 min_level_cap;
    s8 max_level_cap;
    u8 unk_2c;
    u8 min_class;
    u8 mode_3d;
};
static_assert(NN_OFFSETOF(ViewParams, mode_3d) == 0x2e);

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

struct LodRanges {
    u8 unk_00[0x4];
    f32 leaf_size;
    LodRange levels[16];
};

struct Record {
    u16 index;
    u16 parent_index;
    u8 level;
    u8 flags;
    u8 unk_06[0x2];
    f32 centre[2];
    f32 size;
    f32 height_min;
    f32 height_max;
    u8 unk_1c[0x4];
    u8 unk_20[0x8];
    u64 unk_28;
    u16 u_half;
    u16 v_half;
    f32 uv_scale;
    Node* node;
    f32 distance;
    f32 far_distance;
    f32 corner_heights[4];
    Record* neighbours[4];
    u64 unk_78;
};
static_assert(sizeof(Record) == 0x80);

struct RecordPool {
    u32 capacity;
    u8 unk_04[0x4];
    Record* records;
};

struct Bucket {
    Record** pages[32];
    s32 page_index;
    s32 page_count;
};
static_assert(sizeof(Bucket) == 0x108);

struct BucketStore {
    u32 page_capacity;
    u8 unk_04[0x4];
    Record** pages;
    BucketStore* pool;
    s32 pages_used;
    u8 unk_1c[0x4];
    u32 bucket_count;
    u8 unk_24[0x4];
    Bucket* buckets;
    void* allocator;
};
static_assert(sizeof(BucketStore) == 0x38);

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

struct WorkList {
    s32 count;
    s32 capacity;
    WorkItem** items;
    WorkItem* free_head;
    u8 unk_18[0x8];
};
static_assert(sizeof(WorkList) == 0x20);

struct WorkState {
    BucketStore* buckets;
    WorkList lists[2];
};

struct WorkParts {
    BucketStore* buckets;
    WorkList* lists[2];
};

struct GroundStage {
    void** vtable;
    u8 unk_008[0xa0 - 0x8];
    s32 record_count;
    s32 record_capacity;
    Record** records;
    u8 unk_0b0[0xd0 - 0xb0];
    RecordPool pool;
    u8 unk_0e0[0xf0 - 0xe0];
    WorkState* work;
    u8 unk_0f8[0x404 - 0xf8];
    s32 extra_count;
    const u8* extra_ids;
    u8 unk_410[0x8];
    Residency* residency;
    u8 descriptor_id;
    u8 unk_421[0x7];
    Descriptor* descriptor;
    u8 unk_430[0x4];
    s32 extra_descriptor_count;
    Descriptor** extra_descriptors;
    u8 unk_440[0x468 - 0x440];
    u8 flags;

    static GroundStage* CastFrom(void* stage);
    static f32* GetStageRanges(void* stage);
};
static_assert(NN_OFFSETOF(GroundStage, pool) == 0xd0);
static_assert(NN_OFFSETOF(GroundStage, work) == 0xf0);
static_assert(NN_OFFSETOF(GroundStage, residency) == 0x418);
static_assert(NN_OFFSETOF(GroundStage, descriptor) == 0x428);
static_assert(NN_OFFSETOF(GroundStage, extra_descriptors) == 0x438);
static_assert(NN_OFFSETOF(GroundStage, flags) == 0x468);

struct Thread {
    static u64 GetTlsValue(u32 slot);
    static s32 GetCurrentCoreNumber();
};

struct Heap {
    void* Alloc(u64 size, u64 align);

    static Heap* GetOverride();
    static void* AlignedAlloc(u64 align, u64 size);
    static void FreeObject(Heap* heap, void* p);
    static void Free(void* p, Heap* heap);
};

struct HeapManager {
    u8 unk_00[0x8];
    Heap* root_heap;

    static HeapManager* GetInstance();
    static u32 GetTlsSlot();
};
static_assert(NN_OFFSETOF(HeapManager, root_heap) == 0x08);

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

struct NameBuffer {
    char* data;
    s32 size;

    void Format(const char* format, u32 lz, u32 depth, u32 path);
};
static_assert(NN_OFFSETOF(NameBuffer, size) == 0x08);

u32 NodeInit(Node* node, const NodeInitArgs* args);
u32 NodeAttach(Node* parent, s32 index, Node* child);
u32 Crc32Step(u32 crc, u64 value, u32 bits);

// ---- Node Residency ----

struct ResidencyContext {
    u64* bits;
    s32 max_level;
    f32 min_size;
    const f32* ranges;
    const Descriptor* descriptor;
    f32 height_lo;
    f32 height_hi;
    f32 eye[3];
    s32 span;
    s32 span_second;
    s32 unk_3c;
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

ResidencyContext ResidencyBuildContext(const u8* view, u64* bits, const Scene* scene, const f32 eye[3]);
void ResidencyFill(const u8* view, u64* bits, const Scene* scene, const f32 eye[3]);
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

// ---- Resource Slots ----

inline u8 FileTypeKind(u32 type) {
    const u32 b = (type >> 8) & 0xffu;
    return static_cast<u8>((b >> 5) | (b << 3));
}

struct DescriptorList {
    s32 count;
    s32 capacity;
    u8** items;
    u8* free_list;
};
static_assert(NN_OFFSETOF(DescriptorList, items) == 0x08);
static_assert(NN_OFFSETOF(DescriptorList, free_list) == 0x10);

u8* DescriptorGetOrAdd(DescriptorList* list, u8 kind);

struct NodeResourceSlots {
    u8 unk_00[0xc];
    u32 resource_mask;
    const void** resources;

    void SetResources(const void* const* srcResources, u32 n, const DescriptorList* list, Heap* heap);
};
static_assert(NN_OFFSETOF(NodeResourceSlots, resource_mask) == 0x0c);
static_assert(NN_OFFSETOF(NodeResourceSlots, resources) == 0x10);

void NodeResourcesSet(NodeResourceSlots* node, const void* const* resources, u32 n, const DescriptorList* list,
                      Heap* heap);

// ---- Work Heap ----

WorkParts GroundWorkCreate(GroundStage* stage);
void GroundWorkDestroy(GroundStage* stage, WorkParts work);

}  // namespace tera
