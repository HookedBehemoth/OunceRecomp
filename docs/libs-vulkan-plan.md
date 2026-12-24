# Vulkan from libs without the NVN layer: the plan

**A draft: nothing here is decided or started.** It says how libs gets from calling NVN to calling Vulkan, in what order,
and what has to be decided first. The renderer it builds on is described in
[architecture.md](direct/architecture.md); its rules are in [direct-backend-plan.md](direct-backend-plan.md).

## Where we are

No function of OoT's own code calls NVN any more ([the recount](graphics/seam/nvn-ownership.md) gives 0 in every
section). A draw that libs records still goes through all of this:

| Step | Where |
|---|---|
| 1. `CommandBuffer::Draw` calls its backend's virtual function | `libs/src/gfx/gfx_CommandBuffer.cpp` |
| 2. the backend calls `nvn::CommandBufferDrawArrays` | `libs/src/gfx/gfx_NvnBackend.cpp` |
| 3. a stub packs the arguments into an emulated ARM register block, zeroed first | `games/oot/patches/frame_spine.c` |
| 4. the NVN layer unpacks them, finds the open list, counts the console's command bytes | `runtime/nvn_native.c` (3,200 lines) |
| 5. `gpu_draw_arrays` records the Vulkan commands | `renderer/vk_cmd_api.cpp`, `vk_draw.cpp` |

Step 5 already is a direct Vulkan recorder with typed calls (`renderer/api/gpu_cmd_api.h`). **Steps 2 to 4 are what goes.**
They are there because the game's code used to make the same calls; it no longer does.

What makes the layer more than a pass-through is its objects. Pools, buffers, textures, programs and syncs live in the
game's memory in NVN's sizes, and the renderer reads some of those structs (`nvn_tex` above all) directly.

## Decisions needed

1. **Keep `renderer/`, or write a new recorder in `libs/`?** Proposed: keep it. libs calls it directly, and its interface
   takes libs' types instead of NVN's. The recorder, pass handling, shader translation and streaming do not depend on
   who calls them. Moving the files under `libs/` can come at the end, as a move.
2. **Donkey Kong Bananza (`games/dkb`).** Its game code still calls NVN, so the NVN layer cannot be deleted while it
   builds. Proposed: OoT stops linking the layer and DKB keeps it, on the same renderer. The price is an adapter from
   NVN's structs to the renderer's new types. Dropping DKB makes stages 3 to 5 simpler.
3. **The twin.** `ounce twin` compares a port with the game's body by comparing their NVN calls. Stages 1 and 2 can keep
   that: a twin build keeps today's backend. From stage 3 on, the objects are no longer NVN's, and the game's body cannot
   run on them. Proposed: finish the ports that need a twin on GPU objects before stage 3, then rely on `ounce check`,
   `ounce statecmp` and the pictures.

## Stages

Each stage lands by itself, with the game playable. None keeps a switch between old and new in a normal build.

### 1. Commands

A backend in `libs/src/gfx` implements `CommandBufferBackend` with the `gpu_*` calls. It replaces `gfx_VulkanShim.cpp`,
which only tests use. Three things the NVN layer does on the way have to move:

- **The list's kind** is worked out from the caller's return address and frame (`gpu_classify`). libs knows it: it becomes
  an argument of the call that begins a list.
- **The console's command bytes** are counted because agl sizes and splits its command memory by them
  (`agl_DrawHolder.cpp`, `agl_LayerList.cpp`, `agl_DisplayFrame.cpp`). Keep the count first; remove it with agl's
  command memory in stage 2.
- **`debug.dlist`** learns that a call is libs' from the stub in step 3.

Done when a normal build makes no NVN command call, and `ounce check` shows no changed command.

### 2. Lists, submission, sync, present

A command handle becomes the list itself, not a number looked up in a table (`runtime/nvn_handles.h`). Queues, syncs,
events and the window become libs' classes over the renderer's timeline. Command and control memory go.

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
- **Speed.** Steps 2 to 4 cost CPU time on every command, but nobody has measured how much. Measure before stage 1, so
  the plan promises nothing it cannot show.

## How each stage is checked

`ounce check` against the commit before it, `verify full` on the batch, a run with `debug.validation`, and CPU time a
frame in `kokiri_outdoor` and `hyrule_field` before and after.
