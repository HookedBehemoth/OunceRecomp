#pragma once

#include "nn/os/os_Mutex.h"
#include "engine/engine_Boundary.h"
#include "nn/gfx/gfx_NvnObject.h"
#include "nn/types.h"
#include "nn/util/util_EnumFlags.h"

namespace sead {
class Heap;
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

/// A command list: its command memory in a pool, its control memory, its holder while it records, the handle of what it
/// recorded (0x60 bytes)
struct CommandList {
    using Flag = CommandListFlag;

    /// Ends recording on its holder's command buffer, flushes if cached, and returns bytes used (f_80c4df80)
    GUEST_REPLACE(list_end_commands) u32 EndRecordedCommands();
    /// Begins recording an immediate command buffer (agl_cmdbuf_begin)
    GUEST_REPLACE(agl_cmdbuf_begin) bool BeginImmediate(const void* pLabel);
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
    u64 commandHandle = 0;         // +0x50: of the list's command buffer
    Flag flags = Flag::None;       // +0x58
    u8 reserved59[7] = {};
};
static_assert(NN_OFFSETOF(CommandList, commandOffset) == 0x08);
static_assert(NN_OFFSETOF(CommandList, pCommandPool) == 0x18);
static_assert(NN_OFFSETOF(CommandList, commandSize) == 0x28);
static_assert(NN_OFFSETOF(CommandList, pName) == 0x30);
static_assert(NN_OFFSETOF(CommandList, pControlMemory) == 0x40);
static_assert(NN_OFFSETOF(CommandList, commandHandle) == 0x50);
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
    /// What another list recorded (the display's copy of it)
    void CopyRecorded(const LayerList& list);

    Layer* pLayer = nullptr;       // +0x60
    s32 sortKey = 0;               // +0x68
    u8 memoryIndex = 0;            // +0x6c: the recorder's memory the list is in
    u8 commandBank = 0;            // +0x6d
    u8 controlBank = 0;            // +0x6e
    u8 reserved6f = 0;
    u64 unk70[2] = {};             // +0x70
    const u64* pReports[3] = {};   // +0x80: the GPU addresses of the counters' reports (begin, begin, end)
};
static_assert(NN_OFFSETOF(LayerList, pLayer) == 0x60);
static_assert(NN_OFFSETOF(LayerList, sortKey) == 0x68);
static_assert(NN_OFFSETOF(LayerList, memoryIndex) == 0x6c);
static_assert(NN_OFFSETOF(LayerList, unk70) == 0x70);
static_assert(NN_OFFSETOF(LayerList, pReports) == 0x80);
static_assert(sizeof(LayerList) == 0x98);

/// Where the lists of one worker get their memory from
struct ListMemory {
    static constexpr u32 MaxCommandSize = 0x2000000;

    struct CommandBank {
        u64 offset = 0;         // +0x00
        u32 unk08 = 0;          // +0x08
        u8 reserved0c[4] = {};
        detail::MemoryPool* pPool = nullptr;  // +0x10
        u64 unk18 = 0;          // +0x18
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

/// The counters' report buffers, handed out in turn
struct ListReports {
    struct Ring {
        u32 count = 0;          // +0x00
        u8 reserved04[4] = {};
        u8* pReports = nullptr; // +0x08: 0x28 bytes each
        u32 next = 0;           // +0x10
        u8 reserved14[4] = {};
    };
    static_assert(sizeof(Ring) == 0x18);

    u64 unk00 = 0;
    Ring rings[3];              // +0x08
};
static_assert(NN_OFFSETOF(ListReports, rings) == 0x8);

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
    u8 reserved028[0xb8 - 0x28] = {};
    u32 nextList = 0;                    // +0x0b8
    u8 reserved0bc[4] = {};
    s32 memoryCount = 0;                 // +0x0c0
    u8 reserved0c4[4] = {};
    ListMemory* pMemories = nullptr;     // +0x0c8
    u32 listCount = 0;                   // +0x0d0: an index at or past it takes list 0
    u8 reserved0d4[4] = {};
    LayerList* pLists = nullptr;         // +0x0d8
    u8 reserved0e0 = 0;
    u8 commandBank = 0;                  // +0x0e1: this frame's
    u8 reserved0e2[2] = {};
    u8 controlBank = 0;                  // +0x0e4
    u8 reserved0e5[3] = {};
    Flag flags = Flag::None;             // +0x0e8
    Option options = Option::None;       // +0x0e9
    u16 listsPerFrame = 0;               // +0x0ea
    u8 reserved0ec[0x140 - 0xec] = {};
    ListReports* pReports = nullptr;     // +0x140
    u8 reserved148[0x158 - 0x148] = {};

    /// Made in its memory (render_dl_buffer_construct)
    GUEST_CALL(render_dl_buffer_construct) void Construct();
    /// Its lists' command and control memory, from the heap (agl_render_dl_buffer)
    GUEST_CALL(agl_render_dl_buffer) void Initialize(const RenderDLBufferArg& arg, sead::Heap* pHeap, sead::Heap* pTimestampHeap);
    /// Ended and given back (render_dl_buffer_delete, its table's slot 1)
    GUEST_CALL(render_dl_buffer_delete) void Delete();

    struct BeginInfo {
        const void* pName = nullptr;
        s32 sortKey = 0;
        bool setsLabel = false;   // the list's name becomes the holder's label
        const void* pJobKey = nullptr;   // a render job's list: its key record, for the profiler's name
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
static_assert(NN_OFFSETOF(ListRecorder, nextList) == 0xb8);
static_assert(NN_OFFSETOF(ListRecorder, pMemories) == 0xc8);
static_assert(NN_OFFSETOF(ListRecorder, pLists) == 0xd8);
static_assert(NN_OFFSETOF(ListRecorder, commandBank) == 0xe1);
static_assert(NN_OFFSETOF(ListRecorder, controlBank) == 0xe4);
static_assert(NN_OFFSETOF(ListRecorder, flags) == 0xe8);
static_assert(NN_OFFSETOF(ListRecorder, listsPerFrame) == 0xea);
static_assert(NN_OFFSETOF(ListRecorder, pReports) == 0x140);
static_assert(sizeof(ListRecorder) == 0x158);

/// The recorded ones of the lists called in one command, in their order (layer_lists_call)
void CallLayerLists(JobHolder& holder, const LayerList* const* ppLists, s32 count);

}  // namespace lyr
}  // namespace agl
