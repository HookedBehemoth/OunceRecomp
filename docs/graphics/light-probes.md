# Light probes: stopgap sources and open questions

The zoo loads the baked light probes (`Bake/Probe/Scene/<map>/` meta.bkprmb, resident.bkprcb and the bkprb cells),
picks each cell's level as the game's streaming does for the eye, and builds the five GPU buffers and their pointer
table (`hr/probes.{h,cpp}`). It packs the bake records `gsys_user2` and the c4 +0x84 / +0x88 words
(`hr/bake.{h,cpp}`, which fills unnamed material slots as `bake_records_fill` 0x83ad7f40 does). The code cites the game functions.

This page keeps the sources behind the probe STOPGAP tags and open questions.

Marks: C = read in the code or the bytes; I = inferred; U = unknown.

## The interpolator: stopgap sources

The zoo runs `light_probe_interpolator` and binds its ResultBuffer as `gsys_user6` (`hr/renderer.cpp`
`load_probe_interp` and the render slot code cite the game). The manager's program has local size 128×1×1;
`cull_gpu_dispatch` 0x80364080 dispatches an 8×1×1 grid (C).

### STOPGAP(probe-slot-owner): who owns a slot

The actor model component's update `model_probe_point_update` 0x8050d9f0 allocates the slot (cached at component
+0xf0) and sets the point on that allocating call only, not each frame (C, port `model/probe_point_update`:
0x8050e038 skips the step while +0xf0 != -1; `f_810a54c0` frees the slot and resets +0xf0 to -1, so the next update
allocates and sets it again): the centre of the model's box (min +0x3b8, max +0x3c4) through its world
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

## What an unbaked prop gets: no ambient in the Model FS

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

## Recipe: the c4 +0x84 / +0x88 bake words (C unless marked)

Both words are shape user param 0 (c4 +0x80..+0x8c), written by `shape_user_param_write` 0x800a8ae0 with
k = `[[g_84ca75f0]+0x120]` (member 0xe + k). Its writers store (0, w84, w88, 0):

- `shape_bake_words_set` 0x83b0e050: (0, E.w0, E.w1, 0), from `bake_unit_words_update` 0x82e7b430 +0x124.
- `shape_bake_words_reset` 0x83b0dc10 (from `f_82e7b730` +0x124), `f_83b0fa60` and `f_83b0fb50` (on release):
  (0, 0x02000000, 0x02000000, 0).

So a shape that no bake covers holds 0x02000000 in both words, as the Sage Room rocks do.

**The per-unit entries.** `bake_unit_words_update` walks the unit's entries (`[obj+0xb0]`, 0x40 bytes each, count
`[obj+0xa8]`). It uses an entry only when +8 (the key: a u64 Guid hash, then a u32) is set, +0x10 is non-zero and
+0 is 0. Then:

1. `bake_entry_resolve` 0x80431960 binds the entry to a bake resource. For each data element i < min(count, 2)
   (vfunc +0x20 / +0x28 of the resource):
   - n = DE vfunc +0x48, `bake_data_model_lookup` 0x83ad79d0: the ModelElement index whose Guid hash equals the key's
     u64 (open addressing over DE+0x20, size DE+0x34) and whose DE+0x40 word equals the key's u32; else −1.
   - ME = DE vfunc +0x50 (DE+0x50 + n·0x38).
   - DE vfunc +0x68, `bake_data_record_ref` 0x83ad7b60, fills sub-entry i at +0x18 + 16i: +0 = `[DE+0x58]`+0x40,
     +8 = ME+0x20 + DE+0x14, +0xc = 0xf. It fails when `[DE+0x58]` is 0.
   - When that succeeds, i < 4, and (`g_84eb1958` is 0 or sub-entry byte +0xd bit 0 is set), it stores
     +0x38 + 4i = i + ((n & 0xfffff) << 3) | (old byte 3 << 24) (0x80431a78..0x80431a90).
