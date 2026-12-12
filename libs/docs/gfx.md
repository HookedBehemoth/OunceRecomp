# nn::gfx and nvn

`nn::gfx` is the Switch SDK's graphics layer. The engine records its draws through it. In libs, a `CommandBuffer` can
also get another backend that does the recording. [gfx_VulkanShim.h](../include/nn/gfx/gfx_VulkanShim.h) is one for
Vulkan; so far only the tests use it.

## Types

| Header | What |
|---|---|
| [gfx_CommandBuffer.h](../include/nn/gfx/gfx_CommandBuffer.h) | `CommandBuffer`: draws, dispatches, barriers, state |
| [gfx_State.h](../include/nn/gfx/gfx_State.h) | blend, depth, rasterizer and vertex state |
| [gfx_Buffer.h](../include/nn/gfx/gfx_Buffer.h), [gfx_Texture.h](../include/nn/gfx/gfx_Texture.h), [gfx_Shader.h](../include/nn/gfx/gfx_Shader.h) | resources; NVN objects are inside them |
| [gfx_GpuAddress.h](../include/nn/gfx/gfx_GpuAddress.h) | an address, a descriptor slot |
| [gfx_Enum.h](../include/nn/gfx/gfx_Enum.h) | formats and enums, and the conversion to NVN |
| [nvn_State.h](../include/nvn/nvn_State.h), [nvn_Enum.h](../include/nvn/nvn_Enum.h), [nvn_Buffer.h](../include/nvn/nvn_Buffer.h) | NVN's own structs |
| [nvn_StateInert.h](../include/nvn/nvn_StateInert.h) | functions that do nothing, for tests |

## Facts

- A format is the channel layout in the high byte and the number type in the low byte (`gfx_Enum.h`).
- NVN values: depth function 2 LESS, 4 LEQUAL, 5 GREATER, 6 NOTEQUAL, 7 GEQUAL, 8 ALWAYS. Swizzle: 2 R, 3 G, 4 B, 5 A.
- The engine's pass flags pick the functions (`BindStateClassPlain`, [frame](gsys-frame.md)).
- Offsets of NVN structs are fixed by the game, so `static_assert` checks them.
- The fixed-function state the game sets in Hyrule Field was compared with hr's
  ([state-audit](../../docs/graphics/state-audit.md)).

## Still engine code

The driver and the pools. `nvnMemoryPool...` calls bind to the game's procs, or to nothing in tests. The device and the
boot: `nvn_procs_load`, `sead_framework_graphics_init`, `sead_device_queue_pools`, `agl_driver_mgr_dl` and
`gfx_device_queues_events_init`. They go last, once no game function holds an NVN object.
