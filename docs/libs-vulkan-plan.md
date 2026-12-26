# Vulkan from libs without the NVN layer: the plan

How libs gets from calling NVN to calling Vulkan, and in what order. **Stages 1 and 2 are done, and stage 3's core is**
(programs, samplers, descriptors, fixed state, the typed `vk_Commands.h`); the game's small functions around them are being
ported. The renderer it builds on is described in [architecture.md](direct/architecture.md); its rules are in
[direct-backend-plan.md](direct-backend-plan.md).

## Where we are

No function of OoT's own code calls NVN any more (`ounce nvn oot`: 0 in the coverage runs). libs records a command with one
call of the renderer's (`vk::DrawArrays` in `libs/src/vk/vk_Commands.cpp`). Its pools, buffers, textures, programs and syncs
are the renderer's classes, and the device's questions are a table (`vk_Device.cpp`).

What is left of NVN is the room of its objects. Pools, buffers, textures, programs and syncs live in the
game's memory in NVN's sizes, and the renderer reads some of those structs (`vk::Texture` above all) directly.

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
   (settings and files: `ounce_Settings.h`, `os.h`) stays C until the runtime is C++ too.

## Stages

Each stage lands by itself, with the game playable. None keeps a switch between old and new in a normal build.

### 1. Commands (done)

`CommandBuffer`'s methods call the `gpu_*` functions; the backend interface between them is gone, and the unit tests link
a recorder of those functions (`libs/tests/gpu_recorder.h`). Of what the layer did on the way:

- **The checks of the arguments** and the copies of texture objects that a list keeps are the renderer's
  (`libs/src/vk/vk_Commands.cpp`).

### 2. Lists, submission, sync, present

**Lists (done).** A command buffer begins, fills and ends the renderer's list itself. Who begins a list says its kind
(`nn::gfx::CommandListInfo`), and who keeps one holds a `CommandListRef`: [list-lifetimes.md](graphics/list-lifetimes.md).
Command and control memory, their callbacks, the byte counts and the recordings that only measured are gone.

**Queues, syncs, events and the window (done).** `nn::gfx::Queue`, `Sync`, `Event` and `Window` are libs' classes over
the renderer's timelines. The NVN procs for them are gone, and with them the queue
builders, the queues' memory, the events' words, the window's acquire sync and the flushes. `DisplayFrame` calls
`DriverQueues::SubmitWaitingAndFrame` itself, without the game's delegate.

### 3. Programs, samplers, descriptors, fixed state

Small objects with few makers. The state objects are plain values; the renderer takes libs' structs for them.

### 4. Memory pools and buffers

libs makes the Vulkan memory. A pool's role is an argument of its making (`nn::gfx::PoolMaker`): done, libs makes
every pool. The classes and their rules in [memory.md](graphics/memory.md) stay as they are,
the guard on uploaded pools included. GPU addresses are Vulkan device addresses.

### 5. Textures and render targets

The largest one. Texture loading is libs', the files used in place and the terrain
tiles included, and nothing asks any more which texture lives at an address. No game function calls a texture proc
(`ounce nvn oot`), so what remains is between libs and the renderer.

| # | Step | Procs that go | Who asks for them | Waits on |
|---|---|---|---|---|
| 1 | (done) The table of live textures (`live[]`) goes: written at each making, read by nobody | none | nobody | nothing |
| 2 | (done) A view is a value, `vk::TextureView`, in NVN's 16 bytes (the game keeps it on its stack and in `nn::gfx::TextureView`) | the 11 `nvnTextureView*`, the view offsets, `ReadTexels`, `WriteTexels` and their empty flushes | `nn::gfx::TextureView`, `agl_TextureTexels`, `agl_WindowBlit`, `gsys_Smaa*`, `vfx_System`; the renderer reads it | nothing |
| 3 | (done) A texture's description is libs' (`nn::gfx::TextureDesc`), its storage size, alignment and classes are functions of it | the 36 `nvnTextureBuilder*` | `gfx_Texture`, `agl_RenderManagerInit`, `agl_RenderTarget`, `agl_TextureRegistry`, `agl_WindowBlit`, `gsys_SmaaSetup`, `ui2d_GlyphTexture` | nothing; `agl_TextureData.cpp` calls stay as they are |
| 4 | (done) The object is `vk::Texture` in NVN's 0x80 bytes: made, ended, moved and asked directly; a move keeps the serial, and the maker's name is an argument | `nvnTextureInitialize`, `Finalize`, the getters | `nn::gfx::Texture`, `agl_TextureRegistry`, `agl_TextureData` (rebind, move) | 3; the texture data manager's commits (wt/textures), which touch `agl_TextureData` |
| 5 | (done) The renderer takes `vk::Texture` and `vk::TextureView`; its shape and storage layout are `vk::TextureShape` and `vk::TextureLayout`, in place of `nvn_tex` and `nvn_texdesc`. | none | `libs/src/vk`, `ounce_NvnTexels`, `ounce_TransientPool` | 2, 4 |
| 6 | (done) A texture holds a counted reference to its image, beside the image's key (storage address and shape) | none | `vk_image`, `vk_pool`, `vk_pass`, the lists' kept textures | 5 |
| 7 | (done) An image goes with its last texture, at once. A terrain tile holds what the GPU drew into its memory (`vk::TileImage`) | none | `vk_image`, `tera_StreamLoad`, `tera_StreamJobs` | 6 |
| 8 | (done) SMAA's list of edges, a texture used as a buffer, has a buffer, and the render targets' range is no buffer. A target's image is held by its texture (7), which a slot keeps while it is parked: 185 images made in 33,000 frames, so a slot has no use for images of its own | none | `gsys_Smaa` | 7 |

