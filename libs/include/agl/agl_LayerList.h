#pragma once

#include "agl/agl_GPUMemBlock.h"
#include "engine/engine_Boundary.h"
#include "nn/gfx/gfx_CommandList.h"
#include "nn/gfx/gfx_NvnObject.h"
#include "nn/os/os_Mutex.h"
#include "nn/types.h"
#include "nn/util/util_EnumFlags.h"
#include "sead/sead_SafeString.h"

namespace sead {
class Heap;
}

namespace gsys {
struct GpuTimestampSet;
}

namespace agl {

struct DrawHolder;
struct JobHolder;
struct RenderDLBufferArg;

namespace lyr {

struct Layer;

/// A command list's flags
enum class CommandListFlag : u8 {
    None = 0,
    HasCommands = 1u << 0,       // to be called or submitted: ended and not begun again. (CommandList::recorded alone does not
                                 // say so: while the list records again it still holds what was recorded before; the
                                 // game's code reads the flag too)
    Ended = 1u << 1,             // ended and not begun again
    Recording = 1u << 2,
    Submitted = 1u << 4,         // submitted to a queue itself; else another list calls it
};
NN_UTIL_ENUM_FLAGS(CommandListFlag)

/// A command list: its holder while it records, what it recorded (0x60 bytes; the console's command and control memory
/// lie in the reserved ones)
struct CommandList {
    using Flag = CommandListFlag;

    /// Ends the recording on its holder's command buffer. The bytes of the command memory it took: none (the game
    /// takes them off what the memory of one of its own lists has left)
    GUEST_REPLACE(list_end_commands) u32 EndRecordedCommands();
    /// Begins recording a list of the kind on its holder's own command buffer, without a label
    void BeginImmediate(const nn::gfx::CommandListInfo& info);

    const void* pVtable = nullptr; // +0x00: OwnControlList's (the recorder's lists: unknown)
    u8 reserved08[0x28] = {};
    const void* pName = nullptr;   // +0x30
    DrawHolder* pHolder = nullptr; // +0x38
    u8 reserved40[0x10] = {};
    nn::gfx::CommandListRef recorded;   // +0x50: what was recorded (none: nothing yet)
    Flag flags = Flag::None;       // +0x58
    u8 reserved59[7] = {};
};
static_assert(NN_OFFSETOF(CommandList, pName) == 0x30);
static_assert(NN_OFFSETOF(CommandList, recorded) == 0x50);
static_assert(NN_OFFSETOF(CommandList, flags) == 0x58);
static_assert(sizeof(CommandList) == 0x60);

/// A command list with room behind it, the console's control memory of its own, named "untitled" (0x268 bytes): a shape's
/// lists recorded ahead (shape_resource_init_from_fshp makes the LODs'), or a list on the stack that records one
struct OwnControlList : CommandList {
    /// Empty (the image's vtable and name)
    OwnControlList();

    u8 reserved060[0x208] = {};
};
static_assert(sizeof(OwnControlList) == 0x268);

/// The render manager's copy list (0x168 bytes), which the manager names "CopyDisplayList"
struct CopyList : CommandList {
    /// Empty (the image's vtable, "untitled")
    CopyList();

    u8 reserved060[0x108] = {};
};
static_assert(sizeof(CopyList) == 0x168);

/// A list a worker thread recorded for a layer, or a step of one
struct LayerList : CommandList {
    /// Zeroed, named "untitled" (the image's vtable), its ticks the system's (the recorder makes them so)
    LayerList();
    /// What another list recorded (the display's copy of it)
    void CopyRecorded(const LayerList& list);

    Layer* pLayer = nullptr;       // +0x60
    s32 sortKey = 0;               // +0x68
    u8 reserved6c[4] = {};
    u64 ticks[2] = {};             // +0x70: the system's tick, both set when the list is made
    const u64* pReports[3] = {};   // +0x80: the GPU addresses of the counters' reports (begin, begin, end)
};
static_assert(NN_OFFSETOF(LayerList, pLayer) == 0x60);
static_assert(NN_OFFSETOF(LayerList, sortKey) == 0x68);
static_assert(NN_OFFSETOF(LayerList, ticks) == 0x70);
static_assert(NN_OFFSETOF(LayerList, pReports) == 0x80);
static_assert(sizeof(LayerList) == 0x98);

/// A list recorder's options
enum class ListRecorderOption : u8 {
    None = 0,
    KeepRecordingMode = 1u << 0,
    NoReports = 1u << 2,
};
NN_UTIL_ENUM_FLAGS(ListRecorderOption)

/// With a debug heap, the draw filter's text ended at its buffer's end (the game then formats the icon's text and the
/// filter's into a string that it does not use: f_80cf7f90)
void FormatFilterIcon();

/// Makes the lists of a frame's layers and compute work: agl::lyr::RenderDLBuffer (0x158 bytes; the console's command and
/// control memory for the lists lie in the reserved ones)
struct ListRecorder {
    using Option = ListRecorderOption;

