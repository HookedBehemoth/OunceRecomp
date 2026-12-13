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

}  // namespace agl
