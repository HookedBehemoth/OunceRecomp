#pragma once

#include "nn/types.h"
#include "tera/tera_Height.h"

namespace tera {

// ---- Grid Mesh ----

// The engine's grid mesh object (its vtable stored by its constructor). Its virtual functions are not ported; the
// destructor stands for them, so the vtable pointer at +0x00 is the compiler's.
struct GridMeshObj {
    virtual ~GridMeshObj() = default;

    u64 vertex_stream;
    u64 index_stream;
    u32 unk_18;
    u32 base_vertex;
    u32 vertex_count;
    u32 first_index;
    u32 index_count;
    u32 flags;
    u32 cells_x;
    u32 cells_y;
};
static_assert(NN_OFFSETOF(GridMeshObj, vertex_stream) == 0x08);
static_assert(NN_OFFSETOF(GridMeshObj, cells_y) == 0x34);
static_assert(sizeof(GridMeshObj) == 0x38);

extern const s32 kGridDims[45][2];

u32 GridIndexCount(u32 cellsX, u32 cellsY, u32 flags);
// Places grid `grid` (kGridDims) on the streams at the counters and advances them (m: a constructed mesh).
void GridMeshInit(GridMeshObj* m, u64 vertexStream, u64 indexStream, u32 grid, u32* vertexCounter, u32* indexCounter);
void GridWriteVertices(u8* dst, u32 offU, u32 offV, u32 stride, u32 divU, u32 divV, u32 x0, u32 x1, u32 y0, u32 y1,
                       u32 chunk);
void StripIndices(u16* dst, u32 a, u32 b, u32 c, u32 d, u32 flag, u32 base, u32 chunk, u8 lead);
void GridIndices(const GridMeshObj* m, u16* dst, u32 x0, u32 x1, u32 y0, u32 y1, u32 base);
void GridMeshFill(GridMeshObj* m, u8* vertices, u16* indices);

// ---- Mask Cache ----

struct CameraSlot {
    u8 unk_000[0x60];
    MaskCamera camera;
    u8 unk_2cc[0x46c - 0x60 - sizeof(MaskCamera)];
    u32 stamp;
    u8 unk_470[0x480 - 0x470];
};
static_assert(sizeof(CameraSlot) == 0x480);
static_assert(NN_OFFSETOF(CameraSlot, stamp) == 0x46c);

struct CameraTable {
    u8 unk_00[0x10];
    u32 count;
    u8 unk_14[0x4];
    const CameraSlot* slots;
};
static_assert(NN_OFFSETOF(CameraTable, slots) == 0x18);

struct MaskCacheArgs {
    MaskCache* cache;
    u32 drawer_view;
    const u8* ctx;
    const CameraTable* cameras;
    u8 workers;
    u32 tls_slot;
    const DeformableList* deformables;
    const gsys::GridOccluder* occluder;
    const GroundStage* stage;
    f32 alt_far;
    const CascadeSystem* cascades;
};

MaskCacheEntry* MaskCacheLookup(const MaskCacheArgs& a);

// ---- Shape Lookup ----

enum class MaterialSlot : u8 {
    kOpaqueNear = 0,
    kOpaqueMiddle = 1,
    kOpaqueFar = 2,
    kZOnly = 3,
    kOpaqueNearDeformable = 4,
    kOpaqueMiddleDeformable = 5,
    kOpaqueFarDeformable = 6,
    kZOnlyDeformable = 7,
};

enum class TerrainPass : u8 {
    kMain = 0,
    kDepth = 2,
    kMain2 = 3,
    kAltMeshes = 7,
    kCascade = 8,
};

struct DrawerUnit {
    u8 unk_0000[0x1264];
    s32 material_slots[8];
};
static_assert(NN_OFFSETOF(DrawerUnit, material_slots) == 0x1264);

// The terrain view a view slot draws
struct ViewSlotEntry {
    s8 view;   // -1: none
    u8 unk_1;
};
static_assert(sizeof(ViewSlotEntry) == 0x2);

struct GraphicsConfig {
    u8 unk_000[0x150];
    u32 view_slot_count;
    u8 unk_154[0x4];
    const ViewSlotEntry* view_slots;
    u8 unk_160[0x25c - 0x160];
    u8 flags;
};
static_assert(NN_OFFSETOF(GraphicsConfig, view_slots) == 0x158);
static_assert(NN_OFFSETOF(GraphicsConfig, flags) == 0x25c);

struct DrawOverride {
    u8 unk_00[0x10];
    u8 flags;
    u8 unk_11[0x58 - 0x11];
    u32 mode;
};
static_assert(NN_OFFSETOF(DrawOverride, mode) == 0x58);

struct DrawGlobals {
    u8 unk_000[0x68];
    const GraphicsConfig* config;
    u8 unk_070[0x90 - 0x70];
    u8 busy;
    u8 unk_091[0x200 - 0x91];
    u32 draw_off;
    u8 unk_204[0xa40 - 0x204];
    const DrawOverride* override_;
    u8 unk_a48[0xaa8 - 0xa48];
    u32 flags;
};
static_assert(NN_OFFSETOF(DrawGlobals, busy) == 0x90);
static_assert(NN_OFFSETOF(DrawGlobals, draw_off) == 0x200);
static_assert(NN_OFFSETOF(DrawGlobals, override_) == 0xa40);
static_assert(NN_OFFSETOF(DrawGlobals, flags) == 0xaa8);

struct ShapeUnit {
    u8 unk_00[0x1a];
    u16 material_index;
    u8 unk_1c[0x68 - 0x1c];
    const void* const* res;
};
static_assert(NN_OFFSETOF(ShapeUnit, res) == 0x68);

struct DrawContext {
    u8 unk_00[0x39];
    u8 pass;
};
static_assert(NN_OFFSETOF(DrawContext, pass) == 0x39);

struct ShapeLookupResult {
    DrawView* view;
    void* meshes[6];
    void* stage;
    MaterialSlot material;
    const char* name;
    u8 pass;
};

bool ShapeLookup(const Drawer& s, const DrawerUnit& unit, u32 viewIndex, const DrawContext& ctx, const ShapeUnit& shape,
                 const DrawGlobals& g, void* const* altMeshes, ShapeLookupResult* out);

enum class RenderType : u8 {
    kNone = 0,
    kNormal,
    kHiatusX,
    kHiatusY,
};

RenderType RenderTypeOption(const char* modelName, const char* shapeName, u32* bit);
const char* RenderTypeValue(RenderType t);

}  // namespace tera
