# Pool facts from the claims census

The claims system was deleted. Each pool now gets its class when it is made: see [memory](../graphics/memory.md) and
`renderer/api/nvn_pool_role.h`. This page keeps what the old census found about the games' pools and is written nowhere else.

## OoT: what the GPU writes and the CPU reads

- **Event words** are written by the host in submission order, not by the GPU.
- **Reports and queries** live in the gsys heap's general pools (flags 0x22) between other blocks. DKB also has 32-byte
  buffers at the end of sead's command memory.
- **GPU results the CPU reads:** the exposure light sums, the light visibility counters, `dynres_timing_block_create`,
  `gpu_result_block_b_create`, the gather lists (`f_80c576b0`), the grass-cut ring, the depth grid's slots, and the save
  picture. The game's reader zeroes most sums after reading them. With `debug.gpureaders`
  (`games/oot/patches/gpu_readers.c`) the GPU clears them instead, right before the pass that adds to them.
- **A CPU-cached (0x24) pool that the CPU invalidates** is one whose GPU writes it reads.

## OoT: other makers

- Display lists are never bound as buffers: `agl_render_dl_buffer` and `agl_driver_mgr_dl`'s lists (0x12). The same holds
  for the tile cache, `f_80f6dc20`'s pool, `texdata_cpu_lut`'s table and `texdata_init_jpg`'s buffer.
- Terrain streams and `f_82c24db0`'s block are written once, before their first use.
- GPU scratch that the CPU fills only when it makes it: `f_80c62260`, `texdata_storage_block`, NDSR's networks' pool,
  `job_list_build_b`'s 16.5 MB (zeroed by the CPU).
- The vertex and index pages of in-place files: some change 46 to 55 presents after their pool is made, all before their
  first use (Kokiri and Market).
- **The frame's gate.** The Presentation Thread submits a frame whose work waits for an event. The main thread signals
  it at the frame's end. About ten blocks a frame change between the submit and the signal, so the game relies on writes
  up to the signal being seen.
- **A race in the game.** About one write a frame comes after the signal: the next frame's calc jobs
  (`job_calc_runner`, through `ubo_param_dirty_write` 0x814f2c80) write material parameters while the GPU draws.

## DKB (`ounce test dkb`, the tunnel test)

- `f_807935d8`'s block: the scene drawers write about 100 pages a present; draws read it as vertex and storage data.
- `f_804ab060`'s block and GraphicsDriverMgr's results block: GPU work writes them, the CPU reads them.
- Vfx2's pools (`f_808ec234`, `f_808da640`): the CPU and GPU work both write particles, and the CPU reads them back.
- `f_804a0944`'s named blocks: 0x22 written every frame and bound; 0x24 is 450 MB that only GPU work writes.
- Never bound: GraphicsDriverMgr's display lists, and the blocks of `f_8074431c`, `f_80743ba8` and `f_80732960`.

Open, seen with the claims and not checked since:

- A GPU hang in the punch tutorial, about present 5500: 4 of 10 runs with the claims, 0 of 3 without them.
- The voxel scene renders black: the geometry stage is not translated.
