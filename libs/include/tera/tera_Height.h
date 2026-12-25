#pragma once

#include "engine/engine_Boundary.h"
#include "gsys/gsys_Occluder.h"
#include "nn/types.h"
#include "nn/util/util_EnumFlags.h"
#include "sead/sead_OffsetList.h"
#include "tera/tera_Node.h"

namespace tera {

// ---- Height Sample ----

struct HeightSampler {
    const CpuImage* image;
    u8 unk_08;   // +0x08: 0 from the seams (no reader known)
    u8 unk_09;   // +0x09: 1 from the seams (no reader known)
    u8 texel_info;
};
static_assert(NN_OFFSETOF(HeightSampler, texel_info) == 0x0a);

struct HeightSamplerBounded {
    HeightSampler* sampler;
    u32* bound_level;
    ViewParams* view;
    f32* eye_t;
};
static_assert(NN_OFFSETOF(HeightSamplerBounded, eye_t) == 0x18);

struct Cell {
    s32 x;
    s32 y;
    f32 fx;
    f32 fy;
};
static_assert(sizeof(Cell) == 0x10);

void CellSplit(Cell* out, bool clamp, f32 u, f32 v, f32 sizeU, f32 sizeV);
f32 HeightSampleBounded(HeightSamplerBounded* args, f32 u, f32 v);
// The height (0 to 1) at u / v in one level of an image, between its four nearest texels
f32 SampleHeightLevel(const CpuImage& image, u32 levelIndex, bool isFloat, f32 u, f32 v);
f32 HeightSample(ViewParams* view, HeightSampler* sampler, f32 u, f32 v);

// ---- Height Bounds ----

struct BoundsLayout {
    u32 align;
    u32 size;
};
static_assert(sizeof(BoundsLayout) == 0x08);

// The height texture type's bounds layout: each bounds level's offset in the bounds data (the levels past the last
// hold the total size).
struct HeightBoundsInfo {
    u8 unk_00[0x8];
    u32 level_offsets[15];  // +0x08
};
static_assert(NN_OFFSETOF(HeightBoundsInfo, level_offsets) == 0x08);
static_assert(sizeof(HeightBoundsInfo) == 0x44);

// A texel of a bounds level: the cell's highest and lowest height, 0..65535 over the view's height range.
struct HeightBoundsTexel {
    u16 hi;
    u16 lo;
};
static_assert(sizeof(HeightBoundsTexel) == 0x4);

// The resource's height record: its height range.
struct HeightRangeRecord {
    u8 unk_00[0x20];
    f32 height_min;  // +0x20
    f32 height_max;  // +0x24
};
static_assert(NN_OFFSETOF(HeightRangeRecord, height_min) == 0x20);

// The range job's arguments: when the memory was not freed, the owner is given back.
class RangeJobOwner;

// Takes back the owners it handed out.
class RangeJobOwnerPool {
public:
    virtual void Virtual0();
    virtual void Virtual1();
    virtual void Virtual2();
    virtual void Virtual3();
    virtual void Virtual4();
    virtual void Virtual5();
    virtual void Virtual6();
    virtual void Free(RangeJobOwner* owner) = 0;
};

class RangeJobOwner {
public:
    virtual ~RangeJobOwner();

