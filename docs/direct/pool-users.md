# Pool users

This page says what the game does with gsys's GPU memory blocks. It comes from reading the code, not from runs. How a
pool is backed on a PC is in [memory](../graphics/memory.md).

## gsys::GeometryCullingMgr (`gpu_result_block_a_create`)

- **Memory:** made by `job_list_build_b`, at the job list's +0x3b78. Per view, an array of 8-byte GPU addresses
  (GeometryCullingUnitNum, double-buffered objects of 0x98 bytes). One block of GeometryCullingBufferSize bytes (+0xb8)
  with an agl buffer over it (+0x28).
- **CPU:** `cull_cpu_shapes` calls `cull_geometry_slot_alloc` per shape (a bump allocation), then
  `cull_geometry_store_address` stores the slice's address and counts it.
- **GPU:** `cull_geometry_draw_view` draws a view's units as points. The program reads the addresses and writes each
  shape's slice; the shape draws read the slices.
- **Never on:** the constructor sets flags 5 at +0x10c, and both users need bits 0 and 1. DKB's does the same (0x804be87c;
  its memory is `cull_geometry_mgr_memory` 0x804c0d84).

## The depth grid: DepthBufferEx (`depth_grid_slots_create`)

In libs: `agl::OcclusionDepth` (`libs/include/agl/agl_OcclusionDepth.h`, the slot layout `OcclusionDepthData`).
`pass_occlusion_grid_gather` writes a slot on the GPU, the GPU culling reads it in the same frame, and `report_reader_a`
reads the slot stamped one frame back, else two. At 60 fps it is nearly always two frames.

## The query object (`depth_grid_buffers_create`)

In libs: `gsys::GpuCull` (`libs/include/gsys/gsys_GpuCull.h`), made with 5000 and 5000. `cull_gpu_dispatch` gathers up
to 2000 queries a frame and dispatches; the program keeps state per id. The CPU reads none of it.

## The GPU culling lists (`cull_gpu_object_a_create`, `cull_gpu_object_b_create`, `cull_gpu_results_create`)

- **Memory:** object a has the lists, instance buffers, indirect arguments and six double-buffered result lists. Object b
  is the vegetation culling ("GatherLeaf", "GatherUndergrowth", "GatherTurf"). A list starts with records of two counts:
  mesh-draw groups and appended items.
- **CPU:** `cull_gpu_lists_reset` (main thread, from `cull_frame_begin`) reads the counts that the GPU filled two frames
  ago and resets the lists (details in [engine classes](engine-classes.md#the-gsys-gpu-culling-lists)). `foliage_ornament_impostor_draw`
  uses the counts while it records draws.
- **GPU:** the culling programs append with atomics (group count by max, items by add) and reset the other records.
  Indirect mesh draws read the records.

## The vegetation task blocks (`cull_task_block_create`)

In libs: `libs/include/gsys/gsys_Foliage.h` (object b's blocks, `cull_veg_task_records_write`, `cull_task_block_fill`).
What the code does not show:

- `cull_address_block_create` stores an 8-byte GPU address (0x80c64a28) into the pool `cull_task_block_fill` grew. If
  that address is lost, no grass or leaves are drawn. The CPU reads none of these blocks.
- Compute only. `a54f19e927d8faef` and `383a566958350efe` reach object b's blocks through addresses at c4+0x40 and
  c4+0x80. `3e6fe279463b020e`, `4247f1b4c3ce6cf3`, `5b9ba94d1c822e80`, `78ccf14779ec3efb` and others go through stored
  addresses.

## The dedicated-pool path (return address 0x809df2ac)

Not a maker: `gpu_pool_create`'s path for a pool that holds one block. Open: who makes the 0xcc000 pool every frame on
SceneLowPriority. Candidates: the callers of `texdata_block_alloc` and `ubo_object_block_alloc` for texture storage (the JPEG
initializer, `texdata_snapshot_textures`, `f_809e7200`, `f_809e80f0`).

## The probe module (`gpu_calc_block_create`, `storage_block_create`)

- **Memory:** one module (vtable 0x84c7d108). `probe_storage_init` makes the 0x581000 storage block, zeroed.
  `probe_calc_block_init` makes the 150 MB block, split into five objects that the CPU fills when they are made.
- **The five objects:** a header pair; 0x40 bytes of constants; count × 16 bytes; count × 0x20 bytes (0 and 1.0, 35 MB in
  Kokiri); count × 0x80 bytes, zeroed (116 MB).
- **CPU, in play:** `probe_calc_stream_write` (count × 16 bytes a frame), `probe_bake_records_write` (0x80-byte records into
  the fifth object, 0x20-byte ones into the fourth, at x2's indexes), `probe_calc_fields_write`. It reads nothing.
- **GPU:** never bound. `cc62764061c44f6a`, `6935123dc8e37bca` and `5b0baadba86c1489` reach it through the objects' addresses,
  in their small storage buffers at +0, +0x40, +0x80, +0x680 and +0x2190680.

`texdata_storage_block` (0x30e000) is `texdata_model_procedural`'s; its users are not traced.

## Vfx3 particle records (`gsys_vfx_mgr_init`)

In libs: [vfx](../../libs/docs/vfx.md). The records are in Vfx3's resource pool (0x22). The CPU's setters for a new
particle and the emitter's compute program write the same records in place (+0x80, +0x90, +0xa0, +0xf4 to +0xfc); a
setter stores only a value that differs. Kokiri bridge: about 715 setter words a frame.

## The save picture (`texdata_serialize_jpg`)

`texdata_copy_to_buffer` copies the texture into the block, submits and waits. Then the CPU encodes the pixels as JPEG.
Once per capture. DKB's is 0x81663430.

## Other readers

- **Object b's grass-cut ring** (`gsys_Foliage.h`): `cull_grass_cut_dispatch` is its only GPU writer. Its count stays 0 at the Kokiri
  bridge and in Market.
- **`dynres_timing_block_create`, `gpu_result_block_b_create`:** read by `dynres_gpu_timing_read` (misnamed: the
  pixel counts of objects near the camera, only with registered objects) and `gpu_result_block_b_read`.
