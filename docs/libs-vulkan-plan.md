# Vulkan from libs without the NVN layer: the plan

How libs gets from calling NVN to calling Vulkan, and in what order. **Stage 1 is done**; the others are not started. The
renderer it builds on is described in
[architecture.md](direct/architecture.md); its rules are in [direct-backend-plan.md](direct-backend-plan.md).

## Where we are

No function of OoT's own code calls NVN any more ([the recount](graphics/seam/nvn-ownership.md) gives 0 in every
section). A command that libs records is two calls:

| Step | Where |
|---|---|
| 1. `CommandBuffer::Draw` asks for the open list (`nvn_cmd_record`, which counts the console's command bytes) | `libs/src/gfx/gfx_CommandBuffer.cpp`, `runtime/nvn_native.c` |
| 2. `gpu_draw_arrays` records the Vulkan commands | `renderer/vk_cmd_api.cpp`, `vk_draw.cpp` |

Everything else that libs asks of the GPU still goes through the NVN layer: `nvn::X` in `gfx_NvnBackend.cpp`, a stub that
packs the arguments into an emulated ARM register block (`games/oot/patches/frame_spine.c`), and `runtime/nvn_native.c`,
which unpacks them.

What makes the layer more than a pass-through is its objects. Pools, buffers, textures, programs and syncs live in the
game's memory in NVN's sizes, and the renderer reads some of those structs (`nvn_tex` above all) directly.

## Decided

1. **`renderer/` stays, and the NVN layer goes completely.** libs calls the renderer directly, and the renderer's
   interface takes libs' types instead of NVN's. If a stage shows that the layer cannot go this way, the renderer moves
   into `libs/` and is overhauled there instead.
2. **Donkey Kong Bananza is dropped.** It was the only game whose own code still called NVN.
3. **`ounce twin` is given up for functions that make GPU calls.** It compares a port with the game's body by their NVN
   calls, and libs makes none after stage 1. Their ports are checked with `ounce check`, `ounce statecmp` and the
   pictures. The twin stays for functions that only compute.

## Stages

Each stage lands by itself, with the game playable. None keeps a switch between old and new in a normal build.

### 1. Commands (done)

`CommandBuffer`'s methods call the `gpu_*` functions; the backend interface between them is gone, and the unit tests link
a recorder of those functions (`libs/tests/gpu_recorder.h`). What stays on NVN procs, for stage 2: a command buffer's
`Initialize` and `Finalize`, its memory and callbacks, `BeginRecording`, `EndRecording`. Of what the layer did on the way:

- **The console's command bytes** are counted by the same call that gives the open list. agl sizes and splits its command
  memory by them (`agl_DrawHolder.cpp`, `agl_LayerList.cpp`, `agl_DisplayFrame.cpp`); the count goes with that memory.
- **The checks of the arguments** and the copies of texture objects that a list keeps are the renderer's
  (`renderer/vk_cmd_api.cpp`).
- **Asked per bind or write, still through the stub:** `GetTextureHandle`, `GetImageHandle`, `BufferGetAddress` and the
  flushes of mapped ranges.
- **The list's kind** is still worked out from the caller's return address and frame (`gpu_classify`), in `BeginRecording`.

### 2. Lists, submission, sync, present

A command handle becomes the list itself, not a number looked up in a table (`runtime/nvn_handles.h`). Queues, syncs,
events and the window become libs' classes over the renderer's timeline. Command and control memory go.

What stage 1 found out for it:

- `gpu_classify` reads the zeroed registers for libs' lists; their kind comes from the name given just before
  (`gpu_name_next_list`), which `BeginRecording` can take as its argument.
- Many callers build a temporary `CommandBuffer` from the native pointer, so the open list has to be reachable from the
  native object.
- The console's bytes differ by the form of the call (a plain indexed draw is 48, an instanced one 44).
- libs reads an event's GPU address straight out of `nvn_event`.

Risk: threads and list lifetimes. A handle today lives as long as the control memory it was recorded in, so every list
kept across frames needs an owner first.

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
