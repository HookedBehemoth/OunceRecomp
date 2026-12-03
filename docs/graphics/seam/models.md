# Models at the seam

This page says how game logic creates, places, poses and shows models, and which interface hr implements for it. What
the engine does with a model is in [gsys: models](../../../libs/docs/gsys-models.md) and [gsys:
culling](../../../libs/docs/gsys-culling.md). What game logic reads back is in [What hr must
answer](answers.md#model-queries). Marks and notation: [seam overview](README.md#conventions).

In short: game code makes the models, moves them, poses them and says which ones to show. hr stands behind the same
calls, so game code does not notice the change.

## The objects

| Object | Where | Role |
|---|---|---|
| Model holder H | `[actor+0x270]` | H+8 is a component; its vfunc +0xf8 gives the group (0x83b87f00) |
| Model group U | vtable 0x84c288a0, 0x258 bytes, `model_group_create` 0x809dcd00 | an actor's models; libs `gsys::ModelGroup` |
| Node | 0x38 bytes | a ModelUnit and its parent bone; libs `gsys::ModelGroupNode` |
| ModelUnit | gsys | the model; libs `gsys::ModelUnit` |
| Model component | game, vtable 0x84b6cd00 | builds an actor's models (`model_component_models_build` 0x82e78ec0), updates its materials (`model_component_calc` 0x82dfa8a0) |

ModelUnit classes by vtable: 0x84c28cc8 (gsys), 0x84b41960 and 0x84c772e0 (game subclasses). The foliage class
0x84b44a90 (stub base 0x84c29358), 0x84bab5c0 and five more have a `ret` at +0x298 (0x82c23090): their own systems place
them (C-run).

## Model lifetime

C unless marked.

| Step | Entry point |
|---|---|
| Load the file | `model_resource_setup` 0x804558a0: the loaded bfres is `[x0+0]`, named `Model/<name>.bfres.zs`. 5 callers (`f_80457d50`, `f_80c54950`, `f_80ea5e00`, `f_8359ee30`, `f_83bb56e0`) |
| Create a group | `model_group_create` (x1 a config, x2 a heap), 14 callers |
| Create a ModelUnit | the caller allocates 0x308 bytes, then `model_unit_init` 0x8051c740 (x1: `[+0]` the model of the file, w +8, w +0xc the copy count, b +0x1b a flag). 8 callers |
| Create and join in one call | `f_8051b820` (unit at 0x8051ba80): actors (player, NPCs, items) and bake models (`f_83b36330`); the node is appended inline with flags 0x32, not through `cull_group_node_add` |
| Finish | `model_instance_setup` 0x805134c0, after the unit joined (0x82e7a1f8, 0x82e7a26c) |
| Add to a group | `cull_group_node_add` 0x80ddc350 (group, unit, w2 bit 0 "owned"); 10 callers |
| Show | `f_80809e00`(scene, group) via `f_80809cb0`(group) when `[group+0x60]` is set; also `model_group_scene_set` 0x80809f50 |
| Hide | `f_80809a60`(scene, group): leaves `[scene+0x3218]`, tells listeners, clears `[group+0x60]`, w`[mu+0xb0]` = −1; 17 callers |
| Destroy a group | its vfunc +0x20 / +0x28: unregisters, leaves the scene; owned units (node flag bit 1) are deleted |
| Destroy a unit | vfunc +0x10 / +0x18 (`f_80517880`, `f_80517850`) |

`f_8002f7a0` reads an actor's ModelInfo data and requests the files ("Model/%s.%s.bfres"). The steps from there to
`model_component_models_build` are not read. It did not run in Hyrule Field (C-run).

**Pre-actors (C-run).** The manager keeps two groups and refills one each time: it clears the nodes, adds each live
pre-actor and enters the scene. Both hold the same units.

**Threads (C-run).** Creation and registration run on the loader and actor-creation threads and the main thread, in any
stage. Setters run on BaseProcExecutor0-5 in stage A and C. The material float setter +0x198 also runs on the main
thread and ModuleSystemWorker1-5. Final poses exist only after stage C. So hr's fence is the entry of
`frame_wait_present_acquire` 0x81207a50. `module_calc` runs three job graphs per frame (0x80706d3c, 0x80707314,
0x807074b4).

## What game logic hands over each frame

C unless marked.

| Input | Entry point |
|---|---|
| The unit's world matrix | `f_83b87e90` copies the actor body's 3×4 into U+0x1f8 and calls `f_802d0a70` |
| A ModelUnit's world matrix | `f_802d0a70`: vfunc +0x298 (`model_world_matrix_set`) with U's matrix and scale, or the parent's bone matrix first (vfunc +0x78) |
| A bone's local matrix | vfunc +0x50 `f_835b6280`, +0x58 `f_835b6300` (record +0x20; h`[mu+0x12]` bit 8) |
| A bone's local scale | +0x60 `f_835b6360` (record +0x10) |
| A bone's world matrix | +0x70 `f_835b63a0` (bits 0x280 of h`[mu+0x12]`); +0x80 `f_835b6470` returns it for writing (h`[mu+0x2fc]` bit 2) |
| Reset a bone | +0xb8 `f_835b6490` |
| Bone visibility | +0x90 `f_835b5810` (bits at `[mu+0xe0]`, callback mu+0x140) |
| Material visibility | +0xf8 `f_835b5a50` (material and render-info index) |
| Material parameters | +0x100..+0x180: eight get / set pairs by value type; `f_809856a0`(value, material, id) for the wind |
| Registration | `cull_group_node_add` |
| Flags from the actor's data | `model_unit_actor_info_flags` 0x80511b90 |

**The world comes only through +0x298.** `model_unit_init` calls it with the identity (0x8051d0e4). Later worlds come
from game code (pre-actor singles, actors) or a group flush (`f_802d0a70` and its copies in `f_802cf7f0`, `f_802ca820`,
`f_8018dba0`, `f_804295a0`). The flush runs only with the group's dirty bit `[g+0x240]` bit 0 or h`[mu+0x12]` bit 8. The
inlined writers in `f_802ca820` and `f_802cf7f0` store `[[mu+0xd8]+0x20]` directly; an object with its own vtable skips
them.

**Instances.** Pre-actors: the manager fills the type model's record (`actor_preactor_render_update` 0x83b0a9e0,
0x83b0bc9c..0x83b0bcd4; complete at 0x83b0c138); see [pre-actor](../pre-actor.md). The model component:
`model_component_models_build` hands records to `instance_array_init` (0x82e79360, 0x82e7a158); `f_831e1e80` refreshes
them (not yet hooked).