#### Whose image it is

- **A texture holds its image**, and the last one's end destroys it: the game ends a texture when nothing that it gave the GPU
  uses it any more. Textures over one storage in one shape share an image, and so do prepared textures of one content.
- **A terrain tile holds the images that the GPU wrote**, from its load until its memory is freed. Its normal map is drawn
  once, and the texture over it is made again after a save loads. A compaction moves the tile, never the image.
- **A list's copy of a texture**, a load-time list's or a capture's, has a hold on the image of its own. No key finds an image
  after the texture is made.

Rules that come from the game's code:

- The room and the fields after it stay: `agl::TextureObject` has its reference count right after the texture (+0x80), and
  the game changes such counts inline. A reference to an image lies in the texture's own reserved bytes (+0x30).
- The game copies `agl::TextureData` (0xc0 bytes: the place, the shape, a registered id), not the texture object. That no
  code copies the object itself is likely, not proven: copies of a fixed size were not searched. A copy must not count.
- A compaction moves a texture's storage and never its image: end and making at the new place keep the serial.
- The storage stays an address range with no Vulkan buffer: the game's heaps, compaction and eviction work on it.

The twin's child runs the game's bodies, which fill builders on their stacks. As pools and buffers do, it answers the procs
of 2 and 3 itself where a function under the twin needs them.

### 6. Removal (done)

The renderer's interface has a typed header for each subject. The table of the 735 procs is in the twin and the coverage build
alone (`libs/src/ounce/ounce_NvnProcs.cpp`), and `nvn_api.h` is data of `tools/re`.

### 7. GPU memory is libs'

First a table for `hyrule_field`: every byte of video memory by owner and purpose, what is there twice, what nothing ever
wrote, and what is free room in our blocks. Then libs decides it as a whole: who allocates, for how long, from which kind of
memory, and what leaves when it gets tight. The game's budgets and pool sizes are a console's and stay only where its own
code reads them.

#### Resources stay with the game's objects

The renderer finds much of what it needs in tables of its own, by an address or a key, where the game's object could hold it.
Each goes when its object has it. Sizes and offsets stay: the data goes into bytes of the object that are ours.

| # | Table | Finds | Goes to |
|---|---|---|---|
| 1 | (done) `by_serial`, `links` (`vk_assets.cpp`) | a texture's asset record, and the record for the object's next making | the texture's image; an argument of the making (`vk::TextureContent`) |
| 2 | (done) `by_key` for a storage address (`vk_image.cpp`) | the image over a storage in a shape | the texture; who makes a second texture over a storage names the first (`agl::TextureData::PlaceOver`). A tile's are found in the tile |
| 3 | (done) `tile_places` (`vk_image.cpp`), `s_WrittenTiles` (`ounce_NvnTexels.cpp`) | a terrain tile by address; the tiles written | `tera::ResourceData::tile_image`; a bit of its `load_flags` |
| 4 | (done) `Pool::caps` (`vk_image.cpp`) | the bytes of a render target's slot | nothing: `agl_DynamicTexturePlaces` measures the image before it makes the slot |
| 5 | `pools` (`vk_memory.cpp`) | a pool by address | `vk::MemoryPool` (212 bytes of it are free) |
| 6 | `List::mem_refs`, `retired` (`vk_memory.cpp`) | the pools a list uses, and those waiting for the GPU | nothing: the game ends a pool when the GPU is done with it. First a run with the validation layer |
| 7 | `formats_by_key` (`vk_pass.cpp`), `s_Hashes` (`ounce_Passes.cpp`) | a pass's formats | (stays) the keys are built again each frame, so the pass has no object that could keep them |
| 8 | `s_Works` (`agl_JobWork.cpp`) | the waits and dispatches of a pass's jobs | (stays) neither the pass record nor the command list has room for it; an entry lives for one frame |
| 9 | (done) `s_States` (`ounce_TextureEvents.cpp`) | whether a texture is live, cached or an alias; how many are cached, for the eviction | `agl::TextureDataUnit::hostState` |

`regions` stays while the game binds buffers by address; where it has a `Buffer`, that names the pool. What stays: what is shared
by content (prepared images, shader code, objects and constants), the caches' indices, the descriptor table, whose numbers are the game's.

### 8. Performance

After stage 7, with nothing else running on the PC: no agents, no builds. Background work makes the numbers useless.

1. **Measure.** One report a scene, the same scenes each time, the spread of repeated runs with it:
   - CPU: each thread's time by phase of the frame, and what it waits for;
   - GPU: time by pass, idle time, barriers and what they wait for;
   - copies: bytes and number a frame by direction (RAM to VRAM, back, within VRAM) and by cause;
   - frames that took too long, and why.
   What `ounce profile`, `debug.gputime` and `debug.pstats` give already is used, not made again.
2. **The renderer**: what we leave on the table ourselves. RGP captures for barriers, idle time and occupancy; RGA for the
   costliest shaders' registers and spills.
3. **The game and libs**: what they ask for that a PC does not need, or could ask for in another way.

**Linked shader stages** were tried and dropped: at equal frame rates about 2 % of GPU time in hyrule_field and nothing in kokiri, for 64 % larger
binaries. The patch is `/mnt/multimedia/hookshot-scratch/stage3/linked_trial.patch`; repeat it with nothing else running.

Each change is measured alone against the report, and one that gains less than the runs differ goes.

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
