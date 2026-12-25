# Pre-actor placements

Some actors are drawn before they exist. Until such an actor is created, its placement slot is drawn by the pre-actor
renderer, with one instanced model per actor type. In the Hyrule Field runs, this path drew ShadowBoard and the castle
gate, and most of the `cull_group_node_add` calls on PlacementMgr came through it.

In libs (`libs/include/game`, `libs/src/game`):

- `game_ActorJudge.h`: `BindPreActor` (`actor_slot_preactor_bind`, Step 1), `ActorJudge::JudgeDisplay`
  (`actor_display_judge`, Step 2), `JudgePresence` / `JudgePresenceDistance` (`actor_presence_judge`,
  `actor_presence_distance`), `JudgeLoad`, the reference points `ActorJudgePoints`.
- `game_PreActorRenderer.h`: `PreActorRenderer` (`actor_preactor_render_update`, Step 3): collect, sort and group the
  slots, the instance records and their draw bit.
- `game_PrecomputedCulling.h`: `PrecomputedCulling` (`cull_precomputed`, `pcc_hash_hidden`, the two file parsers).

This page keeps what is not in libs (the gather, the near test, when the display set updates, the create pass and the
deletion rule) and the facts the code does not show.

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
  | +0xe1 | IsFarActor | 17 |
  | +0xe2 | IsNotCreatePreActor | 19 |
  | +0xe3 | IsNotTurnToActor | 20 |
  | +0xe5 | NoUseIActorPresenceJudgeIfBanc | 21 |
  | +0xe0 | IsCalcNodePushBack | 22 |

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

### Step 1: eligibility, slot+0x98 bit 13

`game::BindPreActor` (`actor_slot_preactor_bind` 0x83b044d0). Bit 13 needs UsePreActorRenderer and either info+0xbc bit
18 or a loaded PreActorRenderInfo.

### Step 2: the display test, slot+0x98 bit 12

