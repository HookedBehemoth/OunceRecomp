# Scene and pre-recorded lists

## Guest/host split

**The scene renderer stays in guest code.** Guest code keeps `pass_scene_pipeline`, `draw_shape`, `draw_material_bind`, `draw_instance_loop`, `mesh_drawer_*`, shadows, depth, opaque/XLU, sky/fog/water/vegetation, lighting/post, compute dispatches, render jobs, and shader selection.

We do **not** migrate scene passes one by one into a host batch abstraction. Because `nn::gfx` is inlined into hundreds of call sites across `main`, all scene draws, dispatches, state binds, and barriers enter the host renderer uniformly through the NVN proc table and record **directly into Vulkan command buffers in one pass**.

## Direct single-pass recording by list kind

| Game command list | Vulkan recording | Notes |
|---|---|---|
| Layer lists, gate primary, async-compute, queue head, immediate | Recorded directly into a primary `VkCommandBuffer` on the calling thread | One recording; no `NOP_*` stream, no second decode pass |
| Render jobs (6 worker threads, ~102/frame) | Recorded directly into a rendering secondary `VkCommandBuffer` using the pass-key format table | Pass-key miss falls back to the game's own inline path (never guesses formats) |
| Load-time lists (static vertex, draw, shape, material lists built once at load and invoked via `CallCommands`) | Compact typed replay list (no `NOP_*` byte-stream header/decoding) emitted directly into the caller's active `VkCommandBuffer` at `CallCommands` | These are the only lists NVN reuses across frames; per-frame lists never buffer ops |

## Special scene mechanics kept cleanly at the seam

- **Deferred binds (`Bind*Deferred`):** Snapshotted once at submission into the frame arena before the command buffer executes, preserving late-written material/handle tables without copying everything at bind time.
- **Task and mesh shaders:** Mesh stages run natively; task stages run via the existing compute-to-indirect-mesh step until native gang-submitted task shaders are viable on target drivers.
- **Render-job sync & formats:** Retain only the minimal job pass-key format table and job-sync hooks required by Vulkan secondary command buffer rules (secondary command buffers cannot contain barriers/events/dispatches inside dynamic rendering).
- **Bidirectional scene buffers (culling, grass-cut, depth grid, exposure):** Handled by the memory model ([GPU memory and buffers](memory.md)) rather than per-pass scene rewrites or `PATCH_NOP` reset hacks.

## Strict rules

- **Fatal on stub:** Any unimplemented draw topology, indirect draw, mesh/task call, compute dispatch, render-condition mode, query/report op, or state bind calls `hos_fatal` immediately.
- No per-pass or per-shader special cases in the Vulkan backend.
