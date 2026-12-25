#pragma once

#include "nn/os/os_Mutex.h"
#include "agl/agl_GPUMemBlock.h"
#include "engine/engine_Boundary.h"
#include "nn/gfx/gfx_CommandList.h"
#include "nn/gfx/gfx_NvnObject.h"
#include "nn/types.h"
#include "nn/util/util_EnumFlags.h"

namespace sead {
class Heap;
}

namespace gsys {
struct GpuTimestampSet;
}

namespace agl {

namespace detail {
class MemoryPool;
}

struct DrawHolder;
struct GPUMemAddress;
struct JobHolder;
struct RenderDLBufferArg;

namespace lyr {

struct Layer;

/// A command list's flags
enum class CommandListFlag : u8 {
    None = 0,
    HasCommands = 1u << 0,
    Ended = 1u << 1,
    Recording = 1u << 2,
    HasControlMemory = 1u << 3,
    Kind = 1u << 4,              // a compute list, or one of a kind other than 0
    NoCommandCallback = 1u << 5,
};
NN_UTIL_ENUM_FLAGS(CommandListFlag)

/// A command list: its command memory in a pool, its control memory, its holder while it records, what it recorded
/// (0x60 bytes)
struct CommandList {
    using Flag = CommandListFlag;

    /// Ends recording on its holder's command buffer, flushes if cached, and returns bytes used (f_80c4df80)
    GUEST_REPLACE(list_end_commands) u32 EndRecordedCommands();
    /// Begins recording a list of the kind on its holder's own command buffer, without a label
    bool BeginImmediate(const nn::gfx::CommandListInfo& info);
    /// Begins recording into the bank's memory from its start, the size's low word (none without a pool), without a
    /// label; first, when asked, the CPU's cached copy of that memory is dropped if the pool is CPU-cached
    GUEST_REPLACE(shape_list_build_vertex_scratch) bool BeginInMemory(const GPUMemAddress& memory, u64 size, bool invalidate);
    /// BeginInMemory's memory step, without the begin: the bank's memory from its start, the size's low word (none
    /// without a pool), its CPU-cached copy dropped first when asked
    void SetMemory(const GPUMemAddress& memory, u64 size, bool invalidate);
    /// The block's memory from its start for good, the size (none without a pool), none of it used yet; the first flag
    /// whether it has control memory, the second cleared (f_80c4d610)
    void TakeMemory(const GPUMemAddress& memory, u32 size);

    const void* pVtable = nullptr; // +0x00: OwnControlList's (the recorder's lists: unknown)
    u64 commandOffset = 0;         // +0x08: in the pool
    u32 poolSerial = 0;            // +0x10: of the pool
    u8 reserved14[4] = {};
    detail::MemoryPool* pCommandPool = nullptr;  // +0x18
    u64 memoryBlock = 0;           // +0x20: the GPUMemBlockBase the memory is of
    u32 commandSize = 0;           // +0x28
    u32 commandUsed = 0;           // +0x2c
    const void* pName = nullptr;   // +0x30
    DrawHolder* pHolder = nullptr; // +0x38
    u8* pControlMemory = nullptr;  // +0x40
    u32 controlSize = 0;           // +0x48
    u32 controlUsed = 0;           // +0x4c
    nn::gfx::CommandListRef recorded;   // +0x50: what was recorded (none: nothing yet)
    Flag flags = Flag::None;       // +0x58
    u8 reserved59[7] = {};
};
static_assert(NN_OFFSETOF(CommandList, commandOffset) == 0x08);
static_assert(NN_OFFSETOF(CommandList, pCommandPool) == 0x18);
static_assert(NN_OFFSETOF(CommandList, commandSize) == 0x28);
static_assert(NN_OFFSETOF(CommandList, pName) == 0x30);
static_assert(NN_OFFSETOF(CommandList, pControlMemory) == 0x40);
static_assert(NN_OFFSETOF(CommandList, recorded) == 0x50);
static_assert(NN_OFFSETOF(CommandList, flags) == 0x58);
static_assert(sizeof(CommandList) == 0x60);

/// A command list with its own control memory behind it, named "untitled" (0x268 bytes): a shape LOD's draw recorded
/// ahead (shape_resource_init_from_fshp makes them), or a list on the stack that measures a draw
struct OwnControlList : CommandList {
    static constexpr u32 ControlSize = 0x200;

