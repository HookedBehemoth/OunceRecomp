# Engine classes behind the GPU memory blocks

This page describes the agl and gsys classes that hold GPU memory, in OoT, DKB and MKW. Their users are in
[pool users](pool-users.md); how a pool is backed is in [memory](../graphics/memory.md). libs has OoT's classes
themselves: `UniformBlock` and `ShaderStorageBlock` (`libs/include/agl/agl_DrawContext.h`), `UniformRing`
(`agl_UniformRing.h`), `DepthBufferEx` (`agl_OcclusionDepth.h`) and `gsys::GpuCull` (`gsys_GpuCull.h`). This page keeps
what holds across the games.

Class names come from the games' `getName` strings and from the TOTK headers in
[aquacluck/ghidra_scripts](https://github.com/aquacluck/ghidra_scripts) (`dt_totk_gdt_export`). That export has no licence:
this repository cites it and copies nothing.

## agl::UniformBlock and agl::ShaderStorageBlock

The "ubo object" of the labels is agl::UniformBlock. ShaderStorageBlock derives from it and adds an alignment. OoT, DKB and
(by size) MKW share the layout. TOTK's members from the pool offset on are 8 bytes earlier.

- **Declare:** `ubo_object_init` and `ubo_object_add_member`, functions in every game.
- **Allocate:** `ubo_object_pool_alloc` → `ubo_object_block_alloc`, then `ubo_object_set_buffer` (DKB, MKW:
  `agl_ssb_set_storage`). DKB inlines the buffer set-up, and its `ubo_object_block_alloc_b` inlines the pool helper. OoT has
  180, 34 and 110 calls of the three allocators.
- **Write and flip:** inlined in hundreds of functions. The address is base + aligned size × (elements × copy + element) +
  member offset. No patch on one method can see the writes.
- **Flush:** `ubo_object_flush`, or inlined. It flushes the current copy, only in a CPU-cached pool (0x24).
- **Bind:** `ubo_object_bind` and `ubo_object_bind_uniform`, about 830 and 250 calls in OoT.

A flush says little about what the CPU wrote: NintendoWare's dynamic buffers flush 2 MB about ten times a frame, and
`probe_bake_records_write` flushes 156 MB per bake, before it writes. Many flushes also cover bytes that the GPU writes.

## The gsys GPU culling lists

Only OoT has them. A list object holds a ring of ShaderStorageBlocks, the copy count and current copy, the counts read last
and a count that the CPU sets. A list declares up to 12 members: mesh draw records and appended counts.

- **Reset** is inlined per list in `cull_gpu_lists_reset`, and called twice as `cull_gpu_list_reset_one`: flip, read the
  counts of the copy the GPU filled, zero records and counts, set a count, set a dispatch record to {0, 1, 1, 0}, flush.
  Which members are reset differs per list (libs' `gsys::FoliageMeshObjects::ResetLists`, `gsys_FoliageMeshLists.cpp`).
- **Headers:** `report_reader_b`, six calls: flip a two-copy block, read its 0x40-byte header, zero it.
- **Gather lists:** `actor_records_read_a` reads and zeroes eleven counts. Two are zeroed only when the list's first byte is
  1. The culling pass writes two of the three lists before its event signals. The render jobs that also append to them
  wait for those signals.
- **`actor_records_read_b`** writes object b's own indirect records on the CPU.

libs' resets give the indirect records Vulkan's layout (`DEVIATION(cull-list-vulkan-records)`), and `cull_lists.c`
object b's CPU-built records ([task and mesh shaders](task-mesh.md)).

## agl::utl::DynamicUniformBlockAllocator

libs: `agl::UniformRing`. The ring, its slots, the slot index and the offset are at the same places in OoT, DKB and TOTK.
`agl_dynamic_uniform_block_init` makes it. `ubo_ring_16mb` (DKB: `ubo_ring_alloc`) bumps the offset, copies the caller's data
in and hands out a slot: 72 calls in OoT, 101 in DKB. See [uniform data](uniform-rings.md).

## Objects the CPU reads back

- **Exposure light buffers** (`exposure_light_buffers_create`, `exposure_light_readback`) and **light visibility**
  (`render_light_visibility_buffer`, `render_light_visibility_readback`): OoT only.
- **agl::utl::DepthBufferEx** (`depth_grid_slots_create`, `report_reader_a`, `depth_grid_camera_write`): all three games. DKB's
  voxel culling also reads a coarse depth grid on the CPU.
- **The query object** (`depth_grid_buffers_create`, `cull_gpu_dispatch`): OoT only. It is a compute query, not
  agl::cull::OcclusionQuery (the NVN-report query that DKB, MKW and TOTK have). The CPU reads none of its results.

## gsys::GeometryCullingMgr and Vfx3

- The manager has the same offsets in OoT, DKB and MKW; TOTK is 8 bytes shorter after the first block.
  `cull_geometry_slot_alloc` is a function in OoT and DKB; DKB inlines the address store as a loop.
- OoT uses NintendoWare Vfx3; DKB and MKW use nn::vfx2. Vfx3's resource pool is not CPU-cached, so nothing flushes it.
