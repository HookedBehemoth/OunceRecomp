# Light probes and bakes: what is not in libs

The probes' GPU memory and points, the bake records' places and the material check are code:
[gsys: lights](../../libs/docs/gsys-lights.md). Files, streaming and records are in `hr/probes.cpp` and `hr/bake.cpp`. This
page keeps the `STOPGAP` sources, engine code and open questions. Marks: C = read; I = inferred; U = unknown.

## The interpolator: stopgap sources

### STOPGAP(probe-slot-owner): who owns a slot

`model_probe_point_update` 0x8050d9f0 allocates it once, and sets the point on that call only: the centre of the model's
box in the world (C). `f_810a54c0` frees it, so the next update allocates again. Two other owners: `f_80984c60` (registered
by `gfx_system_init` +0x1278) and the message handler `f_831f6210` (hash 0xd4b48608; `f_831f6370`, 0x31af0dfb, frees). U:
the writer of the model box (+0x3b8, +0x3c4), and which components own slots (so the slot order).

### STOPGAP(lpi-view), STOPGAP(lpi-inner-mask)

- The 0x80 bytes of `LightProbePoints::viewBlock` (c1 `cViewUBO`): writer not found.
- The inner masks are `[[scene+0xb60]+0x10]` + idx × 0x318 and + 0xf8 (`f_802a67c0`). The pass that draws them is U.

## STOPGAP(probe-reference): the table 879 reads

Two 0x40-byte tables in `gpu_calc_block_create` 0x80c5c5a0 share A, B, D, E: 0x823c0580 =
[base, +0x40, +0x140, +0x200, E] (ProbeReference, compute s2) and 0x823c0540 = [base, +0x40, +0x80, +0x200, E] (`gsys_user5`,
model draws). The zoo binds one for both. Which frame's copy each gets is U.

## What an unbaked prop gets: no ambient in the Model FS

Checked on the Sage Room rocks (FS `d6c27ce7433e3f36`): bake words 0x02000000, so record 0 of `gsys_user2` with handles 0,
in the game too. The probe weights are 0, so SH ambient is 0; the cubes are scaled by it. The result is ≤ 0.002. The
haze on the rocks is the fog.

## Recipe: the c4 +0x84 / +0x88 bake words

Both words are shape user param 0 (`shape_user_param_write` 0x800a8ae0, member 0xe + k, k = `[[g_84ca75f0]+0x120]`).
`shape_bake_words_set` 0x83b0e050 writes (0, w0, w1, 0). `shape_bake_words_reset` 0x83b0dc10, `f_83b0fa60` and
`f_83b0fb50` write (0, 0x02000000, 0x02000000, 0).

1. `bake_unit_words_update` 0x82e7b430 walks the unit's entries (`[obj+0xb0]`, 0x40 bytes). An entry has a key: a u64 Guid
   hash and a u32.
2. `bake_entry_resolve` 0x80431960 looks up the ModelElement by key (`bake_data_model_lookup` 0x83ad79d0; open addressing)
   for data elements 0 and 1, and takes a record reference (slot wrapper `bake_slot_record_ref` 0x83b12340).
3. `bake_entry_words_build` 0x83b0e200 builds the words: 0x80000000 | (ME+0x20 + B), when `bake_entry_material_check`
   passes and `g_84eb1958` (bit 0 of the bake config, `bake_word_format_set` 0x80b16940) is set. Clear, it would be
   0x40000000 | ((0xf − byte +0xc) & 0x3c000000) | index.
   The old +0x38 + 4i store in the entry: i + ((n & 0xfffff) << 3) | the old byte 3 << 24.

ME+0x20 is the prefix sum of earlier OriginalMaterialCounts in the file (`bake_data_element_parse` 0x805cdfa8).

### B, the record base

The wrapper's W+0x28 = `bake_records_first_index`(slot, i) = 1 + R·slot + R·S·i; it has one writer
(`storage_block_create`), so it is fixed per slot. The HF sample has words 0x800016e1 and 0x800176e1 (difference
0x16000 = R·S). `bake_data_record_ref` (DE+0x14) is not on this path.

### The pre-actor path

