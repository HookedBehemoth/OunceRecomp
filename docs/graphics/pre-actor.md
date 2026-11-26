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
    - build its model (`f_83b08350` → `f_83b08450`, a 0x308-byte model from `f_809dcd00`).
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
  `f_80711ce0`(slot) runs when the old (+0x98 & 0x800783) was 0x80.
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

   Then these run:
   - `model_world_matrix_set_full`(record, X+0x40) when X exists;
   - `f_83b0d8c0`;
   - `f_83b0ea10` (the bake words).
5. **Register.** The model is registered with `cull_group_node_add` at 0x83b0c138.

The first loop of the same function (0x83b0aac4..0x83b0acc0) is separate. It ranks the PreActorRenderInfo loads by J's
vfunc +0x38 / +0x40 distance, for the slots with bit 13 set.

### Open

- Who writes points 1..6, and the other paths of `f_832c4c40` that write point 0. They stayed NaN in the HF runs.
- The writers of G+0xc8 (the move threshold), G+0xcc (its distance type) and G+0xd4 (the timer period).
- The names of the ActorInfo fields at row+0xb4, +0xb8 and +0xdc (the gather radius and its distance type).
- `f_80711ce0`, which the near test calls.
- What IsSinglePreActorRender (info+0xbc bit 16) changes on this path. The data match is: instanced iff
  UsePreActorRenderer is set and IsSinglePreActorRender is clear (U in the code).
