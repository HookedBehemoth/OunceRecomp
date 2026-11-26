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

### Step 2: the per-frame display test, slot+0x98 bit 12

`f_80b1a950` runs once per frame and calls `actor_preactor_display_update` 0x83b036a0 (at +0x420 and +0x5c0).
- **Gather.** `actor_grid_slots_gather` 0x8036cb20 gathers the slots from the placement grid cells listed at
  update+0xa8. The judge J = `[0x84eb1888]` is passed in.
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
   k = 0..6. A point whose x has the bit pattern 0x7fc00000 is skipped.
5. **The distance type.** The type is row+0xac (I: DisplayRadiusDistanceType, the parser's field after DisplayRadius),
   mapped through the table 0x83f10410 = {0, 1, 2, 3}; values above 2 become 0. With d = P_k − the slot position
   (slot+0x18 / +0x1c / +0x20):
   - type 1: d.x² + d.z² ≤ R²;
   - any other type: d.x² + d.y² + d.z² ≤ R².

   The code also has Manhattan and Chebyshev forms (cases 10, 11, 0x14 and 0x15), which this table cannot select.
   Points 0..5 use this test. Point 6 goes through `f_8036d850` instead.
6. **The result.** The slot is displayed iff any point passes.

### Step 3: collection, groups and instance records (`actor_preactor_render_update` 0x83b0a9e0)

`f_80b1a950` calls this function at +0x530 and +0x6d8, which gives the lrs 0x80b1ae84 and 0x80b1b02c.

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

- **(a)** What the seven points J+0x10.. are, and who writes them (I: the player and the camera).
- **(b)** `f_8036d850`, the test for point 6.
- What IsSinglePreActorRender (info+0xbc bit 16) changes on this path. The data match is: instanced iff
  UsePreActorRenderer is set and IsSinglePreActorRender is clear (U in the code).
