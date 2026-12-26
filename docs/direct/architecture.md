# How the direct back end works

libs (`libs/src/gfx/gfx_CommandBuffer.cpp`) calls the renderer for each command on the calling thread
(`libs/include/vk/vk_Commands.h`). Nothing walks the commands again later.

**When a command needs something it does not carry, take it from the engine code that has it. Never infer it at submit.**
Examples: the pass of a render job (its [key](jobs.md)), the kind of a list, a texture's record in the store.

## What a command list becomes

Who begins a list says its kind (`nn::gfx::CommandListKind`).

| List | Becomes |
|---|---|
| render job | one rendering secondary command buffer that inherits its pass's formats |
| layer list, gate, compute list, queue head | primary command buffers, cut at the waits between the queues |
| immediate list (submitted and waited for, as the save picture's copy) | primary command buffers |
| load-time list (tens of thousands live) | a packet: its ops, expanded into the caller's command buffer at record time |

- Rendering begins at the first draw, so the clears before it become load operations. A barrier, a dispatch, a copy or a
  texture clear ends it, and the next draw loads. Images stay in `VK_IMAGE_LAYOUT_GENERAL`.
- **The console waits where the game asks for no barrier:** after a dispatch before other work, and after a copy or a
  texture clear. The back end adds these (`vk_barrier.h`).
- **RADV has no dynamic-state inheritance and no inherited conditional rendering.** Each secondary sets all its state and
  begins and ends its render condition.

## Data a draw reads

- **Deferred handle arrays are copied at the game's submit.** They cannot be read in place: the game keeps two copies,
  flips them each frame and rewrites most words one present after the submit that read them.
- **Every pool has its region from the moment it is made,** also one the CPU cannot reach: shaders follow pointers that the
  game stores in memory, so a pool may be used that no list names.
- **A dispatch never skips.** What it writes later frames read; a skipped one is lost state, not a glitch. (The foliage's
  grass-cut variant, skipped once, emptied the frame's foliage.) It makes its variant itself or waits.

## Guest memory on the GPU

A pool the GPU uses is a buffer in an arena of its memory type, and its GPU address is the buffer's device address: shaders use
the addresses that the game keeps in memory as they are. An address below 1 GB is that of nothing bound; a shader's read there
gives 0. Storage with no GPU memory of its own has a number from 2^56 on, which no shader can reach. A pool's class comes from its flags
and its maker's role: [memory](../graphics/memory.md). A use outside every pool stops the game.

## Textures

- The back end never reads texture storage in guest memory: texels come from the store, from an upload that names them, or
  from the GPU. It has no block-linear code and no ASTC decoder ([converters](converters.md)), no cache keyed by bytes and
  no page tracking.
- A loaded texture that the store does not know is an error, named with the game's call.
- Sparse textures are not supported. A virtual or physical pool may only be render-target storage.

## Reports and render conditions

A report is a Vulkan query whose result a compute step writes to its guest address; a condition is conditional rendering on
the low word of its first counter. See `libs/src/vk/vk_query.h`.

## Submission

Both of the game's queues go to one Vulkan queue with one timeline semaphore; chunks are ordered so that each wait follows
its signal. A wait whose signal comes from the CPU is held on the host. A sender thread calls `vkQueueSubmit2`.
