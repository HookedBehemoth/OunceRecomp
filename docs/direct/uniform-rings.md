# Uniform data

This page describes how OoT's uniform data reaches the GPU. How the pools are backed is in
[memory](../graphics/memory.md). The facts come from the code and from the runs in `work/assets/native/uniform-buffers.md`.

## The paths

| Path | Made by | Written by | Bytes |
|---|---|---|---|
| Object blocks | `ubo_object_pool_alloc`, in the general pools (0x22) | their owners, in place | 40 to 60 KB written a frame; 0.55 to 0.97 MB bound |
| The dynamic ring | `agl_dynamic_uniform_block_init` (from `dta_create`): 16 MB | `ubo_ring_16mb` copies the data in when it allocates | about 26 allocations a frame of 256 to 1,280 bytes |
| Inline updates | the 64 KB block of `dta_create` | `nvnCommandBufferUpdateUniformBuffer`, about 80 a frame, 2 KB | the 2D path; the CPU never writes it |

`cull_query_block_alloc` (0x8366d570, also inlined at 0x83647b20) makes report slots and storage, not uniform buffers.

**Object blocks.** A block holds copies × elements members. The byte at +0x4a holds the copy count (low nibble) and the current
copy (high nibble). An owner flips the copy right before it writes, so it never writes the copy bound last frame. Static
models have one copy. Blocks at 60 fps:

| Block | Size | Writers |
|---|---|---|
| Camera, per view | 13,568 B, 2 copies | `ubo_view_camera_write`, `ubo_model_scene_view_write`, `ubo_view_pool_write`; 10.8 KB written, 11.4 KB read back |
| Environment, per view | 16,960 B, 2 copies | `ubo_env_block_write`, at the first bind each frame; 0.8 KB |
| Small, per view | 240 B | `ubo_param_dirty_write`, `ubo_view_small_block_write`, `f_80680730`; 0.5 KB |
| Shape, material, skeleton | 256 B, 976 B, 13,440 B | `ubo_shape_block_write`, `ubo_param_dirty_write` (the next frame's calc jobs), `f_80bd1d00`, `f_800a8ae0`, `f_8051c740`, `f_800acfa0`; 1.8 KB |
| Deformable, per instance | 150 to 180 B | `draw_deformable_model`, the binder itself; 2.5 KB |
| Sky, Vfx3 | 464 to 2,432 B | `sysbind_ubo_block`, `vfx_emitter_ubo_write`, `vfx_emitter_c14_write` |

Camera, shape and skeleton blocks are written after their binds are recorded and before the frame's gate. Code that reads
uniform contents when a bind is recorded gets them wrong.

**The ring.** `ubo_ring_16mb` bumps an offset with a compare-and-swap and starts again at 0 when a request does not fit. Nothing
fences it against the GPU: 16 MB lasts several hundred frames. The data is complete when the call returns.

## How far the GPU runs behind

Two copies are enough while the GPU is at most one frame behind. The game ensures it, and the back end keeps it:

- `frame_end_wait_and_gate` waits for the previous frame's fence, then the window's, and only then signals the gate that
  the next frame's work waits for.
- A CPU wait on an NVN fence waits until its submission is sent, then for its value on the GPU.
- Work after the gate's wait is held on the host until the CPU signals.
- The present has three slots and waits for the fence of three presents ago. Lists reach the queue up to two presents after
  they were begun (the transient pool's `REUSE_AFTER`).

## DKB

The same code at other addresses: `ubo_object_pool_alloc`, `ubo_object_block_alloc_b`, `gsys_gpu_heap_pool_create`,
`agl_dynamic_uniform_block_init`, `ubo_ring_alloc` (`games/dkb/labels.txt`). Its writers are not traced.
