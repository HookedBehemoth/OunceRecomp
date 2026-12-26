# nn::gfx and nn::g3d

`nn::gfx` is the SDK's graphics layer. The engine records its draws through it; in libs each command of a `CommandBuffer`
is a call of the renderer's (`libs/include/vk/gpu_cmd_api.h`). What still goes through NVN procs is in
[the plan](../../docs/libs-vulkan-plan.md). The unit tests link a recorder in the renderer's place
([gpu_recorder.h](../tests/gpu_recorder.h)).

- **The rooms stay.** The game's classes keep an NVN object's bytes in place, and libs' objects lie in them: a command buffer
  is the open list in 0xa0 bytes, a sampler a value of 0x28 in 0x40, a program `nn::gfx::Program`. Many callers make a
  `CommandBuffer` from the pointer to its bytes.
- **Queues, syncs, events and the window** are libs' classes over the renderer's timelines (`gfx_Queue.h`,
  `gfx_Window.h`). Nothing is held back until a flush, so there is none.
- A format is the channel layout in the high byte and the number type in the low byte (`gfx_Enum.h`). NVN's depth functions: 2
  LESS, 4 LEQUAL, 5 GREATER, 6 NOTEQUAL, 7 GEQUAL, 8 ALWAYS. Its swizzle: 2 R, 3 G, 4 B, 5 A.
- **A shader's set-up:** a binary program's stages go to `Program::Create` as (code address, control). A stage-6 code
  makes no program: its words stand in the program's place, and `FinalizeShader` leaves it alone (stage bits 0x100). A source
  program would go through GLSLC, which the retail image lacks.
- `MemoryPool::Attach` makes a pool a view of one made elsewhere (agl's): flag bit 0, which `Init` clears.
- **g3d's sine table** (`SinCosSample`, 256 angles) is game data and not exact: 228 entries can be computed, the others must
  be copied. `SinCosEst` and `VectorSinCosEst` use other formulas.
- **sead's global random generator** is xorshift128, seeded from the clock (`sead_random_init_tick`). That is why the fluid's
  noise differs from run to run; `debug.seed` fixes it.
