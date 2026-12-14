#pragma once

#include "agl/agl_TextureFormat.h"
#include "engine/engine_Boundary.h"
#include "nn/types.h"
#include "nn/util/util_EnumFlags.h"

namespace agl {

/// The graphics settings (s_pGraphicsSettings): the tiled cache, the colour reduction, the lists' memory callback and which
/// GPU memory block attributes take an uncached pool
struct GraphicsSettings {
    /// Bits 0..1: the passes do not turn the tiled cache on themselves (bit 0: the frame's 3D is drawn with it on)
    static constexpr u32 Flags_TiledCacheOff = 3;
    static constexpr u32 Flag_TileSize = 1u << 2;          // the tile size below, else the drawer's own
    static constexpr u32 Flag_ColorReduction = 1u << 3;
    static constexpr u32 Flag_MemoryCallback = 1u << 5;    // the lists' memory callback

    u8 reserved00[8] = {};
    u32 flags = 0;                       // +0x08
    u32 cpuUncachedAttributes = 0;       // +0x0c: the GPU memory block attributes whose pools the CPU does not cache
    u32 gpuUncachedAttributes = 0;       // +0x10: those the GPU does not cache
    u16 tileWidth = 0;                   // +0x14
    u16 tileHeight = 0;                  // +0x16

    /// A fast clear colour registered with the NVN device for the format: whether it was
    GUEST_REPLACE(gfx_fast_clear_color_register) bool RegisterFastClearColor(TextureFormat format, const f32* pColor) const;
    /// The texture allocator's (dta_create): black a fast clear colour of RGBA16F, the memory callback on, and the
    /// attributes the pools cache
    GUEST_REPLACE(gfx_settings_allocator_setup) void SetUpForTextureAllocator();
};
static_assert(NN_OFFSETOF(GraphicsSettings, flags) == 0x08);
static_assert(NN_OFFSETOF(GraphicsSettings, cpuUncachedAttributes) == 0x0c);
static_assert(NN_OFFSETOF(GraphicsSettings, tileWidth) == 0x14);

GraphicsSettings& GetGraphicsSettings();
/// The engine's graphics settings (the record options)
__attribute__((weak)) extern GraphicsSettings* const s_pGraphicsSettings;

/// A queue's memory sizes (compute, command, control)
struct QueueMemorySizes {
    s64 computeMemorySize = 0;
    s64 commandMemorySize = 0;
    s64 controlMemorySize = 0;
};
static_assert(sizeof(QueueMemorySizes) == 0x18);

/// agl::lyr::RenderDLBuffer's sizes (agl_render_dl_buffer's argument, lyr::ListRecorder's): the compute lists' command memory
struct RenderDLBufferArg {
    s64 commandSize = 0;   // +0x00: a list's command memory (rounded up to 4)
    s64 controlSize = 0;   // +0x08: its control memory (rounded up to 8)
    s32 listCount = 0;     // +0x10: the count of the device's arrays of lists (gfx_device_queues_events_init's)
    u32 copyCount = 0;     // +0x14: its low byte: the copies of each list
    u32 entryCount = 0;    // +0x18: the buffer's entries (f_811207f0's), times which the memory is taken
};
static_assert(sizeof(RenderDLBufferArg) == 0x20);

/// The compute overlap mode the queues take as their usual one (QueueMemorySettings::overlapChoice, DriverQueues::overlapMode)
enum class OverlapChoice : u32 {
    None = 0,      // the queues' own (0)
    Off = 1u << 0,   // 0 (wins over On)
    On = 1u << 1,    // 1
};
NN_UTIL_ENUM_FLAGS(OverlapChoice)

/// The queues' memory settings of agl's init parameters (at their +0xb0, and the texture allocator's at +0x1a8), which
/// gfx_device_queues_events_init makes the device's queues of
struct QueueMemorySettings {
    static constexpr s32 QueueCount = 6;

    QueueMemorySizes queues[QueueCount];   // +0x00
    u8 makesQueue[QueueCount] = {};        // +0x90: each queue made (an NVN queue of its own) when not 0; any: the DL buffer
    u8 reserved96[2] = {};
    OverlapChoice overlapChoice = OverlapChoice::None;   // +0x98
    u8 reserved9c[4] = {};
    RenderDLBufferArg dlBuffer;            // +0xa0

    /// The defaults: everything before makesQueue cleared; the queues but the first the NVN device's least command and
    /// control memory, the second to fourth its default compute memory; the second and the last three made; the DL
    /// buffer's sizes (gfx_queue_memory_defaults)
    GUEST_REPLACE(gfx_queue_memory_defaults) void SetDefaults();
};
static_assert(NN_OFFSETOF(QueueMemorySettings, makesQueue) == 0x90);
static_assert(NN_OFFSETOF(QueueMemorySettings, overlapChoice) == 0x98);
static_assert(NN_OFFSETOF(QueueMemorySettings, dlBuffer) == 0xa0);
static_assert(sizeof(QueueMemorySettings) == 0xc0);

/// The render manager's init parameters (the texture allocator's at +0x1a8, agl_driver_mgr_dl's): the queues' memory
/// settings, the immediate list's command memory, and the textures for each handle
struct RenderManagerArg : QueueMemorySettings {
    s64 temporaryListSize = 0;   // +0xc0: the immediate list's command memory (its low word read)
    u32 texturesPerHandle = 0;   // +0xc8: the handles are the textures' count over it (none for 0)
    u8 reservedcc[4] = {};
};
static_assert(NN_OFFSETOF(RenderManagerArg, temporaryListSize) == 0xc0);
static_assert(NN_OFFSETOF(RenderManagerArg, texturesPerHandle) == 0xc8);

}  // namespace agl