    /// Zeroed, its control memory its own (the image's vtable and name)
    OwnControlList();

    u8 controlMemory[ControlSize] = {};   // +0x060
    u64 unk260 = 0;                       // +0x260: zeroed with the control memory
};
static_assert(NN_OFFSETOF(OwnControlList, controlMemory) == 0x60);
static_assert(sizeof(OwnControlList) == 0x268);

/// The render manager's copy list (0x168 bytes): a command list with less control memory of its own, which the manager
/// names "CopyDisplayList"
struct CopyList : CommandList {
    static constexpr u32 ControlSize = 0x100;

    /// Zeroed, its control memory its own (the image's vtable, "untitled")
    CopyList();

    u8 controlMemory[ControlSize] = {};   // +0x060
    u64 reserved160 = 0;                  // +0x160: zeroed with the control memory
};
static_assert(NN_OFFSETOF(CopyList, controlMemory) == 0x60);
static_assert(sizeof(CopyList) == 0x168);

/// A list a worker thread recorded for a layer, or a step of one
struct LayerList : CommandList {
    /// Zeroed, named "untitled" (the image's vtable), its ticks the system's (the recorder makes them so)
    LayerList();
    /// What another list recorded (the display's copy of it)
    void CopyRecorded(const LayerList& list);

    Layer* pLayer = nullptr;       // +0x60
    s32 sortKey = 0;               // +0x68
    u8 memoryIndex = 0;            // +0x6c: the recorder's memory the list is in
    u8 commandBank = 0;            // +0x6d
    u8 controlBank = 0;            // +0x6e
    u8 reserved6f = 0;
    u64 ticks[2] = {};             // +0x70: the system's tick, both set when the list is made
    const u64* pReports[3] = {};   // +0x80: the GPU addresses of the counters' reports (begin, begin, end)
};
static_assert(NN_OFFSETOF(LayerList, pLayer) == 0x60);
static_assert(NN_OFFSETOF(LayerList, sortKey) == 0x68);
static_assert(NN_OFFSETOF(LayerList, memoryIndex) == 0x6c);
static_assert(NN_OFFSETOF(LayerList, ticks) == 0x70);
static_assert(NN_OFFSETOF(LayerList, pReports) == 0x80);
static_assert(sizeof(LayerList) == 0x98);

/// Where the lists of one worker get their memory from
struct ListMemory {
    static constexpr u32 MaxCommandSize = 0x2000000;

    struct CommandBank {
        u64 offset = 0;         // +0x00: in the pool
        u32 poolSerial = 0;     // +0x08: of the pool
        u8 reserved0c[4] = {};
        detail::MemoryPool* pPool = nullptr;  // +0x10
        const GPUMemBlockBase* pBlock = nullptr;   // +0x18: the recorder's block the bank is of
        s32 used = 0;           // +0x20
        u32 free = 0;           // +0x24: 0 while a list records into it
    };
    static_assert(sizeof(CommandBank) == 0x28);
    struct ControlBank {
        u8* pMemory = nullptr;  // +0x0
        s32 used = 0;           // +0x8
        u32 free = 0;           // +0xc
    };
    static_assert(sizeof(ControlBank) == 0x10);

