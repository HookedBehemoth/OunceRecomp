# Light probes: stopgap sources and open questions

The zoo loads the baked light probes (`Bake/Probe/Scene/<map>/` meta.bkprmb, resident.bkprcb and the bkprb cells),
picks each cell's level as the game's streaming does for the eye, and builds the five GPU buffers and their pointer
table (`zoo/render/probes.{h,cpp}`). It packs the bake records `gsys_user2` and the c4 +0x84 / +0x88 words
(`zoo/render/bake.{h,cpp}`). The code cites the game functions.

This page keeps the sources behind the probe STOPGAP tags and open questions.

Marks: C = read in the code or the bytes; I = inferred; U = unknown.

## The interpolator: stopgap sources

The zoo runs `light_probe_interpolator` and binds its ResultBuffer as `gsys_user6` (`zoo/render/renderer.cpp`
`load_probe_interp` and the render slot code cite the game). The manager's program has local size 128×1×1;
`cull_gpu_dispatch` 0x80364080 dispatches an 8×1×1 grid (C).

### STOPGAP(probe-slot-owner): who owns a slot

The actor model component's update `model_probe_point_update` 0x8050d9f0 allocates the slot (cached at component
+0xf0) and stamps the point each frame: the centre of the model's box (min +0x3b8, max +0x3c4) through its world
matrix +0x31c..+0x340 (C). It writes the slot into every shape unit with `shape_user_param_write` 0x800a8ae0
(`unit, 6, {slot, 0, 0, 0}`); the slot goes back with the manager's free `probe_points_free` 0x82d033e0. When a global flag is set or `[owner+0x270]+0x3b0` != 0, the point comes from
`[model+0x70]` or `f_807e5bb0` instead (I: the actor or bone position). Two other owners exist (C):

- `f_80984c60` (registered by `gfx_system_init` +0x1278) allocates, writes param 6 and calls set.
- The message handler `f_831f6210` (hash 0xd4b48608, registered by `f_80eed7a0`) allocates and keeps a model → slot
  map at +0x218; `f_831f6370` (hash 0x31af0dfb) frees.

Open (U): the writer of the model box +0x3b8 / +0x3c4; which actor components own slots, and so the slot order.

### STOPGAP(lpi-view): the view uniforms

The manager's 0x80 bytes of uniforms at +0x2a0 are bound by `cull_gpu_dispatch` as c1 `cViewUBO` (C). Their writer is
not found (U).

### STOPGAP(lpi-inner-mask): the inner mask

`f_802a67c0` binds t0 `cInnerMaskLinear` = `[[scene+0xb60]+0x10]` + idx × 0x318 and t1 `cInnerMaskNearest` = that +
0xf8 (C). The pass that draws them is not traced (U).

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
