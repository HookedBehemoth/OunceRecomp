# Baked light probes (bkprb / bkprcb / bkprmb)

A map's baked indirect light: a grid of top cells, each split into n³ bricks whose eight corners index probes that
hold 7 float4 of SH-like data. The game streams them per cell by distance and builds five GPU buffers. The model, moss,
volume fog and `light_probe_interpolator` programs reach those buffers through a 0x40-byte table of five pointers.

Confidence: **C** confirmed (code read, or byte for byte against a capture), **I** inferred, **G** guess. "Untraced" means
the deciding code was not read.

The evidence comes from the capture `work/oot/runs/probe_dekutree`: `debug.blockdump=1500` with the probe-table scan in
`renderer/vk_draw.cpp blockdump_write`, 'P' records. The decoders are in the session scratch: py/cap2.py.

## 1. Files (romfs `Bake/Probe/Scene/<map>/`, zstd)

The folder is the map's name (InsideTheDekuTree, KokiriForest_Child, HyruleField_Child, SageRoom; 80 folders) (I).
The game formats `"%s/meta.bkprmb"` and the others with a path string at the streaming object's +0x18. Where that
string comes from is untraced.

### meta.bkprmb (C: `probe_meta_parse` 0x80a9e1a0, and the GPU B buffer)

| Offset | Contents |
|---|---|
| +0x00 | u32 version 2, then 3 zeros (the parser rejects anything else) |
| +0x10 | float3 origin, float cell size (Deku -88, 44, -22, 64) |
| +0x20 | u32 dims xyz (Deku 3, 2, 2), u32 the finest n (32) |
| +0x30 | u32 level count (4), u32 a second count (4; the level count is the smaller of the two), u32 1, 0 |
| +0x40 | per level a 16-byte record: u32 max probes (Deku 14219, 3640, 729, 125), and +4 filled at load with the number of cells whose finest level ≤ this level |
| +0x40 + 16·levels | per cell (index x + dimX·(y + dimY·z)) a 16-byte record. Word 0 is the finest level its files hold: 0, 1, or 3 = resident only. Checked against the files present for Deku and Kokiri. |

`probe_meta_parse` copies the first 0x40 bytes to object +0x150; that copy is the GPU's B buffer.

### X\<x>\_Y\<y>\_Z\<z>\_\<lod>.bkprb (C)

- u32 version 2, then 3 zeros.
- +0x10: u32 n. The level gives n: LOD 0 → 32, LOD 1 → 16, LOD 2 → 8.
- n³ records of 0x30 bytes:
  - 8 u32 corner indices, relative to the cell's first probe;
  - float3 brick offset;
  - float brick size.
- A 0x20-byte tail: u32 4, u32 probe count, then 6 zeros.
- count probes of 72 bytes: float3 position, u32 w, 28 halves.

### resident.bkprcb (C)

- A 0x20-byte header: version 2, three zeros, then at +0x10 the cell count (= dims product), then three zeros.
- Per cell, in x, y, z order, one block in the bkprb layout from n on. These are the coarsest data: Deku n 4 with ≤ 125 probes; SageRoom has cells with n 1.

## 2. Streaming: which level each cell holds (C, code read; verified on the Deku capture)

The level count is L = min(meta +0x34, meta +0x30), which is 4 in every map read. `probe_meta_parse` writes it to object +4 when the object's first byte is clear (untraced: what sets that byte).

The steps:

