# Vulkan from libs without the NVN layer: the plan

How libs gets from calling NVN to calling Vulkan, and in what order. **Stages 1 and 2 are done, and stage 3's core is**
(programs, samplers, descriptors, fixed state, the typed `gpu_cmd_api.h`); the game's small functions around them are being
ported. The renderer it builds on is described in [architecture.md](direct/architecture.md); its rules are in
[direct-backend-plan.md](direct-backend-plan.md).

## Where we are

No function of OoT's own code calls NVN any more (`ounce nvn oot`: 0 in the coverage runs). libs records a command with one
call of the renderer's (`vk::DrawArrays` in `libs/src/vk/vk_cmd_api.cpp`). Its pools, buffers, textures, programs and syncs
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
   (the window, settings, logs: `host.h`, `settings.h`, `hos_window.h`) stays C until the runtime is C++ too.

## Stages

Each stage lands by itself, with the game playable. None keeps a switch between old and new in a normal build.

### 1. Commands (done)

`CommandBuffer`'s methods call the `gpu_*` functions; the backend interface between them is gone, and the unit tests link
a recorder of those functions (`libs/tests/gpu_recorder.h`). Of what the layer did on the way:

- **The checks of the arguments** and the copies of texture objects that a list keeps are the renderer's
  (`libs/src/vk/vk_cmd_api.cpp`).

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
the guard on uploaded pools included. GPU addresses stay NVN-style until nothing stored in memory holds one.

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
| 6 | (done) A texture holds a counted reference to its image, beside the image's key (storage address and shape); `debug.image_refs` compares both | none | `vk_image`, `vk_pool`, `vk_pass`, the lists' kept textures | 5 |
| 7 | The key goes. Each case of "the same storage and shape has the same content" gets an owner: transient targets made again each frame, terrain normal maps, tiles made again over storage nobody writes | none | `vk_image`, `ounce_TransientPool`, `tera_TileUpload` | 6 |
| 8 | A render target's slot owns its images; SMAA's edge data, a texture read as a buffer, gets a buffer | none | `agl::DynamicTextureAllocator`, `gsys_Smaa` | 7 |

#### Step 7: the image goes with its last holder

The key does two jobs today. It finds the image of a texture that a list kept, and it gives a texture made again over the
same storage the image with the old content. Each gets a holder with counts.

- **A list holds the images it names**, as it holds its memory regions (`List::mem_refs`) and programs: one count an image,
  taken when a command names it (targets, copies, clears), for a packet as for a list with command buffers. A packet that is
  copied into its caller gives the caller counts of its own. The kept copy of the texture (`kept()`) then lies in the list,
  not in a table for the session.
- **It gives them back when the list is freed** (`list_unref`): after its last holder, its last caller and its last
  submission. A submission lets go of its lists when their work is sent, not when it is done. So the image still waits
  for the timeline value of the work sent until then, as now (`dead_value`).
- **A list that is never submitted** is freed by its last holder on the same path, so nothing else is needed. One that is
  kept (a bank of a recorder that is not used again, a model's lists) keeps its images: the log's line counts the images
  that only a list holds.
- **A sampled texture is not named by a list.** Draws read it by its id from the descriptor pool, and the handle may be read
  as late as the submission. Only the 8 presents after the last texture's end keep such an image until those lists are
  sent. They stay, for every image; a count in the pool's entry would keep the image of each id that is not used again.
- **Content that outlives its texture** has these holders: the transient pool, for a slot's images (until step 8); the
  tile, for a terrain tile and its normal map, from its load until its memory is given to another; the texture store's
  record, for a prepared texture, by its content as now. A move of a tile's memory then hands the image on, and
  `vk::MoveStorage` copies nothing.

First a count, before anything goes: with `debug.image_refs`, every texture that finds an image which was there before,
by these kinds and "another". "Another" has to be 0, or to get a holder, in hyrule_field, trail_warps and a load of a save.

Step 7 must not break:

- a transient target made again each frame, under another serial, that keeps its image;
- a normal map that is drawn once, whose texture is made again after a save loads;
- textures of one storage in two formats of the same size a texel, which share an image;
- a tile that moves while a list not yet sent reads the old place;
- a texture ended between a list's recording and its submission.

**Test.** `gpu_cmd_api_test` with counted images: a list records a copy from a texture; the texture ends; another is made
over its storage; the presents pass. The first image has to be there, and the list's command has to name it, until the list
is freed. Then it goes, once. The same with a list that is never submitted, with a packet called twice, and with a sampled
texture, which goes by its presents alone. In the game: trail_warps with `debug.validation=1`, where an image destroyed in
use is an error (`VUID-vkDestroyImage-image-01000`).

Rules that come from the game's code:

- The room and the fields after it stay: `agl::TextureObject` has its reference count right after the texture (+0x80), and
  the game changes such counts inline. A reference to an image lies in the texture's own reserved bytes (+0x30).
- The game copies `agl::TextureData` (0xc0 bytes: the place, the shape, a registered id), not the texture object. That no
  code copies the object itself is likely, not proven: copies of a fixed size were not searched. A copy must not count.
- A compaction moves a texture's storage and never its image: end and making at the new place keep the serial.
- An image lives 8 presents past its last texture, and until the GPU is done with it.
- The storage stays an address range with no Vulkan buffer: the game's heaps, compaction and eviction work on it.

The twin's child runs the game's bodies, which fill builders on their stacks. As pools and buffers do, it answers the procs
of 2 and 3 itself where a function under the twin needs them.

### 6. Removal

`gpu_cmd_api.h`, `vk_list_api.h`, `nvn_api.h` and `rx_nvn.h` end here: no `extern "C"`, no `void *` for an object, no
NVN type between libs and the renderer.

The object storage types and the table of 735 procs (`gfx_GameProcs.cpp`) leave OoT's build.

### 7. GPU memory is libs'

First a table for `hyrule_field`: every byte of video memory by owner and purpose, what is there twice, what nothing ever
wrote, and what is free room in our blocks. Then libs decides it as a whole: who allocates, for how long, from which kind of
memory, and what leaves when it gets tight. The game's budgets and pool sizes are a console's and stay only where its own
code reads them.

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
