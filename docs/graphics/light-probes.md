# Light probes: the interpolator recipe, stopgap sources and open questions

The zoo loads the baked light probes (`Bake/Probe/Scene/<map>/` meta.bkprmb, resident.bkprcb and the bkprb cells),
picks each cell's level as the game's streaming does for the eye, and builds the five GPU buffers and their pointer
table (`zoo/render/probes.{h,cpp}`). It packs the bake records `gsys_user2` and the c4 +0x84 / +0x88 words
(`zoo/render/bake.{h,cpp}`). The code cites the game functions.

This page keeps the `light_probe_interpolator` recipe the zoo does not run, the sources behind STOPGAP(bake-default)
and STOPGAP(probe-reference), and open questions.

Marks: C = read in the code or the bytes; I = inferred; U = unknown.

## Recipe: `light_probe_interpolator` (per-actor probe light, `gsys_user6`)

Actor models with a light-probe FS (Obj_Plant_Grass, Land_Deku_RoomProp, candles, Enemy_Dekubaba / Skulltula /
ScrubDeku, chests, switches, the mushrooms) read their probe light from FS storage `gsys_user6` (L3). The zoo binds
zeros there, so these models are black in probe-lit rooms.

### The manager (C unless marked)

The manager lives at `[[g_84c9e740]+0x1e8]+0xc80`, made by `texdata_model_procedural`; its constructor
`depth_grid_buffers_ctor` sets the vtable 0x84b59068. `depth_grid_buffers_create` 0x80366600, with N = arg +4 (5000),
builds:

| Field | Contents |
|---|---|
| +0x210 | the program `light_probe_interpolator` (AglShader compute `4b03b3040d7cf076`, local 8×1×1) |
| +0x8 | N × 0x90 records, zeroed (the ResultBuffer) |
| +0xf0 | (arg +0 + 2000) × 16 bytes, double-buffered: the PointsBuffer upload |
| +0x180 | N × 16 bytes, set to 1e6 |
| +0x2a0 | 0x80 bytes of uniforms |
| +0xb8 | the free list: indices 1 .. N − 1 (cap +0xc0, head +0xc4, count +0xc8, mutex +0x98); slot 0 is never handed out |
| +0xd8 | the slot table: N entries of 0x38 bytes (count +0xd0): {mutex, …, +0x20 x, y, +0x28 z, +0x2c slot or −1, +0x30 frame stamp}; the frame counter is +0xe0 |

The vtable:

| vfunc | Function | What it does |
|---|---|---|
| +0x10 | alloc 0x82d032e0 | pops a slot from the free list (0 when empty) |
| +0x18 | set 0x82d03360 | `(mgr, slot, float3 *pos)`: entry[slot] +0x20 / +0x28 = pos, +0x2c = slot, +0x30 = this frame |
| +0x20 | free 0x82d033e0 | pushes the slot back and sets entry +0x2c = −1 |

Bindings (`f_80b69a40` names them): c0 cPointsInfoUBO, c1 cViewUBO, c2 Env; s0 PointsBuffer, s1 ProbePtrBuffer, s2
ResultBuffer, s3 SceneShadingAnalyzeInfo (the ambient record), s4 IndoorRateBuffer; t0 cInnerMaskLinear, t1
cInnerMaskNearest (C, code). The shader's reflection orders the storage differently: s1 PointsBuffer, s2
ProbeReference, s3 ResultBuffer, s4 IndoorRateBuffer, with SceneShadingAnalyzeInfo as user1 (C, capture). Bind by
name. Options: DISABLE_STATIC_LIGHT, SKY_LIGHT, BOUNCED_SKY_LIGHT,
BOUNCED_DIRECTIONAL_LIGHT.

### Who owns a slot (C unless marked)

Three paths allocate a slot and write `f_800a8ae0(unit, 6, {slot, 0, 0, 0})` into every shape unit of the model:

