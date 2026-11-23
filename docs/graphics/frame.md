# Submission, synchronization and present

## Single recording, in-order GPU submission

We do **not** replace OoT's pass scheduler with a host-reconstructed frame graph. Instead, the host executes the game's own command buffers in the **exact order the game submits them**:

- Command buffers record directly into Vulkan command buffers once on the recording thread — no `REC()`/`NOP_*` byte-stream serialization, no `nvn_list.c` control-memory marks or 25,000-recording sweeps, and no decode pass at submit.
- When the game calls `nvnQueueSubmitCommands` (12 call sites across OoT), the host flushes any dirty CPU-written pages for `DEVICE_LOCAL` pools, snapshots any deferred-bind arrays needed by that submission, and submits the recorded Vulkan command buffers to the GPU **in the game's submission order**.
- Cross-queue events (`nvnCommandBufferSignalEvent`, `nvnCommandBufferWaitEvent`, `nvnEventSignal`) and sync objects (`nvnQueueFenceSync`, `nvnSyncWait`, `nvnQueueWaitSync`) map directly onto Vulkan timeline semaphores and barriers while preserving exact submission ordering.
- Because small bidirectional buffers live in `HOST_VISIBLE | HOST_COHERENT | HOST_CACHED` memory ([GPU memory and buffers](memory.md)), GPU writes become visible to the CPU upon `nvnSyncWait` / `nvnQueueFinish` completion via standard Vulkan memory visibility — eliminating per-pool readback copy-out orchestration for those buffers.

## Lifetime

- Every command buffer slot, staging slice, destroyed pool, and retired render target carries the timeline value of the last submission that referenced it and is freed/reused only after the GPU passes that value.
- Command handles are managed directly by host object lifetime rather than by scanning guest control memory for overwritten `COPY_MARK` tags.

## Present

- `nvnWindowAcquireTexture` and `nvnQueuePresentTexture` drive host swapchain acquisition, composition/blitting (and optional upscaling), and presentation directly.

## Strict rules

- **Fatal on stub:** Any unimplemented queue, event, sync, barrier, or window/present call calls `hos_fatal` immediately.
- Never silently drop an event wait, reorder submissions across a game sync/event boundary, or fall back to a decoded command stream.
