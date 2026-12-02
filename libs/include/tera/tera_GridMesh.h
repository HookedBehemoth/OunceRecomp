#pragma once

#include "nn/types.h"
#include "tera/tera_Height.h"

namespace tera {

// ---- Grid Mesh ----

// The index stream the grid meshes lie on: an NVN buffer with its index type and primitive.
struct IndexBuffer {
    u8 unk_00[0x8];
    u32 index_type;   // +0x08: NVNindexType
    u32 mode;         // +0x0c: NVNdrawPrimitive
    u8 unk_10[0x24];
    u32 index_size;   // +0x34: bytes
    u8 buffer[0x8];   // +0x38: the NVN buffer

    u64 GetBufferAddress() const;
};
static_assert(NN_OFFSETOF(IndexBuffer, index_type) == 0x08);
static_assert(NN_OFFSETOF(IndexBuffer, mode) == 0x0c);
static_assert(NN_OFFSETOF(IndexBuffer, index_size) == 0x34);
static_assert(NN_OFFSETOF(IndexBuffer, buffer) == 0x38);

// A grid patch on the shared vertex and index streams.
// A mesh of the engine's mesh lists.
struct LodMesh;

struct GridMesh {
    // The engine's run-time cast: null when the mesh is no grid mesh
    static GridMesh* CastFrom(LodMesh* mesh);

    virtual ~GridMesh() = default;
    virtual void unk10() {}
    virtual void unk18() {}
    virtual void unk20() {}
    // Draws the whole grid; returns the indices drawn (both draws)
    virtual s32 Draw(agl::JobHolder* job, s32 baseInstance);
    virtual s32 DrawElements(agl::JobHolder* job, s32 firstIndex, s32 count, u32 instances, s32 baseVertex, s32 baseInstance);
    virtual void BeginPrimitiveRestart(agl::JobHolder* job);
    virtual void EndPrimitiveRestart(agl::JobHolder* job);
    virtual void unk48() {}
    virtual void unk50() {}
    virtual void unk58() {}
    virtual u32 GetCellsX() const { return cells_x; }

    u64 vertex_stream;     // +0x08
    IndexBuffer* indices;  // +0x10
    u32 unk_18;
    u32 base_vertex;       // +0x1c
    u32 vertex_count;      // +0x20
    u32 first_index;       // +0x24
    u32 index_count;       // +0x28
    u32 flags;             // +0x2c
    u32 cells_x;           // +0x30
    u32 cells_y;           // +0x34
};
static_assert(NN_OFFSETOF(GridMesh, vertex_stream) == 0x08);
static_assert(NN_OFFSETOF(GridMesh, indices) == 0x10);
static_assert(NN_OFFSETOF(GridMesh, base_vertex) == 0x1c);
static_assert(NN_OFFSETOF(GridMesh, cells_y) == 0x34);
static_assert(sizeof(GridMesh) == 0x38);

extern const s32 kGridDims[45][2];

u32 GridIndexCount(u32 cellsX, u32 cellsY, u32 flags);
// Places grid `grid` (kGridDims) on the streams at the counters and advances them (m: a constructed mesh).
void GridMeshInit(GridMesh* m, u64 vertexStream, IndexBuffer* indexStream, u32 grid, u32* vertexCounter, u32* indexCounter);
void GridWriteVertices(u8* dst, u32 offU, u32 offV, u32 stride, u32 divU, u32 divV, u32 x0, u32 x1, u32 y0, u32 y1,
                       u32 chunk);
void StripIndices(u16* dst, u32 a, u32 b, u32 c, u32 d, u32 flag, u32 base, u32 chunk, u8 lead);
void GridIndices(const GridMesh* m, u16* dst, u32 x0, u32 x1, u32 y0, u32 y1, u32 base);
void GridMeshFill(GridMesh* m, u8* vertices, u16* indices);

// ---- Mask Cache ----

enum class TerrainPass : u8 {
    kMain = 0,
    kDepth = 2,
    kMain2 = 3,
    kAltMeshes = 7,
    kCascade = 8,
};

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
    const agl::DrawContext* ctx;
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

// ---- Shader Options ----

enum class RenderType : u8 {
    kNone = 0,
    kNormal,
    kHiatusX,
    kHiatusY,
};

RenderType RenderTypeOption(const char* modelName, const char* shapeName, u32* bit);
const char* RenderTypeValue(RenderType t);

}  // namespace tera
