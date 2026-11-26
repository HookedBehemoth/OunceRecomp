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
  - R0 = row+0xb4 + row+0xdc when row+0xdc ≥ 0 and row+0xb4 ≥ 0, else −1;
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
   mapped through the table 0x83f10410 = {0, 1, 2, 3}; values above 2 become 0. With d = P_k − the slot position
   (slot+0x18 / +0x1c / +0x20):
   - type 1: d.x² + d.z² ≤ R²;
   - any other type: d.x² + d.y² + d.z² ≤ R².

   The code also has Manhattan and Chebyshev forms (cases 10, 11, 0x14 and 0x15), which this table cannot select.
   Points 0..5 use this test inline. Point 6 goes through `actor_point_distance_test` 0x8036d850(R, P, Q, type), which
   is the same test as a function: it maps the type through the same table and returns d ≤ R (squared forms against
   R²).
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
2. **Sort and group.** The list is heap-sorted by actor type, `[slot+0x58]`+0x10, then by slot address. It is cut into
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
that path. Of the Hyrule Field placements that the game displays but does not draw, 283 have their centre inside
the frustum, and only 9 instances in the run lack the draw bit (C, the instance walk of `verify_hf_seed`). So the
occluder test is what removes them (I; the run request in `work/handover/re-deep.md` confirms it per instance).

The first loop of the same function (0x83b0aac4..0x83b0acc0) is separate. It ranks the PreActorRenderInfo loads by J's
vfunc +0x38 / +0x40 distance, for the slots with bit 13 set.

### Open

- Who writes points 1..6, and the other paths of `f_832c4c40` that write point 0. They stayed NaN in the HF runs.
- The writers of G+0xc8 (the move threshold) and G+0xcc (its distance type). G = `[0x84eb1930]`. G+0xd4 (the timer
  period) is written by `f_83301e50`, a vfunc (pointer at 0x84bdb770) that stores the float at `[[x0+0x20]` & ~3]`. Its
  class is U (I: a script action).
- The names of the ActorInfo fields at row+0xb4, +0xb8 and +0xdc (the gather radius and its distance type).
- `slot_presence_notify` 0x80711ce0, which the near test calls, does the following (C as read; what the listeners
  do is U). It runs when slot+0x60 is 0 or tagged (bit 0), or none of (slot+0x98 & 0x848681) is set:
  - for each listener in `[g_84ea7ff0]+0xc0`, it marks the Hash slot+0x88 in the listener's sorted list
    (`f_80714120`(…, Hash, 1)) and calls `f_8024f7c0` when the listener's id equals slot+0xa8;
  - when (slot+0x98 & 0x800783) == 0 and bit 31 is clear, `f_80542ac0`(`g_84eaedb0`, &Hash, 1) sets the presence
    byte of every group that lists that Hash;
  - it then calls vfunc +0x38(1) of slot+0x80 when that is set.

  `f_80713fd0` is called where the opposite transition happens (I: the same notification with 0).
- The presence judge's callers other than `actor_preactor_job`, the list it walks, what `f_800b7330` does, and
  `[info+0]` (whose +0x64 is H).
- What IsSinglePreActorRender (info+0xbc bit 16) changes on this path. The data match is: instanced iff
  UsePreActorRenderer is set and IsSinglePreActorRender is clear (U in the code).

## Recipe: the actor presence judge (real actors)

This decides when a placement's real actor is created. It shares the slots, the judge J and the points with the
pre-actor recipe above.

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
   - Otherwise, with L = row+0x88, O = row+0x94 and C = O + L when O ≥ 0 and L ≥ 0, else −1
     (0x800bce0c..0x800bce64):
     - info+0xbc bit 15 set (pre-actor types): R = C, with type row+0x8c;
     - otherwise: R = row+0xa8 + max(C − L, 0), with type row+0xac.

   (I: L is the create radius and O its offset; the parser's names are U.) When R < 0, the result is true.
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