`f_83b0ea10` (from `actor_preactor_render_update` 0x83b0bd30), per instance, when the bake list's +0x11 and +0x12 bits are
set. A slot with +0x98 bit 28 gets its key from `f_805d2520`(slot+0x88): the number as decimal, "_", then hashes
(I: the placement's Hash). Words are built as above, with flag 0 (no material check), and `f_83b0dcd0` writes
{0, w0, w1, 0} into the instance's buffer. Without bit 28 the words stay. When `[g_84ca75f0]`+0x288 == 1, each slot
also gets a probe point handle (vfunc +0x10 of `[+0x2a0]`), placed at its box centre.

### Which file, which ME+0x20, which slot

In HF the resource is the level-1 file `_G1_<x>_<y>.bkres` for distant objects. Checked: `0xc907 = 9 × 0x1600 + 0x307`
(G1_1_2, slot 9) and `0xdfb9`, `0xe186` (G1_2_2, slot 10).

### Recipe: which bake files load, and their slots

Code: `hr/bake.cpp` (`bake_scene_stream_update` 0x8083fba0, grid mode +0x2a0 == 2, up to 32 candidates, 16 wanted, fine
125-unit cells and level-1 1000-unit cells, hysteresis 7 units, sort key). Game facts:

- Position: `[[g_84c9f3e0]]` vfunc +0x98, then +0x30(0). Which point it is, is U (I: the player; the HF run fits).
- Grid bounds and the LOD flag: GameBancParam `WorldAabbMin` / `Max`, `IsEnableBakeTextureLOD`. HF ±2000 and on; Kokiri ±500,
  off; Deku ±125; Sage ±125 and on. Class defaults ±100 and off.
- The grid list is `Game/BakeSceneLayerConfig/<scene>.game__bake__SceneLayerConfig.bgyml`.
- Slots are state once the player crosses a cell edge: a leaving file frees its slot and the next file takes the lowest.
  HF (`verify_hf_batch15`, player (−0.045, 32.16)): slots 0..8 = G_15_16, G_16_16, G_15_15, G_16_15, G_15_17, G_16_17, G_17_16,
  G_17_15, G_17_17, then G1_1_2, G1_2_2, G1_1_1, G1_2_1, G1_1_3, G1_2_3, G1_3_2 (0..10 and 12 observed).

### The slots

From a fresh scene, slot i is the i-th wanted file; it needs the loads to finish in order (I: one loader). STOPGAP(bake-load-order).

### Which file an entry binds to

By LevelOfDetail (signed byte at resource +0x30). The streaming object's list is heap-sorted by it
(`bake_resource_list_add` 0x806ade50), lowest first.

- **New entry** (`bake_entry_bind` 0x80431560): the first file with the Guid that passes the check.
- **A file arrives** (`bake_resource_added_rebind` 0x806aca40): takes unbound entries and those of a higher level.
- **A file leaves** (`bake_resource_removed_rebind` 0x806adb10): its entries try files of a higher level.
- **Per frame, per pre-actor instance** (`bake_entry_bind_check` 0x80430d00): released and bound again if a lower level now
  holds it.
- **A miss** leaves 0x02000000 (models) or the record's old words (pre-actors).

Two files of one level never compete in HF: each Guid is in exactly one fine and one level-1 file (3092 per element). In
`verify_hf_batch15` 178 words with both bind to the fine file, 162 to the level-1 file.

### The material check

`bake_entry_material_check` 0x80431090 is ported (`gsys_BakeMaterials`). What fills its option table `[g_84cd9270]` is U.

### The default record

`bake_records_fill` 0x83ad7f40 writes one record per slot; a slot without an element gets scale (1, 1), offset (0, 0),
handles 0.

## Open questions

- **The config's writer** of R, S, K (Kokiri: 0x1600, 16, 2). The zoo packs tightly.
- **The streaming's +0x39 branch** (reach of 12 or 1 for cells 84..94, mask 0x603); what sets `probe_meta_parse`'s first
  byte. Probe streaming position I: the camera. The folder name is at streaming object +0x18.
- **`[mgr+0x80]`** (`probe_stream_table_refill` 0x80710850) is the C buffer, not the PointsBuffer (I).
- **Other readers** of ResultBuffer: `8acfcae0`, `755a777a`, `27426cb3`.
- **The bake texture a record names** is the plain file texture (`bake_records_textures_request` 0x80c4ee30). HF's slot 0
  has handle 0x102007b1 (texture 1969). Open: the term of the gate's stone FS that gives the chain shadow.
- `bake_records_first_index` as used for the +0x11c term: [x0+0x11c]·k.
