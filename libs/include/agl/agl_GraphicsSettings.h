#pragma once

#include "agl/agl_TextureFormat.h"
#include "engine/engine_Boundary.h"
#include "nn/types.h"

namespace agl {

/// The graphics settings (hr_pRecordOptions): the tiled cache, the colour reduction, the lists' memory callback and which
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

/// A queue's memory sizes (compute, command, control)
struct QueueMemorySizes {
    s64 computeMemorySize = 0;
    s64 commandMemorySize = 0;
    s64 controlMemorySize = 0;
};
static_assert(sizeof(QueueMemorySizes) == 0x18);

/// The queues' memory settings of agl's init parameters (at their +0xb0, and the texture allocator's at +0x1a8)
struct QueueMemorySettings {
    static constexpr s32 QueueCount = 5;

    u8 unk00[0x18] = {};
    QueueMemorySizes queues[QueueCount];   // +0x18
    u8 unk90 = 0;
    u8 unk91 = 0;
    u8 unk92 = 0;
    u8 unk93 = 0;
    u8 unk94 = 0;
    u8 unk95 = 0;
    u8 reserved96[2] = {};
    u32 unk98 = 0;
    u8 reserved9c[4] = {};
    s64 unkA0 = 0;
    s64 unkA8 = 0;
    u32 unkB0 = 0;
    u32 unkB4 = 0;
    u32 unkB8 = 0;
    u8 reservedBc[4] = {};

    /// The defaults: the first 0x90 bytes cleared; every queue the NVN device's default compute memory and least
    /// command and control memory, but the last two no compute memory; the words after them (gfx_queue_memory_defaults)
    GUEST_REPLACE(gfx_queue_memory_defaults) void SetDefaults();
};
static_assert(NN_OFFSETOF(QueueMemorySettings, unk90) == 0x90);
static_assert(NN_OFFSETOF(QueueMemorySettings, unkB8) == 0xb8);
static_assert(sizeof(QueueMemorySettings) == 0xc0);

}  // namespace agl
