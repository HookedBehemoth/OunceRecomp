#pragma once

#include "agl/agl_DrawContext.h"
#include "engine/engine_Boundary.h"
#include "gsys/gsys_VfxDraw.h"
#include "nn/types.h"
#include "nn/util/util_EnumFlags.h"

namespace sead {
class Heap;
}

// The render pipeline's frame start, before its queues are built: the objects it resets. Offsets are the engine's; spans
// nobody reads are reserved.

namespace gsys {

struct VfxQueueSetName;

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

/// VfxViewQueues::flags
enum class VfxViewQueuesFlag : u8 {
    None = 0,
    Changed = 1u << 0,
};
NN_UTIL_ENUM_FLAGS(VfxViewQueuesFlag)

/// A view's vfx queues (0x78 bytes)
struct VfxViewQueues {
    static constexpr s32 TableCount = 6;

    u8 reserved00[8] = {};
    VfxQueueTable tables[TableCount];    // +0x08
    u8 reserved68[0xc] = {};
    VfxViewQueuesFlag flags = VfxViewQueuesFlag::None;  // +0x74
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
    /// Its set-up as the pipeline's procedural unit of the particle passes: the draw's name, the unit of the pipeline's
    /// views, then each pass's shape slot (its name, state class, keys and material state)
    GUEST_REPLACE(vfx_queue_set_create) void Create(sead::Heap* pHeap, const VfxQueueSetName& name);
};
static_assert(NN_OFFSETOF(VfxQueueSet, ppViews) == 0x38);

/// The manager the pipelines draw their effects with, null without one (an engine global; not ported)
VfxManager* GetPipelineVfxManager();

/// What a write of `size` bytes into a storage block needs first (its virtual +0x40; not ported, the default does
/// nothing)
void PrepareStorageBlockWrite(const agl::ShaderStorageBlock& block, u32 size);

}  // namespace gsys
