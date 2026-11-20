# Pool users

This page describes what the game does with the gsys object blocks, and how each one fits a claim kind. Read it before you claim one of these makers in `games/oot/patches/pools.c`, or before you write a patch
that changes how the game shares memory between the CPU and the GPU. The claim kinds and the plan are in
[pool claims](pool-claims.md).

The findings come from reading the game's code without running it. Each table ends with what a runtime census must
confirm before a claim moves.

## The rule for these makers

The games assume unified memory. When a maker's data flow fits a claim kind as it is, claim it. When the game shares
memory in a way a discrete GPU does badly, change the game's code with a patch: move a CPU reset to a buffer clear recorded at the pass that writes the data, read a
small copy instead of a whole list, or report a CPU write where the writer makes it. The back end stays plain.

Two facts about the back end matter for every table below:

- A claim that copies from guest memory (Upload, Readback, Load once, and VRAM for a pool the CPU can access) copies the
  whole pool at the first submission after the pool is made. Writes the CPU makes while it creates a pool arrive.
- A 16-byte grain that GPU work writes as storage belongs to the GPU from then on. Bound ranges never copy it again, and
  only a reported write (`nvn_claim_write`) moves a later CPU write there. Writes that a shader makes through an address
  it loaded from memory are not seen as writes.

## gsys::GeometryCullingMgr (`gpu_result_block_a_create`)

| Question | Answer |
|---|---|
| System and data | gsys's geometry culling, made by `job_list_build_b` into the job list's +0x3b78. Two kinds of memory: per-view ubo objects (0x98 each, double-buffered), each an array of GeometryCullingUnitNum 8-byte GPU addresses; and one block of GeometryCullingBufferSize bytes (+0xb8) with an agl buffer over it (+0x28). |
| CPU users | `cull_cpu_shapes` (the calc jobs) calls `cull_geometry_slot_alloc` per shape: a bump allocation in the block, then `cull_geometry_store_address` writes the slice's address into the view's array and adds to the view's count. |
| GPU users | `cull_geometry_draw_view` draws a view's units as points and binds the address array as a storage buffer. Its program reads the addresses and writes each shape's slice of the block through them. The shape draws then read the slices. |
| In OoT | Never enabled: the constructor sets the flags at +0x10c to 5, and both the slot allocator and the draw need bits 0 and 1. Outdoors at the Kokiri bridge, no address store and no draw in 45 s. DKB's constructor (inlined at 0x804be87c) sets the same 5. |
| Desktop match | The block is GPU scratch (VRAM, `ubo_object_block_alloc_b` at 0x80ecdd24). The arrays are CPU data the GPU only reads: Upload (`ubo_object_pool_alloc` at 0x80ecdcc0). Their small pool also holds the exposure record, which only GPU work writes and no CPU code reads. |
| Open | The translator marks the arrays' binding written, because the program stores through the global-memory fallback, which may reach any storage binding. The back end would then take the arrays' grains for the GPU's after the first draw, and later addresses would not reach it. OoT's and DKB's `pools.c` stop the game at an address store. |

DKB has the same object: `cull_geometry_mgr_memory` (0x804c0d84), made by 0x804bd9cc.

## The depth grid: DepthBufferEx (`depth_grid_slots_create`)

| Question | Answer |
|---|---|
| System and data | agl::utl::DepthBufferEx, the coarse occlusion grid: a double-buffered constants block (0x390, made 0x27b0 to hold a camera staging area per slot), two grid slots (0x3970 each: a 0x240-byte header, 32 × 18 cell pairs, a frame stamp at +0x1540, 0x2420 bytes of camera data at +0x1550), and a 0x5b40 block. |
| CPU users | Each frame, `depth_grid_frame_begin` picks the slot, `depth_grid_camera_write` gives that slot's camera data, and `report_reader_a` reads the slot stamped one frame back, else the other stamped two frames back, into the object's own arrays. |
| GPU users | `pass_occlusion_grid_gather` binds the slot and dispatches the grid programs: they read the camera data and write the header, the cells, the stamp, and 0x900 bytes at +0x20 of the camera data. The GPU culling reads the slot in the same frame. |
| Order | The camera copy is recorded on the pass's command buffer before its first dispatch, so it lands before the programs read it (list order). The stamp tells the reader which frame a slot holds; at 60 fps the reader takes the slot of two frames back in nearly every frame. |
| Desktop match | Slots Readback, constants Upload, the 0x5b40 block VRAM. `games/oot/patches/depth_grid.c` replaces the reader with host code that reads the copied-out slots, and the camera write with a write into the staging area plus a recorded buffer copy into the slot. |