    u32 commandBankCount = 0;             // +0x00: an index at or past it takes bank 0
    u8 reserved04[4] = {};
    CommandBank* pCommandBanks = nullptr; // +0x08
    u32 controlBankCount = 0;             // +0x10
    u8 reserved14[4] = {};
    ControlBank* pControlBanks = nullptr; // +0x18
    u32 commandSize = 0;                  // +0x20: of a bank
    u32 controlSize = 0;                  // +0x24
};
static_assert(sizeof(ListMemory) == 0x28);

/// A list recorder's flags
enum class ListRecorderFlag : u8 {
    None = 0,
    MostFreeMemory = 1u << 0,
};
NN_UTIL_ENUM_FLAGS(ListRecorderFlag)

/// A list recorder's options
enum class ListRecorderOption : u8 {
    None = 0,
    KeepRecordingMode = 1u << 0,
    NoReports = 1u << 2,
};
NN_UTIL_ENUM_FLAGS(ListRecorderOption)

/// Makes the lists of a frame's layers and compute work: agl::lyr::RenderDLBuffer, their command memory (0x158 bytes)
struct ListRecorder {
    using Flag = ListRecorderFlag;
    using Option = ListRecorderOption;

    u8 reserved000[8] = {};
    nn::os::MutexType mutex;             // +0x008
    /// The lists' command memory ("agl::lyr::RenderDLBuffer", in the first), the banks taken from the two in turn when
    /// the second has some
    GPUMemBlockBase commandBlocks[2];    // +0x028
    u8* pControlMemory[2] = {};          // +0x0a8: the lists' control memory, the second's past the first's end
    u32 nextList = 0;                    // +0x0b8
    u8 reserved0bc[4] = {};
    s32 memoryCount = 0;                 // +0x0c0
    u8 reserved0c4[4] = {};
    ListMemory* pMemories = nullptr;     // +0x0c8
    u32 listCount = 0;                   // +0x0d0: an index at or past it takes list 0
    u8 reserved0d4[4] = {};
    LayerList* pLists = nullptr;         // +0x0d8
    u8 commandBankCount = 0;             // +0x0e0: of each memory (the lists' copies)
    u8 commandBank = 0;                  // +0x0e1: this frame's
    u8 lastCommandBank = 0;              // +0x0e2: the last frame's
    u8 controlBankCount = 0;             // +0x0e3: of each memory
    u8 controlBank = 0;                  // +0x0e4
    u8 lastControlBank = 0;              // +0x0e5
    u16 lastListCount = 0;               // +0x0e6: the last frame's lists
    Flag flags = Flag::None;             // +0x0e8
    Option options = Option::None;       // +0x0e9
    u16 listsPerFrame = 0;               // +0x0ea
    u16 mostLists = 0;                   // +0x0ec: the most of a frame
    u8 reserved0ee[2] = {};
    u64 commandSize = 0;                 // +0x0f0: a bank's (a multiple of 4)
    u64 controlSize = 0;                 // +0x0f8: a bank's (a multiple of 8)
    u64 commandMemorySize = 0;           // +0x100: all the memories' banks'
    u64 controlMemorySize = 0;           // +0x108
    u64 commandUsed = 0;                 // +0x110: the last frame's banks'
    u64 controlUsed = 0;                 // +0x118
    u64 mostCommandUsed = 0;             // +0x120: the most of a frame
    u64 mostControlUsed = 0;             // +0x128
    u64 mostBankCommandUsed = 0;         // +0x130: the most of a bank
    u64 mostBankControlUsed = 0;         // +0x138
    gsys::GpuTimestampSet* pReports = nullptr;   // +0x140: the lists' time stamps, with a time stamp heap
    s32 timestampListCount = 0;          // +0x148: listsPerFrame, with a time stamp heap
    u8 reserved14c[4] = {};
    LayerList* pTimestampLists = nullptr;   // +0x150: lists made on the time stamp heap

