# Models at the seam

This page covers how game logic creates, places, poses and shows models, and the ModelUnit interface hr implements
for it. What game logic reads back from a model is in [What hr must answer](answers.md#model-queries). Marks and
notation are in the [seam overview](README.md#conventions).

## The objects

| Object | Where | Role |
|---|---|---|
| The actor | game | holds its model holder at +0x270 |
| The model holder H | `[actor+0x270]` | H+8 is a component; its vfunc +0xf8 (default: `[c+0x18]`) gives the model group (0x83b87f00) |
| The model group U | an engine class (vtable 0x84c288a0, 0x258 bytes), made by `model_group_create` 0x809dcd00 | the group's world 3×4 at U+0x1f8..+0x227 (identity at creation), scale factors at U+0x228 and U+0x234 (three floats each, multiplied), flag bytes at U+0x240..+0x242 (bit 0 of +0x240: the matrix changed), its nodes: 0x38 bytes each at `[U+0x18]` (count w U+0x10), pointer arrays at `[U+0x28]` (by index) and `[U+0x38]` (count w U+0x30) |
| A node | `[[U+0x38]` + 8·i] | +0 the ModelUnit, h +0x18 the parent's index, h +0x1a the parent's bone (0xffff: a root), h +0x1c its own index, b +0x1e flags (bit 0: normalise the parent's axes, I; bit 4: placed by the group) |
| The ModelUnit | gsys | the model: shapes, materials, skeleton, flags |
| The model component | game, vtable 0x84b6cd00 | builds the models and instances of an actor (`model_component_models_build` 0x82e78ec0) and updates per-actor material parameters (`model_component_calc` 0x82dfa8a0) |

The model group is also the unit of the engine's population lists, and `cull_group_node_add` adds a ModelUnit to one.

ModelUnit implementers, by `[mu+0]`: 0x84c28cc8 (gsys), 0x84b41960 and 0x84c772e0 (the two game subclasses),
0x84b44a90 (the foliage module's; stub base 0x84c29358). The second family (the foliage class 0x84b44a90, 0x84bab5c0
and five more) has a `ret` at +0x298 (0x82c23090), so their own systems place them (C-run).

## Model lifetime

| Step | Entry point | Callers | Mark |
|---|---|---|---|
| Load the model file | `model_resource_setup` 0x804558a0 | 5: `f_80457d50`, `f_80c54950`, `f_80ea5e00`, `f_8359ee30`, `f_83bb56e0` | C |
| Create a model group | `model_group_create` 0x809dcd00 (x1 a config: w +0 the node count, bytes +9, +10, +0xb, +0x19 into the flags; x2 a heap) | 14: `model_component_models_build`, `actor_preactor_model_build`, `f_82e0b9d0`, `f_83b36330` (the bake models), `f_83b49e00`, `f_83b581a0`, `f_80ed6f00` (the pre-actor manager), `cull_gpu_objects_create`, `job_list_build_b`, `f_836c03e0`, `f_80c56600`, `f_809dc6a0`, `f_809dcc60`, `f_809dd2f0` | C |
| Create a ModelUnit | the caller allocates 0x308 bytes and constructs it inline, then calls `model_unit_init` 0x8051c740 (x0 the ModelUnit; x1 an init record: `[x1+0]` the bfres model of the relocated file, w +8, w +0xc a copy count, b +0x1b a flag; x2 a heap record) | 8: `model_component_models_build` (0x82e7a004), `actor_preactor_model_build`, `scene_stages_init`, `job_list_build_b`, `f_8051b820`, `f_809dc6a0`, `f_80df0000`, `f_831df1f0` | C |
| Create a ModelUnit and join a group in one call | `f_8051b820`, after `model_unit_init` at 0x8051ba80: x20 group, x21 ModelUnit. The node is appended inline with flags 0x32 (owned), without `cull_group_node_add`. The actors' models (the player, NPCs, items) and the bake models (`f_83b36330`) take this path | | C |
| Finish a ModelUnit | `model_instance_setup` 0x805134c0 (x1 the ModelUnit; x0 unused by the head): the actor-info flags, material options and variant flags. It runs after `cull_group_node_add` in the model component (0x82e7a1f8, 0x82e7a26c) | 4: `model_component_models_build`, `f_805134a0`, `f_80516bf0`, `f_831ef730` | C |
| Add a ModelUnit to a group | `cull_group_node_add` 0x80ddc350 (x0 group, x1 ModelUnit, w2 bit 0 "owned") | 10 | C |
| Put a group into a scene (show) | `f_80809e00`(scene, group) through `f_80809cb0`(group) when `[group+0x60]` (the scene) is set: each ModelUnit's vfunc +0x268(mu, scene); group +0x244 = w`[scene+0x3bfc]`. `model_group_scene_set` 0x80809f50 (g, scene) reaches it too | `f_80809cb0`: 18 callers, among them `model_component_models_build`, `actor_preactor_render_update`, `f_82e0b9d0`, `f_83b36330` | C |
| Take a group out of its scene (hide) | `f_80809a60`(scene, group): removes it from `[scene+0x3218]` (count +0x3210) under the mutexes scene+0x3b98 and +0x3220, tells the listeners `[scene+0x178]` (vfunc +0x20) and the hook dispatcher; then `[group+0x60]` = 0 and `f_80809cb0` calls each ModelUnit's vfunc +0x270(mu, 0), which sets w`[mu+0xb0]` = −1 (`f_8366c1b0`) | `f_80809a60`: 17 callers | C |
| Destroy a group | its vfunc +0x20 / +0x28 (`f_80809780`, `f_80809750`): unregisters from R (`f_80809b70`), leaves the scene, then per node the ModelUnit's vfunc +0x290 and, when the node's flag bit 1 is set (the group owns it: `cull_group_node_add`'s w2 bit 0), its deleting destructor (vfunc +0x18) | virtual | C |
| Destroy a ModelUnit | vfunc +0x10 / +0x18 (`f_80517880`, `f_80517850`; 0x308 bytes): unlinks from its resource's list under the resource's mutex (+0x3f8). All three gsys vtables share `f_80517880` | virtual | C |

The actor's model component starts from its ModelInfo data: `f_8002f7a0` (7,008 instructions; strings
"ModelComponent", "Model/%s.%s.bfres") reads it and requests the files. The steps between that function and
`model_component_models_build` are not read. `model_component_models_build` did not run in Hyrule Field (C-run).

**The pre-actor groups (C-run).** The pre-actor manager (`actor_preactor_render_update`) keeps two groups and refills
one of them each time it runs: it clears the nodes (h`[g+0x248]`, w`[g+0x20]`, w`[g+0x30]` set to 0), adds each live
pre-actor through `cull_group_node_add`, and enters the scene again. So the two groups hold the same ModelUnits.

**A model's file and name.** `model_resource_setup` 0x804558a0 receives the loaded bfres (`[x0+0]`, the ResFile):
its name (+0x20) is the file's, `Model/<name>.bfres.zs`, and it lists its models (+0x28, 0x78 bytes each; the
dictionary +0x30 holds the count at +4). `model_unit_init` receives the ResModel a unit is made from (its init
record's +0). The engine's copy of the name is the string at `[[mu+0x78]+8]`+0x14, or the char* there (C-run).

**Threads (C-run).** Group and ModelUnit creation and registration run on the loader and actor-creation threads
(BaseProcCreateAndDeleteThread, PlacementMgr, BootupBackgroundWorkThread) and the main thread, in any stage. The
setters run concurrently on BaseProcExecutor0-5 in stage A, and again in a second BaseProc step inside stage C. The
material float setter +0x198 also runs on the main thread and ModuleSystemWorker1-5 in A and C. Creation threads
call setters on new models at any time. Final poses exist only after stage C, so hr's frame fence is after stage C:
the entry of `frame_wait_present_acquire` 0x81207a50, the main thread's next step. In a running frame `module_calc`
runs three job graphs on the main thread: 0x80706d3c (built from `[M+0x4c8]`), 0x80707314 (`[M+0x4d0]`) and the tail
call 0x807074b4 (`[M+0x4d8]`); the runs at 0x80706cd0, 0x80706ff0 and 0x80707008 happen at boot only.

## What game logic hands over each frame

| Input | Entry point | Mark |
|---|---|---|
| The unit's world matrix | `f_83b87e90` (engine:: module) copies the actor body's 3×4 (body +0x1d0..+0x1ff) into U+0x1f8, sets the dirty bit and calls `f_802d0a70` (0x83b87fd8..0x83b88004). Other callers of `f_802d0a70`: `f_8018dba0` (the player's large calc), `f_809f7220`, `f_8268f960`, `f_82ee0270` | C |
| The world matrix of each ModelUnit | `f_802d0a70`: for a root node, ModelUnit vfunc +0x298 (`model_world_matrix_set`) with U+0x1f8 and the scale; for an attached node, the parent's bone matrix (parent vfunc +0x78) first | C |
| A bone's local matrix | vfunc +0x50 (`f_835b6280`) and +0x58 (`f_835b6300`): the 3×4 into the bone's local record +0x20; sets h`[mu+0x12]` bit 8 | C |
| A bone's local scale | vfunc +0x60 (`f_835b6360`): three floats into the record +0x10 | C |
| A bone's world matrix, written directly | vfunc +0x70 (`f_835b63a0`): sets bits 0x280 of h`[mu+0x12]`; vfunc +0x80 (`f_835b6470`) returns the bone's world matrix for writing and sets h`[mu+0x2fc]` bit 2 | C |
| Reset a bone to the bind pose | vfunc +0xb8 (`f_835b6490`) | C |
| Bone visibility | vfunc +0x90 (`f_835b5810`): a bit array at `[mu+0xe0]`, a callback at mu+0x140 on change | C |
| Material (shape) visibility | vfunc +0xf8 (`f_835b5a50`): by material and render-info index; marks the material dirty | C |
| Per-material parameters by index | vfuncs +0x100..+0x180: eight get / set pairs (material, parameter index, value), one pair per value type (`f_835b5af0`..`f_835b6140`); a set marks the block copies dirty in h`[mu+0x14]`. Vfuncs +0x188 / +0x190 take three more arguments (not read) | C |
| Per-material parameters | `f_809856a0`(value, material, parameter id), called per actor by `model_component_calc` for the wind ratio and intensity (0x82dfc08c..0x82dfc2c8) | C for these two; the general setter set is U |
| Instances of an instanced model | see [Instances](#instances) | C |
| Registration for drawing | `cull_group_node_add` 0x80ddc350 (group, ModelUnit, ...) | C |
| Per-unit flags from the actor's data | `model_unit_actor_info_flags` 0x80511b90: IsBakeCaster, IsFarActor, IsForceEnableStaticDepthShadow into the unit's +0x88. After its call in `model_instance_setup` (0x80513540; x28 = Q = `[[mu+0x78]+0x18]`): the flags Q+0x88, the DisplayRadius Q+0x20 (−1: no ActorInfo row) and the half diagonal Q+0x24 | C |

**The world comes only through +0x298 (C).** `model_unit_init` itself calls +0x298 with the identity and a unit scale
(0x8051d0e4). Later worlds come from game logic: directly (the pre-actor singles, the actors), or through a group
flush that hands each root node the group's matrix times its scale. The flush is `f_802d0a70` and its inlined copies
in `f_802cf7f0`, `f_802ca820`, `f_8018dba0` and `f_804295a0`. It runs only for a group whose dirty bit `[g+0x240]`
bit 0 is set, or for a model whose h`[mu+0x12]` bit 8 is set. `model_world_matrix_set` clears that bit and stores into
the transform node `[[mu+0xd8]+0x20]`. Its only other writers are the inlined copies in `f_802ca820` and `f_802cf7f0`,
which an object with its own vtable bypasses.

**Who animates.** The pose setters are called from outside agl and gsys: the animation components' strings
(`engine__component__ASOptimizeBone`, `ASInfoAutoPlaySkeletals`) are in the engine:: module, the bone modifiers
(`phive__BoneModifierSet`, the IK solvers) in phive, and the player's calc `f_8018dba0` names "BoneModifier" and
"BoneModifierPostIK" (C for the strings; that these are the callers of the setters is I).

### Instances

- **Pre-actor placements.** The pre-actor manager hands over each instance when it fills the type model's record
  (`actor_preactor_render_update` 0x83b0a9e0, 0x83b0bc9c..0x83b0bcd4: rows +0x30, scale +0x60, flags h+0x86 with bit
  0 drawn). The set is complete when the manager registers the model (0x83b0c138). See [pre-actor](../pre-actor.md).
- **The model component.** `model_component_models_build` fills its records and hands them to `instance_array_init`
  (0x82e79360, 0x82e7a158); `f_831e1e80` refreshes them through `model_world_matrix_set_full` (0x831e20e0). These are
  its handover points (C, not yet hooked). Layout: [gsys-culling.md](../../../libs/docs/gsys-culling.md).

## Where a pose crosses the seam

C unless marked. Poses do not pass through a ModelUnit slot: of the bone local records of the shown models, most were
never set by a setter call (C-run). They reach the bone local records through the model group: a group holds an
animation set at `[g+0x40]`, and two drivers apply that set to the group's ModelUnits by writing the records
directly. Bone modifiers and IK then adjust single bones through the setters.

**The animation set** (0x108 bytes, vtable 0x84c28930) is made by `f_8050a370` / `f_8050a540`, called from the
ModelComponent setup `f_83b36330` and from `f_83b198e0`, `f_83b2f800` and `f_80946850`.

| Field | Meaning |
|---|---|
| `[S+0x40]`, w`[S+0x38]` | the skeletal slots, 0xb0 bytes each. A slot's skeletal animation object is at slot+0x18 (vtable 0x8489a9a0, set at 0x8050b48c) |
| `[S+0x10]`, w`[S+8]` | one 0x18-byte entry per model of the group. h entry+0x10 is the mode: 1 = one slot (index h`[entry+8]`), otherwise a blend |
| S+0x18 | the blend buffer (`f_8050a4b0`) |
| `[S+0x98]`, w`[S+0x90]` | per-slot 0x28-byte records; byte +0x20 bit 2 means "evaluate this slot" |
| `[S+0xd0]` | a callback object, called between evaluation and apply unless its first slot is the default `g_84cd94e0` |
| `[S+0xe8]`, h`[S+0xf4]` | the ModelUnit and the model index being applied (written by the drivers) |

**The two drivers.** Both walk the group's nodes. For each node they take the ModelUnit (`[[g+0x28]` + 8·k], cast
through `g_84ca3050`) and set h`[mu+0x12]` bit 0x100 with a direct store (0x802c6b60, 0x802c74e4). Then:

1. If the mode is 1, they evaluate the slot's animation with `f_802c73c0`(slot+0x18), call the callback `[S+0xd0]`
   when it is not the default, and apply with `f_802c8520`(slot+0x18, SK).
2. Otherwise they blend into S+0x18 (`f_802c7350`, `f_802c83c0`, `f_814f8f60`, `f_802c8480`) and apply with
   `f_802c8380`(S+0x18, SK), which tail-calls `f_814f9460`(blend buffer, `[SK+0x18]`).

- **`f_802c6a30`(g, g) → `f_802c6ac0`** (skeleton only), then `f_80b36280` and `f_80a6ba10` (not read). Called from
  `group_calc_job` `f_835afcb0`(g) at 0x835afcd4 when g+0x243 bit 0 is set. `job_calc_runner` calls `f_835afcb0` at
  0x8009b318 and 0x8009b508 for each group whose g+0x241 bit 2 is set (0x8009acb0, 0x8009a84c), and clears the bit
  afterwards (0x8009b324). The groups are claimed with an atomic add (0x8009ac68), so this runs in stage C on the main
  thread and ModuleSystemWorker1-5, in parallel across groups. Who sets g+0x241 bit 2 is U.
- **`f_802c7420`(g, g, mask)**: skeleton (mask bit 0) plus the material and visibility loops (the slots' vfunc +0x38
  or `f_814fe6c0` with mu+0xd8, which mark h`[mu+0x14]`). Called directly from game logic: `actor_player_calc`
  (0x82c3fd40, mask 7); `f_802ca820` (0x802cac0c, mask 7; a vtable slot at 0x84b463f0); `f_82c3d740`, `f_802bcf40`,
  `f_80608a20`, `f_809bc040`, `f_809f7220`, `f_826c4b00` and `f_828458a0`. These callers run on the BaseProcExecutors
  in stages A and C (I).

**The writers** carry every group pose; they are reached only from `f_802c6ac0` and `f_802c7420`.

- **`anim_skeletal_apply_records` 0x802c8520**(A, SK). For each animated bone i < h`[A+0x64]`, b = w`[[A+0x58]` +
  4i], skipped when b < 0 or (b & 0x7fff) == 0x7fff. The result r = `[A+0x48]` + 0x30·i is written into the record
  `[SK+0x18]` + 0x60·(b & 0x7fff): +0x10..+0x18 the scale (r+4..+0xc); +0x50..+0x58 the translation (r+0x10..+0x18);
  flags bits 23-27 from r+0 bits 23-27; the rotation into +0x20..+0x4f by the function at `g_84cb4e60` /
  `g_84cb4e68` / `g_84cb4e70`, chosen by `[A+0x7c]` bits 2-3 (0x802c85d0..0x802c8614). The rotation encoding is not
  decoded (U). Call sites: 0x802c6c6c, 0x802c6e28, 0x802c7820 and 0x802c816c.
- **`anim_blend_apply_records` 0x814f9460**(B, `[SK+0x18]`): the same per-bone write from the blend buffer (`[B]`,
  0x50 per bone, count h`[B+0xa]`), skipping bones whose weight |w| < 1e-5 (0x814f9720). Call sites: 0x802c6de0 and
  0x802c7718.
- The local setters `f_835b6280` and `f_835b6360` clear flag bits 24 to 27. Every other site with the setters' flag
  mask (0xf0ffffff, 33 sites) is an inlined +0x50 / +0x58 / +0x60 copy behind the default-pointer guard.
- **Timing (C-run).** In a steady frame the writers run only on the BaseProcExecutors in stage C, from 0x802c7820
  (caller 0x82c3e4b4); the calls on BaseProcCreateAndDeleteThread are from the load. The engine's world pass has run
  by the entry of `frame_wait_present_acquire`.
- **Setter order (I).** A setter call before the frame's apply is overwritten by it. Whether stage C setters come
  before or after the stage C apply is U.

**The auto-play set at `[mu+0x168]`** (0x48 bytes, vtable `[g_84cb5d18]`) runs material, texture-pattern,
visibility and skeletal auto-play animation. It is engine-internal: its state is the resource plus the scene step,
not a game-logic handover. hr runs it itself from the model resource's animation, the random start and the scene
step.

1. Built by `f_809bd550` from the model resource's animation table. Callers: `model_unit_init` (0x8051d4c4) and
   `actor_preactor_model_build` (0x83b08f90, stored at 0x83b08fd0, then `f_809bde10`).
2. Three lists: +0x10 / +0x18 skeletal objects (0x90 bytes, class 0x8489a9a0, bound with vfunc +0x140(obj,
   mu+0xd8)); +0x20 / +0x28 material objects (0xa0 bytes, vtable 0x8489aa90); +0x30 / +0x38 a third kind (U).
3. Each object's frame controller is at `[obj+8]`: frame +0, start +4, end +8, step +0xc, the play function +0x10. A
   resource flag of 1 starts it at a random frame below min(end, 3600) (0x809bdb30).
4. Nothing sets the frame afterwards. Vfunc +0x2a0 (`f_835b6d70`) advances it by the step × `[S+0x40]` (initially
   1.0) and applies each object with its vfunc +0x38(obj, mu+0xd8). For the skeletal list that is `f_814f5000`
   (vtable pointer 0x8489a9d8), the same record write as `f_802c8520` (0x814f5070..0x814f50fc); its call sets
   h`[mu+0x12]` bit 0x100. The material list marks h`[mu+0x14]`.
5. The only caller of +0x2a0 is `cull_cpu_shapes` (0x8009bc34, an inlined copy behind the guard `g_84ca3148`):
   stage C.

**The skeleton calculator** is a third pose source: game logic fixes one bone (I: the attach or controller bone)
during the engine's world pass. The world pass `f_815001c0` picks entries 3..5 of the table 0x8489aad0 when
h`[SK+0x4a]` != 0xffff and `[SK+0x50]` != 0. Those variants (`f_81500a80` and the next two) call `[SK+0x50]` vfunc
+0x10 at bone h`[SK+0x4a]` (0x81500b80, 0x81500cdc) with the bone's record and world.

- **The object.** `[SK+0x50]` is the ModelUnit's secondary base, mu+0xc0. `model_unit_construct` stores the vtable
  0x84c28cc8 + 0x340 there (0x811ca0a0). Its +0x10 is `model_unit_calculator_calc` 0x835b4e60. With this = mu+0xc0,
  it clears bits 26-27 and 30-31 of the record's flags, builds the bone's matrix, and adds the offset mu+0x2d0.. when
  b mu+0x2fd bit 0 is set. It then calls the delegate at mu+0x170 (the game object at mu+0x178), unless that is the
  default `g_84cd81c8`. It does not write the record. That delegate call is the seam for calculator bones.
- **The setter.** `model_unit_calculator_set` 0x835b4dc0 (mu, bone). When bone = −1, or the delegate's vfunc +0x10
  returns false, it stores `[SK+0x50]` = 0 and clears h mu+0x2fc bit 3. Otherwise it stores `[SK+0x50]` = mu+0xc0,
  sets h mu+0x2fc bit 3 and h`[mu+0x12]` bit 0x100. It then writes h`[SK+0x4a]` = bone if bone < h`[SK+0x48]`, else
  0xffff. Its one caller is the installer (inline copies were not searched).
- **The installer.** `model_unit_calculator_bind` 0x807b47b0 runs over a group's units. For each unit it stores
  mu+0x170 = {0x84c58a80, the game object} and mu+0x180 = {`g_84cd81d8`, 0}, then runs the setter inline with the
  object's bone s16 `[[obj+0x20]+0x10]+0x2a`. The delegate vtable 0x84c58a80 has +0 `f_80ba2270` (a member-pointer
  call on the object, I), +8 a clone and +0x10 `f_807b4c60` (returns 1).
- **The callers.** `f_806d9c30`, `f_807b1ec0`, `f_807b3660` and `f_807b4c70` call the installer. Their callers are
  the Player character controller (`f_827f2fb0`, "Player_cct"), the chemistry objects (`f_82bbd840`, "ChmObj"), the
  flamethrower (`f_82e00990`), `f_82e98700`, `f_807b1bd0` and `f_807b3250`. `model_unit_init` (0x8051ccd8) and
  `f_814ff970` (from `f_8051e0a0`) clear both fields.
- **Open.** Enemy_Peahat has `[SK+0x50]` = mu+0xc0 and h`[SK+0x4a]` = 1 (C-run), but Peahat is not among the
  installer's known callers, so who set it is U. Whether Npc_Navi and Enemy_ReDead install a calculator is U. This
  is `STOPGAP(skeleton-calculator)`.

## Visibility requests from game logic

Whether a model draws is decided by game-logic requests, not by an engine cull. The engine's tests read the fields
below; hr takes each field at its game-logic writer.

| Field | What it means | Game-logic writers | Mark |
|---|---|---|---|
| Scene membership, `[g+0x60]` and `[L+0x3218]` | the group is shown in a scene | `f_80809e00`, `model_group_scene_set`, `f_80809a60` ([Model lifetime](#model-lifetime)) | C |
| The walk lists `[L+0x3248]` (k = 0), `[L+0x3258]` (k = 1), +0x3268 (k = 2) | this group wants drawing this frame | `model_group_walk_list_add` 0x803f2d60 and its inlined copies (below) | C |
| b g+0x240 bit 3, g+0x241 bit 0 | a group the engine skips | `model_group_create` builds g+0x240 = 1 \| cfg+9 << 1 \| cfg+0xa << 2 \| cfg+0xb << 4 \| cfg+0x19 << 7 (0x809dce54..0x809dce84). Bit 3 is set only if cfg+0xa is above 1 (I: no other writer found). g+0x241 bit 0 is set by `f_835ae6e0` (its caller `f_82c220f0`): a group release (I) | C for the writers |
| node+0x1e bits 3 and 5 | the node is drawable (bit 5 set, bit 3 clear) | `cull_group_node_add` writes 0x30 or 0x32 (0x80ddc400, 0x80ddc580). No writer of bit 3 was found (I) | C |
| w`[mu+8]` | the views the model is in; the engine tests it against the view mask V+0x3b2c | below | C |
| b`[[mu+0x38]+0x31]` | the material set's view byte, tested against V+0x3b39 | U | U |
| h`[mu+0x24]`, `[mu+0x30]` | the visible shape items | `model_unit_shape_item_set` 0x8051dd50, `model_visible_shapes_rebuild_a` 0x80517350 / `_b` 0x80517620 keep the items whose vfunc +0x20 returns bit 0, then set h`[mu+0x12]` bit 9. Slot +0x1c8 (`model_unit_shape_visible_set` 0x835b61f0) writes bit i of `[mu+0xe8]` and, on a change, calls `[mu+0x148]`(mu+0xd8). Slot +0x90 (`model_unit_bone_visible_set` 0x835b5810) does the same for `[mu+0xe0]` and `[mu+0x140]`. Defaults from the resource (+0x1b8 / +0x1c0) | C for the writers; that the rebuilds are the callbacks is I; what item vfunc +0x20 reads is U |
| Instance record h I+0x86 bit 0, w I+0x70 | the instance is drawn, and in which views | `instance_array_alloc` 0x80ed7770: +0x86 = 0x43, +0x70 = ~0. The model component (below). Pre-actor instances: [pre-actor](../pre-actor.md) "the record's draw bit" | C |
| b`[SI+0x2c+pass]` | a shape item's pass slot (0xff: not in that pass) | `model_unit_shape_item_set` copies the record's bytes (0x8051ddf8..0x8051de6c). Slot +0x1e0, `model_unit_material_pass_slot_set` 0x8051a450 (mu, material, pass, value), rewrites it for each item of that material (0x8051a488) | C |
| h`[SI+0x5c]` | a shape item's instance count | slot +0x260 (`model_unit_items_instance_count_set` 0x835ba170) on every item (0x835ba1b0) | C; U for the effect of 0 |

No test that drops a model by distance or DisplayRadius was found: the LOD table only picks a LOD (U for the instance
LOD pick `f_836b82e0`).

**The walk lists (C).** No pass over `[L+0x3218]` fills them, and none culls by distance, radius or view on the way
in. `model_group_walk_list_add` 0x803f2d60 (g):

1. Returns unless (b g+0x241 & 3) = 0, w`[g+0x20]` > 0 and b`[[g+0x60]+0x3200]` bit 0 is set.
2. Picks list k = b g+0x24a: count at S+0x3240+0x10·k, capacity +0x3244, array +0x3248, S = `[g+0x60]`.
3. Increments the count atomically, stores g if the count was below the capacity, and sets g+0x241 bit 1 even when
   the list is full.

Its callers are game logic. The stores of g into the list, in the nine functions that load the capacity +0x3244, are
0x803f2db0, 0x800d02e8, 0x800d12dc, 0x80224e60, 0x8034ed18, 0x80409d90, 0x8042a6dc, 0x8052436c, 0x82c49150 and
0x8325d660 (C-run: this set is complete).

- `actor_model_calc` 0x800cdbe0, from `actor_baseproc_post_phys_job` (+0x488), `actor_player_calc` (+0xdec) and the
  pointer 0x84b45fc8. It adds inline the model groups of the holder list `[[actor+0x270]+0x1d0]` (count +0x20,
  entries `[+0x28]` of stride 0x28, entry +0 the group) whose byte +8 is 1 (0x800d0234..0x800d02ec,
  0x800d1230..0x800d12d8). Who writes byte +8 is U.
- Other inlined copies: `f_80224c80` (from `f_82c20a40`), `f_80406b80`, `f_804295a0`, `f_805242e0`, `f_82c490c0`
  (pointer 0x84b46028) and `f_8325c580`. The copy at 0x8034ed08 is in `dynres_a` (below).
- `model_group_walk_list_add` itself, from `f_8007a490` (the job scheduler's system model `[obj+0x840]`),
  `f_803f2f60`, `f_804a0c80`, `f_836c0470`, `f_836cd490`, `f_836d49d0`, `f_83af4330` and `f_83b4b5a0`.

An actor that does not run its post-physics model calc adds nothing. `job_list_reset` either empties the three lists
each frame (the branch with (a1 & [L+0x3b14]) bit 0 clear, 0x80671bc0) or keeps them and prunes them
(`scene_group_lists_prune` 0x80671eb0); which branch runs in play is U.

**The list index b g+0x24a (C).** Resetting a group writes (b g+0x240 >> 5) & 2 (`actor_preactor_render_update`
0x83b0c068, `f_804295a0`, `f_831e1e80`, `f_835ae810`). Adding a node writes 2 when g+0x240 bit 6 is set, 1 when the
node count is now ≥ 2, and leaves it otherwise (`cull_group_node_add` 0x80ddc43c, `f_8051b820` 0x8051bb04,
`f_835ae9b0` 0x835aeafc). So list 0 holds the one-node groups, list 1 the groups with two or more nodes, and list 2
the bit-6 groups. `job_calc_runner` walks lists 1 and 0 only.

**List 2 (C unless marked).** `dynres_a` adds the scene's own group `[L+0x3300]` every frame with an inlined add
(0x8034ecc4..0x8034ed24); the add is skipped when bit 13 of w`[[[L+0x38]+8]]` differs from w21 bit 0
(0x8034ecac..0x8034ecc0; w21 is not traced). `job_list_build_b` 0x80c7dbb0 ORs 0x40 into that group's +0x240, sets
its +0x24a to 2 and gives it the one node L+0x3b88, the vfx3 placement array (I: the effects group). No reader was
found; `job_list_reset` clears the count (0x80671bcc). I: list 2 is a request that nothing walks, and the effects node
is drawn by the vfx system. hr does not draw list 2.

**View bit 0 of w`[mu+8]`.** The main view's bit. w`[mu+8]` is 0xffffffff at construction (`model_unit_construct`
0x811c9fe0, 0x811ca064). Its writers (C for the stores):

- **The model component.** `model_component_visibility_apply` 0x82e7a9d0 writes −(shown) for each ModelUnit entry
  (0x82e7a9ec), only when comp+0xa0 bit 3 is set, and bit 0 of every instance entry (0x82e7aa3c, 0x82e7aa54).
  `model_component_entry_visible_set` 0x82e7b110 does the same for one entry (0x82e7b1a0). The component's vtable
  0x84b6cd00: +0x68 `model_component_show` 0x82e7aae0 clears comp+0xa4 bits 0 and 1; +0x78 / +0x80 set bits 1 / 2
  (`model_component_hide_a` 0x82e7aa80, `_b` 0x82e7aaa0); +0x88 clears bit 2 (`model_component_unhide_b`
  0x82e7aac0). Each then calls `model_component_visibility_apply`(comp, comp+0xa4 == 0).
  `model_component_models_build` clears bit 0 on the component's instance records (0x82e794d0) and sets comp+0xa4
  bit 0 and comp+0xa0 bit 3 (0x82e79560, 0x82e79564).
- **The actor's draw state.** `actor_model_state_update` 0x800d43d0 (a0 = D, the actor's draw state, D+0x18 the
  actor; D = `[[actor+0x270]+0x260]` is I), from `actor_model_calc` (+0x130, +0x218) and `f_80406b80`. When D+0x120
  bit 11 is set, it writes bit 0 = b D+0xe5 bit 0 for each unit of the holder's main group (`[[actor+0x270]+8]`
  vfunc +0x7c0; units `[g+0x18]` of stride 0x38, count min(w g+0x10, h g+0x248); 0x800d6bdc..0x800d6c04 clear,
  0x800d8db0 set) and of every group of the holder list (0x800d6f9c..0x800d6fc4, 0x800d6fd8), then clears bit 11 and
  sets D+0x124 bit 9 (0x800d6c30). The stores are 0x800d6c00, 0x800d6fc0 (clear), 0x800d8dc0, 0x800d6fe8 (set). D+0xe5
  is game logic: `model_draw_state_visible_set` 0x82e3d280 (D, b) stores b & 1 and sets D+0x120 bit 11 on change
  (called with 0 by actor-logic vfuncs at 0x84b75208, 0x84b75220, 0x849f3420, 0x849a2ca8, 0x849a1000 (Item_Bomb,
  Item_Bombchu) and by `f_8306f750` (ShootableArrow, Chemical); with 1 by the vfunc at 0x849f3430);
  `model_draw_state_reset` 0x8088e1f0 sets 1 (0x8088e52c, 16 callers); `f_82eaa470`, `f_82eaab40` and `f_8306f130`
  store 0 with the dirty bit; and the link copy from `[[A'+0x270]+0x260]`+0xe5 (0x800d5604..0x800d5634) when that
  state's +0x125 bit 1, or D+0x120 bit 12, or D+0x128 bit 13 is set.
- **DuplicatedModel.** `duplicated_model_setup` 0x82e0b9d0 (vtable slot 0x84b68b30; comp+0x18 the actor, comp+0x10
  the parameter holder) builds the "%s_Child%d" child models and reads "DuplicatedModel_OverwriteModelNum". At
  0x82e0c518..0x82e0c588 it clears bit 0 for every unit of the actor's main group `[[[actor+0x270]+8]+0x18]`, after
  the `[model]+0xf8` vfunc check against `g_84cd9d58`. It skips the clear only when the resolved parameter's byte
  +0x60 is 1 and the child count w`[comp+0x20]` (set at 0x82e0bf0c) is ≥ 1. The clear at 0x82e0c584: x10 the unit,
  x11 the word, `[x19+0x18]` the actor. So a DuplicatedModel actor hides its parent model in the main view and draws
  the children.
- **Placement unit sets.** `f_804295a0` walks a placement unit set (units `[[set+0x140]+8·i]`, i < w`[set+0x100]`)
  and copies bit 0 of the unit's instance record h`[rec+0x86]` into bit 0 of w`[mu+8]` (0x80429b44..0x80429b58); a
  second copy does the same at 0x80429cf0. Store: x24 = mu, w9 = the word. This is the writer for
  Land_LonLon_Carriage_A_01 (C-run).
- **Linked units.** `actor_link_unit_view_bit0` 0x800d4120 (x1 = A), from `actor_model_calc` (0x800ce478,
  0x800ce9f4) with A = `[actor+0x3d8]` and 16 other sites. In `actor_model_calc` it runs when actor w+0x4a8 bit 0 is
  set, A+0x98 bit 13 is set, actor w+0x2c is not in 7..11 and actor w+0x30 bit 16 is clear; just before, it clears
  A+0x98 bit 11 atomically (`ldclr` 0x800ce45c, 0x800ce9d8). v = (w`[A+0x98]` & 0x800f83) == 0x800
  (0x800d4134..0x800d4164). For each link L of `[A+0x70]` and `[A+0x78]` with `[L]` == A, mu =
  `f_80359200`(`[A+0x68]`); it writes h`[[L+8]+0x86]` bit 0 = v. When mu+0x48 is 0, bit 0 of w`[mu+8]` becomes v,
  stored only on change (0x800d42dc..0x800d42f8, 0x800d4300..0x800d431c); when instanced, bit 0 is set only when v =
  1 (0x800d4324, 0x800d432c). What A is and who sets its bit 11 are U.
- **Other candidates.** `f_83379c40` (from `f_80dff110`, `f_83379ba0`) and `f_82965d20` (from `f_82965cb0`,
  `f_829660d0`): bit 0 of w`[[obj+0x68]+8]` = the argument (0x83379c90, 0x82965d68). `f_831e1cc0` (from
  `f_804a0c80`): bit 0 of w`[x8+8]` from a per-entry value (0x831e1da8). The objects are U.

Only bit 0, the main view, is written by these; the main view's mask is `STOPGAP(main-view-mask)`.

**Calls that are not visibility (C unless marked).** Slot +0x128, `model_unit_material_param_set` 0x80513400 (value,
mu, material m, param), writes a 32-bit value into the material copy `[mu+0x108]` + 0x80·m (or `[[mu+0x110]+8m]`)
at `[copy+0x48]` + h`[param+0x10]`; it sets the parameter's dirty bit in `[copy+0x10]` and copy+0x2c bit 0, and
resets the copy bits of h`[mu+0x14]`. Slot +0xf8, `model_unit_material_bool_set` 0x835b5a50, is the same for a
boolean. Slot +0x198 (`f_80520880`) clamps an index against the material's parameter record (`f_805203a0`); the part
read writes no visibility field (I). Slot +0x240 sets SI+0x58 bit 3, a bit of the state key (the cull face). The
model component's per-frame calc makes these calls whether the model is drawn or not (I).

## LOD inputs

The instance LOD choice (`f_836b82e0`, [foliage](../foliage.md) "Recipe: the spruce trees' crowns") reads words
that no game-logic call hands over; `STOPGAP(lod-table)` takes them as they stand when the LOD writer runs.

- **The unit's Q words.** At the entry of `model_lod_table_write` 0x80516d50 (M, mu): Q = `[[mu+0x78]+0x18]`, its
  +0x38, +0x3c, b+0x84, the kind b+0x87 and +0x88. The writer runs at the end of `model_instance_setup` and after
  `model_probe_point_update`. The writers of Q+0x38, +0x3c, +0x84, +0x87 and Q+0x88 bit 5 are not found.
- **Q+0x40 / +0x44.** The placement's `GameModelController_LodStartDistCoef` / `_LodMaxLevelDistScale`, stored by
  `shape_block_lod_seed_write` (`stp` at 0x800a97e8: x26 the unit, x20 Q; the values w19 / w27).
- **The owner's words.** `[mu+0x88]` read at the same entry: w+0xe20, w+0xe30, b+0xe36, f+0xd84..+0xd90; and
  ModelLodParam MaxLevelDistScale.
- **The shape seed** (c4 +0x34): murmur3 of the placement's banc Hash. `f_805cf0e0` writes it at banc load.
- A model without an instance set gets the same LOD rule from its model-level record in `cull_cpu_shapes`:
  rec+0x60 = v.z of the model's sphere `[model+0x60]` (0x8009dec4..0x8009def0), and the rule runs inline after it
  (0x8009e000.., the same owner test against `g_84caa3e0` / `g_84caa3e8`).

## The interface hr implements

**The inlined slots.** Thirty slots have a default-pointer table at 0x84ca3078: an entry holds the slot's default
function, and a caller that devirtualised the slot loads the entry, compares it with the object's slot, and runs its
inlined copy only when they are equal (C: every copy is guarded by that compare, for example 0x802d0b28). The code
references to each entry are therefore the inlined sites: 227 in all. "Game" means the game's range
(0x82200000..0x83480000) or a hot function only the game's vtables or callers name; "?" marks a hot function classed
by its callers.

| Slot | Default | What | Sites, functions | Where |
|---|---|---|---|---|
| +0x298 | `model_world_matrix_set` | world matrix (set) | 4 in 4 | game 1, game? 2 (`f_8018dba0`, `f_802cf7f0`), engine::? 1 (`f_802d0a70`) |
| +0x50 | `f_835b6280` | bone local matrix and scale (set) | 28 in 14 | game 8, game? 4, engine:: 2 |
| +0x60 | `f_835b6360` | bone local scale (set) | 1 in 1 | game? 1 |
| +0x70 | `f_835b63a0` | bone world matrix (set) | 3 in 3 | havok? 1, engine:: 2 |
| +0x128 | `f_80513400` | material float parameter (set) | 2 in 2 | game-gfx 2 |
| +0x158 | `f_835b5f60` | material vec4 parameter (set) | 3 in 1 | game? 1 |
| +0x198 | `f_80520880` | material float parameter by component (set) | 1 in 1 | game? 1 |
| +0x78 | `f_803a1360` | bone world matrix (read) | 26 in 18 | game 9, gsys 5, havok 2, engine:: 1, unclassed 1 |
| +0x68, +0x98, +0xa0, +0x1e8, +0x1f0, +0x30, +0x40, +0x48 and 14 more | | reads and queries | 159 | mixed |

Slots with inlined copies in game-side functions: +0x50 (8 game functions), +0x68 (3), +0x70 (1), +0x48 (1), +0x1e8
(2), +0x1f0 (2 game, 2 game-gfx), +0x290 (1 game, 1 game-gfx), and in the game's gfx module +0xc8, +0xe0, +0x128 and
+0x2e8. The other 111 functions with copies are in the hot region and are not classed.

The other setters (+0x58, +0x80, +0x90, +0xb8, +0xf8, the material setters +0x108..+0x188 except +0x128 and +0x158,
and +0x1c8) have no default-table entry and no direct callers: every call is virtual.

**One mechanism for all.** An object whose slot holds anything but the default fails every guard, so every caller
takes the virtual call. hr's own ModelUnit has its own vtable, so all 30 guards fail and every caller calls hr, with no
patch at any of the 227 sites and no write to the image's read-only data. Code pointers in this runtime are host
function pointers, so a slot can hold a host function directly (C-run: +0x298 and +0x50 calls from the guarded
callers reach a replaced slot). Two costs remain:

- The inlined read paths become virtual calls (+0x78 in 18 functions, +0x1e8 and +0x1f0 at 30 sites each).
- Fields that game code reads directly, without a slot, must stay where they are (below). That count is still open.

The setter slots: +0x50, +0x58, +0x60, +0x70, +0x80 (hands out the bone's world matrix for writing), +0x90, +0xb8,
+0xf8, +0x108..+0x198 (the material parameter setters), +0x1a0 (reset a material's parameters), +0x1a8 (copy them from
another model), +0x1c8, +0x298.

**The layout the inlined copies freeze.** An implementation behind the same interface must keep these fields where
they are, or install non-default slot pointers so that the callers take the virtual call.

| Field | Meaning |
|---|---|
| `[mu+0xf8]` = SK | the skeleton object: `[SK+0]` the bfres skeleton (bones of 0x58 at `[+0x10]`; bone count h`[[SK+0]+0x38]`, vfunc +0x30), `[SK+0x18]` the local records (0x60 a bone: flags +0, scale +0x10, 3×4 +0x20), `[SK+0x20]` the world matrices (0x40 a bone, columns) |
| h`[mu+0x12]` | dirty bits: 0x100 a local pose changed, 0x280 a world matrix or the root changed |
| h`[mu+0x14]` | the block copy bits (low two: current) |
| `[mu+0x48]` | the instance set of an instanced model |
| `[mu+0xe0]`, mu+0x140 | bone visibility bits and the change callback |
| h`[mu+0xf4]`, `[mu+0x158]` | the shape items |
| `[mu+0x100]`, `[mu+0x108]`, `[mu+0x110]` | shapes (0x70), materials (0x80), the material remap |
| mu+0x2d0..+0x2e8, h`[mu+0x2fc]` | the world cell offset and its flags (`model_world_matrix_set`) |

## Open questions

- The callers of the pose setters (who animates), and who requests the stage C apply (g+0x241 bit 2).
- Who binds and drives the material animation object `[mu+0x168]` beyond the auto-play set.
- Whether stage C setters run before or after the world pass.
- The calculator bones of Npc_Navi, Enemy_Peahat and Enemy_ReDead.
- The writer of the holder entry's byte +8, and of the material set's view byte `[[mu+0x38]+0x31]`.