## Where a pose crosses the seam

Poses do not pass through a ModelUnit slot: most bone records of the shown models are never set by a setter (C-run). A
group has an animation set at `[g+0x40]`. Two drivers write it into the bone records. Bone modifiers and IK then adjust
single bones through the setters. The animation parts are strings of the engine:: module, the bone modifiers of phive,
and the player's calc `f_8018dba0` names BoneModifier (C for the strings, I that they call the setters).

**The animation set** S (0x108 bytes, vtable 0x84c28930, made by `f_8050a370` / `f_8050a540` from `f_83b36330`,
`f_83b198e0`, `f_83b2f800`, `f_80946850`): `[S+0x40]`, w`[S+0x38]` the slots (0xb0 bytes; the animation object at +0x18,
vtable 0x8489a9a0); `[S+0x10]`, w`[S+8]` an entry of 0x18 per model (h +0x10 = 1: one slot, h`[entry+8]`, else a blend);
S+0x18 the blend buffer (`f_8050a4b0`); `[S+0x98]` the 0x28-byte evaluate flags (b +0x20 bit 2); `[S+0xd0]` a callback
between evaluating and applying (default `g_84cd94e0`); `[S+0xe8]`, h`[S+0xf4]` the unit and model index being applied.

**The drivers** set h`[mu+0x12]` bit 0x100 and, for each node: mode 1 evaluates (`f_802c73c0`), calls the callback and
applies (`f_802c8520`); else they blend (`f_802c7350`, `f_802c83c0`, `f_814f8f60`, `f_802c8480`) and apply
(`f_802c8380`).
- `f_802c6a30` → `f_802c6ac0` (skeleton only), from `group_calc_job` 0x835afcb0 when g+0x243 bit 0 is set; run per group
  with g+0x241 bit 2 (0x8009b318, 0x8009b508) in stage C, on the main thread and the workers. Who sets the bit is U.