    u64 offset;               // +0x08
    u64 unk_10;
    RangeJobOwnerPool* pool;  // +0x18: null: the owner is deleted
};
static_assert(NN_OFFSETOF(RangeJobOwner, offset) == 0x08);
static_assert(NN_OFFSETOF(RangeJobOwner, pool) == 0x18);

struct RangeJobArgs {
    u64 base;              // +0x00
    u32 unk_08;            // +0x08
    u32 unk_0c;            // +0x0c
    u64 pending;           // +0x10: 0: no job
    RangeJobOwner* owner;  // +0x18
};
static_assert(sizeof(RangeJobArgs) == 0x20);

struct HeightBounds {
    // Gives the job's owner back (to its pool, or deletes it) and clears the job
    static void ReleaseRangeJob(RangeJobArgs& job);
};

void HeightBoundsLayout(HeightBoundsInfo* info, BoundsLayout* layout, const Descriptor* desc);
u32 CpuImageHeader(CpuImage* image, const ResourceData* data, const Descriptor* desc);
void HeightBoundsHeader(const HeightBoundsInfo* info, CpuImage* image, const ResourceData* data, const Descriptor* desc);
u32 HeightBoundsBuild(const HeightBoundsInfo* info, u8* out, u32 size, const u8* texels, u32 cpuSize,
                      const Descriptor* desc);
u32 HeightRangeFromRecord(Resource* res, const HeightRangeRecord* record);
void HeightRangeMerge(const HeightBoundsInfo* info, Node* node, const Descriptor* desc, const RangeJobArgs* job);

// ---- View Mask ----

struct MaskPlane {
    f32 normal[3];
    f32 distance;
};
static_assert(sizeof(MaskPlane) == 0x10);

enum class MaskCameraFlag : u8 {
    kPerspective = 1u << 0,
};

struct MaskCamera {
    u8 unk_000[0xd8];
    f32 to_world[3][4];
    u8 unk_108[0x188 - 0x108];
    f32 frustum_terms[3][4];
    u8 unk_1b8[0x1c8 - 0x1b8];
    f32 near_distance;
    f32 far_distance;
    u8 unk_1d0[0x1f0 - 0x1d0];
    MaskPlane planes[6];
    sead::BoundBox3f bounds;
    u8 flags;
};
static_assert(NN_OFFSETOF(MaskCamera, to_world) == 0xd8);
static_assert(NN_OFFSETOF(MaskCamera, frustum_terms) == 0x188);
static_assert(NN_OFFSETOF(MaskCamera, near_distance) == 0x1c8);
static_assert(NN_OFFSETOF(MaskCamera, planes) == 0x1f0);
static_assert(NN_OFFSETOF(MaskCamera, bounds) == 0x250);
static_assert(NN_OFFSETOF(MaskCamera, flags) == 0x268);

struct Cascade {
    u8 unk_000[0x490];
    s32 plane_count;
    MaskPlane planes[24];
    u8 unk_614[0x628 - 0x614];
};
static_assert(sizeof(Cascade) == 0x628);
static_assert(NN_OFFSETOF(Cascade, planes) == 0x494);

struct CascadeView {
    u8 unk_000[0x388];
    sead::Buffer<Cascade> cascades;
    u8 unk_398[0x15d0 - 0x398];
};
static_assert(sizeof(CascadeView) == 0x15d0);
static_assert(NN_OFFSETOF(CascadeView, cascades) == 0x388);

struct CascadeSettings {
    u8 unk_000[0x4e0];
    u8 enabled_4e0;
    u8 unk_4e1[0xa40 - 0x4e1];
    u8 enabled_a40;
    u8 unk_a41[0x19f8 - 0xa41];
    u8 flags_19f8;
};
static_assert(NN_OFFSETOF(CascadeSettings, enabled_a40) == 0xa40);
static_assert(NN_OFFSETOF(CascadeSettings, flags_19f8) == 0x19f8);

struct CascadeSystem {
    u8 unk_000[0xae8];
    const CascadeSettings* settings;
    u8 unk_af0[0xd58 - 0xaf0];
    sead::Buffer<const CascadeView> views;
    u8 unk_d68[0xe40 - 0xd68];
    u32 view_mask;
};
static_assert(NN_OFFSETOF(CascadeSystem, settings) == 0xae8);
static_assert(NN_OFFSETOF(CascadeSystem, views) == 0xd58);
static_assert(NN_OFFSETOF(CascadeSystem, view_mask) == 0xe40);

using ListNode = sead::ListNode;

/// Deformable::flags
enum class DeformableFlag : u32 {
    None = 0,
    kActive = 1u << 1,
    kAffectsGround = 1u << 3,
    kSecondRecord = 1u << 30,   // which of its records is the current one
};
NN_UTIL_ENUM_FLAGS(DeformableFlag)

struct Deformable {
    u8 unk_000[0x28];
    u8 group;
    u8 unk_029[0x50 - 0x29];
    f32 box[4];
    f32 offset_lo;       // +0x60: the heights its image adds to the ground
    f32 offset_hi;
    f32 height_lo;
    f32 height_hi;
    u8 unk_070[0x78 - 0x70];
    u8 records[2][0x10];         // +0x78: one a frame, by flags bit 30
    const u8* current_record;    // +0x98
    const u8* other_record;      // +0xa0
    CpuImage image;      // +0xa8
    u8 unk_290[0x4];
    DeformableFlag flags;                // +0x294

