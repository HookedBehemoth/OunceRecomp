#pragma once

#include "agl/agl_DrawContext.h"
#include "gsys/gsys_DrawList.h"
#include "gsys/gsys_JobRecord.h"
#include "gsys/gsys_ModelUnit.h"
#include "gsys/gsys_RenderPassKey.h"
#include "gsys/gsys_RenderQueue.h"
#include "nn/types.h"

// The recording of a render queue's records, on the game's objects: a job's command list (RecordRenderJob) or a pass
// drawn at once (RecordPassInline)
namespace gsys {

struct PassInlineArg;

/// The graphics device object
struct GraphicsDevice {
    u8 reserved00[0x40] = {};
    void* pDefaultCommandBuffer = nullptr;   // +0x40: a job holder's when it records nothing
    u8 reserved48[0x170 - 0x48] = {};
    void* pNvnDevice = nullptr;              // +0x170
};
static_assert(NN_OFFSETOF(GraphicsDevice, pDefaultCommandBuffer) == 0x40);
static_assert(NN_OFFSETOF(GraphicsDevice, pNvnDevice) == 0x170);

/// The manager of the recorders and fences: its count of the command buffers that record now
struct RenderManager {
    u8 reserved000[0xd1c] = {};
    s32 recordingCount = 0;                  // +0xd1c
};
static_assert(NN_OFFSETOF(RenderManager, recordingCount) == 0xd1c);

struct RecordOptions {
    static constexpr u8 Flag_MemoryCallback = 1u << 5;

    u8 reserved00[8] = {};
    u8 flags = 0;                            // +0x08
};

/// A job's records of the queue
struct RenderJobRange {
    static constexpr s32 ToEnd = -1;

    s32 start = 0;
    s32 count = 0;
};
static_assert(sizeof(RenderJobRange) == 0x8);

/// The job holder's part that a command list's recording changes
struct RecordingHolder {
    static constexpr u8 Flag_Recording = 1u << 1;

    u8 reserved00[0x09] = {};
    u8 stateFlags = 0;                     // +0x009
    u8 reserved0a[0xd8 - 0x0a] = {};
    void* pCommandBuffer = nullptr;        // +0x0d8: the NVN command buffer
    u8 reservede0[0x148 - 0xe0] = {};
    const char* pName = nullptr;           // +0x148
    u8 reserved150[0x168 - 0x150] = {};
    u8 savedFlags = 0;                     // +0x168: bit 0 the state flag to go back to
    u8 reserved169[7] = {};
    struct RenderCommandList* pList = nullptr;       // +0x170: the list that records
    struct RenderCommandList* pFirstList = nullptr;  // +0x178
    u16 unk180 = 0;                        // +0x180
    u8 reserved182 = 0;
    u8 recordingMode = 0;                  // +0x183
    u8 reserved184[2] = {};
    u8 arenaIndex = 0;                     // +0x186
    u8 reserved187 = 0;
    u8 ownCommandBuffer[8] = {};           // +0x188: its own NVN command buffer
};
static_assert(NN_OFFSETOF(RecordingHolder, pCommandBuffer) == 0x0d8);
static_assert(NN_OFFSETOF(RecordingHolder, pName) == 0x148);
static_assert(NN_OFFSETOF(RecordingHolder, savedFlags) == 0x168);
static_assert(NN_OFFSETOF(RecordingHolder, pList) == 0x170);
static_assert(NN_OFFSETOF(RecordingHolder, recordingMode) == 0x183);
static_assert(NN_OFFSETOF(RecordingHolder, ownCommandBuffer) == 0x188);

/// A command list of the pool
struct RenderCommandList {
    static constexpr u8 Flag_Recorded = 1u << 0;
    static constexpr u8 Flag_Ended = 1u << 1;
    static constexpr u8 Flag_Recording = 1u << 2;
    static constexpr u8 Flag_HasControl = 1u << 3;
    static constexpr u8 Flag_Unk4 = 1u << 4;
    static constexpr u8 Flag_NoMemoryCallback = 1u << 5;