1. `f_8050d9f0`, an actor model component's per-frame update (vtable pointer at 0x84b6a600):
   - It allocates once; the slot is cached at component +0xf0 (−1 = none; 0x8050e03c..0x8050e05c).
   - It writes param 6 for the model's units and for the sub-model list at holder +0x1d0.
   - Every frame it calls `set(slot, pos)` (0x8050e1d4). pos is the model's AABB centre in world space: c = (min
     +0x3b8 + max +0x3c4) / 2, pos = T(+0x31c..+0x324) + R(rows +0x328 / +0x334 / +0x340) · c, on the model of
     `[owner+0x270]+8`. When a global flag is set or `[owner+0x270]+0x3b0` != 0, pos comes from `[model+0x70]` or
     `f_807e5bb0` instead (I: the actor or bone position).
2. `f_80984c60` (registered by `gfx_system_init` +0x1278) allocates, writes param 6 and calls set (0x80984c64).
3. The message handler `f_831f6210` (hash 0xd4b48608, registered by `f_80eed7a0`) allocates, keeps a model → slot map
   at +0x218 and writes param 6. `f_831f6370` (hash 0x31af0dfb) frees.

`f_800a8ae0(unit, k, float4)` writes 16 bytes into the shape block: member 0xe + k for k ≥ 8, else member 0xe at
offset k × 16; the member's base offset is from the runtime table `[[g_84cb5a08]+0xa0]`. I: member 0xe is the
user-param array at c4 +0x80, so param 6 is c4 +0xe0 (the point index the FS reads). The captured mushrooms read
0x9b..0x9d (I: consistent).

### Upload and dispatch (C)

`cull_gpu_dispatch` 0x80364080, each frame:

1. Copy the 16-byte records {x, y, z, slot} of every slot stamped this frame into +0xf0.
2. Also copy up to 2000 stale ones (entry +0x2c > 0), round-robin from +0xec.
3. Bind the program and dispatch 8×1×1 (0x80364608).

For each point the program interpolates 8 corners × 8 float4 trilinearly and writes 0x80 bytes plus a luminance at
+0x80 (weights 0.16547681, 0.08431814, 0.032271646): 144 bytes per point into ResultBuffer[slot].

### Steps for the zoo

1. Give each model with a light-probe FS a slot (1, 2, …).
2. Write c4 +0xe0 = slot.
3. Each frame, put {AABB centre in world space, slot} into PointsBuffer.
4. Run `light_probe_interpolator` over the points and bind its ResultBuffer as `gsys_user6`.

The order slots are handed out in, and the stale round-robin, matter only to match captured indices (I).

## STOPGAP(probe-reference): the table 879 reads

Two 0x40-byte tables in `gpu_calc_block_create` 0x80c5c5a0 share A, B, D and E (C, Deku capture):

- 0x823c0580 = [base, base+0x40, base+0x140, base+0x200, E]: ProbeReference, compute s2 of nearly every async
  dispatch.
- 0x823c0540 = [base, base+0x40, base+0x80, base+0x200, E]: `gsys_user5` (s1) of most model draws and the moss.

The two C copies are double-buffered and identical in the captured frame. The zoo binds one table for both. Which
frame's copy each table gets, and when the two differ, is U.

## STOPGAP(bake-default): unnamed material slots

`bake_records_fill` 0x83ad7f40 (asm 0x83ad7f40..0x83ad8048) writes, for a material slot no MaterialElement names,
`{TexcoordScale (1, 1), TexcoordOffset (0, 0), handle 0, handle 0}` (C). The zoo leaves such a slot all zeros.

### What an unbaked prop gets: no ambient in the Model FS

Checked on the Sage Room rocks (C, FS `d6c27ce7433e3f36` run on the capture's blocks and storage with
`work/handover/tools/irpy.py`). The rocks' c4 +0x84 / +0x88 = 0x02000000: bits 31-30 are not 10b, so the FS takes
`gsys_user2` record 0 with every handle 0, in the game too. Then:

- The probe-SH weights that multiply `gsys_user1` +0x30..+0x6c default to 0, so the SH ambient is 0.
- The specular cube is × min(SH luminance / user1 +0x8c, 1) (env 0x440 = 1) = 0.
- The diffuse cube is × (1 − env 0x440) = 0.
- The caustics volume (slot `gsys_gbuffer_material_id`) runs only inside water; the water-data dummy (50000, 50000,
  0, 0) keeps it off.
- With albedo 0 the output is ≤ 0.002 (direct specular); every other term is albedo-weighted.

So a prop with no bake gets no ambient in this FS at all. The Sage Room's blue-grey haze on the rocks is the volume
fog's in-scatter, not an FS term.

### The Kokiri tunnel (too bright)

FS `96f6b8e9adb4ffe1`'s s1.3 is the bake records, indexed by c4 +0x84 / +0x88. On LostWoodGate_A_01 in
KokiriForest_Child_G_3_3 (ME offset 0x411) the captured words are 0x80000412 / 0x80016412: slot 0, R 0x1600, S 16,
R·S 0x16000 (C). They have the game's shape, so the brightness is not an index error. Next:

1. Find which TextureNames entry is behind handle 0x102007b1 (record 0x412) and compare it with the zoo's upload;
   check `gsys_material_id`.
2. Run irpy (`work/handover/tools/irpy.py`) on one tunnel pixel with the capture's c4 +0x84 / +0x88 and s1.3, to
   confirm the A = 0 area's darkening before any zoo change.

The c4 word writer is not found. Next: the readers of slot +0x30 / +0x60 with ME +0x20, or the callers of DataElement
vfuncs +0x20 / +0x40 (`bake_data_model_index` / `_find`).

## Open questions

- **ProbeReference against `gsys_user5`**: see STOPGAP(probe-reference).
- **The bake records' layout in the game:** `storage_block_create` 0x80c4e250 makes R·S·K + 1 records (R = config
  +0x13bc, S = +0x1384, K = +0x13c0), and `bake_records_first_index` 0x80c4e570 = `[x0+0x118]`·slot + `[x0+0x11c]`·k
  + 1. Kokiri's capture gives R = 0x1600, S = 16, K = 2 (C). The config writer is U. The zoo packs the records tightly.
- **The c4 +0x84 / +0x88 writer** (= 0x80000000 | (1 + R·slot (+ R·S for element 1) + ModelElement +0x20)): not found.
  Ruled out: `ubo_shape_block_write`, `ubo_param_dirty_write`, `model_instance_setup`, `ubo_model_scene_view_write`,
  f_8150f8c0, f_8152f8c0, f_81531a60, f_80ac4b40. A file's slot is its registration order, which follows the streaming
  of `Bake/Scene/%s_%%s_%%u_%%u.bkres` (`f_80845540`, from `f_8083fba0`).
- **The streaming's +0x39 branch** (copied from the manager's +0x3f8): a fixed reach of 12 or 1 for cells 84..94 (mask
  0x603). And what sets `probe_meta_parse`'s object first byte.
- **The streaming position**: I, the camera (`[[x20]]` vfunc 0x98 then 0x30).
- **The folder name**: the path string at the streaming object's +0x18.
- **`[mgr+0x80]`**: `probe_stream_table_refill` 0x80710850 copies a pool entry's first 16 bytes there per cell index
  (via `probe_stream_table_refill_all` 0x83ad5b50). It is very likely the C buffer, not the PointsBuffer (I).
  `probe_calc_stream_write` uploads it from `probe_calc_stream_gate` 0x806ad110 when `[x0+0x168] == 2`. A capture
  comparison with the C buffer settles it.
- **The three other readers** of ResultBuffer: computes 8acfcae0, 755a777a, 27426cb3 (s1 / s4).