    /// The frame's turn: the other record becomes the current one (tera_deformable_flip)
    void FlipRecords();
};
static_assert(NN_OFFSETOF(Deformable, height_lo) == 0x68);
static_assert(NN_OFFSETOF(Deformable, current_record) == 0x98);
static_assert(NN_OFFSETOF(Deformable, flags) == 0x294);

using DeformableList = sead::OffsetList<Deformable>;

struct MaskVolume {
    u8 use_planes = 0;
    u8 use_box = 0;
    s8 cascade = -1;
    u8 plane_count = 0;
    MaskPlane planes[12] = {};
    sead::BoundBox3f bounds = {};
    const CascadeView* cascade_view = nullptr;
};
static_assert(NN_OFFSETOF(MaskVolume, planes) == 0x04);
static_assert(NN_OFFSETOF(MaskVolume, bounds) == 0xc4);
static_assert(NN_OFFSETOF(MaskVolume, cascade_view) == 0xe0);
static_assert(sizeof(MaskVolume) == 0xe8);

struct ViewMaskArgs {
    const DeformableList* deformables;
    u32 tera_view;
    u32 camera_index;
    const MaskCamera* camera;
    const gsys::GridOccluder* occluder;
    s32 record_count;
    Record* const* records;
    u32 mask_records;
    f32 far_override;
    bool cascade_pass;
    u32 deformable_group;
    const CascadeSystem* cascades;
};

void ViewMaskCameraPlanes(MaskVolume& q, const MaskCamera& camera, f32 far);
u32 OccluderBoxTest(const gsys::GridOccluder& o, const f32 centre[3], const f32 extents[3], f32 near);
void ViewMaskBuild(u64* mask, const ViewMaskArgs& a);

// ---- View Ranges ----

struct DrawView;

void LodRatios(f32 out[32], f32 m, f32 h);
void LodRangesScale(LodRanges* ranges, const f32 ratios[32], f32 f);
void ViewRangesUpdate(DrawView* view, u32 arg);
void ViewSetSize(DrawView* view, const Scene* scene, f32 size);

// ---- View Setup ----

void SceneViewSetup(Scene* scene, u32 mode);
// The engine's: 1 unless its settings byte (+0x2e9) is set
u32 GetViewSetupMode();

// ---- Ground Height ----

// What a search by position found.
enum class GroundResult : s32 {
    kOutside = -3,          // not over the terrain
    kCoarseHole = -2,       // a hole in the ground, in a texture of a higher level
    kNoData = -1,           // the terrain has nothing there, or a hole
    kNone = 0,              // nothing loaded
    kCoarse = 1,            // a texture of a higher level
    kFound = 2,
};

// The result at a hole in the ground
constexpr GroundResult ToHole(GroundResult result) {
    const bool isCoarse = result == GroundResult::kCoarse || result == GroundResult::kCoarseHole;
    return isCoarse ? GroundResult::kCoarseHole : GroundResult::kNoData;
}

// The node at a point (at maxLevel or above) with a loaded texture of a kind, which the caller has to let go of (its
// state counts the users), and the node's centre and size
GroundResult FindLoadedNode(Node** outNode, nn::util::Float2* centre, f32* size, const nn::util::Float2& point,
                            Scene* scene, const Descriptor& desc, u32 maxLevel);

// The ground's height at a point in x / z (unchanged when nothing is loaded there), from a level of the height texture's
// bounds (0: the texture). withMaterial asks for the material there too, withDeformables adds the deformed ground.
GroundResult QueryGroundHeight(f32* height, const nn::util::Float2& point, Scene* scene, u32 maxLevel, u32 imageLevel,
                               bool withMaterial, bool withDeformables);
// The ground's materials at a point: the last is the one that counts most
struct GroundMaterials {
    static constexpr u8 kNone = 0xff;

    u8 ids[4] = {kNone, 0, 0, 0};
    u8 weights[4] = {0xff, 0, 0, 0};
};
static_assert(sizeof(GroundMaterials) == 0x8);

GroundResult QueryGroundMaterial(GroundMaterials* out, const nn::util::Float2& point, Scene* scene, u32 maxLevel);

// ---- Shared Drawer & Mask Cache Types ----

inline constexpr u32 kGroundStageType = 0x24950135u;

// A tera view's stage: its type id at +0x10.
struct StageHeader {
    const void* vtable;
    const char* name;  // +0x08
    u32 type;          // +0x10

