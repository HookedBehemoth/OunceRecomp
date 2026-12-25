# nn::gfx and nvn

`nn::gfx` is the Switch SDK's graphics layer. The engine records its draws through it. In libs, each command of a
`CommandBuffer` is a call of the renderer's (`libs/include/vk/gpu_cmd_api.h`), which records it in Vulkan. Queues, syncs,
events and the window are libs' classes over the renderer too ([submission.md](../../docs/graphics/submission.md)). Memory,
buffers and textures still go through NVN procs (`gfx_NvnBackend.cpp`; [the
plan](../../docs/libs-vulkan-plan.md)). The unit tests link a recorder in the renderer's place
([gpu_recorder.h](../tests/gpu_recorder.h)).

## Types

| Header | What |
|---|---|
| [gfx_CommandBuffer.h](../include/nn/gfx/gfx_CommandBuffer.h) | `CommandBuffer`: draws, dispatches, barriers, state |
| [gfx_State.h](../include/nn/gfx/gfx_State.h) | blend, depth, rasterizer and vertex state |
| [gfx_Buffer.h](../include/nn/gfx/gfx_Buffer.h), [gfx_Texture.h](../include/nn/gfx/gfx_Texture.h), [gfx_Shader.h](../include/nn/gfx/gfx_Shader.h) | resources; NVN objects are inside them |
| [gfx_GpuAddress.h](../include/nn/gfx/gfx_GpuAddress.h) | an address, a descriptor slot |
| [gfx_CommandEnum.h](../include/nn/gfx/gfx_CommandEnum.h) | what a command's arguments choose from, as the renderer takes them: stages, primitives, counters, a descriptor's handle |
| [gfx_Enum.h](../include/nn/gfx/gfx_Enum.h) | the engine's formats and enums, and their conversion |
| [nvn_Enum.h](../include/nvn/nvn_Enum.h) | NVN's own enums: formats, texture and pool flags, states |

## Facts

- A command buffer is the open list and what it is (`Recording` in `gfx_CommandBuffer.cpp`), in the 0xa0 bytes the engine's
  classes have for an NVN command buffer: many callers make a `CommandBuffer` from the pointer to them. What a recording
  leaves is a `CommandListRef` ([who holds one](../../docs/graphics/list-lifetimes.md)).
- A format is the channel layout in the high byte and the number type in the low byte (`gfx_Enum.h`).
- NVN values: depth function 2 LESS, 4 LEQUAL, 5 GREATER, 6 NOTEQUAL, 7 GEQUAL, 8 ALWAYS. Swizzle: 2 R, 3 G, 4 B, 5 A.
- The engine's pass flags pick the functions (`BindStateClassPlain`, [frame](gsys-frame.md)).
- Offsets of NVN structs are fixed by the game, so `static_assert` checks them.
- Descriptors: `RegisterTexture` and `RegisterSampler` say what an id means, and a handle is the ids in one number
  (`GetTextureHandle`); there is no pool to bind. Ids start at the device's reserved counts (device info 0x11, 0x12;
  `nextTextureId`, `nextSamplerId` at the graphics device's +0x214 and +0x210), and the first sampler id is the default
  sampler's. `agl::GraphicsDevice::CreateDescriptorPools` (`desc_pools_create`; the name is from the game's pools) sets
  these up, and allocates the `nn::gfx::Device` (0x3018 bytes) over the NVN device that is there by then.
- A sampler is a value (`SamplerState`, [gfx_SamplerState.h](../include/nn/gfx/gfx_SamplerState.h)). `SamplerImpl` (state
  byte, flag byte, pointer to the sampler it holds at +0x10) makes it of a `SamplerInfo` through the game's tables
  (`engine::pGfxAddressModes`, `pGfxComparisonFunctions`, `pGfxBorderColors`, `pGfxReductionFilters`).
- A shader file's code (`ResShaderContainer::Initialize`): the file's own pool takes flags 0x64 (nn::gfx's shader code
  pool, a host pool) from the file's pool info, else the code lies in a given pool at an offset. Each variation's binary
  program (the first of `engine::pGfxVariationProgramOffsets`, the game's preference: binary, intermediate, source) gets
  each stage code's GPU address (0 for an empty code). `FinalizeShader` leaves the program alone when the stage bits
  are 0x100 (a stage-6 shader's data stands in its place) and frees what a compile from source kept (`+0xd8`).
- A shader's set-up (`InitializeShader`, `gfx_shader_initialize`): a binary program's stages go to
  `Program::Create` ([gfx_Program.h](../include/nn/gfx/gfx_Program.h)) as (code address, control); decomposed (program
  flag bit 1), after each code's control parts are copied together into its control section, in place in the file. The
  game gives NVN a third word then, the code's +0x30: 0 in every file seen. A stage-6 code makes no program: its words stand in the program's place. A source
  program goes through GLSLC (`detail::GlslcProcs`, the executable's imports, null in the retail image) under a static
  mutex; its output's GPU code sections get a 0x64 pool of their own (Host role) in the record at `+0xd8`.
- `nn::gfx::MemoryPool::Init` (`gfx_memory_pool_init`): a zeroed builder is given the device first, then the defaults,
  the info's flags without bit 16 (nn::gfx's own) and its memory with the large size when there is one
  (`gfx_memory_pool_builder_set_info`); the pool is not mapped. Its pool role is GpuInput unless a caller's holds.
- `nn::gfx::MemoryPool::Attach` (`gfx_memory_pool_attach`) makes a pool a view of an NVN pool made elsewhere (agl's
  pools): the handle is the other pool, flag bit 0 (+0x111) set, which `Init` clears.
- The fixed-function state the game sets in Hyrule Field was compared with hr's
  ([state-audit](../../docs/graphics/state-audit.md)).

## Still engine code

The driver and the pools. `nvnMemoryPool...` calls bind to the game's procs, or to nothing in tests. The device and the
boot: `nvn_procs_load`, `sead_framework_graphics_init`, `sead_device_queue_pools`, `agl_driver_mgr_dl` and
`gfx_device_queues_events_init`. They go last, once no game function holds an NVN object.
