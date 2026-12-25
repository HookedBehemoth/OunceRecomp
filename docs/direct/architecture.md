# How the direct back end works

This page explains how the engine's NVN commands become Vulkan work: where the back end takes over, what each kind of
command list becomes, how a draw finds its data, and how a frame is submitted. Read it before you work in `renderer`.
The rules the back end keeps and the open work are in [the direct back end plan](../direct-backend-plan.md).

## The seam

The host's NVN layer, `runtime/nvn_native.c`, keeps the NVN objects: device, memory pools, buffers, textures, samplers,
syncs and events, and a command buffer's open list. Commands are not its: libs (`libs/src/gfx/gfx_CommandBuffer.cpp`)
calls the back end's function for each, on the calling thread (`libs/include/vk/gpu_cmd_api.h`), with the open list that
`nvn_cmd_record` gives. A command proc that the game's own code would call is not implemented and stops the game. The
lists' interface is `libs/include/vk/vk_list_api.h`, the objects' formats are in `libs/include/vk/rx_nvn.h`, and the host's side
is `runtime/renderer.h`. What is still NVN, and how it goes, is in [the plan](../libs-vulkan-plan.md).

NVN alone does not say everything the back end needs. For example, a render job's command list is anonymous. Each
missing fact comes from the engine code that has it: libs' code, or a hook on the game's function:

| NVN lacks | Taken from |
|---|---|
| which pass a render job belongs to | the job recorder's pass key ([render jobs](jobs.md)) |
| the job's target formats | a table keyed by the pass key, filled where the layer lists call their jobs (`libs/src/vk/vk_pass.cpp`) |
| what kind of list a recording is | libs, where it begins the recording (`nn::gfx::CommandListInfo`) |
| final deferred texture handles | a copy at the guest's submit |
| whether a texture's image exists | the texture loader hooks and libs' render-target allocator, at registration |
| report values | the GPU, written to guest memory |

When a command needs something NVN does not carry, take it from the engine code that has it. Never infer it at submit.

## What a command list becomes

