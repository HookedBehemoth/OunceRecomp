# Pool users

This page says what the game does with gsys's GPU memory blocks. It comes from reading the code, not from runs. How a
pool is backed on a PC is in [memory](../graphics/memory.md).

Some patches move a CPU write or reset onto the GPU's command list. They are now switches for comparing, off by default:
`debug.cullgpureset`, `debug.depthgridgpu`, `debug.gpureaders`, `debug.vfxgpu`. Each patch file's head comment says what it does.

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

- **Memory:** a double-buffered constants block (0x390); two slots of 0x3970 bytes (a 0x240-byte header, 32 × 18 cell
  pairs, a frame stamp at +0x1540, 0x2420 bytes of camera data at +0x1550); a 0x5b40 block.
- **CPU:** each frame `depth_grid_frame_begin` picks the slot and `depth_grid_camera_write` fills its camera data.
  `report_reader_a` reads the slot stamped one frame back, else the one stamped two frames back. At 60 fps it is nearly
  always two frames.
- **GPU:** `pass_occlusion_grid_gather` writes the header, the cells, the stamp, and 0x900 bytes at +0x20 of the camera data.
  The GPU culling reads the slot in the same frame.

## The query object (`depth_grid_buffers_create`)

- **Memory:** 0x330 bytes, at `texdata_model_procedural`'s +0xc80, made with 5000 and 5000. +0x8: 5000 zeroed records of
  0x90 bytes. +0x180: 5000 × 16 bytes of 1e6. +0xf0: 7000 × 16 bytes, double-buffered. +0x2a0: constants. 4999 free ids.
- **CPU:** `cull_gpu_dispatch` gathers up to 2000 queries a frame into +0xf0's next copy and dispatches. It reads nothing.
- **GPU:** the program keeps state per id in +0x8 and +0x180.

## The GPU culling lists (`cull_gpu_object_a_create`, `cull_gpu_object_b_create`, `cull_gpu_results_create`)

- **Memory:** object a has the lists, instance buffers, indirect arguments and six double-buffered result lists. Object b
  is the vegetation culling ("GatherLeaf", "GatherUndergrowth", "GatherTurf"). A list starts with records of two counts:
  mesh-draw groups and appended items.
- **CPU:** `cull_gpu_lists_reset` (main thread, from `cull_frame_begin`) flips each list, reads the counts that the GPU
  filled two frames ago, and resets them. `report_reader_b` does it for the result lists' 0x40-byte headers.
  `actor_records_read_a` reads object b's counts. `mesh_drawer_d` uses the counts while it records draws.
- **GPU:** the culling programs append with atomics (group count by max, items by add) and reset the other records.
  Indirect mesh draws read the records. More: [engine classes](engine-classes.md#the-gsys-gpu-culling-lists).

## The vegetation task blocks (`cull_task_block_create`)

- **Memory:** a double-buffered parameter layout (a count at +4, 0x40-byte records at +0x4c, arrays at +0x10, +0x40, +0x58,
  +0x70). Two are object b's; two are made by `cull_task_block_fill`, at a scene's load on SceneLowPriority.
- **CPU:** `cull_veg_task_records_write` writes object b's count and records each frame. `cull_task_block_fill` writes its
  block once. `cull_address_block_create` later stores an 8-byte GPU address (0x80c64a28) into the pool
  `cull_task_block_fill` grew. If that address is lost, no grass or leaves are drawn. The CPU reads none of these.
- **GPU:** compute only. `a54f19e927d8faef` and `383a566958350efe` reach object b's blocks through addresses at c4+0x40 and
  c4+0x80. `3e6fe279463b020e`, `4247f1b4c3ce6cf3`, `5b9ba94d1c822e80`, `78ccf14779ec3efb` and others go through stored addresses.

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

- **Memory:** Vfx3's resource pool (0x22). A GPU emitter's particles are records of 0x100 bytes (some 0x110 to 0x140).
- **CPU:** `vfx_particle_init_callbacks` runs the emitter plugins' setters for a new particle (+0x80, +0x90, +0xa0, +0xf0 to
  +0xfc among them). A setter stores only a value that differs from the record's.
- **GPU:** the emitter's program (`vfx_compute_2x1`, recorded by `vfx_compute_pass`) updates each live record in place: +0x80,
  +0x90, +0xa0 and one word at +0xf4 to +0xfc. The draws only read. Kokiri bridge: about 715 setter words a frame.

## The save picture (`texdata_serialize_jpg`)

`texdata_copy_to_buffer` copies the texture into the block, submits and waits. Then the CPU encodes the pixels as JPEG.
Once per capture. DKB's is 0x81663430.

## Other readers

- **Object b's grass-cut ring:** `cull_grass_cut_dispatch` is its only GPU writer. Its count stays 0 at the Kokiri
  bridge and in Market.
- **`dynres_timing_block_create`, `gpu_result_block_b_create`:** read by `dynres_gpu_timing_read` (only while dynamic resolution
  times items) and `gpu_result_block_b_read`.
