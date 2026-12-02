#pragma once

#include "agl/agl_DrawContext.h"
#include "nn/types.h"

// The draw holder as the recording code uses it: the command list it records into, made on a thread's stack for a layer.
// JobHolder (agl_DrawContext.h) is the same object as the draw code uses it

namespace agl {

namespace lyr {
struct LayerList;
}

/// The graphics device's fields the recording reads
struct GraphicsDevice {
    u8 reserved000[0x40] = {};
    void* pImmediateCommands = nullptr;   // +0x040: the NVN command buffer of a holder that records no list
    u8 reserved048[0x170 - 0x48] = {};
    void* pNvnDevice = nullptr;           // +0x170
    void* pGfxDevice = nullptr;           // +0x178
};
static_assert(NN_OFFSETOF(GraphicsDevice, pImmediateCommands) == 0x40);
static_assert(NN_OFFSETOF(GraphicsDevice, pNvnDevice) == 0x170);

/// The render manager's fields the recording uses
struct RenderManager {
    static constexpr u8 Flag_ConservativeRaster = 1u << 4;
    static constexpr u8 BarrierFlag_L2Cache = 1u << 1;   // a barrier on textures takes the L2 cache too

    u8 reserved000[0x28] = {};
    u8 jobs[0x9cc - 0x28] = {};   // +0x028: the jobs the CPU submits and may wait for
    u8 barrierFlags = 0;          // +0x9cc: BarrierFlag_*
    u8 reserved9cd[0xc97 - 0x9cd] = {};
    u8 flags = 0;                 // +0xc97: Flag_*
    u8 reserved098[0xd1c - 0xc98] = {};
    s32 openCommandBuffers = 0;   // +0xd1c
};
static_assert(NN_OFFSETOF(RenderManager, barrierFlags) == 0x9cc);
static_assert(NN_OFFSETOF(RenderManager, flags) == 0xc97);
static_assert(NN_OFFSETOF(RenderManager, openCommandBuffers) == 0xd1c);

GraphicsDevice& GetGraphicsDevice();
RenderManager& GetRenderManager();

struct DrawHolder {
    static constexpr u8 StateFlag_Saved = 1u << 1;
    static constexpr u8 SavedFlag_Label = 1u << 0;
    static constexpr u8 SavedFlag_State = 1u << 1;
    static constexpr u8 Flag187_Finish = 1u << 0;
    static constexpr u8 Flag187_Submit = 1u << 1;
    static constexpr u8 Flag187_WaitedJob = 1u << 3;
    static constexpr u8 Raster_Off = 3;
    static constexpr u8 Job_WaitedA = 3;
    static constexpr u8 Job_WaitedB = 5;
    static constexpr s32 MaxTargets = 4;

    /// A holder on the stack that records nothing yet
    DrawHolder();
    ~DrawHolder();
    DrawHolder(const DrawHolder&) = delete;
    DrawHolder& operator=(const DrawHolder&) = delete;

    void* GetCommands() { return nvnCommands; }
    /// Records no list any more: what comes goes to the device's own command buffer
    void Detach();

    void* pVtable = nullptr;              // +0x000
    u8 stateKind = 0;                     // +0x008: 2: live
    u8 stateFlags = 0;                    // +0x009: StateFlag_*
    u8 reserved00a[6] = {};
    void* pGfxDevice = nullptr;           // +0x010
    u8 reserved018[0xd8 - 0x18] = {};
    void* pCommands = nullptr;            // +0x0d8: the NVN command buffer recorded into
    u8 reserved0e0[0x108 - 0xe0] = {};
    DrawHolder* pTargetsOwner = nullptr;  // +0x108
    u64 boundState = 0;                   // +0x110
    s32 targetDepth = 0;                  // +0x118
    s32 targetCapacity = 0;               // +0x11c
    void** ppTargets = nullptr;           // +0x120
    void* targets[MaxTargets] = {};       // +0x128
    const void* labels[4] = {};           // +0x148
    u8 savedFlags = 0;                    // +0x168: SavedFlag_*
    u8 reserved169[7] = {};
    lyr::LayerList* pList = nullptr;      // +0x170: the list recorded
    lyr::LayerList* pLastList = nullptr;  // +0x178
    s16 listIndex = 0;                    // +0x180: -1: none
    u8 jobKind = 0;                       // +0x182
    u8 recordingMode = 0;                 // +0x183
    u8 rasterMode = 0;                    // +0x184: not 0: conservative raster was set
    u8 rasterBits = 0;                    // +0x185
    u8 worker = 0;                        // +0x186
    u8 flags187 = 0;                      // +0x187: Flag187_*
    u8 nvnCommands[0xa0] = {};            // +0x188: the holder's own NVN command buffer

    JobHolder& GetJobHolder() { return reinterpret_cast<JobHolder&>(*this); }
};
static_assert(NN_OFFSETOF(DrawHolder, pGfxDevice) == 0x10);
static_assert(NN_OFFSETOF(DrawHolder, pCommands) == 0xd8);
static_assert(NN_OFFSETOF(DrawHolder, pTargetsOwner) == 0x108);
static_assert(NN_OFFSETOF(DrawHolder, targetDepth) == 0x118);
static_assert(NN_OFFSETOF(DrawHolder, ppTargets) == 0x120);
static_assert(NN_OFFSETOF(DrawHolder, labels) == 0x148);
static_assert(NN_OFFSETOF(DrawHolder, savedFlags) == 0x168);
static_assert(NN_OFFSETOF(DrawHolder, pList) == 0x170);
static_assert(NN_OFFSETOF(DrawHolder, listIndex) == 0x180);
static_assert(NN_OFFSETOF(DrawHolder, rasterMode) == 0x184);
static_assert(NN_OFFSETOF(DrawHolder, flags187) == 0x187);
static_assert(NN_OFFSETOF(DrawHolder, nvnCommands) == 0x188);

}  // namespace agl
