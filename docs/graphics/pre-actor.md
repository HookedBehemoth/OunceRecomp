# Pre-actor placements

Some actors are drawn before they exist. Until such an actor is created, its placement slot is drawn by the pre-actor
renderer, with one instanced model per actor type. In the Hyrule Field runs, this path drew ShadowBoard and the castle
gate, and most of the `cull_group_node_add` calls on PlacementMgr came through it.

Claims are marked C (read from the code), I (inferred) or U (unknown). C unless marked.

## Recipe: the pre-actor placements

### The objects

- **The manager** is `[g_84eb1940]+8`. `f_83b059a0` builds it by calling `f_80ed6f00` 0x80ed6f00.
  - Its object at +0x5f8 (`f_80ed7880`) holds two work queues, at +0x30 and +0x58.
  - The "PreActorModelCompose" jobs run `actor_preactor_compose_job` 0x8068d9b0 on those queues. The jobs do not combine
    placements. For each actor type they:
    - load its PreActorRenderInfo model (`Model/<ModelProjectName>.<FmdbName>.bfres`, `f_809727c0`);
    - build its model (`f_83b08350` → `actor_preactor_model_build` 0x83b08450). The model is 0x308 bytes, built
      inline with the flags h`[model+0x10]` = 0xbe (see `shadows.md`, "The model flags"); `f_809dcd00` makes its
      600-byte cull group.
- **The actor info** is a 0xd8-byte cache entry per actor name. `actor_info_lookup` 0x802dbd90 finds it with a murmur3
  hash and `actor_info_fill` 0x805d3de0 fills it from the ActorInfo row, kept at info+0xc8. The fill packs these row
  bytes into the word info+0xbc:

  | Row byte | Field | info+0xbc bit |
  |---|---|---|
  | +0xe6 | UsePreActorRenderer | 15 |
  | +0xe4 | IsSinglePreActorRender | 16 |
  | +0xe1 | | 17 |
  | +0xe2 | | 19 |
  | +0xe3 | | 20 |
  | +0xe5 | NoUseIActorPresenceJudgeIfBanc | 21 |
  | +0xe0 | | 22 |

  When bit 15 is set and ModelProjectName and FmdbName are both non-empty, info+0xa0 is ModelProjectName and info+0xa8
  is FmdbName. When info+0xbc bit 15 is set, `actor_info_lookup` also creates the type's PreActorRenderInfo: a 0x40-byte
  entry, filled by `f_80972f70`.
- **The placement slot** is one per banc placement. `f_83b072b0` allocates it and `f_83b044d0` binds it to its type:
  - slot+0x58 is the actor info;
  - slot+0x68 is the PreActorRenderInfo;
  - slot+0x98 is the flag word.

  Other slot fields:
  - slot+0x18..+0x44: the placement's 3×4 (I: the copy below reads it as rows);
  - slot+0x48..+0x50: the placement's scale;
  - slot+0x10: an extra display radius (NaN when unused);
  - slot+0xac: a parent index (-1 when the slot has no parent).

### Step 1: eligibility, slot+0x98 bit 13 (`actor_slot_preactor_bind` 0x83b044d0)

Bit 13 (0x2000) is set iff both of these hold (0x83b04504..0x83b04578):
- info+0xbc bit 15 is set (UsePreActorRenderer);
- either info+0xbc bit 18 is set, or the type's ModelProjectName is non-empty and its PreActorRenderInfo is loaded
  (+0x3c bit 8).

  When ModelProjectName is empty, the strings at `[info+0xc8]`+0x58 / +0x78 decide instead.

Otherwise bit 13 is cleared. Bit 21 copies info+0xbe bit 4, and bit 11 (0x800) is set when bit 13 is set
(0x83b0457c..0x83b045b0).

### Step 2: the display test, slot+0x98 bit 12

