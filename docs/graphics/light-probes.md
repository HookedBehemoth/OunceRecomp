# Light probes and bakes: what is not in libs

The probes' GPU memory and points, the bake records, entries, streaming and material check are code:
[gsys: lights](../../libs/docs/gsys-lights.md) (`gsys_LightProbePoints.h`, `gsys_LightProbeStorage.h`, `gsys_BakeRecords.h`,
`gsys_BakeEntry.h`, `gsys_BakeStream.h`, `gsys_BakeGrid.cpp`, `gsys_BakeMaterials.h`). This page keeps facts the code does
not show and open questions. Marks: C = read; I = inferred; U = unknown.

## The interpolator's inputs

### STOPGAP(probe-slot-owner): who owns a slot

`model_probe_point_update` 0x8050d9f0 allocates it once, and sets the point on that call only: the centre of the model's
box in the world (C). `f_810a54c0` frees it, so the next update allocates again. Two other owners: `f_80984c60` (registered
by `gfx_system_init` +0x1278) and the message handler `f_831f6210` (hash 0xd4b48608; `f_831f6370`, 0x31af0dfb, frees). U:
the writer of the model box (+0x3b8, +0x3c4), and which components own slots (so the slot order).

### STOPGAP(lpi-view), STOPGAP(lpi-inner-mask)

- The 0x80 bytes of `LightProbePoints::viewBlock` (c1 `cViewUBO`): writer not found.
- The inner masks are `[[scene+0xb60]+0x10]` + idx × 0x318 and + 0xf8 (`f_802a67c0`). The pass that draws them is U.

The two probe tables (`gpu_calc_block_create` 0x80c5c5a0: 0x823c0580 for ProbeReference, compute s2; 0x823c0540 for
`gsys_user5`, model draws) differ in one pointer; see [gsys: lights](../../libs/docs/gsys-lights.md).

## Recipe: the c4 +0x84 / +0x88 bake words

The words are built by `BakeEntry::BuildWords` (`bake_entry_words_build`); an unbaked shape holds 0x02000000 in both and
gets no ambient light from the probes (checked on the Sage Room rocks, FS `d6c27ce7433e3f36`: the haze on them is fog).
Both words are shape user param 0 (`shape_user_param_write` 0x800a8ae0, member 0xe + k, k = `[[g_84ca75f0]+0x120]`).
`shape_bake_words_set` 0x83b0e050 writes (0, w0, w1, 0); `shape_bake_words_reset` 0x83b0dc10, `f_83b0fa60` and
`f_83b0fb50` write (0, 0x02000000, 0x02000000, 0). `bake_unit_words_update` 0x82e7b430 walks the unit's entries
(`[obj+0xb0]`, 0x40 bytes). ME+0x20 is the prefix sum of earlier OriginalMaterialCounts in the file
(`bake_data_element_parse` 0x805cdfa8).

### B, the record base

1 + R·slot + R·S·i (`bake_records_first_index`); it has one writer (`storage_block_create`), so it is fixed per slot.
The HF sample has words 0x800016e1 and 0x800176e1 (difference 0x16000 = R·S). In HF distant objects take the level-1
file `_G1_<x>_<y>.bkres`. Checked: `0xc907 = 9 × 0x1600 + 0x307` (G1_1_2, slot 9) and `0xdfb9`, `0xe186` (G1_2_2,
slot 10).

### The pre-actor path

`f_83b0ea10` (from `actor_preactor_render_update` 0x83b0bd30), per instance, when the bake list's +0x11 and +0x12 bits are
set. A slot with +0x98 bit 28 gets its key from `f_805d2520`(slot+0x88): the number as decimal, "_", then hashes
(I: the placement's Hash). Words are built with flag 0 (no material check), and `f_83b0dcd0` writes {0, w0, w1, 0} into
the instance's buffer. Without bit 28 the words stay. When `[g_84ca75f0]`+0x288 == 1, each slot also gets a probe point
handle (vfunc +0x10 of `[+0x2a0]`), placed at its box centre.

### Recipe: which bake files load, and their slots

The code is `gsys_BakeStream.h` (`bake_scene_stream_update`) and `gsys_BakeGrid.cpp`. Game facts:

- Position: `[[g_84c9f3e0]]` vfunc +0x98, then +0x30(0). Which point it is, is U (I: the player; the HF run fits).
- GameBancParam `WorldAabbMin` / `Max`, `IsEnableBakeTextureLOD`: HF ±2000 and on; Kokiri ±500, off; Deku ±125; Sage
  ±125 and on. Class defaults ±100 and off.

### The slots

Slots are state once the player crosses a cell edge: a leaving file frees its slot and the next file takes the lowest.
From a fresh scene, slot i is the i-th wanted file if the loads finish in order (I: one loader;
STOPGAP(bake-load-order)). HF (player (−0.045, 32.16)): slots 0..8 = G_15_16, G_16_16, G_15_15, G_16_15, G_15_17,
G_16_17, G_17_16, G_17_15, G_17_17, then G1_1_2, G1_2_2, G1_1_1, G1_2_1, G1_1_3, G1_2_3, G1_3_2.

### Which file an entry binds to

By LevelOfDetail (signed byte at resource +0x30), lowest first (`BakeFileList::Bind`, `IsBindOutdated`). Still engine
code: `bake_resource_added_rebind` 0x806aca40 (a file arrives: takes unbound entries and those of a higher level) and
`bake_resource_removed_rebind` 0x806adb10 (a file leaves: its entries try files of a higher level). A miss leaves
0x02000000 (models) or the record's old words (pre-actors). Two files of one level never compete in HF: each Guid is in
exactly one fine and one level-1 file (3092 per element).

What fills the material check's option table `[g_84cd9270]` is U. `bake_records_fill` 0x83ad7f40 writes one record per
slot; a slot without an element gets scale (1, 1), offset (0, 0), handles 0.

## Open questions

- **The config's writer** of R, S, K (Kokiri: 0x1600, 16, 2).
- **The streaming's +0x39 branch** (reach of 12 or 1 for cells 84..94, mask 0x603); what sets `probe_meta_parse`'s first
  byte. Probe streaming position I: the camera. The folder name is at streaming object +0x18.
- **`[mgr+0x80]`** (`probe_stream_table_refill` 0x80710850) is the C buffer, not the PointsBuffer (I).
- **Other readers** of ResultBuffer: `8acfcae0`, `755a777a`, `27426cb3`.
- **The bake texture a record names** is the plain file texture (`bake_records_textures_request` 0x80c4ee30). HF's slot 0
  has handle 0x102007b1 (texture 1969). Open: the term of the gate's stone FS that gives the chain shadow.