## The query object (`depth_grid_buffers_create`)

| Question | Answer |
|---|---|
| System and data | A 0x330 object that `texdata_model_procedural` keeps at +0xc80, made with 5000 and 5000. +0x8: 5000 records of 0x90 bytes, zeroed (the 0xb0000 pool). +0x180: 5000 × 16 bytes set to 1e6 (the 0x14000 pool). +0xf0: 7000 × 16 bytes, double-buffered (the 0x37000 block). +0x2a0: constants. A free list of 4999 ids. |
| CPU users | `cull_gpu_dispatch` gathers up to 2000 pending queries a frame, writes their 16-byte records into the +0xf0 block's next copy, flushes, and dispatches. It reads nothing back. |
| GPU users | The dispatch's program reads the records and the constants, and keeps per-id state in +0x8 and +0x180. |
| Desktop match | +0xf0 is Upload (debug.claimuse: storage reads only); its invalidate after the flush is removed by a word patch. +0x8 and +0x180 are VRAM: the CPU writes them once, at creation, after their allocations, so a scope over the whole of `depth_grid_buffers_create` that names no kind ends the maker's writes there. |

## The GPU culling lists (`cull_gpu_object_a_create`, `cull_gpu_object_b_create`, `cull_gpu_results_create`)

| Question | Answer |
|---|---|
| System and data | The game's GPU culling. Object a holds the lists, instance buffers and indirect arguments, and six double-buffered result lists. Object b is the vegetation culling ("GatherLeaf", "GatherUndergrowth", "GatherTurf"). Each list starts with records whose words are the mesh-draw group count and the appended count. |
| CPU users | `cull_gpu_lists_reset` (main thread, at the frame's start, through `cull_frame_begin`) flips each of object a's lists, reads the counts of the copy the GPU filled two frames ago and resets its records and counts; through `report_reader_b` it does the same for the six result lists' 0x40-byte headers. `actor_records_read_a` reads object b's gather lists' counts. `mesh_drawer_d` uses the counts while it records draws. |
| GPU users | The culling programs append with atomics (group count by atomicMax, items by atomicAdd), reset the other records themselves, and bind whole lists as written storage. Indirect mesh draws read the records. |
| Flow per frame | CPU zeroes the first records, then the GPU culling appends, then indirect draws read the records; two frames later the CPU reads and zeroes the headers. |
| Desktop match | Object a is VRAM. `games/oot/patches/cull_lists.c` replaces `cull_gpu_lists_reset` with host code that flips and reads the copied-out records (`nvn_claim_read`, named when the object is made); the resets ({0, 1, 1, w3} per mesh draw record, {0, 1, 1, 0} per dispatch record, the counts) are buffer clears recorded at the culling pass. The gather lists are Readback; their counts are cleared at the same pass, and `actor_records_read_a` reads them through rows after its loads. |
| Confidence and census | High for the flow (read from the code; `cull_lists.c` names each list's words). The foliage pass's 6.1 ms under VRAM is not explained. All of object a's resets are now made in one call at `cull_frame_begin`, so the open question is which submission first carries them: count the submissions between that call and the first culling dispatch. |

## The vegetation task blocks (`cull_task_block_create`)

`cull_task_block_create` makes a gsys ubo object block: a double-buffered parameter layout (a count at layout +4,
0x40-byte records at +0x4c, strided arrays at +0x10, +0x40, +0x58, +0x70) in a pool it grows from the gsys heap. It has
four calls: two in `cull_gpu_object_b_create` (object b's task records) and two in `cull_task_block_fill`, which
`cull_scene_blocks_init` runs on SceneLowPriority at a scene's load.

| Question | Answer |
|---|---|
| System and data | Object b's blocks: the task count and records of the vegetation culling. `cull_task_block_fill`'s: per-scene vegetation parameters, written once. The heap pool `cull_task_block_fill` grows is shared: `cull_address_block_create`'s one-word block (an 8-byte GPU address) lands in it later. |
| CPU users | `cull_veg_task_records_write` (main thread, each frame) writes object b's count and count x 0x40 bytes of records, both reported. `cull_task_block_fill` writes its block once, after making it, in the same call. `cull_address_block_create` (SceneLowPriority, after `cull_task_block_fill`) stores a ubo object's GPU address into its one-word block (0x80c64a28). No CPU reader: the census counts no CPU read of either block. |
| GPU users | Compute only. `a54f19e927d8faef` and `383a566958350efe` reach object b's blocks as storage buffers whose address and size words sit in a uniform buffer (c4+0x40 and c4+0x80), both declared written. Programs that store to global memory (`3e6fe279463b020e`, `4247f1b4c3ce6cf3`, `5b9ba94d1c822e80`, `78ccf14779ec3efb` and others) hold the blocks' base addresses in their small storage buffers, and `cull_address_block_create`'s word is one of those addresses. |
| Flow per frame | CPU writes object b's count and records, the culling dispatches read them and write the GPU's part of the block, and later dispatches read that. `cull_task_block_fill`'s block is read only, through the stored address. |
| Desktop match | VRAM for all four, with the CPU's writes reported. |
| What broke before, and the changes | As Upload or VRAM, the scene's address word never reached the GPU: it is written outside the maker's scope, into a pool another maker grew, so shaders read address 0 and drew no grass or leaves. It is now reported. The storage buffers addressed through a uniform buffer were not counted as GPU writes. They are now counted for draws and dispatches, so Upload would no longer copy over what the GPU wrote. The check compared VRAM ranges, which global stores change rightly. It now leaves them to the owned-page scan, which finds the CPU writes no report hands over. |

`cull_scene_blocks_init`'s own two block sets (VRAM) are filled 16 bytes an entry after the claim's scope. The patch
gathers each loop's range and reports it where the loop's paths meet.

## The dedicated-pool path (lr 0x809df2ac)

| Question | Answer |
|---|---|
| System and data | Not a maker. 0x809df2ac is in `gpu_pool_create`, after its third `nvnMemoryPoolInitialize`: the path for a pool that holds exactly one block. The block's maker is the caller of `ubo_object_block_alloc` or `dta_alloc`, so each is claimed there. |
| CPU users | Those of the block's maker. |
| GPU users | Those of the block's maker. |
| Flow per frame | The 0xcc000 pool made every frame on SceneLowPriority is one maker's block, made and freed each frame. Static reading did not identify it. Candidates are the texture-storage makers through `texdata_block_alloc` and `ubo_object_block_alloc` (the JPEG initializer, `texdata_snapshot_textures`, f_809e7200 and f_809e80f0). |
| Desktop match | Claim the maker. A pool made every frame should become a block the patch keeps instead. |
| Confidence and census | High for the path; the maker is open. The census should record the guest return chain of each 0x809df2ac pool. |

## The probe module (`gpu_calc_block_create`, `storage_block_create`)

| Question | Answer |
|---|---|
| System and data | One module (vtable 0x84c7d108) makes both. Its scene step `probe_module_scene_init` runs `probe_storage_init` (the 0x581000 storage block, zeroed at creation) and `probe_bake_load` ("BakeProbe": baked probe files). Its job `probe_calc_block_init` makes `gpu_calc_block_create`'s 150 MB block, split into five ubo objects that the CPU fills at creation. |
| CPU users | At creation, in `gpu_calc_block_create` after it makes the pool: a header pair, 0x40 bytes of constants, count x 16 bytes of data, count x 0x20-byte entries (0 and 1.0) at the fourth object, count x 0x80 bytes zeroed at the fifth (in Kokiri 35 MB and 116 MB). In play: `probe_calc_stream_write` (count x 16 bytes a frame), `probe_bake_records_write` on the BakeProbe thread (0x80-byte records into the fifth object, 0x20-byte ones into the fourth, both at x2's indexes), `probe_calc_fields_write` (the small block). No CPU reader. |
| GPU users | Never bound: global-memory programs reach it through addresses in their small storage buffers (`cc62764061c44f6a`, `6935123dc8e37bca`, `5b0baadba86c1489` at +0, +0x40, +0x80, +0x680, +0x2190680: the objects' bases). |
| Flow per frame | The CPU streams probe data in, the shaders read it through the stored addresses. |
| Desktop match | VRAM, every CPU write reported. |
| What blocked it | The creation's fill takes tens of milliseconds, and a submission's whole copy came between the pool's making and the fill: now the scope's end copies again. `probe_bake_records_write`'s report read the second loop's index from x1; the loop reads x2's first word (it keeps x2 at [sp + 8]). |

`texdata_storage_block` (0x30e000) is `texdata_model_procedural`'s, through `texdata_block_alloc`; its users are not
traced yet.

## Vfx3 particle records (`gsys_vfx_mgr_init`)

| Question | Answer |
|---|---|
| System and data | NintendoWare Vfx3's resource pool (0x22, Upload): a GPU emitter's particles, records of 0x100 bytes (some emitters 0x110 to 0x140). |
| CPU users | `vfx_particle_init_callbacks`, when a particle is emitted, runs the emitter plugins' callbacks; their setters (float to mat4) write the new particle's attributes, +0x80, +0x90, +0xa0 and +0xf0 to +0xfc among them. The game's setters store only a value that differs from the record's, which on the console is what the GPU last wrote. |
| GPU users | Each GPU emitter's compute program (`vfx_compute_2x1`, recorded by `vfx_compute_pass`) updates every live record in place: it writes +0x80, +0x90 and +0xa0 (three vectors) and one word at +0xf4 to +0xfc. The particle draws only read the records. |
| Flow per frame | CPU sets new particles' attributes in calc, then the compute pass updates all records, then the draws read them. |
| Desktop match | The setters are replaced whole (`vfx_particles.c`): a word for a record becomes a 4-byte buffer clear, recorded on `vfx_compute_pass`'s command buffer before its dispatches; the fill of a new buffer (0x6f) becomes one clear. The CPU neither writes nor reads the records. Setters into a CPU emitter's array (outside the pool) run as the game's. Log line "direct patch vfx particles". |
| Confidence and census | High. The compute programs' stores come from their translated code; the setters' offsets from a run. Kokiri bridge: about 715 setter words a frame become about 500 clears, recorded before the dispatches in the same command buffer; the back end recorded exactly the clears the setters made. The game's compare would have skipped 94% of the +0x90 and 99% of the +0xa0 writes against the CPU's own last value, so particles in reused slots used to start with the previous particle's evolved values. |

## The save picture (`texdata_serialize_jpg`)

| Question | Answer |
|---|---|
| System and data | agl::utl::TextureDataSerializerJPG: a block that receives the picture's pixels. |
| CPU users | After `texdata_copy_to_buffer` returns, the CPU reads the pixels and encodes them with nn::image's JPEG encoder. |
| GPU users | `texdata_copy_to_buffer` copies the texture into the block, submits and finishes. |
| Flow per frame | Once per capture: GPU copy, finish, CPU read. |
| Desktop match | Readback as it is: the copy's destination is copied out before the finish returns. |
| Confidence and census | High. Confirm with a save. DKB's is 0x81663430. |

## Game patches made, and what is open

1. **The culling lists:** the resets are buffer clears recorded at the culling pass, and only the records the CPU reads
   are copied out (`nvn_claim_read`): object a is VRAM. Object b is claimed by maker, its task blocks VRAM (above).
2. **GeometryCullingMgr split:** the views' arrays are Upload (the GPU only reads them; OoT never enables the
   manager), the block VRAM.
3. **Vfx3:** the particle records get the setters' words and the new-buffer fill as clears recorded at the Vfx3 compute
   pass; the stream copies and the dirty-range copy write CPU data no GPU work writes, and report it.
4. **The probe module:** the storage block and both calc blocks are VRAM, their writers reported.
5. **The depth grid:** its slots are Readback, read by host code; the camera is copied in by a buffer copy at the grid
   pass; the query's input is Upload, its records and per-id state VRAM.
6. **The per-frame dedicated pool:** open.
7. **Object b's grass-cut ring:** its count is cleared at the culling pass, before `cull_grass_cut_dispatch` (its
   only writer) adds to it; `cull_object_b_frame`'s zero store and flush are NOPs and a row gives 0 for a copy no pass
   reset (`cull_lists.c`). The count stays 0 at the Kokiri bridge and in Market: the nonzero path is read from the code.
8. **`dynres_timing_block_create`, `gpu_result_block_b_create`:** GPU work writes them and the CPU reads them, through
   `dynres_gpu_timing_read` (only while dynamic resolution times items) and `gpu_result_block_b_read`. Both are still
   the game's readers over Readback copies, with their invalidates: host replacements are open.