The display set is not updated every frame. It is updated when a reference point moves (see "When the display set
updates" below).
- **Gather.** `actor_grid_slots_gather` 0x8036cb20 gathers the slots from the placement grid cells listed at
  update+0xa8. The judge J = `[[0x84eb1888]]` is passed in. For a slot whose info+0xbc bit 15 is set, the gather first
  tests point 0 only (0x8036d354..0x8036d438):
  - R0 = LoadRadius (row+0xb4) + UnloadRadiusOffset (row+0xdc) when both are ≥ 0, else −1;
  - R = `actor_display_radius_scale`(R0, slot) (the scale rule of item 3 below), plus slot+0x10 when it is not NaN;
  - `actor_point_distance_test`(R, P₀, slot+0x18, row+0xb8) must pass, or the slot is not gathered.
- **The near test.** For each gathered slot, J's vfunc +0x90, `actor_display_judge_any` 0x82c4ee80, runs first
  (0x83b037d8). It returns false when J+0xe8 bit 0 is set or R0 = row+0xa8 < 0. Otherwise it tests the points in order
  0..6 with the scaled radius and returns true on the first pass. When it returns true, slot+0x98 bit 7 is cleared, and
  `slot_presence_notify`(slot) runs when the old (+0x98 & 0x800783) was 0x80.
- **Test.** For each slot with bit 13 set, bit 12 (0x1000) = J's vfunc +0x48 applied to the slot (0x83b03908..0x83b0394c).
  The vfunc is called on the slot's "Reference"-linked parent instead when that parent exists and either g_84eb1940+0x268
  bit 0 is set or info+0xbc bit 23 is set.

J+0x48 is `actor_display_judge` 0x8036e940. (I: J's vtable is 0x84b46a68, the only vtable whose +0x30 slot holds the
default that `actor_grid_slots_gather` compares against.)

1. **Early outs.** Several flag tests return before any distance is computed:
   - the precomputed culling gate ("Recipe: precomputed culling" below): false;
   - the word `[info+0]`+0x58 has bit m set, m the mode of `[[g_84c9e898]+0x578]` vfunc +0x38 (0 or 1; 2 counts as
     0): false (0x8036e968..0x8036e9cc);
   - slot+0x9c bit 6 set: false;
   - slot+0x14 bit 2 and slot+0x98 bit 1 both set: false;
   - slot+0x98 bit 15 set: the branch at 0x8036eb2c. It returns true for a slot whose
     (+0x98 & 0x803681) == 0x3000.
2. **The radius.** R0 = DisplayRadius, the float at row+0xa8. If R0 < 0, the slot is displayed (true).
3. **The scale rule.** With s = slot+0x48..+0x50, the enum at row+0x80 (I: ApplyScaleType, the parser's field before
   CalcPriority at +0x84) gives R:

   | row+0x80 | R |
   |---|---|
   | 0 | R0 · min(max(s), 100) |
   | 1 | R0 · min(max(s), 10) |
   | 2 | R0 · min(max(s), 2) |
   | 4 | R0 · \|s\| |
   | 5 | R0 + max(s) |
   | 6 | R0 + \|s\| |
   | 7 | R0 + sx + sy |
   | 8 | R0 |
   | any other | R0 · max(s) |

   When info+0xbc bit 0 is set, slot+0x9c bits 1..3 choose instead:
   - 1: R0 + |s|;
   - 0: R0 + max(s);
   - any other value: the row+0x80 table above.

   Then R += slot+0x10 when slot+0x10 is not NaN.
4. **The points.** There are seven reference points P_k, double-buffered at J+0x10 + 0xc·(2k + (J+0xb8 bit k)), for
   k = 0..6. A point whose x has the bit pattern 0x7fc00000 is skipped. See "The reference points" below.
5. **The distance type.** The type is row+0xac (I: DisplayRadiusDistanceType, the parser's field after DisplayRadius),
   mapped through the 12-entry table 0x83f10410 = {0, 1, 2, 3, 10, 11, 12, 13, 20, 21, 22, 23}; types above 11 become
   0. With d = P_k − the slot position (slot+0x18 / +0x1c / +0x20):
   - type 1: d.x² + d.z² ≤ R²;
   - type 4 (10): |d.x| + |d.y| + |d.z| ≤ R; type 5 (11): |d.x| + |d.z| ≤ R;
   - type 8 (20): the largest of |d.x|, |d.y|, |d.z| ≤ R; type 9 (21): the larger of |d.x|, |d.z| ≤ R;
   - any other type: d.x² + d.y² + d.z² ≤ R².

   Point 1 is not tested (0x8036eccc goes from point 0 to point 2). Points 0 and 2..5 use this test inline. Point 6
   goes through `actor_point_distance_test` 0x8036d850(R, P, Q, type), the same test as a function. (C: the test
   `hr/port/tests/actor_judge` runs both against libs `game::ActorJudge`.)
6. **The result.** The slot is displayed iff any point passes.

### The reference points

The points live in P = J+8, an object with vtable 0x84bb9818 (J's vfunc +0x98, `f_8036bfd0`, returns J+8). Its
vfuncs are:
- +0x20, `actor_judge_point_set` 0x83218680(P, pos, k), for k ≤ 6:
  - It writes pos into the copy that readers do not use: 2k + 1 − (bit k of P+0xb0, which is J+0xb8).
  - When pos.x is NaN it writes (0, 0, 0) instead.
  - It then flips bit k (`ldclr` / `ldset`), so readers see the new value.
- +0x38, `actor_judge_point_get` 0x8036c550(P, out, k): copy 2k + bit k; false when its x is NaN.
- +0x40: the count, 7.
- +0x48, 0x83218780: calls +0x20 with k + 2.

The writer of point 0 is `f_832c4c40` (the player function that also writes the env player words; see
`blocks-environment.md`). At 0x832c6524 it calls P's vfunc +0x20 with (P, the player position at sp+0x130, 0). P comes
from `[[0x84eb1888]]` vfunc +0x98 (0x832c59f4..0x832c5a04). The call is on the path through 0x832c6504, taken when
the float at [x25+0xe0] is below 15.0. The other paths of that function (0x832c652c on) are U.

In the HF runs only point 0 was set, to the player position, and points 1..6 stayed NaN (C, captured).

### When the display set updates

`actor_preactor_traverse_update` 0x8036c5c0 runs from `actor_baseproc_stage_node` (+0x354) on the placement grid
object G (I: the same object that `actor_preactor_job` receives as x0; they share the words +0xfc and +0x100). Unless
G+0xfc bit 19 is set or G+0xa8 is 0, for each point k with a value it:
- computes the point's grid cell from the last level of G's grid ([G]+0x18 + (n − 1)·0x18: origin +0 / +4, cell size
  +0x10, dimensions +8 / +0xc, base index +0x14; x and z, clamped). A cell different from G+0xa8[k] stores the new
  cell and marks a change.
- when G+0xc8 ≥ 0 and the snapshot G+0xc0[k] is not NaN, marks a change when
  `actor_point_distance_test`(G+0xc8, P_k, snapshot, G+0xcc) fails, that is, when the point moved more than G+0xc8
  from the snapshot.

A point without a value gets the cell −1. Then:
1. While the cool-down G+0xd8 > 0, it is decremented and the change is ignored.
2. The timer G+0xd0 is decremented.
3. When the timer is below 0, or a change was marked:
   - each point is copied into the snapshot G+0xc0 (NaN as zeros);
   - G+0xd8 = 6.0 and G+0xd0 = G+0xd4;
   - G+0xfc bit 11 is set.
4. When G+0xfc has none of 0x3000 and none of 0xf, bit 11 is moved to bit 12 and the message 'trav' (0x74726176) is
   sent through G+0x28's vfunc +0x10.

`actor_preactor_job` 0x80b1a950 handles the messages 'init', 'frch', 'trav' and 'uprd' (0x75707264).
- On 'trav' it runs the display update at 0x80b1ad70 once, the first time (state +0x100 goes from 1 to 2).
- After that, it runs it at 0x80b1af10, after `f_8036e000`, unless `actor_preactor_types_pending` 0x83b06da0
  returns true. That function returns true while any type record (G2+0xb8, 0x40 bytes each, count G2+0xb0) has bit 12
  or bit 14 of +0x3c set.
- On 'uprd' it runs `actor_preactor_render_update` (0x80b1ae80), retrying with a sleep while that returns false.
  `actor_preactor_traverse_update` sends 'uprd' when G+0xfc bit 5 is set and neither bit of 0xc0 is.

So with the player standing still and the timer not expired, the display bits keep their last values. This is why
the judge did not run at p1500 in the HF run.

### Step 3: collection, groups and instance records (`actor_preactor_render_update` 0x83b0a9e0)

`actor_preactor_job` calls this function at +0x530 and +0x6d8, which gives the lrs 0x80b1ae84 and 0x80b1b02c.

1. **Collect.** The slots with (slot+0x98 & 0x803681) == 0x3000 go into the list +0x5d0 (0x83b0acc4). That is, bits 12
   and 13 are set and bits 0, 7, 9, 10 and 23 are clear.
2. **Sort and group.** The list is heap-sorted by actor type, `[slot+0x58]`+0x10, then by slot address, both descending. It is cut into
   one group per type at +0x5e0. Each group record is four halfwords:
   - +0: the type;
   - +2: the first index;
   - +4: the count in bits 0..13, bit 15 when any slot has a parent (+0xac != -1), bit 14 kept;
   - +6: the number of slots with a parent before this group.
3. **The type's model.** For each group, l12 = `f_83b06a60`(g_84eb1940, type) is the type's model. X = `[l12+0x48]` is its
   instance set (see `shadows.md`, "Recipe: instanced models"). The buffer half is B = a0 + (~a0+0x528 & 1)·0x280.
4. **Each slot's instance record** (0x98 bytes):
   - A slot without a parent takes B+0x68 + i·0x98.
   - A slot with a parent takes the next record of B+0x78.
   - The pair {slot, record} goes to B+0x58 + i·0x20.

   The record is filled at 0x83b0bc48..0x83b0bcd0:
   - +0x30..+0x58, the 3×4:
     - no parent: the slot's 3×4;
     - with a parent: the slot's 3×4 composed with the parent's matrices at +0xe8 and +0x1a8 of `[[l12…+0x30]+idx·0x20]`
       (I: the parent model's bone or world matrix).
   - +0x60..+0x68: the slot scale × info+0xb0..+0xb8;
   - +0x86 bit 1 is set.

   The record's draw bit, +0x86 bit 0, is written at 0x83b0b914..0x83b0b958 and 0x83b0bb88. It is set iff
   (slot+0x98 & 0x800f83) == 0x800: bit 11 set and bits 0, 1, 7, 8, 9, 10 and 23 clear. For a type with info+0xbc
   bit 17 (row byte +0xe1) it is cleared again, and slot+0x98 bit 14 is set, when the slot has a "Reference" link
   (the links from slot+0xf4 in `[[g_84eb1940+0x260]+0x28]`, 0x20 bytes each) whose target slot T is one of these:
   - (T+0x98 & 0x800f83) != 0x800;
   - T's PreActorRenderInfo (T+0x68) has +0x3c bit 16 and T is in this frame's collected list.

   Otherwise slot+0x98 bit 14 is cleared. A record without the draw bit is not culled per view and not drawn
   (`shadows.md`, "Recipe: the per-view instance cull", step 2, item 2). In the HF run `verify_hf_seed`, 9 of 1897 instances
   had the bit clear.

   Then these run:
   - `model_world_matrix_set_full`(record, X+0x40) when X exists;
   - `f_83b0d8c0`;
   - `f_83b0ea10` (the bake words).
5. **Register.** The model is registered with `cull_group_node_add` at 0x83b0c138.

The displayed records are then culled per view like any instanced model: near, the 4 side planes and the occluder
(`shadows.md`, "Recipe: the per-view instance cull"). There is no far test and no other per-instance distance test on
that path. Which placements reach this point is decided by the display test above, including its precomputed
culling gate (next recipe): that gate, not the occluder, removes most placements that a radius-only rule keeps.

The first loop of the same function (0x83b0aac4..0x83b0acc0) is separate. It ranks the PreActorRenderInfo loads by J's
vfunc +0x38 / +0x40 distance, for the slots with bit 13 set.

### Open

- Who writes points 1..6, and the other paths of `f_832c4c40` that write point 0. They stayed NaN in the HF runs.
- The writers of G+0xc8 (the move threshold) and G+0xcc (its distance type). G = `[0x84eb1930]`. G+0xd4 (the timer
  period) is written by `f_83301e50`, a vfunc (pointer at 0x84bdb770) that stores the float at `[[x0+0x20]` & ~3]`. Its
  class is U (I: a script action).
- `slot_presence_notify` 0x80711ce0, which the near test calls, does the following (C as read; what the listeners
  do is U). It runs when slot+0x60 is an address (not 0, bit 0 clear), or none of (slot+0x98 & 0x848681) is set:
  - for each listener in `[g_84ea7ff0]+0xc0`, it marks the Hash slot+0x88 in the listener's sorted list
    (`f_80714120`(…, Hash, 1)) and calls `f_8024f7c0` when the listener's id equals slot+0xa8;
  - when (slot+0x98 & 0x800783) == 0 and bit 31 is clear, `f_80542ac0`(`g_84eaedb0`, &Hash, 1) sets the presence
    byte of every group that lists that Hash;
  - it then calls vfunc +0x38(1) of slot+0x80 when that is set.

  `f_80713fd0` is called where the opposite transition happens (I: the same notification with 0).
- The presence judge's callers other than `actor_preactor_job`, the list it walks, what `f_800b7330` does, and
  `[info+0]` (whose +0x64 is H).
- **IsSinglePreActorRender (info+0xbc bit 16) decides whether the type model has an instance set (C).**
  `actor_preactor_model_build` passes the instancing block (sp+0x638, stored at argument +0x20) to
  `model_unit_init` 0x8051c740 unless info+0xbe bit 0 is set and byte `[[g_84c9e238]]`+0x268 bit 2 is clear
  (0x83b08cf0..0x83b08d0c). `model_unit_init` calls the model's vfunc +0x20 with that block only when it is
  non-null (0x8051cd44), and the build then reads `[model+0x48]` (0x83b08f30). (I: vfunc +0x20 is what creates
  the instance set. The writer of that global byte's bit 2 is not traced; with it set, every type is instanced.)
  A model without an instance set carries its placement in its matrix buffer and is culled by its own sphere
  and its shapes' records, as any non-instanced model (`shadows.md`, "Recipe: the per-view instance cull", last
  paragraph, and "Recipe: the per-cascade CPU cull").

## Recipe: precomputed culling (C unless marked)

Each scene ships a precomputed visibility set. `actor_display_judge` 0x8036e9d8..0x8036eab8 (and 0x8036fcec..) hides a
placement when its Hash is in the culled list of every active box.

**The files** (both zstd-compressed in romfs, little-endian).

`PreComputedCulling/<scene>/Boxes.bbox`, read by `pcc_bbox_parse` 0x80bfedf0:

| Offset | Type | Meaning |
|---|---|---|
| 0 | u32 | Version. The parser rejects anything but 2 (0x80bfee4c). |
| 4 | u32 | Box count. It only sizes the pool (40 bytes a box); the parser rejects 0. |
| 8 | 44 bytes × n | Records, read until the end of the file. |

| Record offset | Type | Meaning |
|---|---|---|
| 0 | u64 | The box id. |
| 8 | 3 floats | Centre c. |
| 0x14 | 3 floats | Read and dropped (0x80bfefd8..0x80bff000). |
| 0x20 | 3 floats | Half-extents h. |

The box in memory is id, min = c − h, max = c + h (0x80bff0a0..0x80bff0c0). One box is patched in code: id
`0x939c55348b5b2455` (Water Temple, centre (34.5, 108, −9.5)) gets h.x + 12 (0x80bff098). In Hyrule Field the boxes
are 8 units apart with half-extents of 11 in x and z, so a point is in up to four boxes per layer.

`PreComputedCulling/RuntimeId/<id as 16 lowercase hex digits>.bcul`, read by `pcc_bcul_parse` 0x82be0e10:

| Offset | Type | Meaning |
|---|---|---|
| 0 | u32 | Version. The parser rejects anything but 2 (0x82be0ea8). |
| 4 | u64 | The box id (stored, not checked). |
| 0xc | u32 | Stored, not used (0 in the files). |
| 0x10 | u32 | Count. It only sizes the set: 2 × max(count, 1) slots. |
| 0x14 | u64 × n | Placement Hashes hidden from that box, read until the end of the file. |

**The manager** M = `[g_84ca0980]`; `cull_precomputed` 0x82bde830 is its per-frame update. The box file loads once
per scene (M+0x50 goes 0, 2, 5; the update does nothing else until it is 5). The lists are streamed by box.
1. **Base positions** (at most 10, 0x82bded84..0x82bdf4bc), in this order:
   - the camera's eye e, taken from the view matrix of `[[g_84c9e888]+0x268]` (stored at M+0xa0..+0xa8);
   - (e.x, p.y, e.z), where p is the player position that `f_832c4c40` stores at M+0xac every frame
     (0x832c62bc). It is added at 0x82bdf3d0..0x82bdf434 only when no event is running
     (`[[g_84c9e090]+0x68]` is null), the scene name does not start with "CrumblingGanonCastle", neither e.x nor p.x
     is the NaN marker 0x7fc00000, and the two tests before it pass (a game flag with name hash 0xdca9ed78 and two
     bytes at +0x9bc / +0x9bd of a player component: I, not traced further);
   - the positions registered since the last update (M+0xf8, count M+0x108). `pcc_base_pos_add` 0x82be02d0
     registers the judge's reference points 2..6 when they have a value (`f_8036c3f0`), and scripted positions use
     the same list ("OneShotAddPreComputedCullingBasePos"). In the Hyrule Field runs those points are empty.
2. **Active boxes** (M+0x1c0, count M+0x1d0): every box that contains a base position p, with all six compares
   inclusive: min.x ≤ p.x ≤ max.x, min.y ≤ p.y ≤ max.y and min.z ≤ p.z ≤ max.z (0x82bdf54c..0x82bdf5a4).
3. **Streaming.** A box becomes a load candidate when its bounds, grown by a margin m in x and z and by 10 in y,
   contain a base position; m is 10, or 22 while an event runs (0x82bdf4f4..0x82bdf5fc). The candidates are
   ordered by a priority of 200000 (the box contains the position) or 100000, minus 10 × the distance from the
   position to the box centre (0x82bdf610..0x82bdf660). Each candidate without an entry gets one from the pool
   (M+0x198, count M+0x190) and its file is queued for a worker thread (0x82bdf874..0x82bdfadc). Outside events,
   an entry is released when its box, grown by 20 in x and z and 25 in y, contains no base position
   (0x82bdf6fc..0x82bdf790, 0x82bdfb10..0x82bdfc90).
4. **Activation** (0x82bdfcd0..0x82bdff2c). When the active set differs from the previous update's set, the
   update clears byte +0xc of every entry and sets M+0x4c bit 7. From then on, every update tries to finish: when
   every active box has a loaded entry it sets byte +0xc = 1 on those entries, sets bit 11 of the placement grid's
   word G+0xfc (which re-runs the display update) and clears bit 7. When an active box's list is not loaded yet,
   bit 7 stays set and the next update tries again.

**While a list is still loading, nothing is hidden.** The gate below requires bit 7 clear, so between a change of
the active set and the arrival of the last list, the gate lets every placement through to the radius test. The
re-run of the display update is requested only when the lists are complete, so a placement's state changes then
at the latest. At a settled frame every active list is loaded.

**The set.** `pcc_bcul_parse` puts a file's Hashes into an open-addressing set (index = Hash mod size, linear
probing, 0x82be15d0..0x82be162c). A Hash below 0x40 sets a bit in a 64-bit mask instead (0x82be1594). A
duplicate Hash makes the parse fail.

**The hard-coded exceptions.** The parser drops these 35 Hashes from every list (the compare tree at
0x82be1230..0x82be1588), so these placements are never hidden. The code holds only the constants; the placements
are large or far-visible scenery, so the list reads as a hand-made correction of the precomputed data (I).

| Hash | Placement file | Gyaml |
|---|---|---|
| `0x0b540899e75c7f50` | Graveyard_Adult_Dynamic | Land_RoyalFamilyTomb_Wall_B_03 |
| `0x26bde1f70b1507c7` | HyruleField_Child_Static | Land_HrlField_DekuTreeFar_A_01 |
| `0x38d7859c8cdfd532` | HyruleField_Adult_Static | Land_HrlField_MiddleMountain_A_01_UnBake |
| `0x3eaa6e92d881146c` | SacredForestMeadow_Child_Dynamic | Land_SacredForest_Prop_A_06 |
| `0x4259f12ec4080833` | HyruleField_Child_Static | Land_HrlField_Middle_Cliff_A_03 |
| `0x42a98fa446a0626e` | GerudoValley_Adult_Dynamic | Land_GerudoValley_Cliff_M_01 |
| `0x44fcb5f58bfc8cdd` | DodongoCavern_Dynamic | Land_DodongoCave_FieldProp_A_11 |
| `0x451eb0c209f8416b` | ForestTemple_Dynamic | Land_ForestTemple_DoorFrame_A_05 |
| `0x4540f9e12e2525b0` | CrumblingGanonCastle_Static | Land_CrumblingGanonCastle_CollapseTower_B_24 |
| `0x57d63c31a8017fb8` | Graveyard_Adult_Dynamic | Land_RoyalFamilyTomb_Wall_B_01 |
| `0x5b8ff90e8ea9ce19` | HyruleField_Adult_Static | Land_HrlField_DekuTreeFar_A_01 |
| `0x60dbd4c3c9daf7a0` | CrumblingGanonCastle_Static | Land_CrumblingGanonCastle_CollapseTower_B_23 |
| `0x7555bb5cd3bb3032` | HyruleField_Adult_Dynamic | Land_LakeHrl_LakeBottomRock_A_03 |
| `0x789ec948c8db9520` | GerudoTrainingGround_Dynamic | Land_GerudoTraining_Carpet_A_01 |
| `0x7e33df1d6ee28f26` | DodongoCavern_Dynamic | Land_DodongoCave_Prop_A_14 |
| `0x7fdccb196f146e8a` | HyruleField_Adult_Dynamic | Land_HrlField_Middle_Cliff_A_04 |
| `0x86308fd0347ff324` | WaterTemple_Dynamic | Land_WaterTemple_DecoPillar_A_01 |
| `0x8afbb202ca27d066` | HyruleField_Adult_Dynamic | Land_HrlField_ZoraWaterfall_A_01 |
| `0x8b2b77dcfebebe13` | GerudoValley_Adult_Static | Land_GerudoValley_Cliff_L_01 |
| `0x8e7a7af8220dc5f5` | WaterTemple_Dynamic | Land_WaterTemple_DecoBrickWall_A_02 |
| `0x95d1a47768d727fb` | HyruleField_Child_Dynamic | Land_HrlField_Middle_Cliff_A_04 |
| `0x9872dd60f74177cf` | ForestTemple_Static | Obj_WaterPlane_A_01 |
| `0xb291fca5625d69fe` | GerudoValley_Adult_Dynamic | Land_GerudoValley_Landscape_Cliff_I_01 |
| `0xbff5762958c84414` | WaterTemple_Dynamic | Land_WaterTemple_DecoBrickWall_A_03 |
| `0xcfab7bc90d9c8249` | GerudoTrainingGround_Dynamic | Land_GerudoTraining_DoorFrame_B_09 |
| `0xd68d4d262340bf4e` | WaterTemple_Dynamic | Land_WaterTemple_DecoPillar_A_01 |
| `0xdbdb7123ffc211f9` | WaterTemple_Dynamic | Land_WaterTemple_DecoPillar_A_01 |
| `0xdfcf512b2caf19a6` | DodongoCavern_Dynamic | Land_Goron_Prop_A_44 |
| `0xdff5b808cda490a0` | HyruleField_Child_Dynamic | Land_HrlField_ZoraWaterfall_A_01 |
| `0xe7782f5fa5620bee` | DodongoCavern_Dynamic | Land_DodongoCave_02_Step_A_01 |
| `0xe8a6e818c97bf852` | HyruleField_Adult_Static | Land_HrlField_Middle_Cliff_A_03 |
| `0xe99e0ba2dc694700` | SacredForestMeadow_Adult_Dynamic | Land_SacredForest_Prop_A_06 |
| `0xe9fddee5b982baea` | ForestTemple_Static | Obj_WaterPlane_A_01 |
| `0xfc0faaf5ea14682f` | HyruleField_Adult_Static | Land_HrlField_MiddleMountain_A_01_UnBake |
| `0xfe04dc2b58c53b37` | DodongoCavern_Dynamic | Land_DodongoCave_02_Step_A_01 |

The whole feature is also off during two events: while an event runs (`[[g_84c9e090]+0x68]` is not null) and its
name is "Dm_Kokiri_0030" or "Dm_Title_0000", the update sets M+0x4c bit 8 and returns (0x82bde9b8..0x82bdf1a8).
It clears the bit when no event runs (0x82bde8fc).

**The gate.** It applies when (M+0x48 & 0x1003) == 0x1003, M+0x4c has bit 6 and not bits 7 or 8, M+0x50 == 5 and
M+0x1d0 != 0. Then the slot is not displayed when its Hash (slot+0x88) is found in the set of every entry of
M+0x198 whose byte +0xc is 1. One active entry without the Hash, or one whose set is not loaded, lets the slot
through to the radius test.

**Checked against Hyrule Field** (`verify_hf_batch15`, camera eye (−0.045, 152.0, 28.33), six active boxes; the
second base position adds no box there for any p.y from 142 up). Of the
1469 placements that the eligibility, gather and DisplayRadius rules keep, the gate hides 392. The game's instance
walk holds 949 instances and every one of them is kept by the gate. The other 128 kept placements are all the only
displayed placement of their type: such a type's model has no instance list in the walk, so their absence there is
walk coverage, not absence from the game.

**Real actors are not gated by their own Hash (C).** The gate above is the pre-actor display test only. A
placement whose real actor exists is drawn by that actor, whatever the lists say about its Hash. The actor code
reads the manager in a different way (`f_800c34e0`, and the same code in `f_800cdbe0` and `f_82c42960`):

- Every tenth frame per actor (frame counter mod 10 == actor+0x18 mod 10, 0x800c40d4..0x800c40f8) the actor
  looks its position up in a table of oriented boxes (0x70-byte records at +0x4e0 of a scene object, index list
  +0x500 / +0x4f8): within the record's radius (+0x60, squared) and within ±0.5 on each local axis
  (0x800c4304..0x800c4898). actor+0x6c0 becomes the u64 at +0x50 of the first box that holds it, else 0
  (0x800c4380). (I: the boxes are area placements such as IndoorAreaBox and the u64 is the box's Hash; the table's
  builder is not traced.)
- When actor+0x6c0 is not 0, `pcc_hash_hidden` 0x800db740(M, actor+0x6c0) runs the same test as the gate (the same
  conditions on M, found in every active list). A true result sets bit 11 of the word at +0x6c of the actor's
  draw component (`[actor+0x270]`), and a false one clears bits 9 and 11 (0x800c43c0..0x800c49c4). The reader
  of bit 11 is `actor_draw_cull_flag_apply` 0x82f82e20 (also inlined in `model_prev_transform_write` at
  0x800227c8, 0x80024280): with bit 11 set it sets bit 12 of the same word, unless bits 8 and 9 are clear and the
  component's byte +0xbc bit 5 is set; otherwise it clears bit 12. Its return value does not depend on either bit
  (it is true when bit 3 is set or the actor's state `[[comp+0x10]+0x2c]` is 4). So bit 12 carries the result.
  (I: bit 12 hides the actor's models. Its reader is not found: no code tests bit 12 of a word at +0x6c with a
  single-bit branch, so it is read through a mask or a copy.)
- An actor with a culling index below 200 at actor+0x6e4 (copied from +0x1178 of its area object) is tested
  against the 64-bit mask M+0x58 instead, which the lists' Hashes below 0x40 fill (0x800c43b4..0x800c4980).

So a real actor is hidden only through the area that contains it. In Hyrule Field (Child) the six active lists at
the batch-15 camera hold 2587 common Hashes: 2582 are pre-actor placements and none is an IndoorAreaBox. No real
actor is hidden there.

The ActorInfo field UsePreComputedCullingOnActorOnly has no reader: its name string has no code reference and
no row sets it.

**The two batch-15 cases.**
- `Land_HrlField_Torch_A_01`, Hash `0xd5dabcfbe6d9f638`: CalcRadius 600 with CalcRadiusDistanceType EuclideanXYZ,
  and the player is 273 away, so the presence judge creates its real actor (R = CalcRadius + CreateRadiusOffset =
  605). The actor draws it. What sets this row apart is the large CalcRadius: most Land types have 20.
- `Land_LakeHrl_HouseOutside_A_01`, Hash `0x719631a8f17955f3`: CalcRadius 20 and the player is 425 away, so no
  rule read so far creates its actor, and the gate hides its pre-actor entry like the 30 other
  IsSinglePreActorRender placements that the gate hides in that frame. Four placements share its exact position
  and ModelProjectName (`Land_LakeHrl_HouseOutside_A`): _A_01, _A_02, _A_04 and _A_05. _A_04 (DisplayRadius 700) is
  in only some of the six lists, so the game displays it. (I: the draw seen in the game is _A_04's. Check the
  FmdbName of the game's draw before treating this as a rule gap.) The placement is in no SimultaneousGroups or
  FarDeleteGroups entry and no AiGroups reference.

Open: the capacities of the entry pool (M+0x194) and of the active list (M+0x1c8), which bound how many boxes
can be active (six fit in Hyrule Field); the two tests before the second base position; the conditions that set
M+0x48 and the other bits of M+0x4c (for example "OneShotPreComputedCullingDisableUntilEventEnd"); the builder of
the actor-side box table.

## Recipe: the actor presence judge (real actors)

This decides when a placement's real actor is created. It shares the slots, the judge J and the points with the
pre-actor recipe above.

### The ActorInfo row fields (C, the parser `f_805cb760`)

| Row offset | Field | Stored at |
|---|---|---|
| +0x80 | ApplyScaleType | |
| +0x88, +0x8c | CalcRadius, CalcRadiusDistanceType | 0x805cbc0c |
| +0x94 | CreateRadiusOffset | 0x805cbc98 |
| +0xa4 | DeleteRadiusOffset | 0x805cbd20 |
| +0xa8, +0xac | DisplayRadius, DisplayRadiusDistanceType | 0x805cbd40 |
| +0xb4, +0xb8 | LoadRadius, LoadRadiusDistanceType | 0x805cbdbc |
| +0xdc | UnloadRadiusOffset | 0x805cbf24 |

### The deletion rule (`actor_calc_one` 0x800b3ce0, 0x800b46f8..0x800b47f4; C unless marked)

An existing actor asks for its own deletion in its calc, with the same radius that created it. There is no
hysteresis from DeleteRadiusOffset: every call of `actor_presence_distance` passes 0 as its float argument (the
term a0 of D = max(0, R' + E + slot+0x10 + a0)), and no reader of row+0xa4 was found (I: a scan for a float load at
+0xa4 from a row pointer; the parser `f_805cb760` is its only user).

With slot = `[actor+0x3d8]`, the actor requests deletion (0x800b4c44: the request code goes into actor+0x4b0, and
into +0x28 of the group `[slot+0xe8]` when the slot has one) when all of these hold:

1. J = `[[g_84c9f3e0]]` exists and J+0xe8 bit 0 is clear.
2. The slot has no simultaneous group (`[slot+0xe0]` == 0). With a group, the test goes on only when actor+0x6a4
   bit 24 is set and the group's byte +0x2c bit 1 is clear.
3. info+0xbc bit 15 is set (UsePreActorRenderer). **Only pre-actor types are deleted by distance here**: the
   actor goes back to its pre-actor entry. Other types stay until something else removes them.
4. slot+0x9c bit 6 is clear, slot+0x98 bit 6 is set and bit 22 is clear.
5. The actor is where it was placed: |actor+0x31c − actor+0x2ec|² ≤ 0.01, and the dot product of (actor+0x328,
   +0x334, +0x340) with (actor+0x2f8, +0x304, +0x310) is ≥ 0.9848 (cos 10°). With actor+0x519 bit 1 the reference
   comes from `[[[[actor+0x270]+0x50]+0x20]+0x180]`+0x10 instead of actor+0x2ec (0x800b4adc). An actor that has
   moved or turned is kept.
6. Byte +0x6e bit 0 of `[[actor+0x270]+0xb0]` is clear.
7. `actor_presence_distance`(0, J, slot, slot+0x18, 1) is false. The last argument 1 adds one test in front
   (0x800bcdb4..0x800bcde8): when slot+0x98 bit 22 and info+0xbc bit 3 are clear and `g_84e8c938` exists,
   `f_8036dc10`(`g_84e8c938`, position, Hash) true makes the result false. That function matches hard-coded Hashes
   under state bits of its object (+0x50 bits 21, 22 and others): game-logic state.

The same block is in the other calc variants (`f_800b9420`, `f_800c0920`, `f_800b7d80`, `f_800bdb20`,
`f_800bf5f0`, `f_800c34e0`, `f_800cdbe0`). Also before it: actor+0x4a8 bit 26 with none of bits 6..9 of the word
tested at 0x800b46f0 requests deletion at once (its writer is U).

So for a pre-actor type at rest, presence is a pure function of the current reference points: the actor exists
iff the presence judge passes now. History matters only for actors that have moved or turned, for grouped
placements and for non-pre-actor types.

**The groups** (the banc Static file's tables; each entry is a list of placement Hashes).
- `SimultaneousGroups`: `banc_simultaneous_groups_parse` 0x80688120 makes a 0x30-byte group per entry and stores it
  at slot+0xe0 of every member (`f_83b15820`). The group's byte +0x2c gets bit 1 when a member's slot+0x98 bit 13
  is clear (a member that is not a pre-actor entry, 0x80688364..0x8068836c). The create pass handles all members
  together (see "The create pass", step 4).
- `FarDeleteGroups`: `banc_far_delete_groups_parse` 0x806876c0 makes a 0x38-byte group per entry and stores it at
  slot+0xe8 (`f_83b15830`). A member's deletion request is copied into the group's +0x28. (I: the group is then
  deleted as a whole; its reader is not traced.)

In Hyrule Field (Child) both tables hold the same 149 groups of 2 to 18 placements.

**slot+0x9c bit 6** is live state: `f_800e1d20` sets it while byte +0x3ce8 of an actor's component is non-zero and
clears it otherwise (0x800e1dbc..0x800e1fac). While set, the presence radius is DisplayRadius, the display judge
returns false and the deletion test above is skipped.

Open: the reader of the group's +0x28, the writers of actor+0x6a4 bit 24, actor+0x4a8 bit 26 and actor+0x519
bit 1, and what the request code at actor+0x4b0 does next.

### What exists in Hyrule Field at a settled frame

- **Pre-actor placements:** computable from files and the camera and player positions: eligibility, the gather
  (LoadRadius + UnloadRadiusOffset), the precomputed culling gate and DisplayRadius. This matches the game's
  instance walk exactly (see "Recipe: precomputed culling").
- **Real actors of pre-actor types:** the presence judge passes only within CalcRadius + CreateRadiusOffset of
  the player (25 for the RockGround types; the nearest RockGround_B_01 is 36 away in the HF runs). A created
  placement leaves the pre-actor set through its slot bits (I: the collect mask 0x803681). Whether any pre-actor
  placement is that near in a given capture is a per-type check against the files.
- **Real actors of other types** (terrain pieces, animals, enemies, non-pre-actor Land types): the distance rule
  below, behind three gates that are game-logic state and must come from the live game: the mode word
  (`[info+0]`+0x58 against the world manager's mode), the time-of-day condition (slot+0x14 bits 0..2) and the save
  flag table (slot+0x14 bit 3). Spawners, AI groups and scripted creation are not placements and are not covered
  by this judge at all. Deletion by distance applies only to pre-actor types at rest ("The deletion rule" above),
  so a real actor of another type, once created, stays until game logic removes it: its presence depends on
  where the player has been.
- **The game walk says nothing about real actors.** `modelwalk` walks one cull list, the one that holds the
  pre-actor type models (234 models, one per type name, in `verify_hf_batch15`). Real actors' models register with
  their own component's cull group (`model_component_models_build`), which that walk does not visit. So "no
  instance in the walk" for terrain, animals, enemies and non-instanced Land types is walk coverage, not absence.
  The same holds for a pre-actor type with a single displayed placement: its model is in the walk without
  instance lines.

Run request for the real-actor set: at the dump present, enumerate the placement slots and log, per slot, the Hash
(slot+0x88), slot+0x98, slot+0x9c, slot+0x14 and slot+0x60 (the actor, non-null when it exists). The gathered list
`[G+0x30 + 0x20·(G+0xb0 & 1)]` (count +0, array +8; G = `[0x84eb1930]`) is the slot set the create pass walks.

### Which slots are judged

At banc load, `f_806524e0` sets slot+0x98 bit 6 (0x40) unless info+0xbc bit 21 (NoUseIActorPresenceJudgeIfBanc) is
set (0x80652704..0x8065271c). A slot without bit 6 skips the judge below.

### The create pass (`actor_slot_create_update` 0x800b6c20)

`actor_preactor_job`, on 'trav', calls it for each slot of the list at G+0x30 + 0x20·(G+0xb0 bit 0) (count +0, array
+8; 0x80b1af2c..0x80b1af98) with a3 = G+0xb4 | 1 << 32 and a4 = G+0xfc bit 18. (I: that list is the gathered slots.)
It also has other callers (`f_800b5400`, `f_82c38140` and others), which are U.

1. Slot+0x98 bit 17 is set for the duration. A slot with bit 21 returns 4.
2. When bit 6 is set, J's vfunc +0x68 runs (`actor_presence_judge` 0x800bca80, inlined when it is the default). A
   false result returns 0xc (not created).
3. `actor_slot_state` 0x800b72a0 gives the slot's state from +0x98 and +0x60 (the actor, I):

   | Condition, in order | State |
   |---|---|
   | none of 0xa48681 | 1 when +0x60 != 0, else 0 |
   | bit 21 | 4 |
   | bit 7 | 5 |
   | bit 23 | 7 |
   | none of 0x601, bit 20 | 9 |
   | none of 0x601, any of 0x48000 | 1 when +0x60 != 0, else 10 |
   | otherwise | 3 |

4. State 0 (or 10 or 1 when a4 bit 0 is set) creates the actor:
   - with slot+0xe0 == 0, `f_800b7330`(slot, a2), after G+0x1b0's vfunc 0 has adjusted a copy of a2 when its vfunc
     +8 says so;
   - otherwise every slot of the group at slot+0xe0 is handled in turn.

### `actor_presence_judge` 0x800bca80 (J vfunc +0x68)

Returns true when the actor should exist:
1. **Gates.** It first consults the slot's own conditions; each failure returns false:
   - the word `[info+0]`+0x58: bit m set returns false, where m is the mode from `[[g_84c9e898]+0x578]` vfunc +0x38
     (0 or 1; 2 counts as 0; other modes skip this test);
   - slot+0x14 bit 2: a time-of-day test (`g_84c9e860`, or `g_84c9f680` when +0x14 bit 0 is set) whose result is
     compared with +0x14 bit 1;
   - slot+0x14 bit 3: the Hash slot+0x88 found with flag byte 1 in the save table `[[g_84c9e180]+0xc60]` (a binary
     search over 16-byte entries) sets slot+0x98 bit 0 and returns false.

   These tests also set or clear slot+0x98 bits 0 and 1, calling `f_80713fd0` (I: remove) or `slot_presence_notify` (I: restore).
2. **J+0xe8 == 1.** It returns false when info+0xbc bit 17 is set or (info+0xbc & 0x108000) == 0x100000, and true
   otherwise.
3. Otherwise, when slot+0x98 bits 23 and 2 are clear, the result is `actor_presence_distance` 0x800bcd80(0, J, slot,
   slot+0x18, 0). Otherwise it is true.

### `actor_presence_distance` 0x800bcd80

With row = info+0xc8, and with no row giving R = −1:

1. **The radius.**
   - When slot+0x9c bit 6 is set: R = row+0xa8 (DisplayRadius), with type row+0xac.
   - Otherwise, with L = CalcRadius (row+0x88), O = CreateRadiusOffset (row+0x94) and C = O + L when O ≥ 0 and
     L ≥ 0, else −1 (0x800bce0c..0x800bce64):
     - info+0xbc bit 15 set (pre-actor types): R = CalcRadius + CreateRadiusOffset, with CalcRadiusDistanceType
       (row+0x8c);
     - otherwise: R = DisplayRadius + max(C − L, 0), that is DisplayRadius + CreateRadiusOffset, with
       DisplayRadiusDistanceType (row+0xac).

   When R < 0, the result is true.
2. **Scale.** R' and the type come from `actor_display_radius_scale`(R, slot) (see Step 2).
3. **Per-placement offsets.** E is added to R':
   - When slot+0x9c bit 4 and J+0xe9 bit 0 are both set: E = −250.
   - Otherwise, by the Hash slot+0x88 (0x800bcf00..0x800bd0d4):

     | Hash | E |
     |---|---|
     | 91d23958400ff1b9, b3b35910830a7a39 | −2000 |
     | 084605cd93612695, 39d722343a4a5761 | 220 |
     | 3d26c2653580ccd7 | 100 |
     | bdc498f0b697e4fd, d96d392bfe06391f, e13465e8025641b1, eed3f3ccb08202ab, 297d1f5578fa3632, 38948616355060a4, 6df24fd8024a31a9, 6e921180739f3878 | 120 |
     | any other | 50 when slot+0x9c bit 12 is set (70 for 37ecab662853c6c8), else 0 |

   Then D = max(0, R' + E + slot+0x10 (0 when NaN)).
4. **The vertical band.** H is the float at `[info+0]`+0x64 (when `[info+0]` exists). The band is
   up = H and down = H. When info+0xbc bit 7 is set, up = 2H/3 and down = 4H/3; when bit 8 is set, up = 4H/3 and
   down = 2H/3. A bound of 0 or less is not tested.
5. **The points.** Point 0 with D, then points 2, 3, 4, 5 and 6 with D + 40. Point 1 is not tested. For each point
   with a value:
   - `actor_point_distance_test`(radius, P, slot+0x18, type) must pass;
   - when tested, P.y ≤ slot.y + up and P.y ≥ slot.y − down.

   The result is true at the first point that passes, and false otherwise.