- `f_802c7420`(g, g, mask): skeleton (bit 0), materials and visibility. Called by game code: `actor_player_calc`
  (0x82c3fd40, mask 7), `f_802ca820`, `f_82c3d740`, `f_802bcf40`, `f_80608a20`, `f_809bc040`, `f_809f7220`,
  `f_826c4b00`, `f_828458a0`.

**The writers** (only from the two drivers), which hr needs to rebuild:
- `anim_skeletal_apply_records` 0x802c8520(A, SK): per bone i < h`[A+0x64]`, b = w`[[A+0x58]+4i]`, skip b < 0 or 0x7fff.
  r = `[A+0x48]`+0x30·i. Record `[SK+0x18]`+0x60·(b & 0x7fff): scale +0x10 from r+4, translation +0x50 from r+0x10, flag
  bits 23..27 from r+0, rotation +0x20..+0x4f by the function of `g_84cb4e60` / `68` / `70` (`[A+0x7c]` bits 2-3;
  encoding U).
- `anim_blend_apply_records` 0x814f9460: the same from the blend buffer (0x50 per bone), skipping |weight| < 1e-5.
- The local setters clear flag bits 24..27. In a steady frame the writers run on BaseProcExecutors in stage C (C-run). A
  setter before the apply is overwritten (I); whether stage C setters run before or after it is U.

**The auto-play set** `[mu+0x168]` is engine-internal: built from the model file by `f_809bd550` (`model_unit_init`
0x8051d4c4, `actor_preactor_model_build` 0x83b08f90), started at a random frame below min(end, 3600) when a flag says so
(0x809bdb30), advanced by the scene step in `cull_cpu_shapes` (vfunc +0x2a0; libs `gsys::StepModelAnim`). Its frame is
never set by game code. hr runs it itself. Lists: skeletal (+0x10), material (+0x20), a third kind (+0x30, U).

