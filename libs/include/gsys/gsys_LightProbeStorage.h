#pragma once

#include "agl/agl_DrawContext.h"
#include "agl/agl_GPUMemBlock.h"
#include "engine/engine_Boundary.h"
#include "nn/os/os_Mutex.h"
#include "sead/sead_Buffer.h"
#include "nn/util/util_EnumFlags.h"

namespace sead {
class Heap;
}

namespace gsys {

/// A queue in a ring of fixed size
template <typename T>
struct LightProbeQueue {
    T* pItems = nullptr;   // +0x00
    s32 capacity = 0;      // +0x08
    s32 head = 0;          // +0x0c
    s32 count = 0;         // +0x10

    void SetBuffer(T* pBuffer, s32 size) {
        pItems = pBuffer;
        capacity = size;
        head = 0;
        count = 0;
    }
    /// The item `i` places after the head
    T& At(s32 i) const {
        s32 index = head + i;
        if (index >= capacity) index -= capacity;
        return pItems[index];
    }
    /// The head taken off
    void Pop() {
        s32 next = head + 1;
        if (next >= capacity) next -= capacity;
        head = next;
        count -= 1;
    }
    /// Dropped when the queue is full
    void Push(const T& item) {
        if (count >= capacity) return;
        s32 index = head + count;
        count += 1;
        if (index >= capacity) index -= capacity;
        pItems[index] = item;
    }
};
static_assert(sizeof(LightProbeQueue<s32>) == 0x18);

/// The places of one kind that are free: the first elements of them
struct LightProbeFreePlaces {
    LightProbeFreePlaces() { nn::os::InitializeMutex(&mutex, true, 0); }

    nn::os::MutexType mutex;        // +0x00
    LightProbeQueue<s32> places;    // +0x20
};
static_assert(sizeof(LightProbeFreePlaces) == 0x38);

/// A cell of a level (meaning of the words U)
struct LightProbeCell {
    u32 reserved00 = 0;
    u32 unk04 = 1;
    u32 unk08[2] = {0, 0};
    s32 unk10[2] = {-1, -1};
    u32 unk18[2] = {0, 0};
    u8 reserved20 = 0;
};
static_assert(sizeof(LightProbeCell) == 0x24);

/// A level of detail: how many cells can be loaded in it, and how much of the two storages each takes
struct LightProbeLevel {
    u32 probesPerCell = 0;            // +0x00
    u32 nodesPerCell = 0;             // +0x04
    s32 cellCapacity = 0;             // +0x08
    u32 firstProbe = 0;               // +0x0c
    u32 firstNode = 0;                // +0x10
    LightProbeFreePlaces probes;      // +0x18
    LightProbeFreePlaces nodes;       // +0x50
    sead::Buffer<LightProbeCell> cells{0, 0, nullptr};   // +0x88
};
static_assert(NN_OFFSETOF(LightProbeLevel, probes) == 0x18);
static_assert(NN_OFFSETOF(LightProbeLevel, nodes) == 0x50);
static_assert(NN_OFFSETOF(LightProbeLevel, cells) == 0x88);
static_assert(sizeof(LightProbeLevel) == 0x98);

/// What the shaders read of a cell: where its nodes and probes lie in the storage
struct LightProbeCellData {
    s32 firstNode = 0;    // +0x00
    u32 unk04 = 1;        // +0x04: the cell file's +0x1c
    s32 firstProbe = 0;   // +0x08
    u32 probeCount = 0;   // +0x0c
};
static_assert(sizeof(LightProbeCellData) == 0x10);

/// A node of the GPU's (as made: an empty one)
struct LightProbeNodeData {
    s16 unk00[8] = {};
    u64 unk10 = 0;
    u32 unk18 = 0;
    f32 unk1c = 1.0f;
};
static_assert(sizeof(LightProbeNodeData) == 0x20);

struct LightProbeData {
    u8 reserved00[0x80];
};

/// A node as a cell's file holds it
struct LightProbeFileNode {
    s32 unk00[8];   // (each the GPU's 16 bits)
    u64 unk20;
    u32 unk28;
    f32 unk2c;
};
static_assert(sizeof(LightProbeFileNode) == 0x30);

/// A cell's file (bkprb) as it is parsed
struct LightProbeFile {
    u8 reserved00[0x1c];
    u32 reserved1c;                     // +0x1c
    s32 nodeCount;                      // +0x20
    u8 reserved24[4];
    const LightProbeFileNode* pNodes;   // +0x28
    s32 probeCount;                     // +0x30
    u8 reserved34[4];
    const LightProbeData* pProbes;      // +0x38
};
static_assert(NN_OFFSETOF(LightProbeFile, pProbes) == 0x38);

/// A cell's places given back: free again once its frames have passed (the GPU may still read them)
struct LightProbeRequest {
    s32 delay;        // +0x00: frames left
    s32 level;        // +0x04
    s32 firstProbe;   // +0x08
    s32 firstNode;    // +0x0c
    u64 reserved10;
};
static_assert(sizeof(LightProbeRequest) == 0x18);

/// The header the shaders read, from the probes' file
struct LightProbeHeader {
    u8 reserved00[0x20];
    s32 cellCounts[3];                // +0x20
    u8 reserved2c[0x14];
};
static_assert(sizeof(LightProbeHeader) == 0x40);

/// The probes' file (meta.bkprmb) as it is parsed
struct LightProbeMeta {
    u8 reserved000[4];
    s32 levelCount;                   // +0x004
    u8 reserved008[0x150 - 8];
    LightProbeHeader header;          // +0x150
};
static_assert(NN_OFFSETOF(LightProbeMeta, header) == 0x150);

struct LightProbeStorageSetup {
    static constexpr s32 MaxLevels = 7;