    /// Made in its memory (render_dl_buffer_construct)
    GUEST_CALL(render_dl_buffer_construct) void Construct();
    /// Its memories (the argument's entries) and their banks (its copies of each), their command memory (4 copies of a
    /// quarter, "agl::lyr::RenderDLBuffer") and control memory from the heap (null: the thread's), each bank placed in
    /// turn; listsPerFrame times the copies lists; with a time stamp heap, listsPerFrame lists more and the time stamps
    /// of all on it (agl_render_dl_buffer)
    GUEST_REPLACE(agl_render_dl_buffer) void Initialize(const RenderDLBufferArg& arg, sead::Heap* pHeap, sead::Heap* pTimestampHeap);
    /// Before a frame's lists: the banks' statistics, the next bank when it turns, the time stamp lists' copies of the
    /// lists of the bank turned to, the lists and the bank's memory taken from their starts. What the bank turned to recorded two frames
    /// ago is let go of: a frame may record fewer lists than it holds
    GUEST_REPLACE(list_recorder_reset) void Reset(bool turns);
    /// Ended and given back (render_dl_buffer_delete, its table's slot 1)
    GUEST_CALL(render_dl_buffer_delete) void Delete();

    struct BeginInfo {
        const void* pName = nullptr;
        s32 sortKey = 0;
        bool setsLabel = false;   // the list's name becomes the holder's label
        const void* pPassKey = nullptr;   // a render job's list: its pass's key
        u32 kind = 0;             // not 0: CommandListFlag::Kind; 2, 3: the recording mode 1, 2
        bool isCompute = false;   // a compute list (DriverQueues::BeginList): no profiler name, other recording modes
        bool isHead = false;      // a head list of the queues (GPU_LIST_HEAD)
    };
    /// The frame's next list, recorded by the holder (layer_list_record_b); its index
    s32 Begin(DrawHolder& holder, const BeginInfo& info);
    /// Ends the list and gives what it did not use back (layer_list_end_b)
    GUEST_REPLACE(layer_list_end_b) LayerList& End(DrawHolder& holder, s32 index);

    LayerList& GetList(s32 index) {
        const u32 slot = commandBank * static_cast<u32>(listsPerFrame) + static_cast<u32>(index);
        return pLists[slot < listCount ? slot : 0u];
    }
    u32 FindMostFreeMemory() const;
};
static_assert(NN_OFFSETOF(ListRecorder, mutex) == 0x8);
static_assert(NN_OFFSETOF(ListRecorder, commandBlocks) == 0x28);
static_assert(NN_OFFSETOF(ListRecorder, pControlMemory) == 0xa8);
static_assert(NN_OFFSETOF(ListRecorder, controlBankCount) == 0xe3);
static_assert(NN_OFFSETOF(ListRecorder, commandSize) == 0xf0);
static_assert(NN_OFFSETOF(ListRecorder, controlMemorySize) == 0x108);
static_assert(NN_OFFSETOF(ListRecorder, pTimestampLists) == 0x150);
static_assert(NN_OFFSETOF(ListRecorder, nextList) == 0xb8);
static_assert(NN_OFFSETOF(ListRecorder, pMemories) == 0xc8);
static_assert(NN_OFFSETOF(ListRecorder, pLists) == 0xd8);
static_assert(NN_OFFSETOF(ListRecorder, commandBank) == 0xe1);
static_assert(NN_OFFSETOF(ListRecorder, controlBank) == 0xe4);
static_assert(NN_OFFSETOF(ListRecorder, lastListCount) == 0xe6);
static_assert(NN_OFFSETOF(ListRecorder, flags) == 0xe8);
static_assert(NN_OFFSETOF(ListRecorder, listsPerFrame) == 0xea);
static_assert(NN_OFFSETOF(ListRecorder, mostLists) == 0xec);
static_assert(NN_OFFSETOF(ListRecorder, commandUsed) == 0x110);
static_assert(NN_OFFSETOF(ListRecorder, pReports) == 0x140);
static_assert(sizeof(ListRecorder) == 0x158);

/// The recorded ones of the lists called in one command, in their order (layer_lists_call)
void CallLayerLists(JobHolder& holder, const LayerList* const* ppLists, s32 count);

}  // namespace lyr
}  // namespace agl
