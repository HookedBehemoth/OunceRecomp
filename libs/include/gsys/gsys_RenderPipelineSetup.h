#pragma once

#include "agl/agl_DrawContext.h"
#include "gsys/gsys_VfxDraw.h"
#include "nn/os/os_Mutex.h"
#include "nn/types.h"

// The render pipeline's frame start, before its queues are built: the objects it resets. Offsets are the engine's; spans
// nobody reads are reserved.

namespace gsys {

/// A record of a view's vfx queues and what it belongs to
struct VfxQueueOwner {
    u8 reserved00[0x18] = {};
    u16 kind = 0;                        // +0x18: VfxQueueKind
};
struct VfxQueueRecord {
    u8 reserved00[8] = {};
    u32 count = 0;                       // +0x08
    u8 reserved0c[4] = {};
    const VfxQueueOwner* pOwner = nullptr;   // +0x10
};
static_assert(NN_OFFSETOF(VfxQueueOwner, kind) == 0x18);
static_assert(NN_OFFSETOF(VfxQueueRecord, pOwner) == 0x10);

struct VfxQueueTable {
    VfxQueueRecord* const* ppRecords = nullptr;
    u16 count = 0;
    u8 reserved0a[6] = {};
};

/// A view's vfx queues (0x78 bytes)
struct VfxViewQueues {
    static constexpr s32 TableCount = 6;
    static constexpr u8 Flag_Changed = 1u << 0;

    u8 reserved00[8] = {};
    VfxQueueTable tables[TableCount];    // +0x08
    u8 reserved68[0xc] = {};
    u8 flags = 0;                        // +0x74
    u8 reserved75[3] = {};

    /// The first record of the kind in each table is emptied.
    void Clear(u16 kind);
};
static_assert(sizeof(VfxViewQueues) == 0x78);
static_assert(NN_OFFSETOF(VfxViewQueues, tables) == 0x08);
static_assert(NN_OFFSETOF(VfxViewQueues, flags) == 0x74);

/// The pipeline's vfx queues
struct VfxQueueSet {
    u8 reserved00[0x38] = {};
    VfxViewQueues* const* ppViews = nullptr;   // +0x38: the views' array

    /// Empties the view's queues of the draw methods that have no emitter in its groups (or that are off).
    void ClearUnused(const VfxDrawView& view);
};
static_assert(NN_OFFSETOF(VfxQueueSet, ppViews) == 0x38);

/// The manager the pipelines draw their effects with, null without one (an engine global; not ported)
VfxManager* GetPipelineVfxManager();

/// A model of the list
struct PipelineModel {
    u8 reserved00[0x60] = {};
    u8 isActive = 0;                     // +0x60: 1
};
static_assert(NN_OFFSETOF(PipelineModel, isActive) == 0x60);

/// A node of the list of names waiting to be found
struct PipelineNameNode {
    PipelineNameNode* pPrev = nullptr;
    PipelineNameNode* pNext = nullptr;   // +0x08
};

/// A name of the pipeline to find (engine class; its node lies nodeOffset into it)
struct PipelineNameRef {
    /// Looks the name up (engine function, not ported).
    void Resolve();
};

/// The pipeline's models (pipeline +0x3310)
struct PipelineModelList {
    static constexpr u32 State_ListChanged = 1u << 0;
    static constexpr u32 State_Requested = 1u << 5;     // a request of the frame before
    static constexpr u32 State_KeepCount = 1u << 10;
    static constexpr u8 Request_Frame = 1u << 0;
    static constexpr u16 Names_Waiting = 1u << 0;

    u8 reserved000[0x28] = {};
    s32 modelCount = 0;                  // +0x028
    u8 reserved02c[4] = {};
    PipelineModel* const* ppModels = nullptr;   // +0x030
    u8 reserved038[0x38] = {};
    PipelineNameNode names;              // +0x070: a circular list, this its end
    u8 reserved080[4] = {};
    s32 nodeOffset = 0;                  // +0x084
    nn::os::MutexType nameMutex;         // +0x088
    u8 reserved0a8[4] = {};
    u16 nameFlags = 0;                   // +0x0ac: Names_*
    u8 reserved0ae[0x1c2] = {};
    u32 state = 0;                       // +0x270: State_*
    u8 requests = 0;                     // +0x274: Request_*
    u8 reserved275[0xb] = {};
    s32 activeCount = 0;                 // +0x280
    s32 activeCapacity = 0;              // +0x284
    PipelineModel** ppActive = nullptr;  // +0x288: the active models
    u8 reserved290[0x24] = {};
    s32 unk2b4 = 0;                      // +0x2b4: the frame's counters
    s32 unk2b8 = 0;                      // +0x2b8
    s32 unk2bc = 0;                      // +0x2bc
    s32 unk2c0 = 0;                      // +0x2c0
    u8 reserved2c4[4] = {};
    u32* pBlockCount = nullptr;          // +0x2c8: the first storage block's data (its count first); null: none
    u8* pBlockData = nullptr;            // +0x2d0: the second's

    /// The frame's start: the active models listed again when the list changed, the counters, the waiting names.
    void BeginFrame();

private:
    void ListActiveModels();
    void ResolveNames();
};
static_assert(NN_OFFSETOF(PipelineModelList, ppModels) == 0x30);
static_assert(NN_OFFSETOF(PipelineModelList, names) == 0x70);
static_assert(NN_OFFSETOF(PipelineModelList, nodeOffset) == 0x84);
static_assert(NN_OFFSETOF(PipelineModelList, nameMutex) == 0x88);
static_assert(NN_OFFSETOF(PipelineModelList, nameFlags) == 0xac);
static_assert(NN_OFFSETOF(PipelineModelList, state) == 0x270);
static_assert(NN_OFFSETOF(PipelineModelList, ppActive) == 0x288);
static_assert(NN_OFFSETOF(PipelineModelList, unk2b4) == 0x2b4);
static_assert(NN_OFFSETOF(PipelineModelList, pBlockCount) == 0x2c8);

/// What a write of `size` bytes into a storage block needs first (its virtual +0x40; not ported, the default does
/// nothing)
void PrepareStorageBlockWrite(const agl::ShaderStorageBlock& block, u32 size);

}  // namespace gsys