    // vfunc +0x40: the stage's selection for one view
    void Select(Scene* scene, ViewContext* ctx, u32 index, u32 frameParity);
    // vfuncs +0x48 and +0x50: before each selection, and what the stage puts into the view's block (how many)
    void Reset();
    u32 WriteTiles(nn::util::Float4* out, u32 space);
};
static_assert(NN_OFFSETOF(StageHeader, type) == 0x10);

struct MaskCacheEntry {
    u64 mask[64];
    u32 stamp;
    u32 key;
};
static_assert(sizeof(MaskCacheEntry) == 0x208);
static_assert(NN_OFFSETOF(MaskCacheEntry, stamp) == 0x200);

struct MaskCache {
    sead::Buffer<MaskCacheEntry> entries;
};
static_assert(sizeof(MaskCache) == 0x10);

struct GridMesh;

// A recursive mutex (nn::os).
struct Mutex {
    u8 unk_00[0x20];

    void Lock();
    void Unlock();
};

// The ground heights asked for through a view (only their count is known).
struct HeightQueries {
    u8 unk_00[0x10];
    u32 count;  // +0x10
};
static_assert(NN_OFFSETOF(HeightQueries, count) == 0x10);

/// DrawView::flags
enum class DrawViewFlag : u16 {
    None = 0,
    FrameParity = 1u << 0,
    Changed = 1u << 2,   // the update reports a change
    HideArea = 1u << 3,
    RangesDirty = 1u << 4,
    RangesSet = 1u << 5,
    OriginChanged = 1u << 6,   // the root node's place or size changed
    Reset = 1u << 7,   // the next update starts from nothing
    ForceUpdate = 1u << 8,
    ForceOrigin = 1u << 9,   // the origin counts as changed
    NoDraw = 1u << 10,
};
NN_UTIL_ENUM_FLAGS(DrawViewFlag)

struct DrawView {
    bool IsAllGround() const;   // the only class of stage known

    static u32 s_Resolution;  // the last view's resolution index

    static constexpr u32 kTileCount = 0x40;

    f32 root_x;                        // +0x000: the root node's centre
    f32 root_z;                        // +0x004
    f32 root_size;                     // +0x008
    ViewParams params;                 // +0x00c
    f32 lod_split;                     // +0x03c: where a level's range starts between its parent's start and its end
    s32 level_offset;                  // +0x040
    LodRanges ranges;                  // +0x044
    f32 distance_bias;                 // +0x0cc
    f32 last_eye[3];                   // +0x0d0: the eye the residency was last made for
    u8 unk_0dc[0x4];
    Residency* residency;              // +0x0e0
    u8 descriptor_id;                  // +0x0e8
    u8 unk_0e9[0xf0 - 0xe9];
    sead::Buffer<void* const> stages;  // +0x0f0
    u8 unk_100[0x120 - 0x100];
    HeightQueries* height_queries;     // +0x120
    GridMesh* meshes[6];               // +0x128
    nn::util::Float4 tiles[kTileCount];  // +0x158: what the stages put into the view's block
    u32 tile_count;                    // +0x558
    f32 stage_range_scale;             // +0x55c
    u32 level_base;                    // +0x560: the levels drawn below the one the eye's height picks (0: not picked)
    f32 level_distance_scale;          // +0x564
    f32 probe_distance;                // +0x568: how far around the eye the ground height is probed
    sead::BoundBox2f hidden_area;      // +0x56c: the patches touching it are not drawn (DrawViewFlag::HideArea)
    u8 unk_57c[0x580 - 0x57c];
    Mutex mutex;                       // +0x580
    DrawViewFlag flags;                         // +0x5a0

    // What its residency is made with (tera_scene_init's)
    struct ResidencyArgs {
        sead::Heap* heap;
        s32 node_capacity;
        const void* stage_makers;   // the scene's (SceneInitArgs)
    };

    /// Its defaults: the parameters, the ranges, the meshes
    GUEST_CALL(tera_view_init) void Init();
    /// Its residency (+0xe0) from the heap, with its stages, and the ranges' defaults
    GUEST_CALL(tera_view_residency_init) void InitResidency(const ResidencyArgs& args);

    // The grid meshes of a resolution: the patch and the seams, each also with half the cells.
    static void SelectMeshes(GridMesh** meshes, u32 resolution);
    static void StoreResolution(u32 value);

