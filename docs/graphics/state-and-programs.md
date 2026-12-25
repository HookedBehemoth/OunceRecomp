# Fixed state, samplers, descriptors, programs: what they are and who holds them

What [stage 3 of the plan](../libs-vulkan-plan.md) replaces, and what stands in its place. The list was made from libs' calls
of the NVN backend, from `ounce nvn` (which game function calls which NVN proc), from the callers of each function
(`re callers`) and from a search of a running game's memory ("Copies", below).

## Now

**Fixed state** is plain values ([gfx_FixedState.h](../../libs/include/nn/gfx/gfx_FixedState.h)): blend targets, colour
state, channel masks, depth and stencil test, polygon, multisample, vertex attributes and streams. The renderer's commands
take them as they are (`libs/include/vk/gpu_cmd_api.h`). They hold no reference, so a copy needs no rule.

**Samplers** are values too ([gfx_SamplerState.h](../../libs/include/nn/gfx/gfx_SamplerState.h)), 0x28 bytes in the 0x40
that the engine's classes have for one (`SamplerStorage`). Nothing has to be freed.

**Descriptors** are the renderer's. `nn::gfx::RegisterTexture` and `RegisterSampler` say what an id means
(`libs/include/vk/gpu_object_api.h`), and a handle is the two ids in one number. The pools, their memory and the commands that
bound them are gone. The mutexes stay: they order two registrations of one id. A texture is still NVN's object, handed to
that one call.

**Programs** are the renderer's, made and released through `vk::CreateProgram` and `vk::ReleaseProgram`. `nn::gfx::Program`
([gfx_Program.h](../../libs/include/nn/gfx/gfx_Program.h)) is the owner's end, in the room of the NVN object: the class
whose room it is makes it and ends it, and nothing copies it. The renderer's end is counted (`libs/src/vk/vk_program.h`): a
list state that has a program bound, a packet or capture that names it and a job that reads its code hold it too, so
a release while a list still has it is harmless. The stages' code and control sections are not counted: they are the
game's memory and stay until the release. A job that finds its program released does not read them.

## Before

| Object | Made by (thread) | Read by | Freed by |
|---|---|---|---|
| blend, colour, channel mask, depth/stencil, polygon, multisample states of nn::gfx's state objects | `InitializeState` (`gfx_*_state_init`; a loader thread, or main) | the state's bind, by address (job workers) | nobody: values |
| the same, on the stack | libs' draws, where they are bound | the bind | nobody |
| vertex attribute and stream states | `VertexArray::SetUpStates`, `InitializeState` | the vertex state's bind | nobody |
| agl's registered samplers (`RegisteredSampler`, room 0x40) | `RegisterSampler` under `samplerMutex` (main, loaders) | the registration | `ReleaseSampler`'s last user |
| the default sampler (`GraphicsDevice` +0x1c0) | `CreateDescriptorPools` (main, boot) | the registration | nobody |
| nn::gfx's samplers (`SamplerImpl` +0x10; g3d's material samplers, 0x78 apart) | `gfx_sampler_initialize`, called by the game's 0x814ec060 | `SamplerDesc::SetFromSampler`, through the pointer at +0x08 | `gfx_sampler_finalize`, called by the game's 0x814ec100 |
| SMAA's 4 samplers | `SmaaNetwork::Setup` (a loader) | `SamplerDesc::SetFromSampler` | nobody |
| the texture pool and the sampler pool (`GraphicsDevice` +0x180, +0x1a0), their descriptors in a memory pool of their own | `CreateDescriptorPools` | registrations (under `texturePoolMutex`, `samplerPoolMutex`), each gate and head list | nobody |
| texture and sampler handles | `GetTextureHandle`, `GetImageHandle`: numbers made of the ids | binds, constant blocks | nobody: values |
| agl's programs (`ShaderProgram` +0xc0, room 0xa0) | `ShaderProgram::Create` (loaders) | binds (job workers) | `ShaderProgram::Destroy` |
| nn::gfx's programs (`Shader` +0x10, room 0xc0) | `gfx_shader_initialize`: libs, and the game's 0x814f14c0 | binds, through the pointer at +0x08 | `gfx_shader_finalize`: libs, and the game's 0x814f14c0 and 0x814f20e0 |
| SMAA's programs: 5, and 3 for each of 16 layers | `SmaaNetwork::Setup` | `SmaaRenderer`'s draws and dispatches | nobody |

## Game code that still names them

- **State procs:** `draw_state_bind_d`, `render_job_record`, `draw_state_polygon`, `draw_occlusion_gated` and 0x80522a20 load
  their slots (`nvn-ownership.tsv`). libs' functions stand where the game would call them. The five also load bind procs
  that already stop the game when called.
- **Handle procs:** `ndsr_network_run_kind3`, of a network kind that OoT does not load.
- **Pointers only:** 0x834bf4a0 (called by `res_inplace_pool`) and 0x80eb3380 hand a sampler's address to
  `SamplerDesc::SetFromSampler`, which is libs'. `SamplerImpl`'s pointer at +0x08 stays for them.
- **The pools:** twelve game functions take their addresses from the graphics device. Nine are replaced or called only from
  replaced ones; `blit_overlay`'s and the movie upscaler's (0x83b831a0, 0x83b83250) are cut (`nvn-cuts.tsv`). No function was
  found that reads a word of the pool objects.

**A program's room can hold garbage.** The game's constructors of `agl::ShaderProgram` (0x8353a510, and inlined in
`shader_program_variations_build`) leave +0xc0..+0x15f as the heap gave it. Only the flag `Ready` says that a program is
there, so whoever puts a reference in that room must make it new when the flag is clear, and never release what lies there.

## Copies

A copied value is harmless. A copied program would be a second owner that nobody counts. No game code was found that copies
one: neither in the references to the vtable of `agl::ShaderProgram` nor in the callers of nn::gfx's functions. A temporary
search of the whole mapped memory of a running game (31,000 to 32,000 programs made; Kokiri Forest and the options menu, up to 3,695
presents, and Castle Town's market) found no program and no sampler of the game's at an address other than its maker's.

What this cannot see: a call through a pointer that was never taken in these runs, a read of an object's bytes by code that
did not run, and a copy that lived only between two searches. The objects' insides have never been NVN's own here but the
host's (`runtime/nvn_native.c`), so code that reads them without a call would have misread them from the start.
