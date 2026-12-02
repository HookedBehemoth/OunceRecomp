#pragma once

#include "agl/agl_DrawContext.h"
#include "agl/agl_GPUMemBlock.h"
#include "nn/os/os_Mutex.h"
#include "sead/sead_Buffer.h"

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
    u32 unk00 = 0;
    u32 unk04 = 1;
    u32 unk08[2] = {0, 0};
    s32 unk10[2] = {-1, -1};
    u32 unk18[2] = {0, 0};
    u8 unk20 = 0;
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

/// What the shaders read of a cell
struct LightProbeCellData {
    u32 unk00 = 0;
    u32 unk04 = 1;
    u64 unk08 = 0;
};
static_assert(sizeof(LightProbeCellData) == 0x10);

/// A node of the GPU's (an empty one)
struct LightProbeNodeData {
    nn::util::Float4 unk00 = {0.0f, 0.0f, 0.0f, 0.0f};
    nn::util::Float4 unk10 = {0.0f, 0.0f, 0.0f, 1.0f};
};
static_assert(sizeof(LightProbeNodeData) == 0x20);

struct LightProbeData {
    u8 unk00[0x80];
};

/// A load request (contents not typed here)
struct LightProbeRequest {
    u64 unk00[3];
};
static_assert(sizeof(LightProbeRequest) == 0x18);

/// The header the shaders read, from the probes' file
struct LightProbeHeader {
    u8 unk00[0x20];
    s32 cellCounts[3];                // +0x20
    u8 unk2c[0x14];
};
static_assert(sizeof(LightProbeHeader) == 0x40);

/// The probes' file (meta.bkprmb) as it is parsed
struct LightProbeMeta {
    u8 unk000[4];
    s32 levelCount;                   // +0x004
    u8 unk008[0x150 - 8];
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

/// The light probes' memory for the GPU: one block of memory, split into five storage blocks. The shaders reach them
/// through stored addresses.
struct LightProbeStorage {
    static constexpr u8 Flag_Created = 1u << 0;

    u8 reserved000[8];
    s32 unk008;                                  // +0x008: 0
    u8 flags;                                    // +0x00c
    u8 reserved00d[3];
    LightProbeSizes sizes;                       // +0x010
    LightProbeHeader header;                     // +0x020
    s32 levelCount;                              // +0x060
    u8 reserved064[4];
    sead::Buffer<LightProbeLevel> levels;        // +0x068
    sead::Buffer<LightProbeCellData> cells;      // +0x078
    u8 reserved088[0xa8 - 0x88];
    agl::ShaderStorageBlock sizeBlock;           // +0x0a8
    agl::ShaderStorageBlock headerBlock;         // +0x138
    agl::ShaderStorageBlock cellBlock;           // +0x1c8: two copies
    agl::ShaderStorageBlock nodeBlock;           // +0x258
    agl::ShaderStorageBlock probeBlock;          // +0x2e8
    nn::os::MutexType requestMutex;              // +0x378
    LightProbeQueue<LightProbeRequest> requests;   // +0x398
    const LightProbeMeta* pMeta;                 // +0x3b0

    /// False when it was made before, and (all undone) when there is no memory or a count is 0
    bool Create(const LightProbeStorageSetup& setup, sead::Heap* pHeap);
    /// Undoes Create (f_8093e230; not ported)
    void Finalize();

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

}  // namespace gsys