    u8 reserved00[8] = {};
    u64 commandOffset = 0;                 // +0x08: its command memory: in the pool
    u32 unk10 = 0;                         // +0x10
    u32 reserved14 = 0;
    void* pCommandPool = nullptr;    // +0x18
    u64 unk20 = 0;                         // +0x20
    u32 commandSize = 0;                   // +0x28
    u32 commandUsed = 0;                   // +0x2c
    const char* pName = nullptr;           // +0x30
    RecordingHolder* pHolder = nullptr;    // +0x38
    u8* pControl = nullptr;                // +0x40: its control memory
    u32 controlSize = 0;                   // +0x48
    u32 controlUsed = 0;                   // +0x4c
    u64 handle = 0;                        // +0x50
    u8 flags = 0;                          // +0x58
    u8 reserved59[7] = {};
    u64 unk60 = 0;                         // +0x60
    s32 order = 0;                         // +0x68: the job's first record
    u8 arena = 0;                          // +0x6c: where its memory is from
    u8 commandFrame = 0;                   // +0x6d
    u8 controlFrame = 0;                   // +0x6e
    u8 reserved6f[0x80 - 0x6f] = {};
    const u64* pBeginTime = nullptr;       // +0x80: the counters it reports: the GPU's time, then counter 0
    const u64* pBeginCounter = nullptr;    // +0x88
    const u64* pEndCounter = nullptr;      // +0x90
};
static_assert(NN_OFFSETOF(RenderCommandList, commandSize) == 0x28);
static_assert(NN_OFFSETOF(RenderCommandList, pControl) == 0x40);
static_assert(NN_OFFSETOF(RenderCommandList, flags) == 0x58);
static_assert(NN_OFFSETOF(RenderCommandList, order) == 0x68);
static_assert(NN_OFFSETOF(RenderCommandList, pBeginTime) == 0x80);
static_assert(sizeof(RenderCommandList) == 0x98);

/// A frame's command memory of an arena
struct RenderCommandMemory {
    u64 offset = 0;             // +0x00
    u32 unk08 = 0;              // +0x08
    u32 reserved0c = 0;
    void* pPool = nullptr;      // +0x10
    u64 unk18 = 0;              // +0x18
    u32 used = 0;               // +0x20
    u32 free = 0;               // +0x24
};
static_assert(sizeof(RenderCommandMemory) == 0x28);

struct RenderControlMemory {
    u8* pBase = nullptr;        // +0x00
    u32 used = 0;               // +0x08
    u32 free = 0;               // +0x0c
};
static_assert(sizeof(RenderControlMemory) == 0x10);

/// The memory of one recording thread
struct RenderCommandArena {
    u32 commandCount = 0;                      // +0x00
    u32 reserved04 = 0;
    RenderCommandMemory* pCommands = nullptr;  // +0x08: by the pool's frame
    u32 controlCount = 0;                      // +0x10
    u32 reserved14 = 0;
    RenderControlMemory* pControls = nullptr;  // +0x18
    u32 commandSize = 0;                       // +0x20
    u32 controlSize = 0;                       // +0x24

    RenderCommandMemory& GetCommand(u32 frame) const { return pCommands[frame < commandCount ? frame : 0]; }
    RenderControlMemory& GetControl(u32 frame) const { return pControls[frame < controlCount ? frame : 0]; }
};
static_assert(sizeof(RenderCommandArena) == 0x28);

/// A ring of counter reports (its entries 0x28 bytes, their address first)
struct RenderReportRing {
    struct Entry {
        u64 address = 0;
        u8 reserved08[0x20] = {};
    };

    u32 count = 0;               // +0x00
    u32 reserved04 = 0;
    Entry* pEntries = nullptr;   // +0x08
    u32 next = 0;                // +0x10
    u32 reserved14 = 0;

    const u64* Take();
};
static_assert(sizeof(RenderReportRing) == 0x18);

struct RenderReports {
    u8 reserved00[8] = {};
    RenderReportRing beginTime;       // +0x08
    RenderReportRing beginCounter;    // +0x20
    RenderReportRing endCounter;      // +0x38
};
static_assert(sizeof(RenderReports) == 0x50);

/// The frames' command lists of the render jobs
struct RenderCommandPool {
    static constexpr u8 Flag_FreestArena = 1u << 0;     // a list's memory is the arena's with most room
    static constexpr u8 Flag_KeepRecordingMode = 1u << 0;
    static constexpr u8 Flag_NoReports = 1u << 2;