2. `bake_entry_words_build` 0x83b0e200(entry, out, unit, 1) builds the two words. Both start as 0x02000000. Word i
   is set only when +0x38 + 4i has no bit of 0x800004 and `bake_entry_material_check` 0x80431090 passes for it.
   - With `g_84eb1958` set: word i = 0x80000000 | (sub-entry i +8 & 0xfffff) (0x83b0e300..0x83b0e308,
     0x83b0e324..0x83b0e328).
   - With it clear: word i = 0x40000000 | ((0xf − byte +0xc) & 0x3c000000) | (+8 & 0xfffff). With +0xc = 0xf this is
     0x40000000 | index.
   - `g_84eb1958` is bit 0 of the bake config byte +0x3b8 (`bake_word_format_set` 0x80b16940, from
     `probe_storage_init` +0x210). The captures' words are 10b, so it is set.

So **w84 = 0x80000000 | (ME+0x20 + B₀)** and **w88 = 0x80000000 | (ME+0x20 + B₁)**, where Bᵢ is the base that
vfunc +0x68 of data element i adds: DE+0x14 for a bare DataElement, W+0x28 for a per-slot wrapper (see "B, the record
base"). The shader adds `gsys_material_id`.

**The pre-actor path** (`f_83b0ea10`, called from `actor_preactor_render_update` at 0x83b0bd30 for each instance;
see `pre-actor.md`). Its arguments are the bake list L, the buffer half, the slot, the instance record I and the type
model. It runs only when L+0x11 bit 0 and L+0x12 bit 0 are set. It gives the slot a bake entry, through the index at
slot+0x96 into L's arrays +0x68 / +0x78 / +0x88 / +0x98.
- **The words.** For a slot with +0x98 bit 28 set, the entry key comes from `f_805d2520`(slot+0x88, 0):
  - the u64 slot+0x88 is formatted as decimal digits, then "_" (I: from the digit tables of `f_805d26b0`);
  - the key's u64 is `f_805d1e70` of that string and its u32 is the string's murmur3.

  (I: slot+0x88 is the placement's Hash.) `f_80431560` registers a new entry, keyed by that, with the bake streaming
  (`[g_84ca75f0]`+0x110). Then two calls build the words:
  - `bake_entry_words_build`(entry, out, type model, **0**). With the flag 0 the words skip
    `bake_entry_material_check`; otherwise they are built as above.
  - `f_83b0dcd0`(I, out).
- **The UBO write.** `f_83b0dcd0` writes {0, word0, word1, 0} into I's object buffer, `[I+0x10]`. The record is at
  `[buf+0x18]` + align(buf+0x40, alignment) · (I's buffer index from h`[I+0x84]` / h`[I+0x88]`) + the offset of
  member 0xe (0xe + n when n = `[[g_84ca75f0]+0x120]` > 7; plus n·16 when n ≤ 7) from the table
  `[[g_84cb5a08]+0xa0]`. It then flushes that range when the buffer needs it and updates I+0x78's dirty mask from
  the tables at 0x83f8f348..0x83f8f6b8.

So on this path the c4 words come from the same `bake_entry_words_build`, without the material check, keyed by the
slot's +0x88. B is W+0x28 (see "B, the record base").

A slot without bit 28 gets no bake entry, so its words stay as they are. Independently, every slot is handled when
`[g_84ca75f0]`+0x288 == 1:
- On first use, a handle comes from vfunc +0x10 of `[+0x2a0]` (or `[+0x2a8]`).
- vfunc +0x18 places it at the slot's 3×4 × the ActorInfo ModelAabb centre.
- The handle is stored at +0x18 of the slot's per-buffer pair record (0x83b0eb78..0x83b0ecc4). (I: a light-probe
  sample point.)

**B, the record base (C).** The data elements that `bake_entry_resolve` gets from the resource are per-slot wrappers,
not the DataElement itself. `storage_block_create` 0x80c4e250 makes one 0x78-byte object per slot (0x80c4e420..
0x80c4e444, 0x80c4e4a4..0x80c4e510):
- +0 is the vtable 0x84c7d680; +0x70 is the slot index.
- +8 and +0x38 are the wrappers W₀ and W₁ (vtable 0x84c7d5d0). Their fields are:
  - W+8: the DataElement;
  - W+0x10: the record buffer (from vfunc +0 of `[x19+8]`; object +0x18 / +0x48);
  - W+0x28: Bᵢ = `bake_records_first_index`(slot, i), from vfunc +0x10 of `[x19+8]` (object +0x30 / +0x60), that is
    1 + R·slot (+ R·S for i = 1).

The wrapper's vfuncs forward to the DataElement, except +0x68:
- +0x48, `bake_slot_model_lookup` 0x83b12260: the lookup of `bake_data_model_lookup`, inlined on W+8.
- +0x50, 0x83b12310: tail call to DE vfunc +0x50.
- +0x68, `bake_slot_record_ref` 0x83b12340: sub-entry +0 = `[W+0x10]`+0x40, +8 = ME+0x20 + **W+0x28**. It also sets
  byte +0xd bit 0, which passes the `g_84eb1958` test in `bake_entry_resolve`. It fails when W+8 is 0.

So **w84 = 0x80000000 | (ME+0x20 + 1 + R·slot)** and **w88 = 0x80000000 | (ME+0x20 + 1 + R·slot + R·S)**. The two
words of one entry differ by R·S = 0x16000 with Kokiri's R and S, and the HF sample at 0x83b0dcd0 has that difference
(0x800016e1 / 0x800176e1). `bake_data_record_ref` (DE+0x14) is not on this path.

W+0x28 has one writer, `storage_block_create` (0x80c4e4d4, 0x80c4e50c), so the base is fixed per slot and is not a
running allocation. `bake_records_first_index` 0x80c4e570 is R·slot + R·S·i + 1, with R = config +0x14 and S =
config +0x10 of `storage_block_create`'s argument.

**Which file, which ME+0x20, which slot.** ME+0x20 is the prefix sum of the earlier ModelElements'
OriginalMaterialCount in the DataElement of the resource that sits in the slot (`bake_data_element_parse`
0x805cdfa8, 0x805ce1d0). In Hyrule Field that resource is the level-1 file `<scene>_G1_<x>_<y>.bkres`, not the
fine `_G_<x>_<y>` file (C for the data; the streaming code that picks the level is not read):

| Fine file of the model | Captured word − 1 − (ME+0x20 in the fine file) | G1 file | ME+0x20 offset of that fine file's models in the G1 file | Slot |
|---|---|---|---|---|
| G_13_18 | 0xc907 | G1_1_2 | 0x307 | 9 |
| G_16_18 | 0xdfb9 | G1_2_2 | 0x3b9 | 10 |
| G_16_19 | 0xe186 | G1_2_2 | 0x586 | 10 |

(0xc907 = 9 · 0x1600 + 0x307, and so on. The fourth captured base, 0xc93f for a model taken to be in G_14_19, does
not fit G_14_19's offset 0x4de in G1_1_2; G_14_18's is 0x327. Look the model's Guid up in G1_1_2 directly.)

So the word is 0x80000000 | (the ModelElement's prefix sum in the file that holds it + 1 + 0x1600 · slot), and the
slot is the first free one when the file registers (`bake_records_register` 0x80c4e67c..0x80c4e6a4: the first slot
with +0x68 == 0).

### Recipe: which bake files load, and their slots (C unless marked)

`bake_scene_stream_update` 0x8083fba0 (the bake manager's per-frame function, vtable entry 0x84bc09f0) picks the
files when the manager's mode +0x2a0 is 2, the grid mode (`f_80845540` sets it with the name format
`Bake/Scene/<scene>_%s_%u_%u.bkres`). Mode 1 is one `Bake/Scene/<scene>.bkres`.

**Inputs.**
- The index `Game/BakeSceneLayerConfig/<scene>.game__bake__SceneLayerConfig.bgyml`: `Grid`, a list of
  {X, Z, LoadDistance}. It lists the fine cells that have a file.
- The scene's bounds, integers (minX, minZ) and (maxX, maxZ), and the byte b, all from the map's GameBancParam
  (`[a0+0x130]`+0x150; each the first of the $parent chain that sets it):
  - min = `WorldAabbMin` (param +0x7c, `f_8083fa70`) and max = `WorldAabbMax` (+0x70, `f_8083fad0`). The field names
    are from the visitor `game_banc_param_visit` (0x8083b7a4, 0x8083b7e4).
  - b = `IsEnableBakeTextureLOD` (+0x350, 0x8083c6c0).
  - The constructor `f_80fcebc0` gives min (−100, −100, −100), max (100, 100, 100) and b = 0 (0x80fcec14,
    0x80fcee2c).

  half = (max − min) / 2 per axis. Hyrule Field Child: ±2000 and b = 1; Kokiri Forest Child: ±500, b unset (0); the
  Deku Tree: ±125, b unset; the Sage Room: ±125, b = 1.
- The reference position p = (x, z): `[[g_84c9f3e0]]` vfunc +0x98, then that object's vfunc +0x30(0)
  (0x8083fc78..0x8083fc98; the update is skipped when x is NaN). Which point it is, is U (I: the player; the HF run
  fits the player position).
- n = 3 when b != 0, else 4: the window width in cells.

**Step 1: snap and window** (0x8083ff28..0x808400e8).
- p5 = floor(p · 0.2 + 0.5) · 5 per axis (the position snapped to 5 units).
- The fine window starts at F = trunc((trunc(p5 + 62 − (125·n >> 1)) − min) / 125) per axis and is n cells wide. A
  fine cell is 125 units.
- The level-1 window starts at G = trunc((trunc(p5 + 500 − 500·n) − min) / 1000) and is n cells wide. A level-1
  cell is 1000 units.
- After the first frame (byte +0x2b4) a window start moves down only when the offset position is at least 7 units
  below the old start's edge (min + old · size − 7); it moves up as soon as the new start is higher. The starts are
  kept at +0x2a4, +0x2a8 (fine) and +0x2ac, +0x2b0 (level 1).

**Step 2: the candidates,** at most 32, in this order of creation.
1. Each `Grid` entry in file order, when its centre (X·125 − half + 62.5, Z·125 − half + 62.5) is inside the
   bounds and either:
   - LoadDistance ≤ 0 and (X, Z) is in the fine window: key = (1 / d, 1);
   - LoadDistance > 0 and the centre is within LoadDistance of p5: key = (1 / d + 2, 1).

   d = max(the distance from p5 to the centre, 1). These are fine files, `<scene>_G_<X>_<Z>`.
2. Only when b != 0: each level-1 cell (X, Z) of the level-1 window, Z outer and X inner, whose centre
   (X·1000 − half + 500, …) is inside the bounds: key = (1 / d, 0). These are `<scene>_G1_<X>_<Z>`
   (0x80840bd0..0x80840cdc).
3. A second list of the config with a name per entry (key (1 / d + 2, 1); 0x80840d64..0x8084157c). No shipped
   config has one.
4. When the manager's byte +0x2b5 is set, one more entry with key (100, 100) (0x80840fd0).

**Step 3: sort and cut.** `bake_stream_candidates_sort` 0x80842640 sorts by the second key, descending, then by
the first, descending: fine files before level-1 files, each nearest first. Below 24 entries it is an insertion
sort, so equal keys keep their creation order. The first 16 are wanted (0x80841088).

**Step 4: load and release.** Wanted entries that the manager's 16-entry table (+0x270..+0x298) already holds
stay; the others are requested, and entries no longer wanted are released (0x80841130 on; not read in detail). A
file takes its bake slot when its load completes.

**The slots.** From a fresh scene the files register in the sorted order: slot i holds the i-th wanted entry. That
is what two runs show (C-run), and it needs the loads to complete in request order (I: one loader, in order). After
that the slots are history: a file that leaves frees its slot and the next new file takes the lowest free one. So
for a capture where the player has crossed a cell edge since the scene loaded, the slot table is state and must
come from the capture.

**Checked against Hyrule Field** (`verify_hf_batch15`, player (−0.045, 32.16), so p5 = (0, 30), F = (15, 15),
G = (1, 1)): the recipe gives slots 0..8 = G_15_16, G_16_16, G_15_15, G_16_15, G_15_17, G_16_17, G_17_16, G_17_15,
G_17_17, then G1_1_2, G1_2_2, G1_1_1, G1_2_1, G1_1_3, G1_2_3, G1_3_2. The run's table has exactly slots 0..10 and 12
so; slots 11 and 13..15 had no record referenced.

**Which file an entry binds to (C).** An entry binds to the loaded file with the lowest LevelOfDetail that holds
its Guid, so a fine file (LevelOfDetail 0) wins over a level-1 file (LevelOfDetail 1). The slot number plays no
part. The code:

- **The level.** The bkdat's `LevelOfDetail` is stored as a signed byte at resource +0x30 (`f_8069c900`
  0x8069cbe4, for Version 9 and up). The slot object's vfunc +0x30 (0x83b12430) returns it.
- **The list.** The bake streaming object S (`[g_84ca75f0]`+0x110) keeps the registered slot objects in an array
  (S+0x48, capacity S+0x40 = the slot count, live count S+0x14). `bake_resource_list_add` 0x806ade50 puts a new
  one in the first empty entry and then heap-sorts the whole array by vfunc +0x30, ascending, with the empty
  entries last. `f_83b0f780` clears an entry on removal.
- **A new entry** (`bake_entry_bind` 0x80431560, the pre-actor path): walks S+0x48 in order and binds to the first
  slot object whose data element 0 or 1 holds the Guid and passes `bake_entry_material_check`
  (0x80431658..0x804317c4). `bake_entry_resolve` then calls `bake_entry_resource_take` 0x804313a0, which takes the
  resource only when the entry has none.
- **A file arrives** (`bake_resource_added_rebind` 0x806aca40): for every registered entry, it tries the new file
  when the entry is unbound, and also when the entry is bound to a file with a higher level than the new one
  (0x806acad8..0x806acb14). So a fine file that loads after the level-1 file takes the entry over. It then
  notifies the listeners (the model units, through `bake_unit_words_update`).
- **A file leaves** (`bake_resource_removed_rebind` 0x806adb10): an entry bound to it is released and then tries
  the remaining files of a higher level, in list order (0x806adbd8..0x806adc68).
- **Each frame, per pre-actor instance** (`bake_entry_bind_check` 0x80430d00, from `f_83b0ea10` +0x304): it walks
  the list up to the bound file. When an earlier file with a lower level holds the Guid and passes the material
  check, the entry is released and bound again.
- **A miss.** When no loaded file holds the Guid, the entry stays unbound (`bake_entry_resolve` returns 0 and
  clears entry +0). The model path's words then stay at the reset value 0x02000000. The pre-actor path writes
  nothing, so the instance record keeps what it held (I: zeros for a fresh record; not traced).

Two files of the same level never compete in Hyrule Field: every Guid of the Child bake files is in exactly one
fine file and exactly one level-1 file (3092 Guids per data element). So the order inside one level, which the
heap sort does not keep stable, does not matter there (I for other scenes).

This matches the `verify_hf_batch15` decode: 178 words whose Guid is in a loaded fine file and a loaded level-1
file all bind to the fine file, and 162 bind to a level-1 file with no loaded fine file holding the Guid. The 5
words that seemed to decode to no slot are not c4 words: they are bytes of vertex buffers bound at slot 4 (type V
rows of the block dump, programs b879cc42379f7c6f and 35c8f8484e4e514b in pass 0x2a). In the c4 uniform blocks
every word is a slot word or 0x02000000.

**The material check** (`bake_entry_material_check`, C as read, its option table U):

- The unit's material count (unit +0xf6) must equal ME+0x24, unless ME+0x24 < 0.
- The table `[g_84cd9270]` (0x68-byte rows, row = DE DataType (+0x18, 1..5) + 6·DE+0x10) must have a row with
  +0x60 non-zero. Its +0 string is looked up by name in each material's option dictionary (`[[material]+0x38]`).
  It loops over the unit's shapes (vfunc +0xc8 / +0xd8) whose DE vfunc +0x60 test passes. It fails at once when the
  entry's index from `f_82dded10` is ≥ 0 and differs from that shape's material +0xa0 halfword. Otherwise it passes
  when at least one of those materials has the option.
- What fills that table, and so the option names, is U.

**The default record.** `bake_records_fill` 0x83ad7f40 writes one record per material slot < ME+0x24. A slot with
no MaterialElement gets scale (1, 1), offset (0, 0) and handles 0, not all zeros.

## Open questions

- **ProbeReference against `gsys_user5`**: see STOPGAP(probe-reference).
- **The bake records' layout in the game:** `storage_block_create` 0x80c4e250 makes R·S·K + 1 records (R = config
  +0x13bc, S = +0x1384, K = +0x13c0), and `bake_records_first_index` 0x80c4e570 = `[x0+0x118]`·slot + `[x0+0x11c]`·k
  + 1. Kokiri's capture gives R = 0x1600, S = 16, K = 2 (C). The config writer is U. The zoo packs the records tightly.
- **The streaming's +0x39 branch** (copied from the manager's +0x3f8): a fixed reach of 12 or 1 for cells 84..94 (mask
  0x603). And what sets `probe_meta_parse`'s object first byte.
- **The streaming position**: I, the camera (`[[x20]]` vfunc 0x98 then 0x30).
- **The folder name**: the path string at the streaming object's +0x18.
- **`[mgr+0x80]`**: `probe_stream_table_refill` 0x80710850 copies a pool entry's first 16 bytes there per cell index
  (via `probe_stream_table_refill_all` 0x83ad5b50). It is very likely the C buffer, not the PointsBuffer (I).
  `probe_calc_stream_write` uploads it from `probe_calc_stream_gate` 0x806ad110 when `[x0+0x168] == 2`. A capture
  comparison with the C buffer settles it.
- **The three other readers** of ResultBuffer: computes 8acfcae0, 755a777a, 27426cb3 (s1 / s4).
- **The bake texture that a record names.** A record's +16 / +24 handle is the plain file texture, not an image made
  at run time (C). `bake_records_textures_request` 0x80c4ee30, called per data element by `bake_records_register`
  0x80c4e740.., requests each `TextureNames` entry with `texres_request` (0x80c4ef48) and stores
  `nvnDeviceGetTextureHandle`(TextureData +0x90, sampler h`[x21+0xf2]`) at W+0x18 + 8i (0x80c4efac..0x80c4efe0);
  `bake_records_fill` copies it into the records. The texture id is the TextureData's descriptor slot +0x90, so the
  image is `Tex/<name>.bntx`. In `verify_hf_batch15` the slot-0 records hold 0x102007b1 (sampler 258, texture 1969),
  and slots 1..5 hold 0x7b4, 0x7b7, 0x7ba, 0x7bd, 0x7c2: one id per file texture, three per file (`d0_t0`, `d1_..._uf3`,
  `d1_..._un3`). So record 194 samples `RBake_Scene_HyruleField_Child_G_15_16_d0_t0`, whose G is 1.0 in every
  texel of the romfs file (C). Open: the term of the gate's stone FS that gives the chain shadow, since the bake
  cannot. The texdump of id 1969 settles whether anything writes into the image (U).
