# Vulkan from libs without the NVN layer: the plan

How libs gets from calling NVN to calling Vulkan, and in what order. **Stages 1 and 2 are done, and stage 3's core is**
(programs, samplers, descriptors, fixed state, the typed `gpu_cmd_api.h`); the game's small functions around them are being
ported. The renderer it builds on is described in [architecture.md](direct/architecture.md); its rules are in
[direct-backend-plan.md](direct-backend-plan.md).

## Where we are

No function of OoT's own code calls NVN any more ([the recount](graphics/seam/nvn-ownership.md) gives 0 in every
section). A command that libs records is two calls:

| Step | Where |
|---|---|
| 1. `CommandBuffer::Draw` asks for the open list (`nvn_cmd_record`, which counts the console's command bytes) | `libs/src/gfx/gfx_CommandBuffer.cpp`, `runtime/nvn_native.c` |
| 2. `vk::DrawArrays` records the Vulkan commands | `renderer/vk_cmd_api.cpp`, `vk_draw.cpp` |

Everything else that libs asks of the GPU still goes through the NVN layer: `nvn::X` in `gfx_NvnBackend.cpp`, a stub that
packs the arguments into an emulated ARM register block (`games/oot/patches/frame_spine.c`), and `runtime/nvn_native.c`,
which unpacks them.

What makes the layer more than a pass-through is its objects. Pools, buffers, textures, programs and syncs live in the
game's memory in NVN's sizes, and the renderer reads some of those structs (`nvn_tex` above all) directly.

## Decided

1. **The renderer moves into `libs/` (`vk`), and the NVN layer goes completely.** Its interface takes libs' types instead
   of NVN's, so the two are one library: [libs-cpp-plan.md](libs-cpp-plan.md).
2. **Donkey Kong Bananza is dropped.** It was the only game whose own code still called NVN.
3. **`ounce twin` is given up for functions that make GPU calls.** It compares a port with the game's body by their NVN
   calls, and libs makes none after stage 1. Their ports are checked with `ounce check`, `ounce statecmp` and the
   pictures. The twin stays for functions that only compute.

4. **The renderer's interface becomes typed C++.** It is C today (`extern "C"`, `void *list`, NVN's structs and integers
   for enums) because its first caller was the NVN layer, which is C. Each stage gives the functions it touches libs'
   types: a list is a `nn::gfx::NativeCommandList`, a state libs' struct, an enum an enum. Only what the C runtime calls
   (the window, settings, logs: `host.h`, `settings.h`, `hos_window.h`) stays C until the runtime is C++ too.

## Stages

Each stage lands by itself, with the game playable. None keeps a switch between old and new in a normal build.

### 1. Commands (done)

`CommandBuffer`'s methods call the `gpu_*` functions; the backend interface between them is gone, and the unit tests link
a recorder of those functions (`libs/tests/gpu_recorder.h`). Of what the layer did on the way:

- **The checks of the arguments** and the copies of texture objects that a list keeps are the renderer's
  (`renderer/vk_cmd_api.cpp`).
- **Asked per bind or write, still through the stub:** `GetTextureHandle`, `GetImageHandle`, `BufferGetAddress` and the
  flushes of mapped ranges.

### 2. Lists, submission, sync, present

**Lists (done).** A command buffer begins, fills and ends the renderer's list itself. Who begins a list says its kind
(`nn::gfx::CommandListInfo`), and who keeps one holds a `CommandListRef`: [list-lifetimes.md](graphics/list-lifetimes.md).
Command and control memory, their callbacks, the byte counts and the recordings that only measured are gone.

**Queues, syncs, events and the window (done).** `nn::gfx::Queue`, `Sync`, `Event` and `Window` are libs' classes over
the renderer's timelines: [submission.md](graphics/submission.md). The NVN procs for them are gone, and with them the queue
builders, the queues' memory, the events' words, the window's acquire sync and the flushes. `DisplayFrame` calls
`DriverQueues::SubmitWaitingAndFrame` itself, without the game's delegate.

### 3. Programs, samplers, descriptors, fixed state

Small objects with few makers. The state objects are plain values; the renderer takes libs' structs for them.

### 4. Memory pools and buffers

libs makes the Vulkan memory. A pool's role is an argument of its constructor, not a scope that a patch opens around the
maker (`games/oot/patches/pools.c`). The classes and their rules in [memory.md](graphics/memory.md) stay as they are,
the guard on uploaded pools included. GPU addresses stay NVN-style until nothing stored in memory holds one.

### 5. Textures and render targets

The largest one: `nvn_tex` is used across the renderer, and texture loading is still a hook on the game (`assets.c`).
Lookups of "which texture lives at this address" (`nvn_tex_live_at`) become references to the texture. Texture loading
itself should become libs' first.

### 6. Removal

`gpu_cmd_api.h`, `vk_list_api.h`, `nvn_api.h` and `rx_nvn.h` end here: no `extern "C"`, no `void *` for an object, no
NVN type between libs and the renderer.

The proc list, the object storage types, the table of 735 procs (`gfx_GameProcs.cpp`) and `runtime/nvn_native.c` leave
OoT's build.

## Why commands before memory

Commands touch the fewest shared parts: the typed calls exist, no object changes its layout, and `ounce check` compares
every command. Memory first would change the objects while every command still reads them through the NVN layer.

## Risks to settle early

- **Objects inside game classes.** Many engine classes hold NVN objects at fixed offsets (`agl_DrawHolder.h`,
  `agl_Draw.h`, `gsys_Smaa.h`), so their room must stay while game code reads fields after them. A reference to a libs
  object can lie in that room. But the game copies texture objects by value, so a reference needs a rule for who owns it.
- **Game code that reads an NVN object without a call.** The recount cannot see it. Before stages 3, 4 and 5, search
  for reads of each object's fields.
- **Speed.** Stage 1 took out 0.4 ms (kokiri_outdoor) and 1.0 ms (hyrule_field) of the CPU time spent recording a frame, out
  of 5.9 and 11.3 ms (one run of 6000 frames a build and scene). The frame got 2 to 4% shorter.

## How each stage is checked

`ounce check` against the commit before it, `verify full` on the batch, a run with `debug.validation`, and CPU time a
frame in `kokiri_outdoor` and `hyrule_field` before and after.