    const void* pVirtuals = nullptr;     // +0x000: the image's (render_dl_buffer_delete in slot 1)
    nn::os::MutexType mutex;             // +0x008
    GPUMemBlockBase memories[2];         // +0x028: (the console's command and control memory: nothing)
    void* pReserved0a8[2] = {};          // +0x0a8: (freed as one byte each at its end; nothing sets them)
    u32 nextList = 0;                    // +0x0b8
    u8 reserved0bc[4] = {};
    u32 workerMemoryCount = 0;           // +0x0c0: (the workers' command memory on the console)
    u8 reserved0c4[4] = {};
    void* pWorkerMemories = nullptr;     // +0x0c8: (of 0x28 bytes each)
    u32 listCount = 0;                   // +0x0d0: an index at or past it takes list 0
    u8 reserved0d4[4] = {};
    LayerList* pLists = nullptr;         // +0x0d8
    u8 bankCount = 0;                    // +0x0e0: the banks of lists that the frames take in turn
    u8 bank = 0;                         // +0x0e1: this frame's
    u8 reserved0e2[4] = {};
    u16 lastListCount = 0;               // +0x0e6: the last frame's lists
    u8 usesWorkerMemory = 0;             // +0x0e8: a list takes its worker's memory (layer_list_record_b)
    Option options = Option::None;       // +0x0e9
    u16 listsPerFrame = 0;               // +0x0ea: of a bank
    u8 reserved0ec[0x140 - 0xec] = {};   // (the engine's counts of the lists and of their memory; nothing reads them)
    gsys::GpuTimestampSet* pReports = nullptr;   // +0x140: the lists' time stamps, with a time stamp heap
    s32 timestampListCount = 0;          // +0x148: listsPerFrame, with a time stamp heap
    u8 reserved14c[4] = {};
    LayerList* pTimestampLists = nullptr;   // +0x150: lists made on the time stamp heap

    /// Made in its memory: no lists yet (render_dl_buffer_construct)
    void Construct();
    /// Its banks of lists (the argument's copies) from the heap (null: the thread's); with a time stamp heap, a bank more
    /// and the time stamps of all on it (agl_render_dl_buffer)
    GUEST_REPLACE(agl_render_dl_buffer) void Initialize(const RenderDLBufferArg& arg, sead::Heap* pHeap, sead::Heap* pTimestampHeap);
    /// Before a frame's lists: the next bank when it turns, the time stamp lists' copies of that bank's lists, the
    /// lists taken from the bank's start. What the bank turned to recorded two frames ago is let go of: a frame may record
    /// fewer lists than it holds
    GUEST_REPLACE(list_recorder_reset) void Reset(bool turns);
    /// Ended and given back (render_dl_buffer_delete, its table's slot 1)
    GUEST_REPLACE(render_dl_buffer_delete) void Delete();

    struct BeginInfo {
        const void* pName = nullptr;
        s32 sortKey = 0;
        bool setsLabel = false;   // the list's name becomes the holder's label
        const void* pPassKey = nullptr;   // a render job's list: its pass's key
        bool isSubmitted = false;   // CommandListFlag::Submitted
        bool isCompute = false;   // a queue's own list (DriverQueues::BeginList): submitted too
        u32 queue = 0;            // isCompute: of DriverQueues::queues
        bool isHead = false;      // a head list of the queues (GPU_LIST_HEAD)
    };
    /// The frame's next list, recorded by the holder; its index
    s32 Begin(DrawHolder& holder, const BeginInfo& info);
    /// What a list of the game's is (Begin's below)
    enum class GameListKind : u32 { Called = 0, Submitted = 1, ComputeQueue = 2, OtherQueue = 3 };
    /// The game's, as job_scheduler's inlined copies call it. The part's name ("begin", "end") goes nowhere, as in the game
    GUEST_REPLACE(layer_list_record_b) s32 Begin(DrawHolder& holder, const sead::SafeString& name, const sead::SafeString& partName,
                                                 s32 sortKey, u64 setsLabel, GameListKind kind);
    /// Ends the list (layer_list_end_b)
    GUEST_REPLACE(layer_list_end_b) LayerList& End(DrawHolder& holder, s32 index);

    LayerList& GetList(s32 index) {
        const u32 slot = bank * static_cast<u32>(listsPerFrame) + static_cast<u32>(index);
        return pLists[slot < listCount ? slot : 0u];
    }
};
static_assert(NN_OFFSETOF(ListRecorder, pTimestampLists) == 0x150);
static_assert(NN_OFFSETOF(ListRecorder, nextList) == 0xb8);
static_assert(NN_OFFSETOF(ListRecorder, pLists) == 0xd8);
static_assert(NN_OFFSETOF(ListRecorder, bank) == 0xe1);
static_assert(NN_OFFSETOF(ListRecorder, lastListCount) == 0xe6);
static_assert(NN_OFFSETOF(ListRecorder, options) == 0xe9);
static_assert(NN_OFFSETOF(ListRecorder, listsPerFrame) == 0xea);
static_assert(NN_OFFSETOF(ListRecorder, pReports) == 0x140);
static_assert(sizeof(ListRecorder) == 0x158);

/// The recorded ones of the lists called in one command, in their order (layer_lists_call)
void CallLayerLists(JobHolder& holder, const LayerList* const* ppLists, s32 count);

}  // namespace lyr
}  // namespace agl