Who begins a list says its kind (`nn::gfx::CommandListKind`, the renderer's `GPU_LIST_*` in `vk_list_api.h`).

| NVN list | About this many a frame | Becomes |
|---|---|---|
| render job | 102 | one rendering secondary command buffer that inherits its pass's formats |
| layer list, gate primary | 10 | primary command buffers, cut at cross-queue event waits; it begins and ends rendering and executes its jobs |
| async-compute list, queue head | 12 | primary command buffers |
| immediate list (a one-shot list the game submits and waits for, such as the save picture's copy) | 0, a few at a save | primary command buffers |
| load-time list (vertex list, draw list, binding cache) | tens of thousands live, hundreds of calls a frame | a packet: a compact op array, expanded into the caller's command buffer where it is called |
| a list not classified | 0 in OoT | a packet, counted |

A packet runs where a list calls it. A packet the game submits by itself runs where it is submitted, as NVN runs a
submitted list: at its first submission its ops are recorded into an immediate list, kept for its next submissions.
The statistics line counts the packets submitted by themselves, and the log names each kind once. What a list records
after a part of it was submitted (`CommandBuffer::ContinueRecording`) has the kind of that part.

The packet expander is the only interpreter, and it runs on the calling thread at record time.

## Passes

`SetRenderTargets` notes the targets. The back end begins dynamic rendering lazily, at the first draw, job call or call
of a list that draws, so the clears in between become load operations. A barrier, a dispatch, a copy or a texture
clear ends the rendering; the next draw begins it again and loads. The next `SetRenderTargets` or the list's end ends
the pass. Images stay in `VK_IMAGE_LAYOUT_GENERAL`.

A game barrier becomes one pipeline barrier with the narrowest stages and accesses its NVN bits ask for. Some work
needs a wait that the console makes without a barrier: after a dispatch, the next work that is not a dispatch waits for
it, and work after a copy or a texture clear waits for that. The back end adds these waits itself. Dispatches in a row
wait for each other only where the game puts a barrier. A list records the waits that are due as one barrier, before
its next command.

RADV has no dynamic-state inheritance and no inherited conditional rendering. A secondary command buffer therefore sets
all its state, and a render condition is begun and ended inside it.

## Data a draw reads

| Data | How it reaches the GPU | CPU work per draw |
|---|---|---|
| uniform, storage, vertex and index buffers | the guest address, through a window buffer or a device address | arithmetic |
| textures and samplers bound by handle | an index in one descriptor set (descriptor indexing, updated after bind) = the NVN pool id, written at registration | none |
| deferred handle arrays | the bind reserves words in the frame arena; one copy from the game's array runs at the guest's submit | none |
| handles and addresses inside uniform buffers | read by the shader from the buffer | none |
| inline uniform updates | the bytes go to the frame arena; later draws of the list bind that copy | a range lookup |
| GPU-made draw arguments | indirect draws; the game's culling writes mesh arguments in Vulkan's layout (a patch) | none |

The deferred arrays cannot be read in place: the game keeps two copies, flips them each frame, and rewrites most words
one present after the submit that read them.

Every pool the GPU can use has its region from the moment it is made, including pools the CPU cannot access.
Shaders follow pointers the game stores in memory, so a pool reachable only through a stored pointer must still be
visible.

What a translated program expects at a draw is in [the shader contract](shader-contract.md).

## Guest memory on the GPU

Every memory pool the game makes gets its class when it is made, from its NVN flags and the role of the code that makes
it ([memory](../graphics/memory.md), `libs/include/vk/nvn_pool_role.h`). A pool the GPU uses has a region: a buffer over the
pool's NVN address range, in an arena of its memory type: device-local for VRAM, uploaded and mapped
pools, host-cached for pools that the CPU reads back. For the last two the game's pointer is the Vulkan mapping. Shaders, vertex and index buffers, copies and reports find a region by its NVN address. A use outside every
region stops the game.

## Programs

All programs are in the romfs. The back end translates them with its fork of Eden's recompiler (`third_party/eden`) and
keeps shader objects in caches beside the executable. A table keyed by the NVN program's serial holds the variants and
is read without locks. A program missing at load is compiled then, and the load waits. A program the game set but the
workers have not read yet is read at its first draw or dispatch, which waits for it: a draw the game makes once, such
as the pause picture's, has no later frame. A variant missing in play skips its draw, is counted, and is compiled in
the background. That happens only when the caches lack the variant (a cold run, or a new combination of colour-target
types): a slot's reading, which a draw waits for, makes every variant the caches hold. A known gap: a draw skipped so
into a target that later frames read loses that state, not only a frame's picture. A dispatch never skips: one whose variant is not made yet makes it on its own thread, or waits for the
worker that has it, at the load as in play, because what a dispatch writes the next frames read (the foliage's draw
list: its grass-cut variant's first dispatch, skipped, emptied that frame's foliage).

## Textures

- **Asset textures** are images made at registration from the prepared pack (`ounce tool textures`). The loader
  hook skips the game's texel copy, so guest texel pages stay unbacked. The back end follows the game's own texture
  events and frees an image when the game destroys its texture. See [texture streaming](texture-streaming.md).
- **Render targets** have an image per stable slot of libs' allocator (`libs/src/agl/agl_DynamicTexturePlaces.cpp`).
  Transient targets live in one constant allocation; see [the transient pool](transient-pool.md) and
  [render targets](render-targets.md).
- **Terrain tiles and other CPU-written texels** arrive linear and are copied into the image at the call; see
  [terrain tiles and CPU texels](terrain-texels.md).

The back end has no block-linear code and no ASTC decoder; both end at the build-time [converters](converters.md). A
texture's texels come only from the store, a game patch's upload or the GPU's own writes. A texture the game loads that
the store has no record of, and a texture with packaged data that is not the store's, are errors: no image, a log line
naming the game's call, and a strict event. There is no texture cache keyed by guest bytes and no page tracking.

Virtual and physical memory pools exist only where a game patch claims them as render-target storage
(the images role, `libs/include/vk/nvn_pool_role.h`): their GPU range has no memory behind it, and `nvnMemoryPoolMapVirtual` does nothing. Any
other virtual or physical pool, and any other mapping, is an error. Sparse textures are not supported.

## Task and mesh shaders

The mesh stage runs natively. The task stage runs as a compute step before the pass, and the mesh stage is drawn with
`vkCmdDrawMeshTasksIndirectEXT`, reading the task's payload from a buffer. See [task and mesh shaders](task-mesh.md).

## Reports and render conditions

Occlusion queries are real Vulkan queries. At the end of the rendering they were recorded in, their results are copied
and one compute step writes each report's 16 bytes (counter and timestamp) at its guest address. The game's CPU readers
then read plain memory. A render condition is Vulkan conditional rendering on the low word of the report's first
counter; `debug.condcheck` counts conditions that need more than that (none seen). The details are in
`libs/src/vk/vk_query.h`.

## Submission

The guest submits on its Presentation Thread. By then every list is recorded Vulkan, in chunks cut at each event signal
and wait. The submit orders the chunks of the guest's two queues so each wait follows its signal, and a sender thread
sends them with `vkQueueSubmit2` on one Vulkan queue with one timeline semaphore. Timeline values are given in order on
the submitting thread, so the game's thread does not wait in the kernel's submit. A wait whose signal comes from the CPU
is held on the host. An NVN sync is the timeline value of its submission's last chunk.

Each recording thread has a command pool, a frame arena, query pools and a task pool per command slot, three slots in
rotation. A slot is reset as a whole once the GPU is past its last submission. A list kept alive longer (a pause, for
example) sets its slot aside, and the thread gets one slot more (`libs/src/vk/vk_cmd.h`).

## Engine code above NVN

The frame above NVN is libs' code, run by `hrhost/` ([the frame spine](../graphics/seam/frame-spine.md)). Texture
loading is libs' too, and leaves the texels out of the game's texture heap ([texture streaming](texture-streaming.md)).
The terrain's tiles keep theirs in their own memory ([terrain tiles](terrain-texels.md)).

The game patches the back end relies on are declared in `games/oot/patches`. To list every patch and the site it
applies to, run `ounce/target/release/ounce-lift scan --game games/oot`.