    void Select(Scene* scene, const f32 eye[3]);
    void SelectViewMeshes();
    void UpdateOrigin(const Scene& scene, const f32 eye[3]);
    void ResetStages();
    void Reset(Scene& scene);
    void Refresh(Scene& scene, const f32 eye[3], bool reset);
    bool Update(f32 rangeScale, Scene& scene, const f32 eye[3]);
    /// Update in the game's when every stage is ground (the only class known); else the game's function
    GUEST_HOOK(tera_view_update) engine::PatchResult UpdateIfAllGround(f32 rangeScale, Scene& scene, const f32* pEye,
                                                                       engine::HookResult<bool>& result);
};
static_assert(NN_OFFSETOF(DrawView, last_eye) == 0xd0);
static_assert(NN_OFFSETOF(DrawView, residency) == 0xe0);
static_assert(NN_OFFSETOF(DrawView, height_queries) == 0x120);
static_assert(NN_OFFSETOF(DrawView, tiles) == 0x158);
static_assert(NN_OFFSETOF(DrawView, tile_count) == 0x558);
static_assert(NN_OFFSETOF(DrawView, params) == 0x0c);
static_assert(NN_OFFSETOF(DrawView, level_offset) == 0x40);
static_assert(NN_OFFSETOF(DrawView, level_base) == 0x560);
static_assert(NN_OFFSETOF(DrawView, mutex) == 0x580);
static_assert(NN_OFFSETOF(DrawView, distance_bias) == 0xcc);
static_assert(NN_OFFSETOF(DrawView, descriptor_id) == 0xe8);
static_assert(NN_OFFSETOF(DrawView, lod_split) == 0x3c);
static_assert(NN_OFFSETOF(DrawView, ranges) == 0x44);
static_assert(NN_OFFSETOF(DrawView, stage_range_scale) == 0x55c);
static_assert(NN_OFFSETOF(DrawView, stages) == 0xf0);
static_assert(NN_OFFSETOF(DrawView, meshes) == 0x128);
static_assert(NN_OFFSETOF(DrawView, flags) == 0x5a0);

struct DrawViewEntry {
    u8 unk_00[0x8];
    DrawView* view;                       // +0x08
    u32 change_mask;                      // +0x10: the changes that make the view update
    u32 frames_since_update;              // +0x14
    f32 range_scale;                      // +0x18
    f32 next_eye[3];                      // +0x1c
    f32 eye[3];                           // +0x28
    u8 unk_34[0x4];
    agl::UniformBlock view_block;         // +0x38
    u32 update_request;                   // +0xc0
    u8 eye_changed;                       // +0xc4
    u8 enabled;                           // +0xc5
    u8 visible;                           // +0xc6
    u8 keep;                              // +0xc7
    u8 block_dirty;                       // +0xc8
    u8 unk_c9[0xd0 - 0xc9];
    const gsys::GridOccluder* occluder;   // +0xd0
    nn::os::MutexType mutex;              // +0xd8
};
static_assert(NN_OFFSETOF(DrawViewEntry, range_scale) == 0x18);
static_assert(NN_OFFSETOF(DrawViewEntry, update_request) == 0xc0);
static_assert(NN_OFFSETOF(DrawViewEntry, visible) == 0xc6);
static_assert(NN_OFFSETOF(DrawViewEntry, occluder) == 0xd0);
static_assert(sizeof(DrawViewEntry) == 0xf8);

// ---- Precull ----

struct PrecullArgs;

struct DrawArgs;

struct DrawerTexture {
    agl::TexData data;
    u8 unk_a0[0x2d0 - sizeof(agl::TexData)];
};
static_assert(sizeof(DrawerTexture) == 0x2d0);

struct Drawable {
    const void* vtable;
    u8 unk_08[0x10];
    const Scene* drawer;
    u8 unk_20[0x90 - 0x20];
    MaskCache cache;
    u8 unk_a0[0x8];
    DrawerTexture textures[3];  // +0xa8: bound until a patch's own (the texture slots 6, 7 and 8)

    void Precull(const PrecullArgs& a);  // the drawable's virtual pre-cull (vtable +0x38)
    GUEST_REPLACE(draw_deformable_model) void DrawShape(u32 viewIndex, const DrawArgs& args);
};
static_assert(NN_OFFSETOF(Drawable, textures) == 0xa8);
static_assert(NN_OFFSETOF(Drawable, cache) == 0x90);

struct PrecullArgs {
    u32 drawer_view;
    u32 tera_view;
    u32 camera_index;
    const u32* stamp;
    const MaskCamera* camera;
    const CascadeSystem* cascades;
};

void DrawablePrecull(Drawable* d, const PrecullArgs& a);
void ScenePrecull(Scene* scene, const PrecullArgs& a);

}  // namespace tera