    u8 reserved00[8] = {};
    u8 mutex[0x20] = {};                       // +0x08
    u8 reserved28[0xb8 - 0x28] = {};
    s32 listsTaken = 0;                        // +0xb8
    u32 reservedbc = 0;
    s32 arenaCount = 0;                        // +0xc0
    u32 reservedc4 = 0;
    RenderCommandArena* pArenas = nullptr;     // +0xc8
    u32 listCount = 0;                         // +0xd0
    u32 reservedd4 = 0;
    RenderCommandList* pLists = nullptr;       // +0xd8
    u8 reservede0 = 0;
    u8 commandFrame = 0;                       // +0xe1
    u8 reservede2[2] = {};
    u8 controlFrame = 0;                       // +0xe4
    u8 reservede5[3] = {};
    u8 flags = 0;                              // +0xe8: Flag_FreestArena
    u8 recordFlags = 0;                        // +0xe9: Flag_KeepRecordingMode, Flag_NoReports
    u16 listsPerFrame = 0;                     // +0xea
    u8 reservedec[0x140 - 0xec] = {};
    RenderReports* pReports = nullptr;         // +0x140

    RenderCommandList& GetList(s32 taken) const {
        const u32 index = static_cast<u32>(taken) + static_cast<u32>(listsPerFrame) * commandFrame;
        return pLists[index < listCount ? index : 0];
    }
    RenderCommandArena& GetArena(u32 index) const { return pArenas[index < static_cast<u32>(arenaCount) ? index : 0]; }
    /// The arena whose command memory has most room (255: none has any)
    u8 FindFreestArena() const;
};
static_assert(NN_OFFSETOF(RenderCommandPool, listsTaken) == 0xb8);
static_assert(NN_OFFSETOF(RenderCommandPool, pArenas) == 0xc8);
static_assert(NN_OFFSETOF(RenderCommandPool, pLists) == 0xd8);
static_assert(NN_OFFSETOF(RenderCommandPool, commandFrame) == 0xe1);
static_assert(NN_OFFSETOF(RenderCommandPool, controlFrame) == 0xe4);
static_assert(NN_OFFSETOF(RenderCommandPool, listsPerFrame) == 0xea);
static_assert(NN_OFFSETOF(RenderCommandPool, pReports) == 0x140);

/// A whole LOD's draw of a shape, recorded ahead (0x270 bytes)
struct ShapeLodCommands {
    static constexpr u8 Flag_Valid = 1u << 0;

    u8 reserved00[0x50] = {};
    u64 handle = 0;            // +0x50
    u8 flags = 0;              // +0x58
    u8 reserved59[0x268 - 0x59] = {};
    s32 triangleCount = 0;     // +0x268
    u32 reserved26c = 0;
};
static_assert(NN_OFFSETOF(ShapeLodCommands, triangleCount) == 0x268);
static_assert(sizeof(ShapeLodCommands) == 0x270);

/// What a key's shape delegate is called with
struct PassShapeDraw {
    enum class Phase : u32 { Begin, BeforeItem, AfterItem, End };

    JobContext* pContext = nullptr;          // +0x00
    const SetupShapeItem* pItem = nullptr;   // +0x08: null at the begin and the end
    u32 lod = 0;                             // +0x10
    Phase phase = Phase::Begin;              // +0x14
    s32 count = 0;                           // +0x18
    s32 index = 0;                           // +0x1c: the record; -1 at the begin, the count at the end
};
static_assert(sizeof(PassShapeDraw) == 0x20);

/// Records a job's part of a pass key's records into a command list of the pool; the list joins the queue's lists of
/// the key
void RecordRenderJob(RenderQueue& queue, RecordingHolder& holder, RenderCommandPool& pool, const RenderPassKey& key,
                     JobPass& pass, const RenderJobRange& range, PassInlineArg* pInlineArg);

/// Draws a pass key's records into the holder's command buffer
void RecordPassInline(RenderQueue& queue, RecordingHolder& holder, const RenderPassKey& key, JobPass& pass,
                      const RenderJobRange& range, u32 flags, u32* pOutTriangles, PassInlineArg* pInlineArg);

/// A shape item's draw of a record (its default): the material, then the draw its path flags choose
void DrawShapeItem(const SetupShapeItem& item, JobContext& ctx, u32 lod, u32 drawFlags);

/// The context's blend, colour, depth, stencil and polygon state
void WriteDrawState(const JobContext& ctx);
/// The polygon state of a group's bits (true: it changed)
bool SetGroupBits(JobContext& ctx, u32 bits);

/// A state group's and a state class's state
void BindStateGroup(JobContext& ctx);
void BindStateClass(JobContext& ctx, u8 stateClass);

}  // namespace gsys