1. `probe_resident_load` (0x80711570) loads every cell's resident block as level L − 1.
2. `probe_stream_wanted_levels` (0x82d03520, slot 2 of the streaming object's vtable) picks a level for each cell. It is called from the manager's update `f_8083fba0` at 0x80840668, which first stores a position at object +0x20.
   - The eye's cell is clamp(trunc((p − origin) · (1 / size)), 0, dims − 1).
   - It recomputes only when that cell changes, or when its dirty byte +0x38 is set.
   - For each cell, d is the Chebyshev distance to the eye's cell. The wanted level is k − 1 for the first k in 1..L−1 with d ≤ k, else L − 1. With L = 4 that gives d ≤ 1 → 0, d = 2 → 1, d = 3 → 2, else 3.
   - Untraced: the branch taken when object +0x39 (copied from the manager's +0x3f8) is set. It uses a fixed reach of 12 or 1 for cells 84..94 (mask 0x603).
3. `probe_stream_level_update` (0x80841840) runs once per level l, from L − 2 down to 0. A cell whose wanted level is ≤ l and that is not loaded is requested (type 0); a loaded cell whose wanted level is > l is released (type 1). Requests are 32 bytes, pushed by `probe_stream_request_push` (0x80842310) into a heap ordered by +0x14.
4. `probe_stream_worker` (0x80710d90, the "BakeProbe" thread) loads `X_Y_Z_<max(l, the cell's finest)>.bkprb`.
5. On the GPU a cell holds max(wanted, finest).

Check against the Deku capture (C): the camera is in cell (1, 0, 0), so every cell is within d ≤ 1.
- Eight cells are at LOD 0.
- Cells 2 and 11 are at LOD 1, because their finest is 1.
- Cells 5 and 9 are resident, because their finest is 3.

This is exactly C0 below.

Unknown: what position the manager passes (I: the camera, from `[[x20]]` vfunc 0x98 then 0x30), and the slot pool sizes
(the per-level records' max counts and cell counts).

## 3. The GPU buffers and the pointer table (C, byte for byte on the Deku capture)

`gpu_calc_block_create` (0x80c5c5a0) holds the five ubo objects. Two 0x40-byte tables hold five qwords each and share A, B, D and E:

- 0x823c0580 = [base, base+0x40, base+0x140, base+0x200, E]. This is ProbeReference: compute s2 of nearly every
  async dispatch. Volume fog 879 reads it.
- 0x823c0540 = [base, base+0x40, base+0x80, base+0x200, E]. This is `gsys_user5` (s1) of most model draws.

The two C copies are double-buffered, and in this frame they are identical.

| Buffer | Stride | Contents |
|---|---|---|
| A | 0x40 in all | u32 strides 16, 32, 128 (C, D, E) |
| B | 0x40 in all | meta.bkprmb's first 0x40 bytes |
| C | 16 | per cell uint4 (first brick, n, first probe, probe count) |
| D | 32 | per brick 8 u16 corner indices (the file's u32, relative to C.z), then float4 (offset xyz, size) copied |
| E | 128 | per probe float3 position + u32 w (the file's 16 bytes), then the 28 halves as 7 float4. Halves below the smallest normal become a zero of their sign. |

- The brick index within a cell is C.x + n·(n·z + y) + x.
- The capture's pool places LOD 0 cells in 32768-brick / 14219-probe slots, then LOD 1 slots, then the resident blocks near the end. The zoo packs the cells tightly instead: the programs address only through C.
- 9 Deku cells were checked: D and E are identical for every LOD 0 cell. The LOD 1 cells' D matched; their E lies past the 16 MB the capture dumped. The resident cells' D also matched.

## 4. Readers (C: bindings in the capture and the zoo's location tables)

- **Model programs (VS)** read `gsys_user5` (storage L1). Example: VS 2d6b101e5868b4ea of the ivy and the Deku objects. The sample point is the world position + c4 +0x40..+0x48.
  - In dekutree the readers are Land_IvyClimbable_A* (the lit green curtain), Land_Deku_Room_A_00/_13, ProceduralIvy, the Obj_InsideTheDekuTree_* objects (webs, lifts, water planes), Obj_SwitchShutter and Gohma.
  - Terrain and Model reflection variants also declare it.
- **Moss mesh stage** (foliage): `gsys_user5`, 61 LoadGlobal128.
- **Volume fog 879**: s1 ProbeReference. Each froxel pair's probe light goes into the probe volume that 882 scatters, which is the Deku light shaft's fog.
- **`light_probe_interpolator`** (AglShader compute 4b03b3040d7cf076, local 8x1x1) reads s2 ProbeReference. Its other bindings:
  - s1 PointsBuffer, 16 B per point (w indexes the IndoorRate);
  - s4 IndoorRateBuffer;
  - s3 ResultBuffer;
  - user1 SceneShadingAnalyzeInfo;
  - c5 view / proj;
  - the textures cInnerMaskNearest / Linear.

  For each point it trilinearly interpolates 8 corners × 8 float4. It writes 0x80 bytes, plus a luminance at +0x80 (weights 0.16547681, 0.08431814, 0.032271646), into ResultBuffer: 144 B per point.
  - Its options are DISABLE_STATIC_LIGHT, SKY_LIGHT, BOUNCED_SKY_LIGHT and BOUNCED_DIRECTIONAL_LIGHT.
  - The CPU writes the points (`probe_calc_stream_write`: count × 16 B), once per frame. Its only caller is a tail call
    from `probe_calc_stream_gate` 0x806ad110, which `probe_calc_fields_write` calls at +0x54. The gate runs only when
    `[x0+0x168] == 2`, and passes `[x0+8]` (C, 2026-11-25 Deep RE 2). Who appends the points to `[mgr+0x78]` /
    `[mgr+0x80]` is still not traced.
  - The result (0x146630000, 0xafc80) is the **FS `gsys_user6` (L3)** of actor models: Obj_Plant_Grass, Land_Deku_RoomProp, candles, Enemy_Dekubaba / Skulltula / ScrubDeku, chests, switches, mushrooms (zoo dump).
  - It is also read by three compute programs (8acfcae0, 755a777a, 27426cb3) through s1 / s4.
  - Who writes which point and how a draw picks its index: section 4b (Deep RE 11).

### 4a. A writer of `[mgr+0x80]` (C, deep RE 4; its meaning is still open)

`f_80710850` (`probe_stream_table_refill`; `mgr, a1 = entry index, a2 = pool index`) is called by
`probe_stream_worker` (bl at +0x2a4) and by `f_83ad5b50` (`probe_stream_table_refill_all`, +0x58).

`probe_stream_table_refill_all` (C, dec 0x83ad5b64..0x83ad5bec): with `l = [a0+8]`, it loops z < `l+0x178`,
y < `l+0x174`, x < `l+0x170` and calls `probe_stream_table_refill(a0+0x10, x + [l+8]·(y + [l+0xc]·z), [l+4] − 1)`.
So entry `a1` is a cell index (x + dimX·(y + dimY·z)), and the table at `[mgr+0x80]` holds one 16-byte record per
cell. The meta's per-cell C record (uint4 first brick, n, first probe, count) is also 16 bytes per cell, so this is
very likely the C buffer, not the interpolator's points (I: not compared byte for byte). Its only caller is
`probe_stream_worker` (bl at +0x438). Its mgr layout is the same as `probe_calc_stream_gate`'s.

1. **The search.** The pool records are at `[mgr+0x70] + i·0x98`, with the pool count at `mgr+0x68`. Each record's
   entry array is at `+0x90` (stride 0x24), with its count at `+0x88`. Starting after `a2`, the function looks for
   the first pool whose entry `a1` has the byte at `+0x20 == 1` (0x807108a8..0x807108e0). The pool range is
   `mgr+0x60`.
2. **The copy.** Under the mutex `mgr+0x88`, it copies that entry's first 16 bytes to `[mgr+0x80] + a1·16`
   (0x8071094c / 0x80710950). `a1` is clamped to `mgr+0x78`.
3. **The free ring.** Under the mutex `mgr+0x378`, it pushes a type-2 record into the ring:
   - The ring is at `[mgr+0x398]`, stride 0x18. Its count is `+0x3a8`, its capacity `+0x3a0`, its head `+0x3a4`.
   - The record is `{2, a2, entry +0x10..+0x1f}` (0x807109d0..0x807109d8).
4. **The release.** It clears pool `a2`'s entry byte `+0x20` (0x807109fc).

So `[mgr+0x80]` (the 16-byte records that `probe_calc_stream_write` uploads) is a table indexed by `a1`. When a
pool's entry is released, the table's slot is refilled from the next pool that holds a valid entry.

Whether these records are the interpolator's PointsBuffer, or the streaming's per-cell table, needs one capture check:
compare the s1 PointsBuffer bytes with the C buffer of section 3.

`cull_gpu_dispatch` (0x80364080) is a different producer. It gathers up to 2000 16-byte records from the lists at
`[a0+0xd8]` (stride 0x38, count `+0xd0`, each with a mutex, a count at `+0x2c`, a frame stamp at `+0x30`, and the
record at `+0x20/+0x28`) into the `+0xf0` block (0x803641d8..0x803641ec). It then dispatches 8x1x1 at 0x80364608.
That is the label's note, re-read with dec.

### 4b. The interpolator's points and the per-draw index (C unless marked; Deep RE 11)

The "query object" labelled `depth_grid_buffers_*` / `cull_gpu_dispatch` is the **light_probe_interpolator
manager**. It is kept at `[[g_84c9e740]+0x1e8]+0xc80`, made by `texdata_model_procedural`, and its constructor
`depth_grid_buffers_ctor` sets vtable `[g_84ca5850]+0x10` = 0x84b59068.

**`depth_grid_buffers_create` 0x80366600**, with N = arg +4 (5000):
- **+0x210**: the program `light_probe_interpolator`, found by name. `f_80b69a40` names its bindings: c0
  cPointsInfoUBO, c1 cViewUBO, c2 Env; s0 PointsBuffer, s1 ProbePtrBuffer, s2 ResultBuffer, s3
  SceneShadingAnalyzeInfo, s4 IndoorRateBuffer; t0 cInnerMaskLinear, t1 cInnerMaskNearest.
- **+0x8**: N × 0x90 records, zeroed. 0x90 = 144 B = the ResultBuffer stride.
- **+0xf0**: (arg +0 + 2000) × 16 B, double-buffered: the PointsBuffer upload.
- **+0x180**: N × 16 B, set to 1e6.
- **+0x2a0**: 0x80 bytes of uniforms.
- **The free list** at +0xb8: indices **1 .. N−1** (cap +0xc0, head +0xc4, count +0xc8, mutex +0x98). Slot 0 is
  never handed out.
- **The slot table** at +0xd8: N entries of 0x38 bytes, count +0xd0. Each entry is {mutex, ..., +0x20 x, y, +0x28 z,
  +0x2c slot or −1, +0x30 frame stamp}. The frame counter is +0xe0.

**The vtable** (0x84b59068):

| vfunc | Function | What it does |
|---|---|---|
| +0x10 | **alloc** 0x82d032e0 | pops a slot from the free list (0 when the list is empty) |
| +0x18 | **set** 0x82d03360 | `(mgr, slot, float3 *pos)`: entry[slot] gets +0x20 / +0x28 = pos, **+0x2c = slot**, +0x30 = mgr +0xe0 (this frame) |
| +0x20 | **free** 0x82d033e0 | pushes the slot back and sets entry +0x2c = −1 |

**Upload and dispatch** (`cull_gpu_dispatch` 0x80364080):
- Each frame, it copies the 16-byte records {x, y, z, slot} of every slot stamped this frame. It also copies up to
  2000 stale ones (entry +0x2c > 0), round-robin from +0xec, into +0xf0.
- It then binds the program and dispatches 8x1x1: the interpolator's local size.
- So **PointsBuffer record = {world x, y, z, slot}**, and ResultBuffer[slot] (144 B) is that point's interpolated
  probe light. That buffer is the FS `gsys_user6` that section 4 found.

**Who owns a slot and writes the model's index.** Three paths allocate a slot and write
**`f_800a8ae0(unit, 6, {slot, 0, 0, 0})`** into every shape unit of the model:
1. `f_8050d9f0`, an actor model component's per-frame update (vtable ptr at 0x84b6a600):
   - It allocates once (slot cached at component +0xf0, −1 = none, 0x8050e03c..0x8050e05c).
   - It writes param 6 for the model's units and for the sub-model list at holder +0x1d0.
   - Then, **every frame**, it calls `set(slot, pos)` (0x8050e1d4) with one of two positions:
     - Normally, **the model's AABB centre in world space**: c = (min +0x3b8 + max +0x3c4) / 2,
       pos = T(+0x31c..+0x324) + R(rows +0x328 / +0x334 / +0x340) · c, on the model object at
       `[owner+0x270]+8`'s model.
     - When a global flag is set or `[owner+0x270]+0x3b0` != 0, a position read from `[model+0x70]` or
       `f_807e5bb0` (I: the actor / bone position).
2. `f_80984c60` (registered by `gfx_system_init` +0x1278) allocates, writes param 6 the same way, and calls set at
   0x80984c64.
3. The message handler `f_831f6210` (hash 0xd4b48608, registered by `f_80eed7a0`) allocates, keeps a model → slot map
   at +0x218, and writes param 6. `f_831f6370` (hash 0x31af0dfb) frees.

**`f_800a8ae0(unit, k, float4)`** writes 16 bytes into the shape's uniform block:
- the member is 0xe + k for k >= 8, else member 0xe at offset k·16;
- the member's base offset comes from the runtime table `[[g_84cb5a08]+0xa0]`.
- I: member 0xe is the user-param array at c4 **+0x80**. Then param 6 is **c4 +0xe0** (the point index the FS
  reads), and param 0's .y / .z are the bake records' +0x84 / +0x88 (section 5). The captured mushrooms read
  0x9b..0x9d: small slot numbers, consistent.

**For the zoo** (mushrooms black, Deep RE 2 notes):
1. Give each model with a light-probe FS a slot (1, 2, …).
2. Write c4 +0xe0 = slot.
3. Each frame, put {AABB centre in world space, slot} into PointsBuffer.
4. Run `light_probe_interpolator` 8x1x1 over the points, and bind its ResultBuffer as `gsys_user6`.

The order slots are handed out in (creation order) and the stale-record round-robin only matter for matching
captured indices exactly (I).

## 5. The bake records: `gsys_user2` and c4 +0x84 / +0x88 (C unless marked)

The FS of baked models reads `gsys_user2` (s1.3): 32-byte records `{float2 TexcoordScale, float2 TexcoordOffset,
u64 handle, u64 handle1}`. The shader reads c4 +0x84 (data element 0) and +0x88 (data element 1) only when bits
31..30 are 10b, and the record index is `(w & 0xfffff) + gsys_material_id`.

### The records block

- `probe_module_scene_init` 0x83b0d020 calls `probe_storage_init` 0x80b16530 (bl 0x83b0d3cc). When config byte
  +0x13b8 bit 0 is set, that allocates the bake-records manager (0x130 bytes, vtable 0x84c7d550, at module+0x1e8)
  and calls `storage_block_create` 0x80c4e250.
- `storage_block_create` takes S (config +0x1384), R (config +0x13bc) and K (config +0x13c0, must be < 3). It
  stores +0x120 R, +0x124 R·S, +0x128 S, +0x12c K (0x80c4e29c..0x80c4e2bc). It makes one buffer of R·S·K + 1
  records, zeroes it and flushes it, and makes S slot objects of 0x78 bytes (0x80c4e3dc..0x80c4e468).
- `bake_records_first_index` 0x80c4e570 (the manager's vtable +0x48) = `[x0+0x118]·slot + [x0+0x11c]·k + 1`
  (asm 0x80c4e570..0x80c4e580). Record 0 is never written: it stays zero.
- **R, S and K from the capture** (sample_kokiri_day, the block 0x81e30000 of 0x580020 bytes): R·S·K + 1 records
  = 0x2c001, and the tunnel's and the Sage Room's +0x88 − +0x84 = 0x16000 = R·S, so K = 2. The filled runs in the
  dumped 1 MB start at 0x1, 0x1601, 0x2c01, 0x4201, 0x6e01: slot starts 1 + 0x1600·i, so **R = 0x1600 (5632),
  S = 16**. The config writer of +0x13bc / +0x1384 is not traced (these numbers are from the capture only).

### Registration and the records

- `bake_records_register` 0x80c4e590 (the manager's vtable +0x10) takes a loaded bkres. It checks the texture count
  and each data element's record total (DataElement +0x84) ≤ R, takes the first free slot ([+0x68] == 0), requests
  the textures by name (`bake_records_textures_request` 0x80c4ee30), and writes element 0 (sub +8) and element 1
  (sub +0x38) through `probe_storage_records_write` 0x80c4e880 at block + first·0x20.
- `bake_records_fill` 0x83ad7f40 (DataElement vfunc +0x88; asm 0x83ad7f40..0x83ad8048): for each ModelElement, for
  each material slot 0 .. OriginalMaterialCount − 1, the MaterialElement whose OriginalMaterialIndex equals the slot
  gives `{TexcoordScale, TexcoordOffset, handle[TextureIndex], handle[TextureIndex1]}` (a handle is 0 when the index
  is out of range); a slot with no MaterialElement gets `{1, 1, 0, 0, 0, 0}`.
- `bake_data_element_parse` 0x805cd570: ModelElement +0x20 is the prefix sum of the earlier ModelElements'
  OriginalMaterialCount (str 0x805cdfa8, add 0x805ce1d0). DataElement +0x84 is the total.

### The c4 words

    c4 +0x84 = 0x80000000 | (1 + R·slot + ModelElement.+0x20)          (element 0: DataType 3)
    c4 +0x88 = 0x80000000 | (1 + R·slot + R·S + ModelElement.+0x20)    (element 1: DataType 5)

Check (C, capture): LostWoodGate_A_01 (the Kokiri tunnel) is in KokiriForest_Child_G_3_3 at ModelElement offset
0x411 in both elements. The captured c4 is +0x84 = 0x80000412 and +0x88 = 0x80016412: slot 0, as the formula says.
Record 0x412 in the capture is `{0.0894, 0.0827, 0.1866, 0.2435, handle 0x102007b1, 0}`.

Not found: **the code that writes the c4 words** (ruled out: `ubo_shape_block_write`, `ubo_param_dirty_write`,
`model_instance_setup`, `ubo_model_scene_view_write`, f_8150f8c0, f_8152f8c0, f_81531a60, f_80ac4b40). Which slot a
file gets is the order of registration (the first free slot), which follows the streaming of
`Bake/Scene/%s_%%s_%%u_%%u.bkres` (`f_80845540`, called from `f_8083fba0`); not traced.

## Open

- The `+0x39` streaming branch and the object's first byte (section 2).
- Where the folder name comes from.
- The light_probe_interpolator points: the producers and the per-draw index (section 4). Until those are traced, the
  zoo's `gsys_user6` for those actor models stays zeros.
- The shaders' interpolation math is not decoded. The zoo runs the game's programs on the verified buffers.