The display set is not updated every frame. It is updated when a reference point moves (see "When the display set
updates" below).
- **Gather.** `actor_grid_slots_gather` 0x8036cb20 gathers the slots from the placement grid cells listed at
  update+0xa8. The judge J = `[[0x84eb1888]]` is passed in. For a slot whose info+0xbc bit 15 is set, the gather first
  tests point 0 only (0x8036d354..0x8036d438):
  - R0 = LoadRadius (row+0xb4) + UnloadRadiusOffset (row+0xdc) when both are ≥ 0, else −1;
  - R = `actor_display_radius_scale`(R0, slot) (the scale rule, libs `ScaleActorRadius`), plus slot+0x10 when it is not NaN;
  - `actor_point_distance_test`(R, P₀, slot+0x18, row+0xb8) must pass, or the slot is not gathered.
- **The near test.** For each gathered slot, J's vfunc +0x90, `actor_display_judge_any` 0x82c4ee80, runs first
  (0x83b037d8). It returns false when J+0xe8 bit 0 is set or R0 = row+0xa8 < 0. Otherwise it tests the points in order
  0..6 with the scaled radius and returns true on the first pass. When it returns true, slot+0x98 bit 7 is cleared, and
  `slot_presence_notify`(slot) runs when the old (+0x98 & 0x800783) was 0x80.
- **Test.** For each slot with bit 13 set, bit 12 (0x1000) = J's vfunc +0x48 applied to the slot (0x83b03908..0x83b0394c):
  `actor_display_judge` 0x8036e940, libs `game::ActorJudge::JudgeDisplay`. The vfunc is called on the slot's
  "Reference"-linked parent instead when that parent exists and either g_84eb1940+0x268 bit 0 is set or info+0xbc bit 23
  is set. (I: J's vtable is 0x84b46a68, the only vtable whose +0x30 slot holds the default that
  `actor_grid_slots_gather` compares against.)

The test's early outs, the scale rule (`actor_display_radius_scale`, libs `ScaleActorRadius`) and the distance types
(`actor_point_distance_test` 0x8036d850, libs `TestActorPointDistance`) are in libs. Point 1 is never tested.

### The reference points

Seven points, two copies each (libs `game::ActorJudgePoints`: `actor_judge_point_set` 0x83218680 writes the copy readers
do not use and flips the bit; `actor_judge_point_get` 0x8036c550). They live in P = J+8 (vtable 0x84bb9818; J's vfunc
+0x98, `f_8036bfd0`, returns J+8).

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

### Step 3: collection, groups and instance records

`game::PreActorRenderer` (`actor_preactor_render_update` 0x83b0a9e0, called by `actor_preactor_job` at +0x530 and
+0x6d8). It collects the slots with (slot+0x98 & 0x803681) == 0x3000, groups them by type and fills one instance record
per slot. A record's draw bit (+0x86 bit 0) is set iff (slot+0x98 & 0x800f83) == 0x800; in the HF run
`verify_hf_seed`, 9 of 1897 instances had it clear. A record without it is not culled per view and not drawn.

The displayed records are then culled per view like any instanced model: near, the 4 side planes and the occluder
(`shadows.md`, "Recipe: the per-view instance cull"). There is no far test and no other per-instance distance test on
that path. Which placements reach this point is decided by the display test above, including its precomputed
culling gate (next recipe): that gate, not the occluder, removes most placements that a radius-only rule keeps.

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

## Recipe: precomputed culling

Each scene ships a precomputed visibility set: `PreComputedCulling/<scene>/Boxes.bbox` and one
`PreComputedCulling/RuntimeId/<box id>.bcul` per box. `actor_display_judge` 0x8036e9d8..0x8036eab8 hides a placement
when its Hash is in the culled list of every active box. All of it is libs `game::PrecomputedCulling`: the file
formats, the base positions, the streaming of the lists by box, the gate and its event exceptions. What the code does
not show:

- **The hard-coded exceptions.** The box file parser patches one box (id `0x939c55348b5b2455`, Water Temple: h.x + 12),
  and `pcc_bcul_parse` drops 35 Hashes from every list, so those placements are never hidden. They are large or
  far-visible scenery (Hyrule Field cliffs and mountains, Water Temple pillars, Dodongo's Cavern props): I, a hand-made
  correction of the precomputed data.
- **While a list is still loading, nothing is hidden.** The gate requires M+0x4c bit 7 clear, so between a change of
  the active set and the arrival of the last list, the gate lets every placement through to the radius test. At a
  settled frame every active list is loaded.
- **Hyrule Field** has boxes 8 units apart with half-extents of 11 in x and z, so a point is in up to four boxes per
  layer.
- **Checked against Hyrule Field** (`verify_hf_batch15`, camera eye (−0.045, 152.0, 28.33), six active boxes; the
  second base position adds no box there for any p.y from 142 up). Of the 1469 placements that the eligibility, gather
  and DisplayRadius rules keep, the gate hides 392. The game's instance walk holds 949 instances and every one of them is
  kept by the gate. The other 128 kept placements are all the only displayed placement of their type: such a type's
  model has no instance list in the walk, so their absence there is walk coverage, not absence from the game.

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
pre-actor recipe above. The judge itself is in libs (below); the create pass and the deletion rule are not.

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

libs `game::ActorJudge::JudgePresence`: the slot's gates (the world mode word, the time-of-day test, the save table),
then J+0xe8, then `actor_presence_distance`.

### `actor_presence_distance` 0x800bcd80

libs `game::ActorJudge::JudgePresenceDistance`. For pre-actor types R = CalcRadius + CreateRadiusOffset with
CalcRadiusDistanceType; for the others DisplayRadius + CreateRadiusOffset with DisplayRadiusDistanceType; DisplayRadius
alone while slot+0x9c bit 6 is set. Then the scale rule gives R', hard-coded offsets E for a few Hashes give D = max(0, R' + E + slot+0x10 + a0), then the
vertical band H = `[info+0]`+0x64 and the points (point 0 with D, points 2..6 with D + 40). U: what `[info+0]` is.