    struct Level {
        u32 probesPerCell;
        u32 nodesPerCell;
        s32 cellCapacity;
    };
    Level levels[MaxLevels];          // +0x00
    u8 reserved54[4];
    const LightProbeMeta* pMeta;      // +0x58
    s32 requestCapacity;              // +0x60
};
static_assert(NN_OFFSETOF(LightProbeStorageSetup, pMeta) == 0x58);

/// The sizes of the elements
struct LightProbeSizes {
    u32 cell;
    u32 node;
    u32 probe;
    u32 unk0c;                        // not set by Create
};

/// LightProbeStorage::flags
enum class LightProbeStorageFlag : u8 {
    None = 0,
    Created = 1u << 0,
};
NN_UTIL_ENUM_FLAGS(LightProbeStorageFlag)

/// The light probes' memory for the GPU: one block of memory, split into five storage blocks. The shaders reach them
/// through stored addresses.
struct LightProbeStorage {
    u8 reserved000[8];
    s32 referenceCount;                          // +0x008: the holders (ProbeManager's); 0 once made
    LightProbeStorageFlag flags = LightProbeStorageFlag::None;  // +0x00c
    u8 reserved00d[3];
    LightProbeSizes sizes;                       // +0x010
    LightProbeHeader header;                     // +0x020
    s32 levelCount;                              // +0x060
    u8 reserved064[4];
    sead::Buffer<LightProbeLevel> levels;        // +0x068
    sead::Buffer<LightProbeCellData> cells;      // +0x078
    nn::os::MutexType cellMutex;                 // +0x088: the cells' (made by the constructor)
    agl::ShaderStorageBlock sizeBlock;           // +0x0a8
    agl::ShaderStorageBlock headerBlock;         // +0x138
    agl::ShaderStorageBlock cellBlock;           // +0x1c8: two copies
    agl::ShaderStorageBlock nodeBlock;           // +0x258
    agl::ShaderStorageBlock probeBlock;          // +0x2e8
    nn::os::MutexType requestMutex;              // +0x378
    LightProbeQueue<LightProbeRequest> requests;   // +0x398
    const LightProbeMeta* pMeta;                 // +0x3b0

    /// False when it was made before, and (all undone) when there is no memory or a count is 0
    GUEST_REPLACE(gpu_calc_block_create) bool Create(const LightProbeStorageSetup& setup, sead::Heap* pHeap);
    /// Undoes Create: the levels' arrays, the requests, the memory and the cells given back, the made flag cleared
    GUEST_CALL(gpu_calc_block_finalize) void Finalize();
    /// A frame's start: the requests a frame older, the places of those due given back (the probes' thread told of
    /// each), the cells into the other copy of their block
    GUEST_REPLACE(probe_calc_stream_write) void Update();
    /// A loaded cell's probes and nodes into their places (the probes' thread; the second argument unused)
    GUEST_REPLACE(probe_bake_records_write) void WriteCell(const LightProbeFile* pUnused, const LightProbeCellData& cell,
                                                           const LightProbeFile& file);

private:
    bool CreateAll(const LightProbeStorageSetup& setup, sead::Heap* pHeap);
    bool CreateLevels(const LightProbeStorageSetup& setup, sead::Heap* pHeap);
    bool CreateRequests(s32 capacity, sead::Heap* pHeap);
    bool CreateCells(sead::Heap* pHeap);
    void CreateFreePlaces(sead::Heap* pHeap);
    bool CreateBlocks(sead::Heap* pHeap);
    void WriteBlocks();
    s32 GetCellCount() const { return header.cellCounts[1] * header.cellCounts[0] * header.cellCounts[2]; }
    u32 GetProbeCount() const;
    u32 GetNodeCount() const;
};
static_assert(NN_OFFSETOF(LightProbeStorage, sizes) == 0x010);
static_assert(NN_OFFSETOF(LightProbeStorage, header) == 0x020);
static_assert(NN_OFFSETOF(LightProbeStorage, levels) == 0x068);
static_assert(NN_OFFSETOF(LightProbeStorage, sizeBlock) == 0x0a8);
static_assert(NN_OFFSETOF(LightProbeStorage, nodeBlock) == 0x258);
static_assert(NN_OFFSETOF(LightProbeStorage, requestMutex) == 0x378);
static_assert(NN_OFFSETOF(LightProbeStorage, requests) == 0x398);
static_assert(NN_OFFSETOF(LightProbeStorage, pMeta) == 0x3b0);
static_assert(sizeof(LightProbeStorage) == 0x3b8);

/// The scene's storage (f_80c5c450's; a ProbeManager without a storage of its own names this one's blocks)
__attribute__((weak)) extern LightProbeStorage* const s_pLightProbeStorage;

}  // namespace gsys