**What hr computes itself** (libs on the game's files, frames and weights; the engine's results are only compared):
poses and mixes, material and bone visibility animations (hr's code for both was deleted with the mirror on 2026-12-03). The game's callbacks on
a set (`[S+0xd0]`) are game code: what they change is taken over. Still the game's: the auto-play set's frame.

**The skeleton calculator** is a third source: game code fixes one bone in the world pass `f_815001c0`, which takes
entries 3..5 of table 0x8489aad0 when h`[SK+0x4a]` is not 0xffff and `[SK+0x50]` is set (`f_81500a80` ...; 0x81500b80).

- `[SK+0x50]` = mu+0xc0 (vtable 0x84c28cc8 + 0x340); its +0x10 is `model_unit_calculator_calc` 0x835b4e60: it clears
  bits 26-27 and 30-31 of the record's flags, builds the matrix, adds the world offset (mu+0x2fd bit 0), and calls the
  delegate at mu+0x170 unless it is the default `g_84cd81c8`. That call is the seam for calculator bones. It does not
  write the record.
- Setter: `model_unit_calculator_set` 0x835b4dc0 (mu, bone) with h mu+0x2fc bit 3. Installer:
  `model_unit_calculator_bind` 0x807b47b0: mu+0x170 = {0x84c58a80, the game object}, the bone s16
  `[[obj+0x20]+0x10]+0x2a`. Callers: `f_806d9c30`, `f_807b1ec0`, `f_807b3660`, `f_807b4c70` (player controller
  "Player_cct", chemistry objects, the flamethrower). `model_unit_init` (0x8051ccd8) and `f_814ff970` clear both fields.
- Open: Enemy_Peahat has bone 1 set (C-run) but no known installer; Npc_Navi and Enemy_ReDead. This is
  `STOPGAP(skeleton-calculator)`.

## Visibility requests from game logic

Whether a model draws is decided by game logic. The engine's tests read these fields; hr takes each at its writer.

| Field | Meaning | Writers |
|---|---|---|
| `[g+0x60]`, `[L+0x3218]` | the group is in a scene | `f_80809e00`, `model_group_scene_set`, `f_80809a60` |
| `[L+0x3248]` (k 0), `+0x3258` (1), `+0x3268` (2) | the group wants drawing this frame | `model_group_walk_list_add` 0x803f2d60 and copies |
| b g+0x240 bit 3, g+0x241 bit 0 | a group the engine skips | `model_group_create` (bit 3 only if cfg+0xa > 1, I); `f_835ae6e0` (a release, I) |
| node+0x1e bits 3, 5 | drawable (5 set, 3 clear) | `cull_group_node_add` writes 0x30 or 0x32; nobody writes bit 3 (I) |
| w`[mu+8]` | the views the model is in | below |
| b`[[mu+0x38]+0x31]` | the material set's view byte (V+0x3b39) | U |
| h`[mu+0x24]`, `[mu+0x30]` | the visible shape items | `model_unit_shape_item_set` 0x8051dd50; rebuilds 0x80517350 / 0x80517620; slot +0x1c8 (0x835b61f0) and +0x90 set the visible bits |
| instance +0x86 bit 0, +0x70 | drawn, in which views | `instance_array_alloc` 0x80ed7770 (0x43, ~0); the model component; [pre-actor](../pre-actor.md) |
| b`[SI+0x2c+pass]` | the item's pass slot (0xff: none) | `model_unit_shape_item_set`; slot +0x1e0 `model_unit_material_pass_slot_set` 0x8051a450 |
| h`[SI+0x5c]` | instance count | slot +0x260 `model_unit_items_instance_count_set` 0x835ba170 |

**The walk lists (C).** Nothing else fills them, and nothing tests distance, radius or view on the way in.
`model_group_walk_list_add`(g) returns unless b g+0x241 & 3 is 0, w`[g+0x20]` > 0 and b`[[g+0x60]+0x3200]` bit 0 is set.
Then it adds g to list b g+0x24a (full lists drop it) and sets g+0x241 bit 1. The adds are game code: 0x803f2db0,
0x800d02e8, 0x800d12dc, 0x80224e60, 0x8034ed18, 0x80409d90, 0x8042a6dc, 0x8052436c, 0x82c49150, 0x8325d660 (C-run:
complete). The main one is `actor_model_calc` 0x800cdbe0: it adds the groups of `[[actor+0x270]+0x1d0]` whose byte +8 is
1 (writer U). An actor that skips its post-physics calc adds nothing. `job_list_reset` empties the lists (0x80671bc0) or
prunes them (`scene_group_lists_prune` 0x80671eb0); which branch runs is U.

List index g+0x24a: reset by `actor_preactor_render_update`, `f_804295a0`, `f_831e1e80`, `f_835ae810`; adding a node
writes 2 (g+0x240 bit 6) or 1 (two or more nodes). List 0: one node. List 1: more. List 2: the scene's own group
`[L+0x3300]`, added by `dynres_a` 0x8034ecc4, with the vfx3 placement array (I: the effects group). Nothing reads it; hr
does not draw it.

**View bit 0 of w`[mu+8]`** (the main view). It is ~0 at construction (`model_unit_construct` 0x811c9fe0). Writers (C):

- **Model component.** `model_component_visibility_apply` 0x82e7a9d0 writes −(shown) per unit and bit 0 of each
  instance, when comp+0xa0 bit 3 is set; `model_component_entry_visible_set` 0x82e7b110 does one entry. Show / hide:
  `model_component_show` 0x82e7aae0, `_hide_a` 0x82e7aa80, `_hide_b` 0x82e7aaa0, `_unhide_b` 0x82e7aac0 (bits of
  comp+0xa4; shown when 0).
- **Actor's draw state** D (`[[actor+0x270]+0x260]`, I). `actor_model_state_update` 0x800d43d0: when D+0x120 bit 11 is
  set, bit 0 = b D+0xe5 for each unit of the main group and the holder list's groups. `model_draw_state_visible_set`
  0x82e3d280 stores +0xe5 (with 0 by vfuncs of Item_Bomb, Item_Bombchu and ShootableArrow, among others);
  `model_draw_state_reset` 0x8088e1f0 sets 1; `f_82eaa470`, `f_82eaab40`, `f_8306f130` store 0; a link copy at
  0x800d5604.
- **DuplicatedModel.** `duplicated_model_setup` 0x82e0b9d0 builds "%s_Child%d" models and clears bit 0 on the actor's
  main group (0x82e0c518..0x82e0c588). It skips that only when parameter byte +0x60 is 1 and children exist.
- **Placement unit sets.** `f_804295a0` copies bit 0 of the instance's +0x86 (0x80429b44, 0x80429cf0):
  Land_LonLon_Carriage_A_01 (C-run).
- **Linked units.** `actor_link_unit_view_bit0` 0x800d4120 (A = `[actor+0x3d8]`): v = (w`[A+0x98]` & 0x800f83) == 0x800
  into the link's instance bit and mu bit 0. It runs in `actor_model_calc` (0x800ce478, 0x800ce9f4) for actor w+0x4a8
  bit 0, A+0x98 bit 13, w+0x2c not 7..11, w+0x30 bit 16 clear; before it, bit 11 is cleared. What A is and who sets bit
  11 are U.
- **Others (objects U):** `f_83379c40` (0x83379c90), `f_82965d20` (0x82965d68), `f_831e1cc0` (0x831e1da8).

**Not visibility:** slot +0x128 `model_unit_material_param_set` 0x80513400 (a value), slot +0xf8 (a boolean), +0x198
`f_80520880`, +0x240 (the state key's cull face).

## LOD inputs

The LOD rule is in [gsys: models](../../../libs/docs/gsys-models.md). `STOPGAP(lod-table)` takes these words, which no
call hands over, as they stand when `model_lod_table_write` 0x80516d50 runs:

- Q = `[[mu+0x78]+0x18]`: +0x38, +0x3c, b+0x84, kind b+0x87, +0x88. The writers of +0x38, +0x3c, +0x84, +0x87 and +0x88
  bit 5 are not found. Q+0x40 / +0x44 are the placement's `LodStartDistCoef` / `LodMaxLevelDistScale`
  (`shape_block_lod_seed_write` 0x800a97e8).
- The owner `[mu+0x88]`: w+0xe20, w+0xe30, b+0xe36, f+0xd84..+0xd90, and ModelLodParam MaxLevelDistScale.
- A model without instances uses its own sphere's depth (0x8009dec4..0x8009def0).

## The interface hr implements

**The inlined slots.** Thirty slots have a default-function table at 0x84ca3078. A caller that knows the class compares
the object's slot with the default and runs its inlined copy only when they are equal (C). The table's uses are 227
sites. hr's own ModelUnit has its own vtable, so every compare fails and every caller calls hr. No patch is needed, and
the image is not changed. A slot can hold a host function (C-run). Costs: the inlined reads become calls (+0x78 in 18
functions, +0x1e8 / +0x1f0 at 30 sites each), and some fields must stay where callers read them.

Setter slots: +0x50, +0x58, +0x60, +0x70, +0x80, +0x90, +0xb8, +0xf8, +0x108..+0x198, +0x1a0 (reset a material), +0x1a8
(copy from another), +0x1c8, +0x298. Inlined copies: +0x298 in 4 functions, +0x50 in 14, +0x60 1, +0x70 3, +0x128 2,
+0x158 1, +0x198 1, +0x78 18. Game-side: +0x50, +0x68, +0x70, +0x48, +0x1e8, +0x1f0, +0x290. 111 functions are not
classed.

**The layout the inlined copies freeze:** `[mu+0xf8]` SK (the skeleton `[SK+0]`, local records `[SK+0x18]` 0x60 a bone,
worlds `[SK+0x20]` 0x40 a bone); h`[mu+0x12]` dirty bits (0x100 a local pose, 0x280 a world); h`[mu+0x14]` block copy
bits; `[mu+0x48]` instance set; `[mu+0xe0]`, mu+0x140 bone visibility; h`[mu+0xf4]`, `[mu+0x158]` shape items;
`[mu+0x100]` / `0x108` / `0x110` shapes, materials, remap; mu+0x2d0..+0x2e8 and h`[mu+0x2fc]` the world offset.

## Open questions

- Who animates (the setters' callers) and who requests the stage C apply (g+0x241 bit 2); whether stage C setters run
  before or after the world pass.
- Who binds and drives `[mu+0x168]` beyond the auto-play set.
- The calculator bones of Npc_Navi, Enemy_Peahat and Enemy_ReDead.
- The writers of the holder entry's byte +8 and of the material set's view byte.
