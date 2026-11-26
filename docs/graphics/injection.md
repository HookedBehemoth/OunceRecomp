# Renderer injection: where our renderer enters the game

The rewrite replaces the game's whole render stack: the code that loads, manages, culls, draws and reads back
graphics resources. The seam is therefore where game logic (actors, components, the scene and weather managers, UI
logic) meets the graphics engine (agl, gsys, the game's gfx module), not a point inside the engine's frame. From "an
actor has a model in this state" downward, everything is ours: visibility and occlusion culling, LOD choice, list
building and sorting, every uniform block, the pass order, the draws and the readbacks.

This page maps that boundary, sizes it, and gives the designs it allows. An earlier version recommended cutting at
the engine's pass pipeline and reading its draw lists; that design is rejected. Its material is kept at the end as a
reference for comparing against the game.

Everything here is static reverse engineering of `games/oot`. Marks: **C** = read in the code at the address given;
**C-run** = measured in an earlier run and cited; **I** = inferred; **U** = unknown. Function names are labels from
`games/oot/labels.txt`; `f_<addr>` has no label. `[x]` is the qword at x; h, w and b are 2, 4 and 1 bytes. The
working notes are in `work/handover/re-injection.md`.

## Summary

- **Game logic reaches the engine through objects, not calls.** Reliably-game code calls about 20 to 24 known engine
  functions directly, and on the order of 100 to 300 by extrapolation (I). The boundary is carried by virtual
  interfaces: about 28 engine base classes have game-side subclasses, and game code holds engine objects and calls
  their virtuals.
- **The model object is gsys's ModelUnit:** one class with 102 virtual slots and two game subclasses that override 2
  and 4 of them. An actor hands its models a world matrix and scale, per-bone poses, bone and material visibility,
  and per-material parameters through that interface.
- **Poses are game output.** The animation system writes each bone's local matrix (or world matrix) through five
  ModelUnit virtuals. The engine only derives the world matrices and the palette. This is the hand-over we want.
- **Part of the interface is inlined.** 30 ModelUnit virtuals have inlined copies in their callers (at least 25
  game-side functions, 111 unclassed hot functions). Those copies freeze the offsets they touch.
- **The designs:** B1 puts our implementation behind ModelUnit and the other subclassed interfaces, keeping the
  object layouts the inlined copies need. B2 cuts at the actor's model component. B1 is the main candidate; B2 is the
  fallback where an interface is too inlined. See [Designs at this seam](#designs-at-this-seam).

## How engine and game code are told apart

The image has no type names and no symbol names for the game. Two layout facts delimit the libraries (C, from the
strings each function references and from the vtables' contents):

- **Cold code is in link order above 0x81240000.** Below it, about half of the code is a profile-ordered hot region
  where game and engine functions are mixed.

  | Range | Library |
  |---|---|
  | 0x80020000..0x81240000 | hot code of every library, mixed |
  | 0x81240000..0x814f8000 | Vfx3 |
  | 0x81500000..0x81670000 | NintendoWare ui, text shaping |
  | 0x81680000..0x82100000, 0x83800000..0x83a80000 | Havok, phive |
  | 0x82200000..0x83480000 | game (the game's gfx module at 0x83180000..0x83200000) |
  | 0x834bb000..0x836d0000 | agl and gsys |
  | 0x83ac0000..0x83c66200 | the engine:: module framework (actor base, components, ModuleSystem) |

- **The vtables are in link order with no mixing:** Vfx3 from 0x84880000, ui from 0x84890000, Havok to 0x84940000,
  game 0x84940000..0x84c10000, agl and gsys about 0x84c16000..0x84c40000, the engine:: module
  0x84c70000..0x84ca0000 (20,201 pointer runs, classed by the cold functions each holds).

A hot function is classed when only one library's vtables name it. A hot function that no vtable names cannot be
classed, so every count below that involves hot non-virtual code is an estimate. "Engine" here is agl and gsys:
7,575 cold functions plus 435 hot ones known through engine vtables. The game's gfx module (render-side glue such as
`gfx_system_init`, `scene_resolution_update`, `fluid_sim_gate`) also stops running; it is counted separately because
its address range holds parameter classes too.

## The surface in numbers

| Measure | Value | Mark |
|---|---|---|
| Direct calls, reliably-game code into reliably-engine code | 39 caller-callee pairs, 20 entry points | C for the pairs; a lower bound |
| Labelled hot engine functions that game code calls directly | 24 of 527 | C |
| Direct entry points, extrapolated to unlabelled hot engine code | 100 to 300 | I |
| Upper bound: unclassed hot functions that game code calls | 3,257 (most are the game's own) | C |
| Direct calls from the engine into game code | 167 pairs, 29 targets | C for the pairs |
| Engine base classes with game-side subclasses | 28, with about 150 subclass vtables | C for the count; roles below |
| ModelUnit virtual slots | 102; game subclasses override 2 (0x84b41960) and 4 (0x84c772e0) | C |
| ModelUnit virtuals with inlined copies | 30 (default table 0x84ca3078..0x84ca3160) | C |
| Functions holding such copies | 111 hot (unclassed), 18 game, 7 game-gfx, 3 engine | C |
| Direct field accesses to ModelUnit objects from game code | not countable statically (no types; the offsets are shared with other classes) | U: needs the run below |

The known direct entry points, by area:

| Area | Functions |
|---|---|
| Textures | `texres_request`, `texres_load_file`, `texres_init`, `texres_handle_release`, `texdata_make_alias`, `texdata_init_from_desc_b`, `texdata_init_jpg`, `texdata_cache_reject_per_frame`, `texheap_compaction_job_num`, `agl_texture_heap_create`, `gfx_res_texture_file` |
| Models | `model_resource_setup` 0x804558a0 |
| Drawing by game code itself | `draw_state_blend`, `draw_viewport_scissor`, `draw_texture_handle`, `shader_program_bind`, `dta_alloc`, `vbuf_dynamic_map` |
| Blocks | `ubo_object_init`, `ubo_object_set_copy`, `ubo_object_block_alloc_b` |
| Memory, terrain, resolution | `gfx_memory_pool_init`; `tera_ground_node_test`; `dynres_state_forward` |

The "drawing by game code itself" row matters: some game-side classes record draws of their own through engine
helpers (the foliage and terrain drawers, debug and 2D drawers). Those classes are part of the render stack even
though they sit in the game's address range.

### The subclassed engine classes

The image has no RTTI names, so a class is named only where a string or a known function identifies it.

| Base vtable | Slots | Game subclasses | What it is | Ours? |
|---|---|---|---|---|
| 0x84c28cc8 | 102 | 2 | gsys ModelUnit (strings "ModelUnitNum", "ModelUnitQueueCallback:%s") | rendering: ours |
| 0x84c29358 | 97 | 5 (first 0x84b44a90, 98 slots, in the foliage module) | a second implementation of the ModelUnit interface whose slots are stubs in the foliage module's code (0x82c22b00..0x82c22e30, 16 bytes apart): the foliage's models are ModelUnits without a skeleton | rendering: ours |
| 0x84c27760 | 18 | 1 ("Layer2D") | the agl layer base (holds `pass_pause_texture`) | rendering: ours; the 2D layer attaches here |
| 0x84c2bb18 | 3 | 3 | the layer draw-method delegate (`layer_3d_delegate_invoke`) | rendering: ours |
| 0x84c20b58, 0x84c2a290 | 29, 33 | 1 each, in the game's gfx module | the agl and gsys root objects (strings "agl", "gsys") | rendering: ours |
| 0x84c24f38 | 17 | 2 ("gsys__ModelSceneShadowParam") | a parameter-set base | resource: read by us |
| 0x84c1f440, 0x84c20c90, 0x84c1b150 | 18, 18, 13 | 5, 1, 1 | parameter and xml objects ("type", "name", "value"; "agl::Debug::xml") | framework: stays |
| 0x84c36a18 | 22 | 2 (ModuleSystem) | the task base | framework: stays |
| 0x84c1acb8 | 30 | 3 | the sead heap | framework: stays |
| 0x84c1a998 | 20 | 32 game tables | pp::TableBase | framework: stays |
| 0x84c289b0 | 5 | 10 (one is `phys_cloth_step_job`) | a job base | framework: stays |
| 0x84c2e3d0, 0x84c1fc68, 0x84c36af8, 0x84c29008, 0x84c2bb68, 0x84c28ae8 | 8, 3, 3, 3, 3, 3 | 33, 23, 5, 2, 1, 1 | small callback classes | U |
| 0x84c288a0 | 6 | 2 | the model group (`model_group_create`) | rendering: ours |
| 0x84c23778, 0x84c23970, 0x84c206f8, 0x84c3d7d8, 0x84c1b080, 0x84c20990, 0x84c2e420 | 11, 37, 6, 9, 11, 9, 16 | 3, 3, 2, 2, 1, 1, 1 | not identified | U |

Three more bases in the same address range have 219, 389 and 1,432 game subclasses each. They are generic framework
bases (I, by their size), not graphics, and are left out of the 28.

## The actor to model boundary

### The objects

| Object | Where | Role |
|---|---|---|
| The actor | game | holds its model holder at +0x270 |
| The model holder H | `[actor+0x270]` | H+8 is a component; its vfunc +0xf8 (default: `[c+0x18]`) gives the model group (0x83b87f00) |
| The model group U | the result above; an engine class (vtable 0x84c288a0, 0x258 bytes), made by `model_group_create` 0x809dcd00 | the group's world 3×4 at U+0x1f8..+0x227 (identity at creation), scale factors at U+0x228 and U+0x234 (three floats each, multiplied), flag bytes at U+0x240..+0x242 (bit 0 of +0x240: the matrix changed), its nodes: 0x38 bytes each at `[U+0x18]` (count w U+0x10), pointer arrays at `[U+0x28]` (by index) and `[U+0x38]` (count w U+0x30) |
| A node | `[[U+0x38]` + 8·i] | +0 the ModelUnit, h +0x18 the parent's index, h +0x1a the parent's bone, h +0x1c its own index, b +0x1e flags (bit 0: normalise the parent's axes, I; bit 4: placed by the group) |
| The ModelUnit | gsys | the model: shapes, materials, skeleton, flags |
| The model component | game, vtable 0x84b6cd00 | builds the models and instances of an actor (`model_component_models_build` 0x82e78ec0) and updates per-actor material parameters (`model_component_calc` 0x82dfa8a0) |

The model group is also the unit of the engine's population lists: the scene's groups at `[L+0x3258]` are these objects
(`diag_trace.c` `diag_walk_frame` reads g+0x240, g+0x241 and the chains at `[g+0x28]`), and `cull_group_node_add` adds a
ModelUnit to one.

### Model lifetime

| Step | Entry point | Callers | Mark |
|---|---|---|---|
| Load the model file | `model_resource_setup` 0x804558a0 | 5: `f_80457d50`, `f_80c54950`, `f_80ea5e00`, `f_8359ee30`, `f_83bb56e0` | C |
| Create a model group | `model_group_create` 0x809dcd00 (x1 a config: w +0 the node count, bytes +9, +10, +0xb, +0x19 into the flags; x2 a heap) | 14: `model_component_models_build`, `actor_preactor_model_build`, `f_82e0b9d0`, `f_83b36330` (the bake models), `f_83b49e00`, `f_83b581a0`, `f_80ed6f00` (the pre-actor manager), `cull_gpu_objects_create`, `job_list_build_b`, `f_836c03e0`, `f_80c56600`, `f_809dc6a0`, `f_809dcc60`, `f_809dd2f0` | C |
| Create a ModelUnit | the caller allocates 0x308 bytes and constructs it inline, then calls `model_unit_init` 0x8051c740 (x0 the ModelUnit; x1 an init record: `[x1+0]` the bfres model of the relocated file, w +8, w +0xc a copy count, b +0x1b a flag; x2 a heap record) | 8: `model_component_models_build` (0x82e7a004), `actor_preactor_model_build`, `scene_stages_init`, `job_list_build_b`, `f_8051b820`, `f_809dc6a0`, `f_80df0000`, `f_831df1f0` | C |
| Finish a ModelUnit | `model_instance_setup` 0x805134c0 (x1 the ModelUnit; x0 unused by the head): the actor-info flags, material options and variant flags. It runs after `cull_group_node_add` in the model component (0x82e7a1f8, 0x82e7a26c) | 4: `model_component_models_build`, `f_805134a0`, `f_80516bf0`, `f_831ef730` | C |
| Add a ModelUnit to a group | `cull_group_node_add` 0x80ddc350 | 10 | C |
| Put a group into a scene (show) | `f_80809e00`(scene, group) through `f_80809cb0`(group) when `[group+0x60]` (the scene) is set: each ModelUnit's vfunc +0x268(mu, scene); group +0x244 = w`[scene+0x3bfc]` | `f_80809cb0`: 18 callers, among them `model_component_models_build`, `actor_preactor_render_update`, `f_82e0b9d0`, `f_83b36330` | C |
| Take a group out of its scene (hide) | `f_80809a60`(scene, group): removes it from `[scene+0x3218]` (count +0x3210) under the mutexes scene+0x3b98 and +0x3220, tells the listeners `[scene+0x178]` (vfunc +0x20) and the hook dispatcher; then `[group+0x60]` = 0 and `f_80809cb0` calls each ModelUnit's vfunc +0x270(mu, 0), which sets w`[mu+0xb0]` = −1 (`f_8366c1b0`) | `f_80809a60`: 17 callers | C |
| Destroy a group | its vfunc +0x20 / +0x28 (`f_80809780`, `f_80809750`): unregisters from R (`f_80809b70`), leaves the scene, then per node the ModelUnit's vfunc +0x290 and, when the node's flag bit 1 is set (the group owns it: `cull_group_node_add`'s w2 bit 0), its deleting destructor (vfunc +0x18) | virtual | C |
| Destroy a ModelUnit | vfunc +0x10 / +0x18 (`f_80517880`, `f_80517850`; 0x308 bytes): unlinks from its resource's list under the resource's mutex (+0x3f8) | virtual | C |
| Finer visibility | bone bits (vfunc +0x90), shape bits `[mu+0xe8]` (vfunc +0x1c8 `f_835b61f0`, +0x1d0), material bits (vfunc +0xf8), a per-item flag (vfunc +0x240 `f_835b6bf0`, +0x248) | virtual | C |

The actor's model component starts from its ModelInfo data: `f_8002f7a0` (7,008 instructions; strings
"ModelComponent", "Model/%s.%s.bfres") reads it and requests the files. The steps between that function and
`model_component_models_build` are not read. For B1's first stage, `model_group_create`, `model_unit_init` and
`cull_group_node_add` are the hook points:
every model group and ModelUnit in the game passes through them (C for the callers listed).

### What game logic hands over each frame

| Input | Entry point | Mark |
|---|---|---|
| The unit's world matrix | `f_83b87e90` (engine:: module) copies the actor body's 3×4 (body +0x1d0..+0x1ff) into U+0x1f8, sets the dirty bit and calls `f_802d0a70` (0x83b87fd8..0x83b88004). Other callers of `f_802d0a70`: `f_8018dba0` (the player's large calc), `f_809f7220`, `f_8268f960`, `f_82ee0270` | C |
| The world matrix of each ModelUnit | `f_802d0a70`: for a root node, ModelUnit vfunc +0x298 (`model_world_matrix_set`) with U+0x1f8 and the scale; for an attached node, the parent's bone matrix (parent vfunc +0x78) first | C |
| A bone's local matrix | ModelUnit vfunc +0x50 (`f_835b6280`) and +0x58 (`f_835b6300`): the 3×4 into the bone's local record +0x20; sets h`[mu+0x12]` bit 8 | C |
| A bone's local scale | vfunc +0x60 (`f_835b6360`): three floats into the record +0x10 | C |
| A bone's world matrix, written directly | vfunc +0x70 (`f_835b63a0`): sets bits 0x280 of h`[mu+0x12]`; vfunc +0x80 (`f_835b6470`) returns the bone's world matrix for writing and sets h`[mu+0x2fc]` bit 2 | C |
| Reset a bone to the bind pose | vfunc +0xb8 (`f_835b6490`) | C |
| Bone visibility | vfunc +0x90 (`f_835b5810`): a bit array at `[mu+0xe0]`, a callback at mu+0x140 on change | C |
| Material (shape) visibility | vfunc +0xf8 (`f_835b5a50`): by material and render-info index; marks the material dirty | C |
| Per-material parameters by index | ModelUnit vfuncs +0x100..+0x180: eight get / set pairs (material, parameter index, value), one pair per value type (`f_835b5af0`..`f_835b6140`); a set marks the block copies dirty in h`[mu+0x14]`. Vfuncs +0x188 / +0x190 take three more arguments (not read) | C |
| Per-material parameters | `f_809856a0`(value, material, parameter id), called per actor by `model_component_calc` for the wind ratio and intensity (0x82dfc08c..0x82dfc2c8) | C for these two; the general setter set is U |
| Material, texture-pattern and visibility animation | the ModelUnit advances an animation object held at `[mu+0x168]` by the scene's step in vfunc +0x2a0 (`f_835b6d70`); who binds it and sets its frame is U | C for the advance |
| Instances of an instanced model | `model_component_models_build` writes the instance records ([shadows](shadows.md) "Instanced models"); `actor_preactor_render_update` 0x83b0a9e0 does it for pre-actor placements ([pre-actor](pre-actor.md)) | C |
| Registration for drawing | `cull_group_node_add` 0x80ddc350 (group, ModelUnit, ...) | C |
| Per-unit flags from the actor's data | `model_unit_actor_info_flags` 0x80511b90: IsBakeCaster, IsFarActor, IsForceEnableStaticDepthShadow into the unit's +0x88 | C |
| Creation | `model_resource_setup` 0x804558a0 (the resource), `model_instance_setup` 0x805134c0 (a ModelUnit from it, with the material option overrides), from the model component and `actor_preactor_model_build` 0x83b08450 | C for the functions; the call sequence is not read |

**Who animates.** The pose setters are called from outside agl and gsys: the animation components' strings
(`engine__component__ASOptimizeBone`, `ASInfoAutoPlaySkeletals`) are in the engine:: module, the bone modifiers
(`phive__BoneModifierSet`, the IK solvers) in phive, and the player's calc `f_8018dba0` names "BoneModifier" and
"BoneModifierPostIK" (C for the strings; that these are the callers of the setters is I). The engine's part is the
world-matrix pass over the skeleton and the palette.

### What game logic reads back from a ModelUnit

| Query | Entry point | Mark |
|---|---|---|
| A bone's world matrix (attachments, held items, effects) | vfunc +0x78 (`f_803a1360`): `[[mu+0xf8]+0x20]` + 0x40·bone, with the cell offset added back when h`[mu+0x2fc]` bit 8 is set. Inlined in 17 hot functions | C |
| A bone's local matrix and scale | vfunc +0x68 (`f_80923230`) | C |
| A bone's index by name, a bone's name, its parent | vfunc +0xd0 (`f_835b5880`), +0xd8 (`f_835b5970`), +0xa0 (`f_809229f0`): read from the bfres skeleton | C |
| Bone and material visibility | vfunc +0x98 (`f_835b5860`), +0xf0 (`f_835b5a00`) | C |
| Shape items | vfunc +0x1e8 (count, h`[mu+0xf4]`), +0x1f0 (`[[mu+0x158]` + 8·k]) | C |
| Bounds | vfunc +0x2f0 (`f_80ba37a0`, 3,444 instructions): fills a min / max box for the model; its callers are not read | C for the slot |
| On-screen and occluded state | no ModelUnit slot found for it among the slots read: U. "What game logic needs from the renderer" lists the occlusion query node game logic uses | U |

### The ModelUnit layout the inlined copies freeze

Thirty slots have a default-pointer table: a caller compares the object's slot with the default and, when equal,
runs an inlined copy. An implementation behind the same interface must keep these fields where they are, or
install non-default slot pointers so that the callers take the virtual call instead (C: every copy is guarded by
that compare, for example 0x802d0b28).

| Field | Meaning |
|---|---|
| `[mu+0xf8]` = SK | the skeleton object: `[SK+0]` the bfres skeleton (bones of 0x58 at `[+0x10]`), `[SK+0x18]` the local records (0x60 a bone: flags +0, scale +0x10, 3×4 +0x20), `[SK+0x20]` the world matrices (0x40 a bone, columns) |
| h`[mu+0x12]` | dirty bits: 0x100 a local pose changed, 0x280 a world matrix or the root changed |
| h`[mu+0x14]` | the block copy bits (low two: current) |
| `[mu+0x48]` | the instance set of an instanced model |
| `[mu+0xe0]`, mu+0x140 | bone visibility bits and the change callback |
| h`[mu+0xf4]`, `[mu+0x158]` | the shape items |
| `[mu+0x100]`, `[mu+0x108]`, `[mu+0x110]` | shapes (0x70), materials (0x80), the material remap |
| mu+0x2d0..+0x2e8, h`[mu+0x2fc]` | the world cell offset and its flags (`model_world_matrix_set`) |

Slots with inlined copies in game-side functions: +0x50 (8 game functions), +0x68 (3), +0x70 (1), +0x48 (1), +0x1e8
(2), +0x1f0 (2 game, 2 game-gfx), +0x290 (1 game, 1 game-gfx), and in the game's gfx module +0xc8, +0xe0, +0x128 and
+0x2e8. The other 111 functions with copies are in the hot region and are not classed.

## The other producers

Game-side code also feeds the engine outside the actor path. This table names the producer on the game's side; the
engine-side holders are in the reference at the end.

| Area | Game-side producer | How it reaches the engine | Mark |
|---|---|---|---|
| Camera | the camera manager `[g_84c9e888]` ("Main": eye, look-at, fovy; [fluid](fluid.md)) | the engine reads it into its view records; the writer is U | C for the holder |
| Time, weather, palette | the world manager `[[g_84c9e898]]` (`scene_env_wm_update`, `scene_env_wm_apply`; [palette-chain](palette-chain.md)) | palette values through `scene_env_value_get`; the game's gfx module turns them into the environment words | C |
| Wind | the wind object `[[[g_84c9e898]]+0x578]` ([blocks-environment](blocks-environment.md)) | read by `f_803e9130` into the scene | C |
| Player | `f_832c4c40`, the player's calc: position, a parameter word, the judge point | writes G+0x29c..+0x2ac, G = `[[g_84c9e740]]` | C |
| Lights | see "Lights, projectors, decals and screen filters" below | | |
| Fog areas, water, fluid areas | area actors register records (`fluid` areas: [fluid](fluid.md) "Area registration"; fog areas: [fog](fog.md)) | per-area records in the scene | C for fluid, I for fog |
| Effects | the ELink system (`elink_component_init` 0x83bed740, `elink_instance_build` 0x83bf29b0) creates, moves and kills Vfx3 emitter sets ([vfx-sim](vfx-sim.md) "The ELink") | Vfx3's own API (about 52 entry points called from game code, I: the count uses the propagated classes) | C for the ELink functions |
| Terrain | the tera manager `[g_84c9f1e8]`; game code reads heights through `tera_ground_node_test` | a game-side drawer class | C for the read |
| Foliage and grass | the foliage manager `[[g_84e42540]+0x120]` and the culling objects; cutting and gathering feed actors (the grass cut contract) | game-side drawer classes; results back through the GPU lists | C |
| Decals, projection shadows | see below | | |
| Pre-actor placements | the placement manager `[g_84eb1940]+8` ([pre-actor](pre-actor.md)) | builds ModelUnits and instance records itself | C |
| Screen effects, fades | see below | | |
| UI | game ui code builds layouts; NintendoWare ui draws them through `ui_layer_draw` 0x81557ca0 on the 2D layer (the game's "Layer2D" subclass of the agl layer base) | a separate, later seam at the layer base: about 25 ui entry points are called from game code (I) | C for the layer |

### Lights, projectors, decals and screen filters

Read from code where marked C; the rest are leads from strings (I).

| Producer | What sets it | Entry point | What hr needs | Mark |
|---|---|---|---|---|
| Light classes | Data. The classes are registered by name with a constructor and a size through `f_80fba530`: PointLightRig (0x570 bytes) and its LightObj (0x360), SpotLightRig, MaskedSpotLightRig, PlaneLightRig, LocationalLightRig, Projector (0x80fba140..0x80fba7f0) | the env object sets: `gsys__EnvObjSetParam` (0x80db2610), files of type "aglenv" / "aglenvset" (0x80cf6440, 0x80cf7eb0), named per scene by "EnvSetName" / "UIEnvSetName" (0x8083b770); the object names come from `agl/EnvObjMgrParam/Main` ([blocks-environment](blocks-environment.md)) | the scene's env set file and the object set: hr can load both itself. Which file a scene names is not read | C for the registration, I for the files |
| A light that follows an actor | the actor's data: ActorInfo "HasLightRigBone" (0x805ca930), `game__gfx__LocationalLightRigSetting` (0x8068b470) with "LocationalLightRigName" (0x80c6d210) | a game component holds the actor's light objects in a list at component+0x40 | per light: its object, the bone it follows | I |
| A light switched by game logic | the AI action "ExecuteChemicalSetLightSourceOn" (input "Active") | `f_82dfa2c0`(component, on, index or −1): for each light object of the list, byte +0x2f0 bit 0 = on and word +0x48 \|= 2 (dirty). Two callers: the action (`f_82685250`) and `f_82750f10` | the on / off bit per light object | C |
| A light's colour over the day | `game__gfx__LightTimeTable` (0x80d83d30, 0x80b373d0) | not read | the table (a parameter file) and the clock | I |
| The cloud shadow projector | the world manager, by time and weather (palette "CloudShadowOnOff"); timeline actions "ExecuteWmSetCloudShadowPos" and "ExecuteWmSetCloudShadowOffForTimeline" | the world manager's request block: wm = `[g_84e9eab0]`, block wm+0xde8 + 0x11a0·w`[wm+0x3128]` under the mutex wm+0x490. `f_834723b0`(x, y, wm) sets flag bit 1 and the position at +0x18 / +0x1c; `f_83474560` sets flag bit 22 (off), `f_834745c0` is its counterpart | the request block's cloud shadow flags and position; the projection maths is in [shadows](shadows.md) | C |
| Projection shadow items | `gsys__ProjectionShadowParam` (0x80d20c30), `agl__ProjectorParam` (0x834fc2b0); updated by `proj_shadow_items_update` | who creates an item at run time is not read | | I |
| Decals | gsys owns a decal system ("CreateDecal", "DecalDrawer", "DecalAo*", "DecalTrailMax": 0x835867c0, 0x8361c090); a game-side "Footprint" string is at 0x805e3e50 | not read | | I |
| The game-over filter | the action "ExecuteSetGameOverFilter" (inputs "StartRadius", "EndRadius", "Alpha") | the filter object F = `[scene+0xb88]`, scene = `[[[g_84c9e740]]+0x1e8]`: enter sets byte F+0x11 bit 0 (`f_80ea2c00`(F, 1), 0x8286aaec); each update writes F+0x18 = StartRadius, F+0x14 = EndRadius, F+0x1c = Alpha (0x8286ab08..0x8286ab34); the bit is cleared when Alpha is 0 (0x8286ab80) | F's enable bit and three floats | C |
| White balance | the palette's "WhiteBalanceTemperature" and "WhiteBalanceTint" (0x83452160), an override flag "IsOverwriteWhiteBalance" (0x83466620) | not read | the palette values | I |
| Fades | the fader has a target of its own, made by `f_809ec490` at scene set-up ("rndr_FaderLayer"); the framework has a fader task ("NullFader", 0x80f48d60) | who starts a fade is not read | | C for the target, U for the trigger |

The world manager's request block is the general pattern for time and weather: game logic and timeline actions
write flags and values into the current block under the manager's mutex (`world_set_time` 0x834722d0 is in the same
family), and the manager applies them on its next update. For hr, that block and the palette it produces are the
contract; the engine-side environment words are derived from them.

## The foliage and terrain modules

Foliage and terrain are game modules, not engine classes: their code is in the game's address range, and their
drawers record draws themselves. There is no engine interface to stand behind, so they are replaced as whole
modules. C for the classes (their vtables and strings); the per-system detail is in [foliage](foliage.md) and
[terrain](terrain.md).

### Foliage

| Class | Vtable | Role |
|---|---|---|
| FoliageModule | 0x84b44800 (35 slots; "Foliage Model Heap", "Foliage Scene Heap") | the module: owns everything below |
| 16 drawers | 0x84b41da8..0x84b424b0, 13 slots each, the draw method at slot +0x58 | Blade, Flower, Forest, Frost, Leaf, LeafNear, LowTree(Impostor), LowTree(ImpostorShootLeaf), Moss, Ornament(Impostor), Stalk, Stone, SystemWait, SystemWait2, Turf, Turf1. Their draw methods are the labelled `foliage_*_draw` and `mesh_drawer_*` functions |
| 16 model loaders | 0x84b426c8..0x84b43038, 15 slots each | "ResModel<Kind>": load `Model/Foliage.Foliage<Kind>.bfres` |
| The foliage ModelUnit | 0x84b44a90 (98 slots) on the stub base 0x84c29358 | carries the drawers' materials and programs through the engine's model path |
| Parameter classes | 0x84b430c8..0x84b446b8 | `game__foliage__Res*` (scene, turf, moss, stone, forest, shoot-leaf lists) |
| The manager and culling objects | `[[g_84e42540]+0x120]`, objects a and b | placement blocks, GPU lists, the grass-cut ring, the gather lists |

- **Where its recording begins.** The compute side is `pass_vegetation_compute` 0x802910a0, a listener of the
  pipeline's hook +0x50. The draw side is each drawer's slot +0x58, called from the engine's render jobs as a
  drawable. The frame step is `cull_frame_begin` 0x805879e0 (`vegetation_ctx_update`, `cull_object_b_frame`).
- **The game-logic state it owns:** which placement units are loaded (the map's streaming), the cut requests queued
  by game code (queue b+0x20), the cut and gather results it hands back to actors (the grass cut contract), and the
  per-frame context: wind, player position, interaction records.
- **What hr still needs from the live game.** hr has the placements, parameters and programs from files. It needs
  the loaded unit set, the cut request queue, the wind object's words, the player position, and the interaction
  records of actors near the player (their source is U, [foliage](foliage.md) `foliage-ctx`). It must deliver the cut
  events as the grass cut contract says; the engine's block layout and latency are not part of that.
- **The smallest replacement point:** the module's three entries (the hook +0x50 listener, the drawers' slot +0x58,
  `cull_frame_begin`), with `cull_object_b_frame`'s reader side kept or fed.

### Terrain

| Class | Vtable | Role |
|---|---|---|
| TerrainModule | 0x84bfba18 (35 slots; "GameTerrainModule::TerrainModule", "GameTerrain-Library") | the module |
| The deformable drawable | 0x84bfbd20 (9 slots; draw at slot +0x30, `draw_deformable_model` 0x80435bc0) | draws Terrain.TeraTerrain through a ModelUnit |
| The stage set | 0x84bfbd90 (20 slots; "Ground", "OpaqueFar", "OpaqueMiddle", the Deformable variants) | the terrain's draw stages |
| The tera library | `[g_84c9f1e8]`: `tera_scene_*`, `tera_view_*`, `tera_ground_select` | tiles, LOD selection, resources |
| An event data class | 0x84b411e8 ("game__event__TerrainCalcCenterInfo": CalcCenter, ElapsedFrame) | events can move the terrain's LOD centre (I, from the names) |

- **The game-logic state it owns:** the height data that game code reads on the CPU (`tera_ground_node_test`, a
  direct call from game code), the LOD centre (the camera, or an event's), and the map's scene category.
- **What hr still needs from the live game:** the LOD centre and view, the map and its category
  (`terrain-bake-category`), and any event override of the centre. The tiles, heights and materials come from files.
- **The smallest replacement point:** the drawable's slot +0x30 and the per-frame view update
  (`tera_scene_view_update` 0x80a3ba20). Keep the tera library's CPU height data loaded: game code queries it.

Both modules derive from the same 35-slot module base as the game's other modules (GameToolModule 0x84bfbec0 has
34). The module base is framework and stays; a replacement module keeps its slots.

## The uniform inputs as game-logic values

For each block the renderer writes, these are the inputs that files do not give. They are the data contract of
the seam. The STOPGAP ids are those of [zoo-inputs](zoo-inputs.md).

| Block | Input | Game-logic source | Mark |
|---|---|---|---|
| Shape (`gsys_shape`) | world matrix | the model group's 3×4 and scale, or the parent bone (above) | C |
| | world offset (c4 +0x40) | derived by us from the matrix; the "full offset" flag comes from the actor's GameActorInfo row and the materials' render infos ([blocks-camera](blocks-camera.md)); one byte's writer is U (`world-offset-full`) | C, U |
| | shape seed (c4 +0x34) | murmur3 of the placement's banc Hash: placement data | C |
| | bake words (c4 +0x84, +0x88) | the bake data element of the actor's model, by Guid ([light-probes](light-probes.md)) | C |
| | probe slot | allocated per model by `model_probe_point_update`; ours to allocate | C |
| Skeleton | the palette | the bone poses handed over through the ModelUnit setters | C |
| Material (`gsys_material`) | wind affect ratio, local wind intensity | per actor, `model_component_calc` (`world-wind-affect-ratio`) | C |
| | other animated parameters | the animation object at `[mu+0x168]` and game-side setters (U) | U |
| | stop-effect colour scale, material id | U | U |
| Camera (`gsys_context`) | view, projection, near, far, fovy | the camera manager | C for the holder |
| | the clocks (m3) | summed by the engine from the frame step; ours to sum ([blocks-camera](blocks-camera.md) "The m3 clocks") | C |
| | shadow focus | measured from depth by the engine; ours (`shadow-focus`) | C |
| Environment | sun, hemisphere, ambient, exposure value, fog, bloom | the palette of the world manager at the current time and weather (`weather`, `palette-defaults`) | C for the chain, U for the weather blend |
| | player position, player parameter | the player's calc (`player-param-word`, `player-g2ac`) | C |
| | wind speed, direction, clock | the wind object (`wind-direction`) | C |
| | the hour (0x2a0) | the world clock (`env-eb4`) | C |
| | fluid grid words (0x240..) | the fluid object's grid origin: ours once the fluid sim is ours (`env-b68-words`) | C |
| | adapted exposure | ours: from our exposure sums (`ev-adapted`) | C |
| | rain, wet, caustics words | weather influence parameters of the world manager (`rain-exposure-weather`, `rendering-mode-links`) | I |
| | static shadow gate and fades | GameBancParam flags of the map (`static-shadow-gate`) | I |
| Per-view (`gsys_scene_material`) | ambient intensities and others | U ([blocks-camera](blocks-camera.md) "Open questions") | U |
| Foliage context | wind, player boxes, interaction records | the wind object, the player, actors near the player ([foliage](foliage.md)) | C for wind, U for the records |
| Volume fog | area records, height map | VolumeFogArea placements and GameBancParam ([fog](fog.md)) | C |
| Effects | emitter set transforms, the wind word, area values | the ELink system; the wind object (`vfx-wind`, `vfx-camera-area`) | C, U |

## Resources: who creates them and what remains when we own them

Game code depends on the layout of loaded model files: the ModelUnit queries read bone names, parents and shape
tables straight from the relocated bfres (above). So our loader runs beside the game's file loading rather than
replacing it: the game keeps the CPU side of each file, and we own everything on the GPU side. Whether game code
depends on loaded bntx, bfsha or ptcl layouts in the same way is U beyond the rows below.

| Resource | Game functions | With our renderer | Still read by game code |
|---|---|---|---|
| Model files | `model_resource_setup` 0x804558a0, `res_relocate` 0x80456370, `res_inplace_pool` 0x804563b0 | Keep the load and the relocation. Give the GPU section's pool no GPU backing | Yes: shapes, bounds, skeletons, material and option tables (C: the cull reads S+0x40) |
| Precompiled lists | `shape_list_build_draw` 0x80293890, `_scratch` 0x80293190, `_material` 0x80445020, `_vertex_scratch` 0x8044e8e0, `f_804581b0`, `shape_list_build_instance` 0x806002e0 | Stub them once nothing calls the lists | The handles, by the binders only (I) |
| Asset textures | `texres_request` 0x805c5ca0, `g3d_res_bind_textures` 0x80380230, `texdata_create` 0x80798d00, `texdata_copy_texels` 0x80798690, `gfx_texture_initialize` 0x80798920, `agl_texture_heap_create` 0x80f6c580 | Keep the names, ids and streaming bookkeeping. Skip the texel copy for textures only 3D materials use (`texdata_copy_texels` is hooked today) | The UI's textures; `texdata_cpu_copy_region` 0x8353d560 reads texels. Which textures only 3D uses is U |
| Shader archives and programs | `res_bfsha_load` 0x80455bc0, `shader_sharcb_load` 0x80b65f00, `shader_program_create` 0x806569a0, `gfx_shader_initialize` 0x812c42c0, `g3d_shader_program_setup_cb` 0x814f26c0 | Keep the archives: program selection reads their option and key tables on the CPU. Program creation becomes a no-op for 3D programs | The key tables (C: `g3d_shading_model_find_program_range` 0x80451140) |
| Render targets | `dta_alloc` 0x8005ed00, `dta_free` 0x802737a0, `dta_pool_record_create` 0x80c49380, `desc_reregister` 0x800634b0 | The 3D targets are allocated inside the step functions, so they are not allocated after the cut (I: not every caller checked). The UI's remain | No |
| The gsys heap and block objects | `ubo_heap_block_alloc` 0x8005e7c0, `gpu_pool_create` 0x809de920, `ubo_object_pool_alloc` 0x805215b0 | Keep as CPU memory: the calc jobs write the blocks there and we read them | Yes: `ubo_view_camera_write` and `ubo_block_member_copy` read the previous copy, `model_prev_transform_write` 0x80021ca0 and `cull_cpu_shapes` read their own blocks ([memory](memory.md)) |
| Vfx3 | `gsys_vfx_mgr_init` 0x8087b9b0, `vfx_resource_load` 0x81272760 | Keep: the emitters are created by game logic. The particle pool needs no GPU backing if we simulate | The CPU emitters' arrays |
| Terrain tiles, glyphs | `terrain_tile_load` 0x80c17040, `terrain_write_texels` 0x83a6d8f0, `font_glyph_cell_write_b` 0x81539300 | Take the bytes at the existing hooks (`assets.c`) | `tera_ground_node_test` reads heights from a cached pool (0x807fba2c; I: file data) |
| Display buffers, descriptor pools | `display_buffers_pool_init` 0x8114e4f0, `desc_pools_create` 0x80966440 | Keep for the UI and the present | |

## What game logic needs from the renderer

The readbacks are ours. hr does not reproduce the engine's GPU result blocks, their formats or their latencies:
exposure, the depth analysis and shadow focus, the cull counts, light visibility, the env cube's SH, the gather
lists and the occlusion grid are renderer internals that hr computes its own way. The engine's blocks and their CPU
readers are described in the reference at the end, for comparison only.

What remains is what game-side objects are told. One result is firm, two more are interface points, and one is
game data:

| What | Game-side receiver | hr's duty | Mark |
|---|---|---|---|
| The grass cut | registered task items, through `grass_cut_task_notify` 0x82c23d00 | decide which registered items a cut request hits, and deliver each hit | C |
| Depth picks | a registered item's vfuncs +0x18, +0x48, +0x28 and +0x38 | answer each registered item with the scene depth, and the world position, at its screen point | C for the interface; who registers is U |
| Occlusion query nodes | the logic node's bool at `[node+0x48]` | answer "is this point visible" per node | C for the interface; which logic uses it is U |
| The save picture and captures | the save file; UI capture panes | hand the serializers a picture (`texdata_copy_to_buffer` 0x80bd22b0's result) | C |

### The grass cut contract (C unless marked)

b is the foliage culling object b (`[mgr+0x338]`); `cull_object_b_frame` 0x80586fd0 is its frame step. The detail
of the engine's own path is in the reference ("Rows 4 and 5").

- **A cut request** is a 0x3c-byte node on the queue b+0x20: a corner position, a float, a unit direction, a length,
  a word and a kind (0x805873f0..0x80587844). The engine pops one request a frame. Who pushes requests (the weapon
  or actor code) is not read: U.
- **A registered item** is an entry of one of two task lists, b+0x3f8 and b+0x490: its position at +0x10..+0x18, a
  halfword id at +0x40, a state word at +0xc, and an owner at +0x60 whose `[+0x18]` is an actor.
- **What hr must decide:** for each request, which registered items the cut shape hits. The engine does this on
  the GPU against the placed grass and reports up to 0x80 records a frame (position, id word, flags). hr is free to
  test the registered items directly.
- **The delivery:** call `grass_cut_task_notify` 0x82c23d00 for each hit item. It sets item+0xc bit 0 and, when
  item+0x60 is set, sends event 10 to the actor's component `[[A+0x270]+0x1c0]` (`f_803c8bb0`), or deletes the actor
  when it has no such component (`f_82e39e40`). Deliver an item once: the engine passes a record on only when the
  item's bit 0 was clear.
- **The second delivery:** every record that passes is also queued on the listener `[b+0x18]` (0x20-byte nodes,
  queue +0x80, `f_82c21c30`). `f_82f142c0` reads that queue through `f_82c21b10`; it names "DropParam", so it is
  the item drop of cut grass (I). hr must queue the same record: position +0, the id word +0xc, flags +0x10.
- **The gather entries** (grass, leaves and undergrowth near a point) are read by game code too: `f_8324af20`
  reads them through `f_82c1f210` and `f_82c1f310`. What it does with them is U; until it is known, treat the gather
  entries as a third interface point of this kind.

### The two interface points

- **Depth picks.** Items register with a screen point (item+0xc, item+0x10, both 0..1) and flag bits at item+8.
  Each frame every pending item gets its calls: vfunc +0x18 with a qword, vfunc +0x48 with the raw record, or, with
  flag bit 2, vfunc +0x28 with the linear depth and vfunc +0x38 with the world position of the point at that depth.
  hr answers at those vfuncs from its own depth, without the engine's block. Reference: "Row 10".
- **Occlusion query nodes.** A 0x50-byte logic node (`occl_query_job` 0x808251a0) has a position input
  (`[node+0x30]`) and a bool output (`[node+0x48]`): visible means a non-zero sample count. hr writes the bool from
  its own occlusion test of the point. Reference: "Row 11".

Run requests for the unknowns here: `debug.trace` at 0x82f142c0 and 0x8324af20 (six frames each) for the consumers
of the cut and gather queues; a `debug.watch` on the queue head b+0x20 for the pusher of cut requests; the sites
already listed for rows 10 and 11.

## Designs at this seam

| | B1: our classes behind the engine's interfaces | B2: cut at the actor's components |
|---|---|---|
| What is replaced | the implementation of ModelUnit, the model-like classes, the layers and the agl and gsys roots: the vtable contents and the non-virtual entry points | the game-side components that talk to the engine: the model component, the pre-actor renderer, the foliage and terrain drawers, the effect components |
| What game code keeps doing | every call it makes today | everything above the components |
| What hr receives | calls on our objects: set world matrix, set bone pose, set visibility, set a parameter, register for drawing | "actor X has model Y at matrix M with pose P": one record per actor per frame |
| ABI we must keep | the 102 ModelUnit slots (most can be stubs at first), the fields the inlined copies touch, the fields game code reads directly (not counted yet), and the 20 to 300 direct entry points | none of the engine's; the components' own interfaces toward actors |
| Patches in game code | none in principle; one per inlined site that proves incompatible | every component: tens of classes, each with its own logic |
| Risk | a field game code reads directly that we do not maintain shows up as a wrong value far from its cause | wide and unbounded: each component is game logic we would re-implement |
| Where it fails | where the engine's behaviour is inlined into game code beyond field reads | where a component mixes game logic with rendering (the foliage objects) |

**Staging for B1.** The order follows what the zoo already verifies:

1. **Shadow objects.** Keep the engine's ModelUnit running. Wrap its vtable: each of our slot functions records
   the call for hr and then calls the original. hr draws from the recorded state (models by resource name, matrices,
   poses, visibility) into its own targets. Nothing the game sees changes. The verifier compares hr's passes with
   the engine's in the same frame.
2. **Present hr's picture.** Copy hr's final image into the display buffer in place of the 3D layer's output; the
   UI stays on the old path over it.
3. **Retire the engine's frame.** Stop the scheduler's graphics node work (the reference section lists it), keep
   the ModelUnit objects as plain state holders that maintain the frozen fields, and answer what game logic
   needs from the renderer (the grass cut, the two interface points, the save picture).
4. **Retire the resources.** Replace the model, texture and shader factories' GPU side; the bfres stays loaded,
   because ModelUnit queries read it (bone names, shape tables).
5. **The other interfaces,** one at a time in the same way: effects (Vfx3's API), the foliage and terrain drawers,
   then the 2D layer.

**Where the surface is too wide or too inlined.** Three places are known:

- The foliage and terrain drawers are game-range classes that record draws themselves. There is no interface to
  stand behind; they are replaced as whole classes (B2 for those two systems).
- The 111 hot functions with inlined ModelUnit copies are unclassed. If many are game code, keep the fields exact
  rather than patch them.
- The game's gfx module is glue between the world manager and the engine. Its inputs (palette values, areas) are
  the contract; the module itself is replaced.

**Fallback.** For an interface that cannot be kept, patch its callers (B2) for that interface only.

## B1 stage 1: the model mirror

Stage 1 changes nothing the game or the engine does. It builds, beside the engine, a mirror of every live model
group and ModelUnit, and checks that mirror against the zoo's file-derived scene. Lifetime (which models and groups
exist and are shown) comes from hooks at creation and registration (1a). Per-frame state comes from the calls game
logic makes on the ModelUnit, its setters (1b). The end state is hr as the implementation behind the ModelUnit
interface, filled by the same calls; so the mirror's per-frame state is never read from the engine's fields. Those
fields serve only as a cross-check: at a fenced point, mirror-from-calls must equal them.

### 1a: the list, from lifetime hooks

Hook these entries with `PATCH_AT ... before` or `after` rows (no behaviour change):

| Event | Hook | What to record |
|---|---|---|
| A group is made | `model_group_create` 0x809dcd00, after: x0 is the group | the group, its node capacity w`[g+0x10]` (not hooked: a group is first seen when a model joins it) |
| A ModelUnit joins a group | `cull_group_node_add` 0x80ddc350, before: x0 group, x1 ModelUnit, w2 bit 0 "owned" | the ModelUnit, its group, its name (below), its vtable (which implementer) |
| A ModelUnit is made and joins a group in one call | `f_8051b820`, at 0x8051ba80 after `model_unit_init`: x20 group, x21 ModelUnit; the node is appended inline with flags 0x32 (owned), without `cull_group_node_add` | as the row above, owned. C: the actors' models (the player, NPCs, items) take this path, the bake models (`f_83b36330`) too |
| A group enters a scene | `f_80809e00`, before: x0 scene, x1 group. Its one caller `f_80809cb0` runs it when `[g+0x60]` is set | shown, and in which scene |
| A group leaves a scene | `f_80809a60`, before: x0 scene, x1 group | hidden |
| A group dies | `f_80809780`, before: x0 group | drop the group and the nodes it owns |
| A ModelUnit dies | `f_80517880`, before: x0 ModelUnit (the destructor all three vtables share) | drop it |
| A ModelUnit is initialised | `model_unit_init` 0x8051c740, before: x0 ModelUnit | the ModelUnit |

The engine's fields of a ModelUnit, which the cross-check reads at the fence (all CPU memory, C for the offsets). They
are not a source of the mirror's state:

| Value | Where |
|---|---|
| The model's name | the string at `[[mu+0x78]+8]`+0x14, or the char* there (`diag_trace.c` `walk_model`, C-run) |
| The implementer | `[mu+0]`: 0x84c28cc8 (gsys), 0x84b41960 and 0x84c772e0 (the two subclasses), 0x84b44a90 (the foliage module's; stub base 0x84c29358). A vtable not in this list is a finding: log it |
| The group's world 3×4 and scale | g+0x1f8..+0x227; g+0x228 and g+0x234 |
| The node's attachment | h node+0x18 (parent index), h node+0x1a (parent bone); 0xffff = a root |
| Bone local records and world matrices | SK = `[mu+0xf8]`: `[SK+0x18]` + 0x60·bone, `[SK+0x20]` + 0x40·bone; the bone count is h`[[SK+0]+0x38]` (vfunc +0x30) |
| The cell offset | mu+0x2d0..+0x2d8 when h`[mu+0x2fc]` bit 8 is set: add it to a world translation |
| Visibility | bone bits `[mu+0xe0]`, shape bits `[mu+0xe8]`, the scene id w`[mu+0xb0]` (−1: in no scene) |
| Instances | X = `[mu+0x48]` ([shadows](shadows.md) "Instanced models") |
| The material animation binding | `[mu+0x168]` (non-null: an animation object is bound) |

**Threads and the fence.** The census run (`mirror_calls_4`, Hyrule Field, calls counted from boot to p1500 by
slot, thread and the stage module_calc was in; C-run):

| Call | Thread | Stage |
|---|---|---|
| Group and ModelUnit creation, registration | the loader and actor-creation threads (BaseProcCreateAndDeleteThread, PlacementMgr, BootupBackgroundWorkThread) and the main thread | any, including after stage C |
| The world matrix, +0x298 | BaseProcExecutor0-5 | A (about 2,500 calls each), and C (390 to 660 each) |
| The bone local setters +0x50, +0x58, +0x60, the bone world +0x70 | BaseProcExecutor0-5 | A and C |
| The material float setters +0x128, +0x198 | BaseProcExecutor0-5 in A; +0x198 also the main thread and ModuleSystemWorker1-5 in A and C | A, C |
| Any setter on a model being created | BaseProcCreateAndDeleteThread | every stage, most after C |

So the setters run concurrently on the six executors in stage A, and again in a second BaseProc step inside stage C
(the setter calls on BaseProcExecutor0-5 counted under C). Final poses exist only after that step, so the frame
fence for hr is after stage C, not at its start. In a running frame `module_calc` runs three job graphs on the main
thread: 0x80706d3c (built from `[M+0x4c8]`), 0x80707314 (`[M+0x4d0]`) and the tail call 0x807074b4 (`[M+0x4d8]`);
the runs at 0x80706cd0, 0x80706ff0 and 0x80707008 happen at boot only. The mirror's fence is the entry of
`frame_wait_present_acquire` 0x81207a50, the main thread's next step: no setter call arrived while the cross-check
ran there. Creation threads still call setters on new models at any time, so each model's call state has its own
lock (the mirror shards them).

Game logic also reads back from the object in the same stage (the bone world matrix, vfunc +0x78, inlined in 18
functions), so in stage 1 the engine's ModelUnit keeps serving those reads, and an implementation of the interface
must answer them synchronously.

### Stage 1 as implemented

`games/oot/patches/model_mirror.c` feeds `hr::Mirror` (`hr/mirror.h`) through `hookshot_hrhost.so`. Turn it on with
`--set hr.mirror=1`; `hr.mirror=2` also logs every lifetime event with its caller chain and thread.

- **Lifetime:** the rows of the 1a table (except `model_group_create`).
- **Calls:** at `model_unit_init`, each ModelUnit of the three gsys vtables gets a copy of its vtable whose setter slots
  hold thunks (1b). A thunk hands the slot and its arguments to the mirror, then runs the slot's own function on the
  same context.
- **The fence and the cross-check:** at `debug.dump`'s frame, at the fence, the patch reads each shown group's
  fields: the nodes, their bone local records, the visibility words and the live instances. The mirror then compares
  them with the calls' state. It also logs the call census by slot, thread and stage.

Facts the Hyrule Field runs settled (`mirror_hf_2`, `mirror_hf_3`, `mirror_calls_4`, `mirror_calls_5`; C-run):

- `cull_group_node_add` is not the only way into a group. `f_8051b820` makes a ModelUnit and appends its node
  inline. Without that hook the player and every actor model are missing.
- The pre-actor manager (`actor_preactor_render_update`) keeps two groups and refills one of them each time it runs:
  it clears the nodes (`h[g+0x248]`, `w[g+0x20]`, `w[g+0x30]` set to 0), adds each live pre-actor through
  `cull_group_node_add`, and enters the scene again. So the two groups hold the same ModelUnits; the mirror lists a
  model once.
- `model_component_models_build` did not run in Hyrule Field.
- At p1500: 365 shown groups, 687 distinct ModelUnits (348 names, 76 unnamed), 949 live instances. Every one of the
  234 models `debug.modelwalk` lists is in the mirror. The other 453 are the actors' models (the player, items, NPCs,
  birds, chests); `modelwalk` does not see them.
- Every ModelUnit of the three gsys vtables is wrapped at `model_unit_init` (831 by p1500). The 112 others are a
  second implementation family (the foliage class 0x84b44a90, 0x84bab5c0 and five more): their +0x298 is `ret`
  (0x82c23090), so their own systems place them (B2).
- **Every world the engine holds came through +0x298.** `model_unit_init` itself calls +0x298 with the identity and a
  unit scale (0x8051d0e4). Later worlds come from game logic: directly (the pre-actor singles, the actors), or through
  a group flush that hands each root node the group's matrix times its scale. The flush is `f_802d0a70` and its
  inlined copies in `f_802cf7f0`, `f_802ca820`, `f_8018dba0` and `f_804295a0`. It runs only for a group whose dirty
  bit `[g+0x240]` bit 0 is set, or for a model whose `h[mu+0x12]` bit 8 is set. `model_world_matrix_set` clears that
  bit and stores into the transform node `[[mu+0xd8]+0x20]`. Its only other writers are the inlined copies in
  `f_802ca820` and `f_802cf7f0`, which a wrapped object's vtable bypasses. So the calls determine the world (C).
- At p1500 (`mirror_place_1`), 295 group-placed models have had only the initial identity call: their group was
  never flushed after they joined. They are dormant actor models at the origin: the challenge menu tapestry, cutscene
  locators, inventory items, chest contents and fairies, plus a bird swarm whose group fields hold y = −100. What
  keeps them from being drawn is open. The world calls by return address: `f_802cf7f0` 14,947, `f_802d0a70` 6,304,
  `f_8018dba0` 3,201, `model_unit_init` 831, `f_804295a0` 159, `f_802ca820` 69.
- **Instances come from a handover.** The pre-actor manager hands over each instance when it fills the type model's
  record (`actor_preactor_render_update` 0x83b0bc9c..0x83b0bcd4: rows +0x30, scale +0x60, flags h+0x86 with bit 0
  drawn). The set is complete when the manager registers the model (0x83b0c138). The mirror takes both:
  `hr_host_instance` at 0x83b0bcd8 (x21 the model, x25 the record) and `hr_host_instances_commit` at 0x83b0c138. At
  p1500 all 174 instanced models' live instances (1898, counted once per holding group) equal instances handed over.
  The model component (`model_component_models_build`, not run in Hyrule Field) fills its records and hands them to
  `instance_array_init` (0x82e79360, 0x82e7a158); `f_831e1e80` refreshes them through `model_world_matrix_set_full`
  (0x831e20e0). Those are its handover points (C, not yet hooked).
- **The zoo comparison** (`work/handover/tools/integration/mirror_vs_zoo.py` against `build/zoo/hrhost/zoo_placed
  hyrulefield_child`): of 1467 file-derived placements, 1138 match a mirrored model by name and translation within
  1 cm. Of the other 329, 255 have no mirrored model of either name: they are not created or not shown (fish,
  single birds, peahat larvae, grass, rupees, tektites, horses). 74 have a mirrored model of that name at another
  translation: they move (bird swarms, scrubs, Kaepora, bean leaves, chests, sign boards). 59 mirrored placements are
  left over: bird swarm members, the player, Navi, and a few objects such as torches, flags and the drawbridge.
- **Poses do not come through the bone setters.** Of 7,536 bone local records of the shown models, 931 equal the
  state the +0x50, +0x58 and +0x60 calls left, none differ, and 6,605 were never set by a call. The player's model
  saw 1,842 +0x50 calls in 1,500 frames. The animation evaluation writes the local records itself; which code does
  that is the next question, since it decides where the pose crosses the seam.
- **Visibility.** No bone visibility call (+0x90) came, and one shape visibility call (+0x1c8). So the all-ones words
  at p1500 are the resource defaults, not a misread.

Stage 1 does not cover: poses (above), the world matrices of attached nodes (they take the parent's bone matrix),
groups with a placement delegate, the model component's instance handover (above), the foliage and terrain modules (B2), effects, and the unnamed models.

### Where a pose crosses the seam

C unless marked. Poses do not pass through a ModelUnit slot. They reach the bone local records through the model
group: a group holds an animation set at `[g+0x40]`, and two drivers apply that set to the group's ModelUnits by
writing the records directly. Bone modifiers then adjust single bones through the setters.

**The animation set** (0x108 bytes, vtable 0x84c28930). It is made by `f_8050a370` / `f_8050a540`, called from the
ModelComponent setup `f_83b36330` and from `f_83b198e0`, `f_83b2f800` and `f_80946850`. Its fields:

| Field | Meaning |
|---|---|
| `[S+0x40]`, w`[S+0x38]` | the skeletal slots, 0xb0 bytes each. A slot's skeletal animation object is at slot+0x18 (vtable 0x8489a9a0, set at 0x8050b48c) |
| `[S+0x10]`, w`[S+8]` | one 0x18-byte entry per model of the group. h entry+0x10 is the mode: 1 = one slot (index h`[entry+8]`), otherwise a blend |
| S+0x18 | the blend buffer (`f_8050a4b0`) |
| `[S+0x98]`, w`[S+0x90]` | per-slot 0x28-byte records; byte +0x20 bit 2 means "evaluate this slot" |
| `[S+0xd0]` | a callback object, called between evaluation and apply unless its first slot is the default `g_84cd94e0` |
| `[S+0xe8]`, h`[S+0xf4]` | the ModelUnit and the model index being applied (written by the drivers) |

**The two drivers.** Both walk the group's nodes. For each node they take the ModelUnit (`[[g+0x28]` + 8·k]`, cast
through `g_84ca3050`) and set h`[mu+0x12]` bit 0x100 with a direct store (0x802c6b60, 0x802c74e4), not through a slot.
Then:

1. If the mode is 1, they evaluate the slot's animation with `f_802c73c0`(slot+0x18), call the callback `[S+0xd0]`
   when it is not the default, and apply with `f_802c8520`(slot+0x18, SK). SK is `[mu+0xf8]`.
2. Otherwise they blend into S+0x18 (`f_802c7350`, `f_802c83c0`, `f_814f8f60`, `f_802c8480`) and apply with
   `f_802c8380`(S+0x18, SK), which tail-calls `f_814f9460`(blend buffer, `[SK+0x18]`).

The drivers are:

- **`f_802c6a30`(g, g) → `f_802c6ac0`** (skeleton only), then `f_80b36280` and `f_80a6ba10` (not read). It is called
  from `f_835afcb0`(g) at 0x835afcd4 when g+0x243 bit 0 is set. `job_calc_runner` calls `f_835afcb0` at 0x8009b318
  and 0x8009b508 for each group whose g+0x241 bit 2 is set (0x8009acb0, 0x8009a84c), and clears the bit afterwards
  (0x8009b324). The groups are claimed with an atomic add (0x8009ac68), so this runs in stage C on the main thread
  and ModuleSystemWorker1-5, in parallel across groups. Who sets g+0x241 bit 2 is U.
- **`f_802c7420`(g, g, mask)**: skeleton (mask bit 0) plus the material and visibility loops (the slots' vfunc +0x38
  or `f_814fe6c0` with mu+0xd8, which mark h`[mu+0x14]`). It is called directly from game logic:
  - `actor_player_calc` (0x82c3fd40, mask 7);
  - `f_802ca820` (0x802cac0c, mask 7; a vtable slot at 0x84b463f0);
  - `f_82c3d740`, `f_802bcf40`, `f_80608a20`, `f_809bc040`, `f_809f7220`, `f_826c4b00` and `f_828458a0`.

  (I) These callers run on the BaseProcExecutors in stages A and C, like the setter calls in the census.

**The writers.**

- **`f_802c8520`(A, R)**: R = SK. For each animated bone i < h`[A+0x64]`, b = w`[[A+0x58]` + 4i]`, skipped when
  b < 0 or (b & 0x7fff) == 0x7fff. The result r = `[A+0x48]` + 0x30·i is written into the record
  `[SK+0x18]` + 0x60·(b & 0x7fff):
  - +0x10..+0x18 the scale (r+4..+0xc);
  - +0x50..+0x58 the translation (r+0x10..+0x18);
  - flags bits 23-27 from r+0 bits 23-27;
  - the rotation into +0x20..+0x4f by the function at `g_84cb4e60` / `g_84cb4e68` / `g_84cb4e70`, chosen by
    `[A+0x7c]` bits 2-3 (0x802c85d0..0x802c8614).
- **`f_814f9460`(B, records)**: the same per-bone write from the blend buffer (`[B]`, 0x50 per bone, count h`[B+0xa]`),
  skipping bones whose weight |w| < 1e-5 (0x814f9720).

Nothing else of the record set was found: every other site with the setters' flag mask (0xf0ffffff, 33 sites) is an
inlined +0x50 / +0x58 / +0x60 copy behind the default-pointer guard. (I) The 931 records the mirror saw set by calls
are bone-modifier and IK corrections after the apply: `f_8018dba0` and `f_83b87c70` switch "BoneModifier" /
"BoneModifierPostIK".

**The material, texture-pattern and visibility animation at `[mu+0x168]`.** This is a separate, auto-play set
(0x48 bytes, vtable `[g_84cb5d18]`).

1. It is built by `f_809bd550` from the model resource's animation table. The callers are `model_unit_init` (0x8051d4c4)
   and `actor_preactor_model_build` (0x83b08f90, stored at 0x83b08fd0, then `f_809bde10`).
2. It holds three lists:
   - +0x10 / +0x18: skeletal objects, 0x90 bytes, class 0x8489a9a0, bound with vfunc +0x140(obj, mu+0xd8);
   - +0x20 / +0x28: material objects, 0xa0 bytes, vtable 0x8489aa90;
   - +0x30 / +0x38: a third kind (U).
3. Each object's frame controller is at `[obj+8]`: frame +0, start +4, end +8, step +0xc, and the play function
   +0x10. A resource flag of 1 starts it at a random frame below min(end, 3600) (0x809bdb30).
4. Nothing sets the frame afterwards. Vfunc +0x2a0 (`f_835b6d70`) advances it by the step × `[S+0x40]` (initially
   1.0) and applies each object with its vfunc +0x38(obj, mu+0xd8). For the skeletal list that is `f_814f5000`, the
   same record write as `f_802c8520`; its call sets h`[mu+0x12]` bit 0x100. The material list marks h`[mu+0x14]`.
5. The only caller of +0x2a0 is `cull_cpu_shapes` (0x8009bc34, an inlined copy behind the guard `g_84ca3148`). That
   is stage C, and the mirror does not wrap +0x2a0. So these animations are engine-internal: their state is the
   resource plus the scene step, not a game-logic handover.

**The skeleton calculator (variants 3..5 of the world pass).** The world pass `f_815001c0` picks entries 3..5 of the
table 0x8489aad0 when h`[SK+0x4a]` != 0xffff and `[SK+0x50]` != 0. Those variants (`f_81500a80` and the next two) call
`[SK+0x50]` vfunc +0x10 at bone h`[SK+0x4a]` (0x81500b80, 0x81500cdc) with the bone's record and world.

- **The object (C).** `[SK+0x50]` is the ModelUnit's secondary base, mu+0xc0. `model_unit_construct` stores the vtable
  0x84c28cc8 + 0x340 there (0x811ca0a0). Its +0x10 is `model_unit_calculator_calc` 0x835b4e60. With this = mu+0xc0,
  it clears bits 26-27 and 30-31 of the record's flags, builds the bone's matrix, and adds the offset mu+0x2d0.. when
  b mu+0x2fd bit 0 is set. It then calls the delegate at mu+0x170 (the game object at mu+0x178), unless that is the
  default `g_84cd81c8`.
- **The setter (C).** `model_unit_calculator_set` 0x835b4dc0 (mu, bone). When bone = −1, or the delegate's vfunc +0x10
  returns false, it stores `[SK+0x50]` = 0 and clears h mu+0x2fc bit 3. Otherwise it stores `[SK+0x50]` = mu+0xc0, sets
  h mu+0x2fc bit 3 and h`[mu+0x12]` bit 0x100. It then writes h`[SK+0x4a]` = bone if bone < h`[SK+0x48]`, else 0xffff.
- **The installer (C).** `model_unit_calculator_bind` 0x807b47b0 runs over a group's units. For each unit it stores
  mu+0x170 = {0x84c58a80, the game object} and mu+0x180 = {`g_84cd81d8`, 0}, then runs the setter inline with the
  object's bone s16 `[[obj+0x20]+0x10]+0x2a`. The delegate vtable 0x84c58a80 has +0 `f_80ba2270` (a member-pointer
  call on the object, I), +8 a clone and +0x10 `f_807b4c60` (returns 1).
- **The callers (C).** `f_806d9c30`, `f_807b1ec0`, `f_807b3660` and `f_807b4c70` call the installer. Their callers are
  the Player character controller (`f_827f2fb0`, "Player_cct"), the chemistry objects (`f_82bbd840`, "ChmObj"), the
  flamethrower (`f_82e00990`), `f_82e98700`, `f_807b1bd0` and `f_807b3250`.
- `model_unit_init` (0x8051ccd8) and `f_814ff970` (from `f_8051e0a0`) clear both fields.

So this is a third record writer: game logic fixes one bone (I: the attach or controller bone) during the engine's
world pass, after the two hooked writers ran. Whether Npc_Navi, Peahat and ReDead install it is U: none of their names
appear in the installer's callers. The other candidates for their 5 of 22 bones are the bone modifiers and IK above.
**Run request:** for those three actors' ModelUnits, log `[SK+0x50]` and h`[SK+0x4a]`, and watch the differing bones'
records after the two writers. A hit inside `model_unit_calculator_calc` or `f_80ba2270` settles it; otherwise log the
writer's PC.

**Recommendation.**

- **Hook the two writers' entries: `f_802c8520`(A, SK) and `f_814f9460`(B, `[SK+0x18]`).** Together they carry every
  group pose, and they are reached only from `f_802c6ac0` and `f_802c7420`.
  - At the entry, the evaluated pose is the handover: the per-bone results (scale, translation, rotation) plus the
    bone binding table. Identify the model through SK, since the mirror knows each ModelUnit's `[mu+0xf8]`, or
    through `[S+0xe8]`.
  - The rotation encoding the three functions read is not decoded (U). Until it is, the pose can be taken at the
    writers' exits as the records they wrote: the same bytes, without reading other engine state.
  - A coarser alternative is to hook the drivers `f_802c6a30` and `f_802c7420` (the group and the mask) and read the
    group's records after them. That is one call per group, but it is a field read, not a handover.
- **Keep the setters.** Bone modifiers and IK arrive after the apply through +0x50 / +0x58 / +0x60 / +0x70.
  - (I) Order matters: a setter call before the frame's apply is overwritten by it.
  - The drivers in stage C (`job_calc_runner`) run after the stage A setters. Whether stage C setters come before or
    after the stage C apply is U.
- **The `[mu+0x168]` set** does not need a call seam: hr can run it itself from the resource, the random start and the
  scene step. Alternatively, the mirror can wrap +0x2a0 to observe it.

**Run requests** (Hyrule Field, as `mirror_calls_5`; the open ones are in [run-requests](run-requests.md)):

1. `debug.watch` on one animated actor's record, for example the player's ModelUnit `[[mu+0xf8]+0x18]` + 0x60·b +
   0x50 (12 bytes), for a few frames. Expect writers `f_802c8520` / `f_814f9460`, the thread (BaseProcExecutor or
   ModuleSystemWorker), and the setter writes after them. The integration patch would need a `texwatch_root_set` for
   the player's ModelUnit.
2. A census of the two writers by thread and stage (patch sites at their entries). This counts the records they
   cover, which should be the 6,605.
3. Whether any shown ModelUnit has `[mu+0x168]` non-null, and the sizes of its three lists.
4. A watch on g+0x241 for one animated group, to find who requests the stage C apply.

### What makes a model draw

These are the tests on the engine's path from a scene's group lists to a recorded draw, in the order the engine runs
them. Each one can drop a model, or all of its shapes, before a draw is recorded. C means traced in the code, I means
inferred, and U means unknown. L is a scene: an entry of `[R+0x38]`, R = `[g_84ea2780]`. It is the same object as
`f_80809e00`'s scene (mutex +0x3220, listeners +0x178). V = `[L+0x3270]` is the scene that holds the view masks, g is a
model group, and mu is a ModelUnit.

**Stage C, the groups** (`job_calc_runner` 0x800998a0). There are two walks with the same tests:

- the population walk over `[L+0x3258]` (count L+0x3250, 0x8009a7b8..0x8009a99c). It appends the passing chains to
  `[L+0x3290]`, the model chains the passes read;
- the walk over `[L+0x3248]` (count L+0x3240, 0x8009abe0..0x8009af48). It calls `cull_cpu_shapes` per passing node
  without an append.

`cull_population_worker` 0x800995a0 is a third copy of the node test (0x80099650..0x80099734), called at 0x8009b094.

| # | Test (drops when) | Code | Field | Who sets the field | Mark |
|---|---|---|---|---|---|
| G1 | the group is not in the list being walked | 0x8009a7f0, 0x8009ac04 | membership of `[L+0x3258]` / `[L+0x3248]` | The scene list `[L+0x3218]` (count +0x3210) gets the group from `f_80809e00`, reached through `model_group_scene_set` 0x80809f50 (g, scene) and `f_80809cb0` when `[g+0x60]` is set; `f_80809a60` removes it. `job_list_reset` empties +0x3240 / +0x3250 / +0x3260 on one branch (0x80671bc0). `scene_group_lists_prune` 0x80671eb0 removes the groups that fail G2. `scene_population_sort` 0x80099350 sorts +0x3258 by w`[g+0x20]`. Nothing copies +0x3218 into the walk lists: the owning actor's per-frame model calc appends the group (`model_group_walk_list_add`, see "Who puts a group in the walk lists" below) | C |
| G2 | g+0x240 bit 3 or g+0x241 bit 0 is set | 0x8009a828..0x8009a83c, 0x8009ac8c..0x8009aca0 | b g+0x240, b g+0x241 | `model_group_create` builds g+0x240 = 1 \| cfg+9 << 1 \| cfg+0xa << 2 \| cfg+0xb << 4 \| cfg+0x19 << 7 (0x809dce54..0x809dce84). Bit 3 is set only if cfg+0xa is above 1, and no other writer of bit 3 was found (I). g+0x241 bit 0 is set by `f_835ae6e0` (its caller `f_82c220f0`): a group release (I) | C for the test |
| G3 | the scene's chain array is full: L+0x3288 + w`[g+0x20]` ≥ L+0x328c skips the group; a chain whose slot index reaches L+0x328c is dropped | 0x8009a884..0x8009a89c, 0x8009a960..0x8009a96c | w L+0x3288, L+0x328c | `job_list_reset` copies +0x3288 to +0x3298 and zeroes +0x3288 (0x806718e8..0x80671900) | C |
| N1 | the chain head's node+0x1e bit 3 is set: the whole chain is skipped | 0x8009a8cc, 0x8009acfc, 0x80099664 | b node+0x1e | `cull_group_node_add` 0x80ddc350 writes 0x30 or 0x32 (0x80ddc400, 0x80ddc580). No writer of bit 3 was found in the model group code (I) | C for the test |
| N2 | node+0x1e bit 5 is clear | 0x8009a8e0, 0x8009ad14, 0x80099678 | b node+0x1e | the same two writes set it | C |
| N3 | w`[mu+8]` & w V+0x3b2c is 0 | 0x8009a8e4..0x8009a8f0, 0x8009ad18..0x8009ad28, 0x8009967c | w mu+8: the views the model is in | V+0x3b2c: reset to 0 in `scene_view_frame_reset` 0x8035c940 (0x8035cac0), then OR-ed with 1 << b`[view+8]` for each view (V+0x138, stride 0x5548) whose h view+0x54dc bit 0 is set (0x8009a52c..0x8009a54c). mu+8: 0xffffffff at construction (`model_unit_construct` 0x811c9fe0, 0x811ca064); `model_component_visibility_apply` 0x82e7a9d0 writes −(shown) for each ModelUnit entry (0x82e7a9ec); `model_component_entry_visible_set` 0x82e7b110 does the same for one entry (0x82e7b1a0); `actor_model_state_update` 0x800d43d0 writes bit 0 only, from the actor's draw state (see "Who clears view bit 0" below) | C |
| N4 | b`[[mu+0x38]+0x31]` & b V+0x3b39 is 0 | 0x8009a8f4..0x8009a900, 0x8009ad2c..0x8009ad3c, 0x80099718 | the material set's byte +0x31 | U for both writers. `debug.modelwalk` already logs both | C for the test |

A node that passes gets node+0x1e bit 6 and b`[mu+0x16]` bit 0 (0x8009a904..0x8009a914). The group's hook `[g+0x48]`
vfunc +0x20 is called with (hook, g, mu, node index). The first passing node of a chain gets bit 2, and the chain is
stored at `[L+0x3290]` + 8·(L+0x3288)++ (0x8009a950..0x8009a974). A failing node has bit 6 cleared. So after the walk,
node+0x1e bit 6 tells which of N1 to N4 passed in this frame. The values 0x32 and 0x72 are the same node before and
after it passes (C).

The steps on the way that do not drop anything (C): g+0x241 bit 2 runs `group_calc_job` (0x8009a84c); h g+0x24c /
g+0x24e attach the group to a parent bone (0x8009a850..0x8009a864); and g+0x240 bit 5 makes the group take the scene's
epoch, marking each ModelUnit with h`[mu+0x12]` |= 0x40 (0x8009b330..0x8009b388). `f_80809cb0` sets bit 5 when a
ModelUnit's +0x278 returns bit 0 (b`[mu+0x300]` bit 0 by default).

**Who puts a group in the walk lists (C).** No pass over `[L+0x3218]` fills the walk lists, and none culls by distance,
radius or view on the way in. A group gets in when its owner's per-frame update calls `model_group_walk_list_add`
0x803f2d60 (g), or one of its inlined copies, which you can find by their capacity loads `[x, #0x3244]`. The add does
the following:

1. It returns unless (b g+0x241 & 3) = 0, w`[g+0x20]` > 0 and b`[[g+0x60]+0x3200]` bit 0 is set (the group has a
   scene, and that scene takes appends).
2. It picks list k = b g+0x24a. The count is at S+0x3240+0x10·k, the capacity at +0x3244 and the array at +0x3248,
   where S = `[g+0x60]`. So k = 0 is the `[L+0x3248]` walk, k = 1 is `[L+0x3258]` (the population walk), and k = 2 is
   +0x3268.
3. It increments the count atomically, stores g if the count was below the capacity, and sets g+0x241 bit 1 even when
   the list is full.

The callers are game logic:

- `actor_model_calc` 0x800cdbe0. It is called from `actor_baseproc_post_phys_job` (+0x488), from `actor_player_calc`
  (+0xdec) and through the pointer 0x84b45fc8. It runs the add inline over the model groups of the holder list
  `[[actor+0x270]+0x1d0]`: count +0x20, entries `[+0x28]` of stride 0x28, entry +0 the group. Only entries whose byte
  +8 is 1 get added (0x800d0234..0x800d02ec, 0x800d1230..0x800d12d8).
- The other inlined copies: `f_80224c80` (from `f_82c20a40`), `f_80406b80`, `f_804295a0`, `f_805242e0`, `f_82c490c0`
  (pointer 0x84b46028, the slot next to `actor_model_calc`'s) and `f_8325c580`. A copy at 0x8034ed08 lies in a
  function with no callers that `dynres_a` covers.
- `model_group_walk_list_add` itself, from `f_8007a490` (the job scheduler's system model `[obj+0x840]`), `f_803f2f60`,
  `f_804a0c80`, `f_836c0470`, `f_836cd490`, `f_836d49d0`, `f_83af4330` and `f_83b4b5a0`.

So the walk lists hold the groups whose owner ran its model calc in this frame, and whose holder entry +8 is 1. That is
a game-logic request ("this group wants drawing"), not a culling pass: an actor that does not execute, or that does
not run its post-physics model calc, adds nothing. `job_list_reset` either empties the three lists each frame (the
branch with (a1 & [L+0x3b14]) bit 0 clear, 0x80671bc0) or keeps them and only prunes them (`scene_group_lists_prune`).
Which branch runs in play is U.

**What b g+0x24a picks (C unless marked).** The list index follows the group's node count and g+0x240 bit 6:

- Resetting a group writes (b g+0x240 >> 5) & 2, so 2 when bit 6 is set and 0 otherwise. The sites are
  `actor_preactor_render_update` 0x83b0c068, `f_804295a0`, `f_831e1e80` and `f_835ae810`.
- Adding a node writes 2 when g+0x240 bit 6 is set, 1 when the node count w`[g+0x20]` is now ≥ 2, and leaves the
  byte as it was otherwise. The sites are `cull_group_node_add` (0x80ddc43c), `f_8051b820` (0x8051bb04) and
  `f_835ae9b0` (0x835aeafc).
- `job_list_build_b` 0x80c7dbb0 ORs 0x40 into the scene's own group `[L+0x3300]`+0x240 and sets its +0x24a to 2.
  That group holds the node L+0x3b88, made just before it; the node's name is the vfx3 placement array (I: the
  effects group).

So list 0 holds the one-node groups, list 1 the groups with two or more nodes, and list 2 the bit-6 groups. The lists
are not layers or views. `job_calc_runner` walks list 1 (count L+0x3250, array +0x3258; 0x8009a7b8, 0x8009a7f0) and
list 0 (L+0x3240 / +0x3248; 0x8009abe0, 0x8009ac04) with the same node tests. Only list 1 goes through the chain array
and `scene_population_sort` (I: a group with one node has no chain to order). At 0x8009917c..0x80099188 it copies the
headers of lists 0 and 1 into the per-frame slot L+0x3400 + stride·b`[L+0x14]`, but not list 2. No reader of list 2
(L+0x3260 / +0x3268) was found in the model or job code (U). `f_832c3ee0` and `f_8161f8a0` read +0x3260 of other
objects: a physics pool's linked-list node and text layout. **Run request:** watch the count L+0x3260 for one frame
and log its readers.

The g+0x241 values in the run follow from the add, not the reverse. `cull_population_worker` iterates the groups it
was handed (`[job+0x70]`, count `[job+0x68]`), and calls `model_group_frame_update` 0x800ad910 for each one. That
function returns the G2 test. On a pass it clears bits 0, 1 and 6 (& 0xbc, 0x800ad95c), then sets 0x28 and 0x40
(0x800ad984, 0x800ad994). When g+0x240 bit 5 is set and the scene epoch `[[g+0x60]+0x3bfc]` differs from w g+0x244, it
also marks the units h`[mu+0x12]` |= 0x40 and stores the epoch. On a fail it only clears bits 1, 2 and 6 (& 0xb9). A group
that is never added therefore keeps g+0x241 = 0 (C).

Who writes the holder entry's byte +8 is U. The seam reads the result: membership of `[L+0x3248]` / `[L+0x3258]` after
the appends. **Run request:** for a never-drawn group (a bird swarm, Dm_Locator), log whether its owner's
`actor_model_calc` runs at all, and the holder entry's byte +8 and b g+0x24a if it does.

**Who clears view bit 0 of w`[mu+8]` (C).** `actor_model_state_update` 0x800d43d0 takes a0 = the actor's draw
state D, with D+0x18 the actor. That D = `[[actor+0x270]+0x260]` is I, from `f_8306f610`'s read of +0xe5 there. It is
called by `actor_model_calc` (+0x130, +0x218) and `f_80406b80`. When D+0x120 bit 11 (0x800) is set, it does the
following:

1. For each ModelUnit of the holder's main group (`[[actor+0x270]+8]` vfunc +0x7c0, default `[comp+0x18]`), it writes
   bit 0 of w`[mu+8]` = b D+0xe5 bit 0. The units are `[g+0x18]` of stride 0x38, count min(w g+0x10, h g+0x248)
   (0x800d6bdc..0x800d6c04 clear, 0x800d8db0 set).
2. It does the same for every group of the holder list `[[actor+0x270]+0x1d0]` (0x800d6f9c..0x800d6fc4, 0x800d6fd8).
3. It clears bit 11 and sets D+0x124 bit 9 (0x800d6c30).

Only bit 0, the main view, is written. This gives 0xfffffffe on a unit that was 0xffffffff.

D+0xe5 is game logic:

- `model_draw_state_visible_set` 0x82e3d280 (D, b) stores b & 1 and sets D+0x120 bit 11 when the value changes. It is
  called with 0 by actor-logic vfuncs (pointers 0x84b75208, 0x84b75220, 0x849f3420, 0x849a2ca8, and 0x849a1000, which
  names Item_Bomb and Item_Bombchu). It is called with 1 by the vfunc at 0x849f3430, the pair of 0x849f3420. It is also
  called by `f_8306f750` (ShootableArrow, Chemical) with 0.
- `model_draw_state_reset` 0x8088e1f0 sets it to 1 (0x8088e52c), with 16 callers.
- `f_82eaa470` (from `f_82ea8f70`), `f_82eaab40` (from `actor_player_calc`) and `f_8306f130` store 0 with the dirty bit.
- `actor_model_state_update` copies a linked actor's value: `[[A'+0x270]+0x260]`+0xe5, where A' is the actor of the
  link D+0x260 (0x800d5604..0x800d5634). It does so when that state's +0x125 bit 1 is set, or when D+0x120 bit 12 or
  D+0x128 bit 13 is set.

So the 0xfffffffe on Land_LonLon_Carriage_A_01, DrawBridge_A_02 and HidingHoleCover_A_01 is their actor logic hiding
them in the main view, or hiding a linked parent (I: which of the writers above did it is not traced). It is a request
from the game, not a cull. **Run request:** watch the store to D+0xe5 for those three actors, and log the caller and
the link D+0x260.

**The DuplicatedModel writer (C for the store).** A run found that neither `actor_model_state_update`'s stores nor
the D+0xe5 stores ran before p1500. The other writer is `duplicated_model_setup` 0x82e0b9d0, a method of the
DuplicatedModel component (vtable slot 0x84b68b30). The component is at comp, with comp+0x18 the actor and comp+0x10
the parameter holder. The method builds the "%s_Child%d" child models and reads "DuplicatedModel_OverwriteModelNum".
At 0x82e0c518..0x82e0c588 it clears bit 0 of w`[mu+8]` for every unit of the actor's main group
`[[[actor+0x270]+8]+0x18]` (stride 0x38, count min(w g+0x10, h g+0x248)). The model must first pass the
`[model]+0xf8` vfunc check against `g_84cd9d58`. It skips the clear only when the resolved parameter's byte +0x60 is 1
and the child count w`[comp+0x20]` (set at 0x82e0bf0c) is ≥ 1.

So a DuplicatedModel actor hides its parent model in the main view and draws the children. That this is the writer for
the 10 units the run saw (the bird swarms, Carriage, HidingHoleCover, DrawBridge) is I. **Run request:** count the hits
at 0x82e0c584 from boot to p1500, and log the actor name and mu for each.

**Stage C, the model** (`cull_cpu_shapes` 0x8009bb80, per node that passed; 0x8009ac48, 0x80099700):

| # | Test (drops when) | Code | Field | Who sets the field | Mark |
|---|---|---|---|---|---|
| M1 | no shape is visible: h`[mu+0x24]` = 0 | the shape loops run over h`[mu+0x24]` entries of `[mu+0x30]` (for example 0x8009c200..0x8009c2d0) | h mu+0x24, `[mu+0x30]` (shape item indices) | Rebuilt by `model_unit_shape_item_set` 0x8051dd50 and by `model_visible_shapes_rebuild_a` 0x80517350 / `_b` 0x80517620. They keep the items whose vfunc +0x20 returns bit 0, then set h`[mu+0x12]` bit 9. Slot +0x1c8 (`model_unit_shape_visible_set` 0x835b61f0) writes bit i of `[mu+0xe8]` and, on a change, calls `[mu+0x148]`(mu+0xd8). Slot +0x90 (`model_unit_bone_visible_set` 0x835b5810) does the same for `[mu+0xe0]` and `[mu+0x140]`. The defaults come from the resource (+0x1b8 / +0x1c0) | C for the writers. That the two rebuilds are the `[mu+0x140]` / `[mu+0x148]` callbacks is I (no pointer to them was found). What item vfunc +0x20 reads is U |
| M2 | the cull flags F = a1 & h`[mu+0x10]` turn on the sphere test (bit 3) and the occluder (bit 4) | 0x8009bbfc | h mu+0x10 | the constructor: 0xbe ([shadows](shadows.md) "The model flags") | C |
| M3 | instanced (X = `[mu+0x48]` != 0): no instance has I+0x86 bit 0 and the view's bit in `[I+0x70]`; or h`[X+0x22]` = 0 | `cull_instances_view` 0x8363c5d8; the draw-time test 0x800716e8.. | h I+0x86 bit 0, w I+0x70 | `instance_array_alloc` 0x80ed7770: +0x86 = 0x43 (bit 0 set), +0x70 = ~0. `model_component_models_build` clears bit 0 on the component's instance records (0x82e794d0) and sets comp+0xa4 bit 0 and comp+0xa0 bit 3 (0x82e79560, 0x82e79564). The component's vtable 0x84b6cd00: +0x68 `model_component_show` 0x82e7aae0 clears comp+0xa4 bits 0 and 1; +0x78 / +0x80 set bits 1 / 2 (`model_component_hide_a` 0x82e7aa80, `_b` 0x82e7aaa0); +0x88 clears bit 2 (`model_component_unhide_b` 0x82e7aac0). Each then calls `model_component_visibility_apply`(comp, comp+0xa4 == 0). That function writes bit 0 of every instance entry (0x82e7aa3c, 0x82e7aa54), and w`[mu+8]` (N3) of every ModelUnit entry, but only when comp+0xa0 bit 3 is set. Pre-actor instances: [pre-actor](pre-actor.md) "the record's draw bit" | C |
| M4 | the view tests: near, the 4 planes and the occluder, on the model sphere `[mu+0x60]` (not instanced) or on X's bounds and each instance's sphere | 0x8009dec4..0x8009df44; `cull_instances_view` | the world matrix through the spheres | the world setters (+0x298 `model_world_matrix_set`, the pose writers); [shadows](shadows.md) "Recipe: the per-view instance cull" | C |
| M5 | a distance or DisplayRadius cut | — | — | The LOD table T ([shadows](shadows.md), `work/handover/re-model-lod.md`) only picks a LOD. No test that drops a model by distance was found. The instance LOD pick `f_836b82e0` is not read | U |

**The pass** (`render_job_record` 0x80084de0, "Recipe: read the game's draw lists" steps 3 and 4 below):

| # | Test (drops when) | Field | Who sets the field | Mark |
|---|---|---|---|---|
| R1 | item mask & the pass record's mask is 0 | w T+8 | U (the queue appender is U) | C for the test |
| R2 | the pass slot p = b`[SI+0x2c+pass byte]` is 0xff | SI+0x2c.. | `model_unit_shape_item_set` copies the record's bytes (0x8051ddf8..0x8051de6c). Slot +0x1e0, `model_unit_material_pass_slot_set` 0x8051a450 (mu, material, pass, value), rewrites it for each item of that material (0x8051a488) | C |
| R3 | the program index s8 `[SI+0x3b+p]` is −1, or the program entry's `[e+0]` is 0 | SI+0x3b.., `[SI+0x60]` | the program selection ([program-selection](program-selection.md)) | C for the test |
| R4 | the LOD index ≥ (h`[SI+0x1e]` >> 4) & 0xf (inline drawing only) | SI+0x1e | load | C |
| R5 | the instance count h`[SI+0x5c]` is 0 | SI+0x5c | slot +0x260 (`model_unit_items_instance_count_set` 0x835ba170) writes it on every item (0x835ba1b0) | U for the effect of 0 |

**The calls the dormant models still get are not visibility.** Slot +0x128, `model_unit_material_param_set`
0x80513400 (value, mu, material m, param), writes a 32-bit value into the material copy `[mu+0x108]` + 0x80·m (or
`[[mu+0x110]+8m]`) at `[copy+0x48]` + h`[param+0x10]`. It sets the parameter's dirty bit in `[copy+0x10]` and copy+0x2c
bit 0, and resets the copy bits of h`[mu+0x14]` (C). Slot +0xf8, `model_unit_material_bool_set` 0x835b5a50, is the same
for a boolean (value & 1) (C). Slot +0x198 (`f_80520880`) clamps an index against the material's parameter record
(`f_805203a0`). The part read writes no visibility field (I). Slot +0x240 sets SI+0x58 bit 3, a bit of the state key
(the cull face), not a visibility bit (C). The model component's per-frame calc makes these calls whether the model is
drawn or not (I).

**Which test holds back each dormant class (I).** All of them get no +0x298 call. In the model component,
`model_component_entries_place` 0x82e7af30 makes that call for each ModelUnit entry (0x82e7b0c4, from `f_82ddf990`). A
ModelUnit it never reached was not placed by its component.

- Inventory items (Item_Bomb and the others), chest contents and fairies are actors that exist without being shown.
  The most plausible test is G1: their group was never given a scene (`[g+0x60]` = 0, no `f_80809e00`). The other
  candidate is N3 / M3: their component is hidden (comp+0xa4 != 0), which sets w`[mu+8]` = 0 or clears the instances'
  bit 0 when comp+0xa0 bit 3 is set.
- Dm_Locator and Tapestry_ChallengeMenu are cutscene and menu models that the game never shows in the field. The
  candidates are G1 and N3, as above.
- The bird swarm: M3 (instances without bit 0) or M4 (instances or a sphere far from the camera).
- At the origin with the identity matrix, M4 drops any model whose local bounds are out of view. So for the classes
  above, a model that passes G1 to M3 is still not drawn in Hyrule Field.

The raw-word diff could not see these fields. The scene lists, the component's +0xa0 / +0xa4, the instance records'
+0x86 and the frame-exact node bit 6 are outside the ModelUnit and group bytes that were compared. Two exceptions:
w`[mu+8]` would have separated the sets if it differed, and node bit 6 needs a read after the walk.

**For the mirror.** The mirror can take each field at its setter rather than read the engine's lists:

- `model_group_scene_set`, `f_80809e00` and `f_80809a60`, for G1;
- `model_component_visibility_apply` and `model_component_entry_visible_set`, for N3 and M3;
- slots +0x90, +0x1c8 and +0x1e0, for M1 and R2;
- +0x298, for M4.

**Run request** (Hyrule Field, two models: one dormant, such as Item_Bomb, and one drawn actor model; a few frames):

1. The group: `[g+0x60]`, b g+0x240, b g+0x241, w g+0x20, and whether g is in `[L+0x3218]` (count +0x3210),
   `[L+0x3248]` (+0x3240) and `[L+0x3258]` (+0x3250) for each L in `[R+0x38]`.
2. Each node, at 0x8009a8c0 (before the test) and at 0x8009a94c (after): node+0x1e, w`[mu+8]`, b`[[mu+0x38]+0x31]`,
   w V+0x3b2c and b V+0x3b39.
3. At the entry of `cull_cpu_shapes` (0x8009bb80, x0 = mu): whether it is called for mu; h`[mu+0x24]`, h`[mu+0x10]`,
   the sphere `[mu+0x60]`, and `[mu+0x48]`. If that is non-zero: h`[X+0x22]` and each I's h+0x86 and w+0x70.
4. The owning component (`[[actor+0x270]+8]`, the model component): comp+0xa0 and w comp+0xa4.
5. At `render_job_record`'s item read (0x800894f4): whether any item has `[SI+8]` = mu.

The first failing step is the test. If the dormant model fails nowhere before 5, the test is R1 to R5 or the queue
appender (U).

### 1a for the foliage and terrain modules

These two systems have no ModelUnit state worth mirroring; their game-logic state is elsewhere. Their own hook
points, all `before` or `after` rows:

| System | Hook | What to record |
|---|---|---|
| Foliage | the foliage ModelUnits reach `cull_group_node_add` like any other (through `cull_gpu_objects_create` and `job_list_build_b`, C): the mirror sees them with the implementer vtable 0x84b44a90 | which of the 16 kinds exist in the scene |
| Foliage | `foliage_placement_file_load` 0x80388c00 and `foliage_unit_placement_file_load` 0x80c63b80 | the placement files requested: the loaded unit set |
| Foliage | `cull_frame_begin` 0x805879e0, after | the per-frame context `vegetation_ctx_update` built (wind, player, interaction records) and the cut queue's state |
| Foliage | `grass_cut_task_notify` 0x82c23d00, before | each cut delivered: the reference for hr's own cut test |
| Terrain | `tera_scene_load_tscb` 0x80a34fa0 | which terrain scene is loaded |
| Terrain | `terrain_tile_load` 0x80c17040 | the tiles loaded |
| Terrain | `tera_scene_view_update` 0x80a3ba20, before: the LOD scale argument | the per-view LOD scale and, from the view, the LOD centre |
| Terrain | `draw_deformable_model` 0x80435bc0, before | that the terrain drew in this pass (already a `diag_trace.c` site) |

### Plan: B2 for the terrain and the foliage

Decided on 2026-11-26: the terrain and the foliage are taken at their module entries, the terrain first ("everything
has to go to the renderer eventually"). The map-name-plus-files alternative below is not taken. hr follows the game's
loads as they come (streaming), on the loader's timing; it does not load the whole map up front. The cut event is the
one value hr will feed back to game logic. The terrain and the foliage are not ModelUnits, so the model mirror does
not see them, and in `mirror_draw_7` they make up most of the 22 % of nld pixels that differ. The proposal applies the
mirror's rule to these two modules: hr records the game's handover calls at the module boundary, and builds
nothing from the modules' run-time state.

**What hr's code needs (the zoo's inputs today):**

| Module | hr entry | Inputs | Where the zoo gets them |
|---|---|---|---|
| Terrain | `hr::load_terrain` (hr/terrain.h) | the terrain scenes (`TerrainScene`: the tscb, the pack that holds it, the placing actor's translate), the bake category (`terrain_bake_category`), the eye that picks the tiles | the map's GameBancParam and the bancs (`hr::load_map`); the eye from the scene's camera |
| Foliage | `hr::Foliage::load` and `uboctx` (hr/foliage.h) | the banc's placement files (`banc_main`), the ResFoliageScene, and per frame the camera block and eye; the untraced UboCtx words and blocks | the map (`banc_main`); `STOPGAP(foliage-ctx)` and `STOPGAP(foliage-blocks)` from a sample's capture |

**Where the game hands them over (the hooks, all before or after a call, as listed in "1a for the foliage and
terrain modules"):**

| Module | Call | What hr would take | Replaces |
|---|---|---|---|
| Terrain | `tera_scene_load_tscb` 0x80a34fa0 | the scene loaded (its tscb) and, from its caller, the placing actor's translate | the map's TerrainArc list from files |
| Terrain | `tera_scene_view_update` 0x80a3ba20 | per frame and view: the LOD scale (its argument) and the view, the LOD centre | the zoo's scene eye |
| Terrain | `terrain_tile_load` 0x80c17040 | the tiles the game loaded: a cross-check of hr's tile choice, not an input | — |
| Foliage | `foliage_placement_file_load` 0x80388c00, `foliage_unit_placement_file_load` 0x80c63b80 | the placement files loaded (the kind and file names) | `banc_main` and the zoo's placement list |
| Foliage | `cull_frame_begin` 0x805879e0, after | the frame's context: wind, player position, interaction records | `STOPGAP(foliage-ctx)` for the words that come from game logic |
| Foliage | `grass_cut_task_notify` 0x82c23d00, before | each cut the game delivered: the reference for hr's cut test | — |

**What the mirror cannot take from these calls (U today):**

- The caller of `tera_scene_load_tscb` and how the placing actor's translate reaches it (the terrain offset). The RE
  agent reads it before any hook is written.
- The bake category (`terrain-bake-category`): it is the map's GameBancParam value, which the game reads from files
  as hr does. A call that carries it is not known.
- The interaction records' source (`foliage-ctx`, [foliage](foliage.md)).

**How it would be built.**

1. The terrain first. Record the scenes at `tera_scene_load_tscb` and the view at `tera_scene_view_update`, then call
   `hr::load_terrain` from the mirror draw with those inputs. Check it with the same verifier run: the terrain draws
   of the game's main pass.
2. Then the foliage. Record the placement files and the frame context, and load `hr::Foliage` with them. The blocks
   still come from `STOPGAP(foliage-blocks)` until they are derived.

**The alternative not taken.** Keep the inputs from files (the zoo's `hr::load_map` on the map the game loaded). It
needs only the map's name from the game, but it would not follow streaming or cuts.

### 1b: the calls, through the vtables

To record what game logic hands over (not what the engine made of it), the setters' calls are intercepted at the
ModelUnit interface.

**The inlined slots.** Thirty slots have a default-pointer table at 0x84ca3078: an entry holds the slot's default
function, and a caller that devirtualised the slot loads the entry, compares it with the object's slot, and runs its
inlined copy only when they are equal. The code references to each entry are therefore the inlined sites
(`work/handover/tools/integration/inlined_slots.py --sites` lists them; C). There are 227 sites in all. "Game" below
means the game's range (0x82200000..0x83480000) or a hot function only the game's vtables or callers name; "?"
marks a hot function classed by its callers.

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

The other setters (+0x58, +0x80, +0x90, +0xb8, +0xf8, the material setters +0x108..+0x188 but +0x128 and +0x158, and
+0x1c8) have no default-table entry and no direct callers: every call is virtual.

**How each is intercepted: one mechanism for all.** An object whose slot holds anything but the default fails every
guard, so every caller takes the virtual call. The mirror therefore gives each ModelUnit, at `model_unit_init`, a copy of
its vtable with thunks in the setter slots. This covers all 227 sites with no patch at any of them, and needs no write
to the image's read-only data. Code pointers in this runtime are host function pointers, so a slot can hold a host
thunk directly. The read slots keep their defaults in stage 1, so their inlined copies still run at full speed. The
run confirms it: +0x298 and +0x50 calls from the guarded callers reach the thunks.

The same mechanism makes the interface cut viable: hr's own ModelUnit has its own vtable, so all 30 guards fail and
every caller calls hr. Two costs remain:

- The inlined read paths become virtual calls (+0x78 in 18 functions, +0x1e8 and +0x1f0 at 30 sites each).
- Fields that game code reads directly, without a slot, must stay where they are (the layout table above). That
  count is still open.

The slots the thunks wrap: +0x50, +0x58, +0x60, +0x70, +0x80, +0x90, +0xb8, +0xf8, +0x108..+0x198 (the material
parameter setters), +0x1a0 (reset a material's parameters), +0x1a8 (copy them from another model), +0x1c8, +0x298.
For +0x80, which hands out the bone's world matrix for writing, the thunk records the bone only. The calls' argument
layouts are in `games/oot/patches/model_mirror.c` `record`.

### The camera handover

The game's camera objects hand their view and projection to the framework objects the engine reads. The mirror takes
them where game logic finishes writing them, in `camera_view_loop` 0x804e48c0 (C; `mirror_cam_3`, Hyrule Field):

| What | Where game logic writes it | Hook | Values |
|---|---|---|---|
| The view | the game camera C (x19) writes eye, target and up into the framework camera V = `[[C+0x18]+8]` (doubles +0x60..+0x88, floats +0x38, +0x44, +0x50; 0x804e4e58..0x804e4ed0). V's view matrix (+8, 3×4 rows) is then computed inline or through V's vfunc +0x20 (`f_807339c0`); both paths join at 0x804e5068 | `hr_host_camera_view` at 0x804e506c | rows, eye, at, up |
| The projection | under the camera mutex, C's near +0x134, far +0x138, fovy +0x13c, aspect +0x140 and offset +0x144 go into the framework projection P = `[[C+0x18]+0x10]` (+0x98, +0x9c, +0xa0, +0xb0, +0xb4; sin, cos and tan of fovy/2 at +0xa4..+0xac), 0x804e52e4..0x804e5348 | `hr_host_camera_projection` at 0x804e534c | near, far, fovy, aspect, offset |

hr builds its own projection matrix from these parameters. The engine's camera block is not read.

The engine takes the camera in `f_8035a240` (from `job_calc_runner`, calc stage C). View 0 takes the layer
L = `[pipeline+0x5f0]`: the matrix of `[L+0x78]`+8 and the projection `[L+0x80]` (`[L+0x1f0]` instead when
h`[L+0x8a]` has bit 1 and one of bits 0 and 5). The mirror's cross-check hook sits at that call (0x8035a2d4).

At p1500, four game cameras hand over each frame (1006 updates each). The main view's camera is the one at eye
(−0.045, 151.997, 28.334), with near 0.1, far 25000, fovy 0.8727 (50°) and aspect 16/9. In 997 of 997 takes, the
engine's main view took exactly the matrix and parameters last handed over.

`STOPGAP(camera-main-binding)`: which game camera feeds the main view is taken from the engine's take (the layer's
`[L+0x78]`). The game-logic call that binds a camera to the layer is not found yet.

### Step 3: hr draws the mirror

With `--set hr.host=1 --set hr.mirror=1 --set hr.mirror_draw=1`, hr draws what the calls placed, in the game's process,
with its own renderer (`hrhost/mirror_draw.cpp`):

- The model's file comes from its resource. `model_resource_setup` 0x804558a0 receives the loaded bfres (`[x0+0]`, the
  ResFile): its name (+0x20) is the file's, `Model/<name>.bfres.zs`, and it lists its models (+0x28, 0x78 bytes each;
  the dictionary +0x30 holds the count at +4). `model_unit_init` 0x8051c740 receives the ResModel a unit is made from
  (its init record's +0). This names every unit, including the second family. When a model's file is first known
  (`hr::Mirror::on_model_named`), the file is queued to hr's worker thread, which loads it with its programs and
  textures.
- The actor-info words come from `model_unit_actor_info_flags` 0x80511b90, after its call in `model_instance_setup`
  (0x80513540; x28 = Q = `[[mu+0x78]+0x18]`): the flags Q+0x88, the DisplayRadius Q+0x20 (−1: no ActorInfo row) and
  the half diagonal Q+0x24.
- The shape block world offset follows `model_world_matrix_set` 0x802ce300. An instanced unit (`[mu+0x48]`) takes the
  identity matrix, so its offset is zero. Otherwise, with h`[mu+0x2fc]` bit 7 clear, the offset is zero and the rows
  keep the translation. With bit 7 set, each translation component t gives i = (int)(t × C) and the offset i / C, and
  the rows keep t − offset (bit 8 records that). C is `[mu+0x2dc]`, 0.1, which only the constructor writes
  (`model_unit_construct` 0x811c9fe0). Bit 7 is `model_instance_setup`'s, `hr::world_offset_zero` in reverse.
- At `debug.dump`'s present, after the fence's cross-check, `hr::Mirror::draw_set` gives the shown groups' models: a
  model at its last world call (rows × scale), an instanced model at the drawn instances (flag bit 0) of the last set
  handed over. A model with neither is left out. The camera is the main view's handover ("The camera handover").
- The worker draws them at bind pose into a 1920×1080 target with hr's passes and writes `hr_<present>/` in the run
  folder: `bloom/nld.bin`, `draws.tsv` and the verifier's trace. Check it with
  `tools/verify/verify.py targets <run> <run>/hr_<present>` and `inputs` (the run needs `debug.dumpraw=1` and
  `debug.blockdump=<present>`).

`mirror_draw_7` (Hyrule Field, p1500): 695 models, 1635 placements, all with a loaded file (557 files), and
6587 draws. nld diverges on 22 % of the pixels. Nearly all of them are where the game is nearer, that is, what hr does
not draw: the terrain and the foliage, which are not ModelUnits and need their own handover. The verifier matches 1554
of the game's 2642 main-pass draws to hr's by code keys and world position. Of hr's draws, 5101 have no match: the
dormant models that the second family's names added (the bird swarm leads), and rocks and cliffs, which "What makes a
model draw" accounts for. The environment is `STOPGAP(mirror-draw-env)`.

**The draw tests in the mirror.** The mirror takes these fields at their setters:

- The views word w`[mu+8]` (N3) and the instance records' bit 0 (M3) come from `model_component_visibility_apply`
  0x82e7a9d0 and `model_component_entry_visible_set` 0x82e7b110.
- The group's flag byte g+0x240 (G2) comes from `model_group_create` (0x809dce84, its last store).
- The release (g+0x241 bit 0) comes from `f_835ae6e0`.

`hr::Mirror::draw_set` leaves out what fails, and the mirror draw lists the result in `hr_<present>/held.tsv`.
At the fence, `mirror_drawtests.tsv` in the run folder holds each test's engine fields for every node of the shown
groups. This file is a cross-check, not an input.

`mirror_draw_8` (Hyrule Field, p1500) shows which test holds back the dormant models:

- **G1 at the walk lists: 342 units.** Their groups are in the scene's list `[L+0x3218]` (`f_80809e00`, the mirror's
  "shown"), but not in the walk lists `[L+0x3248]` / `[L+0x3258]`. This class covers the bird swarms,
  Tapestry_ChallengeMenu, Dm_Locator, Shootable_DekuSeed, the inventory items and the cuccos. Every group that is
  never listed has g+0x241 = 0, and the listed ones have 0x68. `f_800ad910` (from `cull_population_worker`) sets bits
  3, 5 and 6 there, and `scene_group_lists_prune` clears bit 6 when it removes a group. The owner's model calc appends
  the group ("Who puts a group in the walk lists"). The mirror cannot yet tell this class apart and still draws it.
- **N3: 5 units** (Land_LonLon_Carriage_A_01, Land_HrlField_DrawBridge_A_02, Land_HrlField_HidingHoleCover_A_01 and
  two unnamed). Their w`[mu+8]` is 0xfffffffe with the main view's mask at 1: `actor_model_state_update` writes view bit 0
  from the actor's draw state D+0xe5 ("Who clears view bit 0"). The component's setters never wrote 0 in this run.
- **M3: 2 units** (Land_HrlField_Torch_A_01, Land_HrlField_FlagEmblem_A_01): no instance with bit 0. The mirror
  agrees.
- **283 units pass G1 to M3** and are drawn by both, or are dropped later (M4, the pass tests).

The pose writers' census (the same run, to the fence at p1500):

- `f_802c8520` runs mostly on BaseProcCreateAndDeleteThread, after stage C (4799 calls, 1.32 M bone records). The
  BaseProcExecutors call it in stages A and C, and ModuleSystemWorker4 in stage C.
- `f_814f9460` runs in stage C on the executors and ModuleSystemWorker4 (about 20 calls).
- 74 shown units have `[mu+0x168]`. For example, the water planes have one list with one entry at +0x20 / +0x28 and
  none at +0x10 or +0x30.

**hr's own culling and LOD in the mirror draw.** An instance of a pre-actor type gets the main view's per-instance
cull as in the zoo. Its world sphere is computed from the handed-over record rows and scale
(`hr::instance_world_sphere`); the draw bit is the handed-over flag bit 0. In `mirror_draw_9`, this removes the
"side plane" and "near" classes of the main view: hr's draws fall from 6587 to 4875, and the 1554 matched draws stay
matched.

The LOD rule does not run yet, because the mirror draw's scene has no `hr::ModelLod`. The mirror takes these LOD inputs
from calls: Q+0x88, Q+0x20 and Q+0x24 (`model_unit_actor_info_flags`). These inputs have no game-logic call:

- Q+0x40 and Q+0x44 (the placement's `GameModelController_LodStartDistCoef` and `_LodMaxLevelDistScale`). The engine's
  `shape_block_lod_seed_write` writes them (`stp` at 0x800a97e8: x26 the unit, x20 Q), from the placement's
  parameters.
- The owner's words S+0xe20, +0xe30, +0xe36 and +0xd84..+0xd90, and ModelLodParam MaxLevelDistScale.
- The per-unit Q+0x38, +0x3c, +0x84, +0x87 and Q+0x88 bit 5. Their writers are not found (`hr::ModelLod`).
- The shape seed (c4 +0x34): murmur3 of the placement's banc Hash. `f_805cf0e0` writes it at banc load, which a hook
  could take.

**The draw request in the mirror.** The mirror takes the walk lists at their writers. Game logic appends each group it
wants drawn this frame (see "Who puts a group in the walk lists"), and the mirror hooks the store of g into the list in
`model_group_walk_list_add` and in each inlined copy. These are the ten stores of the nine functions that load the
capacity +0x3244: 0x803f2db0, 0x800d02e8, 0x800d12dc, 0x80224e60, 0x8034ed18, 0x80409d90, 0x8042a6dc, 0x8052436c,
0x82c49150 and 0x8325d660. The host's fence (the entry of `frame_wait_present_acquire`) closes each frame's window, and
`Mirror::draw_set` draws only the groups that were requested in the window it closed. That is test G1. The item keeps
the list index b g+0x24a.

- In `mirror_draw_12` (p1500), the cross-check at the fence compares the window with the engine's three lists. 62
  groups match. None is in another list, none is only in the engine's lists, and none is only in the mirror's window.
  The hook set is complete.
- hr's main-pass draws fall from 2239 to 941 (the game has 850, terrain and foliage included). Unmatched hr draws fall
  from 5101 to 734, of which 64 are the 64×64 passes. 1551 of the game's 2754 main-pass draws match (1554 before).
  Most remaining unmatched draws are Obj_Tree_A_01's Leaf, Trunk and trunk_lod (36 each, which is the LOD item) and
  rock and stone placements.
- Run request answer: the bird swarms' owners run `actor_model_calc` in the dump's frame, and their holder entries have
  byte +8 = 0 and b g+0x24a = 0, so the add skips them. The owners of Dm_Locator, Tapestry_ChallengeMenu, the item
  models, cuccos and fairies do not reach `actor_model_calc` with these groups in that frame.
- List use: list 0 (+0x3248) had 58 requested units and list 1 (+0x3258) had 234. Nothing was requested into list 2.
  `job_calc_runner` walks lists 1 and 0 (0x8009a7f0, 0x8009ac04). Both walks apply the same G2 and N tests and call
  `group_calc_job` and `cull_cpu_shapes`. Only the walk of list 1 fills the chain array L+0x3288 (capacity +0x328c,
  test G3), and `scene_population_sort` sorts list 1 by w`[g+0x20]`. `job_calc_runner` does not read list 2; its
  readers are `f_8161f8a0` and `f_832c3ee0`. Whether the lists draw differently is U.

View bit 0 of w`[mu+8]` is taken at `actor_model_state_update`'s four stores (0x800d6c00 and 0x800d6fc0 clear it,
0x800d8dc0 and 0x800d6fe8 set it). None of them ran in `mirror_draw_12` from boot to p1500. Neither did the D+0xe5
stores in `model_draw_state_visible_set`, `model_draw_state_reset` (0x8088e530) or the link copy (0x800d5630). The
0xfffffffe words therefore have another writer. Ten units have such a word: the three bird swarms, Carriage_A_01,
HidingHoleCover_A_01 and DrawBridge_A_02. All of them are left out by G1 in this frame, so the draw does not depend on
it. N3 now tests bit 0 against the main view's mask, `STOPGAP(main-view-mask)`.

Results from `mirror_draw_16`:

- **`duplicated_model_setup`.** Its clear at 0x82e0c584 (x10 the unit, x11 the word, `[x19+0x18]` the actor) ran four
  times from boot, at p390..p400. Each time it cleared the bit on a bird swarm unit (Few, two Tree, Ground). It is now
  hooked into `Mirror::model_view_bit0`.
- **Carriage, HidingHoleCover and DrawBridge.** Each has a second unit whose word is 0xfffffffe and which is requested
  into a walk list, so the mirror drew it while the game did not. Neither this clear nor the four stores of
  `actor_model_state_update` ran on these units. The writer is `f_804295a0` (see "The writer found" below).

**Other writers of bit 0 of w`[mu+8]` (C for the stores; that one of them hit these units is I).** A scan for a
load of +8, a bit 0 clear or insert and a store back to +8 finds these, beside the two known writers:

- `actor_link_unit_view_bit0` 0x800d4120 (x0 unused here, x1 = A). It is called from `actor_model_calc`
  (0x800ce478, 0x800ce9f4) with A = `[actor+0x3d8]`, and from 16 other sites. In `actor_model_calc` the call runs
  when actor w+0x4a8 bit 0 is set, A+0x98 bit 13 is set, actor w+0x2c is not in 7..11 and actor w+0x30 bit 16 is
  clear. Just before the call, it clears A+0x98 bit 11 atomically (`ldclr` 0x800ce45c, 0x800ce9d8).
  - v = (w`[A+0x98]` & 0x800f83) == 0x800 (0x800d4134..0x800d4164).
  - For each of the two links `[A+0x70]` and `[A+0x78]`, the link L must satisfy `[L]` == A. mu is
    `f_80359200`(`[A+0x68]`). The function writes h`[[L+8]+0x86]` bit 0 = v (an instance record).
  - When mu+0x48 is 0 (not instanced), bit 0 of w`[mu+8]` becomes v, and is stored only when it changes
    (0x800d42dc..0x800d42f8, 0x800d4300..0x800d431c). When instanced, bit 0 is set only when v = 1
    (0x800d4324, 0x800d432c).
  - From `actor_model_calc`, bit 11 has just been cleared, so v = 0 and the call gives 0xfffffffe on a
    unit that was 0xffffffff. So an actor whose `[actor+0x3d8]` object has bit 13 hides the units linked to that
    object in the main view. What A is (I: a body or link object with a model handle at +0x68) and who sets
    its bit 11 are U. Its two links fit "a second unit" on each of the three actors (I).
- `f_83379c40` (from `f_80dff110`, `f_83379ba0`) and `f_82965d20` (from `f_82965cb0`, `f_829660d0`): bit 0 of
  w`[[obj+0x68]+8]` = the argument (0x83379c90, 0x82965d68). The object is U.
- `f_831e1cc0` (from `f_804a0c80`): bit 0 of w`[x8+8]` from a per-entry value (0x831e1da8). The object is U.

**The writer found (C).** A `debug.watch` on Land_LonLon_Carriage_A_01's w`[mu+8]` from the moment it joined its group
(`mirror_draw_24`, roots `$carr1`..`$carr4`) caught one change: 0xffffffff to 0xfffffffe at p356 on a
ModuleSystemWorker, in `f_804295a0` at 0x80429b58. `f_804295a0` walks a placement unit set (units `[[set+0x140]+8·i]`,
i < w`[set+0x100]`). For each unit it copies bit 0 of the unit's instance record h`[rec+0x86]` into bit 0 of w`[mu+8]`
(0x80429b44..0x80429b58). A second copy does the same at 0x80429cf0. `actor_link_unit_view_bit0` writes that same
instance-record bit. The mirror passes both stores (x24 = mu, w9 = the word) to `Mirror::model_view_bit0`. In
`mirror_draw_25` the Carriage, HidingHoleCover and DrawBridge units are held back by N3 (the view bit) instead of M3,
held.tsv shrinks from 472 to 403 units, and nld reads 14.55%. In mirror_draw_22, none of the five candidate stores
below ran.

The mirror passes the two stores of `actor_link_unit_view_bit0` to `Mirror::model_view_bit0`. Both are branch targets
of the instanced path's set (0x800d4328, 0x800d4330), so the hooks sit on the branch after each store (0x800d42fc,
0x800d4320), where x0 is still mu and w8 the stored word. The other three stores are logged only.

**Run request:** break on 0x800d42f8, 0x800d431c, 0x83379c94, 0x82965d6c and 0x831e1da8 from boot to p1500. For each
hit, log x0 (mu) and, for the first, the actor at `actor_model_calc`'s x19. Then match the mu against the Carriage,
HidingHoleCover and DrawBridge second units.
- **List 2 (+0x3260).** A `debug.watch` on its count shows code in `dynres_a` set it to 1 each frame (lr 0x8034ef80,
  0x8034eca8, 0x8034dce8, 0x80353480, inside `job_calc_runner` at 0x80099924, on the ModuleSystemWorkers).
  `job_list_reset` (0x80671414, main thread) clears it again in the same frame. So list 2 is empty at the fence and
  the cross-check cannot see it. Its adds do not go through the store at 0x8034ed18 either, because the mirror's window
  had no list-2 request. The watch reports writers only, not readers.

**What goes into list 2 (C unless marked).** `dynres_a` (x19 = the scene L) adds the scene's own group
`[L+0x3300]` every frame with an inlined `model_group_walk_list_add` (0x8034ecc4..0x8034ed24): the same tests (b g+0x241
& 3 = 0, w g+0x20 ≥ 1, scene b+0x3200 bit 0), list k = b g+0x24a, an atomic add on the count and the store at
0x8034ed18. `job_list_build_b` sets that group's +0x24a to 2 and gives it the one node L+0x3b88, the vfx3 placement
array (I: the effects group). So the one add a frame is that group. The `ldadd` at 0x8034ed04 runs with lr = 0x8034eca8,
the return of the `blr` at 0x8034eca4, which explains the watch's lr. The add is skipped when bit 13 of
w`[[[L+0x38]+8]]` differs from w21 bit 0 (0x8034ecac..0x8034ecc0; w21 is not traced).

No reader was found. Apart from `job_list_reset`'s clear (0x80671bcc), no code loads L+0x3260, +0x3264 or +0x3268. The
offsets come only as k-indexed adds (+0x3240 + 0x10·k), and `job_calc_runner` walks k = 0 and 1 only. Other loads of
`[L+0x3300]` are in `job_list_build_b`, `dynres_a`, `texdata_model_procedural` and five unnamed functions, none read.
I: list 2 is a request that nothing walks, and the effects node is drawn by the vfx system, not by the model walk.
So the mirror should not draw list 2.
- **Depth bias.** The main view's table, view 0 of the scene (h+0x54dc = 0xeb7), holds these units/factor pairs at
  m 1..7: −1/−0.2, −5/−0.5, 1/0, 6/7, 0/0, 0/0, 0/0. So cascade 0's (6, 7) and cascades 1..3's zeros are the table's
  own values. The view was not skipped. That scene's P+0x1c38 / +0x1c58 read 0 / 0, so the 6 / 7 does not come from
  those two nodes. The hook at 0x80086184 saw only m = 2 loads (ctx+0x39 = 0) in the dump's frame, so the cascade jobs
  load through another path (0x80087250).
- **Skeleton calculator.** For Enemy_Peahat, `[SK+0x50]` = mu+0xc0 (the unit's secondary base) and h`[SK+0x4a]` = 1.
  The record of bone 1 did not change after p834, so the calculator does not write that bone's record. Its handover
  difference (up to 4.4) has another cause (U). No Enemy_ReDead unit was the first unit of a requested group, so it was
  not rooted.

**Peahat's other record writer (C for the code; that it is Peahat's is I).** Two things reach the pose after the
hooked writers:

1. **The auto-play set at `[mu+0x168]`.** Its skeletal objects apply through `f_814f5000` (vtable pointer 0x8489a9d8):
   this = the animation object, x1 = mu+0xd8, so the records are `[[mu+0xf8]+0x18]` = `[SK+0x18]`. For each animated
   bone it does the same write as `f_802c8520`: scale +0x10, translation +0x50, flags bits 23-27, and the rotation
   through `g_84cb4e60` / `e68` / `e70` (0x814f5070..0x814f50fc). It runs from vfunc +0x2a0 (`f_835b6d70`), whose only
   caller is `cull_cpu_shapes` (0x8009bc34). That is stage C, after the handover, and the mirror does not wrap it.
   Each object loops from a random start frame (0x809bdb30). If Peahat's resource has a skeletal auto-play animation
   (I: the rotor), its bones are rewritten every frame. These would be the bones other than 1 that differ.
2. **The calculator on bone 1.** `model_unit_calculator_calc` does not write the record. It clears flag bits and builds
   bone 1's world matrix, adds mu+0x2d0.. when b mu+0x2fd bit 0 is set, and calls the delegate at mu+0x170. So bone 1's
   record staying unchanged after p834 fits. Its world, and the worlds of its children, still differ from a pose built
   from the records alone.

`model_unit_calculator_set` has one caller, `model_unit_calculator_bind` (inline copies were not searched), and Peahat
is not among the installer's known callers. So who set Peahat's `[SK+0x50]` is U.
**Run request:** for Peahat's mu, log the list sizes at `[mu+0x168]`+0x10 / +0x18 and break on 0x814f50f4 with x8
inside its record set. Log b mu+0x2fd, mu+0x2d0..+0x2d8 and `[mu+0x170]` / `[mu+0x178]`.

**The auto-play records in the mirror (stage 1).** `f_814f5000` writes the bones listed at `[A+0x58]` (count h A+0x64,
the same skip rules as `anim_skeletal_apply_records`; 0x814f509c..0x814f50fc). The mirror takes A and SK = `[x1+0x20]`
at its entry and the records it wrote at 0x814f5108 (0x814f5104 is a branch target), as for the other two writers.
For `$peahat`'s SK it logs the fields of the run request above and the bones written. This animation is the engine's
own: the auto-play set runs it in stage C from a random start frame. hr must run it itself later, from the model
resource's animation and the scene step, rather than take the records. The calculator's delegate call at `[mu+0x170]`
is the seam for calculator bones (bone 1's world, with mu+0x2d0 added when b mu+0x2fd bit 0 is set).

**The terrain in the mirror.** Two module entries hand the terrain over (`games/oot/patches/model_mirror.c`):

- `tera_scene_load_tscb` 0x80a34fa0, at entry: x0 is the tera scene and x4 points to its name. The name is the load's
  file path with the extension cut, for example `TerrainArc/HyruleField_02` at p244. Its only caller is `f_80a38110`,
  which is called only from `f_80b0c4e0` +0x694 (the module's scene load).
- `tera_scene_view_update` 0x80a3ba20, at entry: s0 is the LOD scale, x0 the scene, and w1 the view index.
  `f_8079d830` calls it per frame and view. In `mirror_draw_17` the scale was 1.
- **The LOD centre.** A view entry (the scene's 0xf8-byte entries at `[scene+0x1e30]`) holds a pending centre at
  +0x1c..+0x24 with a priority at +0x14. Two setters store it when their priority is not below the entry's:
  `f_80b0df00` (scene, view, &centre, priority, flag) at 0x80b0e004..0x80b0e018, called by the scene load `f_80b0ce10`
  and by `f_80b0de10`; and `f_802320b0`, an actor's terrain component called from `actor_model_calc`, inlined at
  0x80232580..0x80232598 with priority 1. Its centre is `[[g_84c9ea58]+0x2b8]+0x38` when the module's scene is this
  one. `tera_scene_view_update` takes the pending centre into +0x28..+0x30 at 0x80a3bb38, resets the priority, and
  passes it to `tera_view_update`. A `debug.watch` on +0x1c in `mirror_draw_19` showed `f_802320b0` as the only
  writer after p865. The mirror hooks both stores and the take (0x80a3bb3c; 0x80a3bb38 is a branch target), keeping
  the centre each view took. In `mirror_draw_20` the centre view 0 took equals the game's gsys_user0 eye bit for bit:
  (−0.0449839, 151.997, 28.3439), where the camera's eye is 0.01 nearer in z.
- **The unload.** `f_80a2ee50` (scene) destroys a scene. Its callers are the module's unload `f_80a2ea40`, which first
  removes the scene from the module's list `[M+0x2d0]`, and `f_8093ad10`. The mirror drops the scene there.

The mirror draw calls `hr::load_terrain` with the handed-over scenes and the centre view 0 took (the camera's eye before
any centre is taken), and draws the result as one more instance. Results from `mirror_draw_17`:

- **Tiles.** Every terrain tile the game drew in the main prepass (36) and the colour pass (32) is in hr's set, keyed
  by gsys_user1 (position, size, level). hr draws 220 tiles in the colour pass and 232 in the prepass. The 184 extra
  are mostly tiles of 125 m and more, which the game does not draw in any pass. hr has no frustum test
  (`STOPGAP(terrain-lod)` item 4).
- **The half-grid tiles.** The game also draws 24 tiles with two programs hr does not use in these passes:
  `1aea2d8205bb6a0e` / `d8fb2215aaaa28fe` (11, the half-grid programs) and `a222906e2fa81fd3` / `081a10bcb23895e7`
  (13). Six game tiles are in neither of hr's passes.
- **gsys_user0.** The eye differed by 0.01 in z (the camera's eye; the handed-over centre since `mirror_draw_20`). 446
  words differ, including +0x54..+0x84 and
  +0x8a0 onwards, which hr leaves at 0.
- **nld.** 15.00% of pixels are beyond rounding, down from 21.63% without the terrain. Of the 310954 that still
  differ, 170953 differ by less than 1e-6 and 260638 by less than 1e-3.

**The visibility test.** The terrain module has no frustum test in its node walk. `f_8043d720` builds a 2-bit mask
per record, and a leaf tile is drawn when its class bit is in the pass's mask, its even bit is set and its odd bit is
clear. A record is tested only when its parent passed (0x8043db84..0x8043db98). The record's box is its centre ± size / 2
in x and z, and its height range +0x14 / +0x18 in y, widened by the scene's deformer list (scene+0x2d58). For the main
view (kinds other than the cascades' 5..8) the planes come from `f_8043e080` and the frustum class F:

1. The pre-test: culled unless the box overlaps F's world AABB (F+0x250..+0x264); touching counts as overlap
   (0x8043dc4c..0x8043dc7c).
2. The plane test: for each of the six world planes (normals at F+0x1f0, +0x200, ..., +0x240), the box corner with the
   least n·v; culled when n·v > d (0x8043dc1c..0x8043dc48). In the perspective branch (F+0x268 bit 0) the side planes'
   d is n·E, the near plane's n·(E − near·Z) and the far plane's n·(E − far·Z), with E the eye and Z the view's third
   axis.
3. The occluder O = `[entry0]+0xd0` (kind 0), with the box form of the occluder-sphere test. hr does not apply it
   (`STOPGAP(terrain-occluder)`). hr also takes the deformer offsets as 0 (`STOPGAP(terrain-deformer-y)`).

`hr/terrain.cpp` runs steps 1 and 2 when `TerrainOptions::frustum_test` is set, with the frustum `terrain_frustum`
builds from a camera. The mirror draw passes the handed-over camera's frustum, and the zoo passes its sample's view
record. A tile outside the frustum is left out of the main prepass and colour pass only: it stays a cascade-only draw
and keeps its env cube draw, because the cascades and the cube have selections of their own
(`STOPGAP(terrain-view-select)`). With that, the four zoo scene goldens are unchanged (0 px), and Hyrule Field's nld
against `verify_hf_batch15` stays 7.05%. Results
from `mirror_draw_21`:

- **Tiles.** hr draws 70 tiles in the prepass and 64 in the colour pass, down from 232 and 220; 156 are outside the
  frustum (in this run they were dropped from every pass; since then they stay cascade and cube draws). Every game tile (36 and 32) is still in hr's set. Of the 34 extra in the prepass, 30 are tiles of 125 m to
  1000 m (10 of 500 m, 10 of 250 m, 8 of 125 m, 2 of 1000 m) and 4 are of 15.6 m. The occluder is the open candidate
  for them (I).
- **nld.** 14.57% (302128 px), against 14.55% in `mirror_draw_20`: the culled tiles were off-screen.

**Poses in the mirror.** The mirror takes the bone records at the exits of the two pose writers, keyed by the skeleton
object SK = `[mu+0xf8]`, which the mirror registers when the unit joins a group:

- `anim_skeletal_apply_records` 0x802c8520 (A, SK) writes the records of the bones listed at `[A+0x58]` (count
  h A+0x64). Its call sites are 0x802c6c6c, 0x802c6e28, 0x802c7820 and 0x802c816c.
- `anim_blend_apply_records` 0x814f9460 (B, `[SK+0x18]`) is reached through `f_802c8380`. It writes record i for each
  i < h B+0xa whose blend entry has a weight of at least 1e-5. Its call sites are 0x802c6de0 and 0x802c7718.

The record's flag word goes along. The writers set bits 23 to 27, and the local setters `f_835b6280` and `f_835b6360`
clear bits 24 to 27. In the ten frames before the dump, the writers run only on the BaseProcExecutors in stage C, from
0x802c7820 (caller 0x82c3e4b4). The "after C" calls on BaseProcCreateAndDeleteThread are all from the load.

The fence: hr's frame N uses the records as they are at the entry of `frame_wait_present_acquire`. The engine's world
pass has run by then, because its bone worlds at the fence equal hr's pass on the records at the fence. The bone
local check against the engine's records gives 1701 same, 98 differ (Npc_Navi and the calculator skeletons) and 1579
with a pose record.

hr's world pass (`hr/skeleton.h`) is `f_815001c0`'s table at 0x8489aad0. The index is b`[SK+9]` & 3 (the FSKL scale
mode), plus 3 for a skeleton with a calculator. The census reads 0x11 / 0x12 in b`[SK+9]`, which matches the FSKL
flags' bits 8 and 9.

- Mode 0 is W = P × L with no scale step.
- Mode 1 is the same, and then the axis columns are multiplied by the record's scale unless bits 24 and 25 are both set.
- Mode 2 is the segment scale compensation (`f_81501180`). A bone with bit 23 set, under a parent whose scale counts,
  takes P' = P with its axis columns times 1/(the parent's scale) and its translation times the parent's scale.
- Bits 26 and 27 both set: the parent's matrix is copied.

The multiplies are fmul, then fmla, fmla, as `std::fma` in order. Checked on 47 skinned models in `mirror_draw_12`:

- On the engine's records at the fence, all 994 bones are within 1e-3 and 489 are bit-exact. The skeletons the log
  lists without a calculator (Npc_Navi, Enemy_Scrub_Business, its leaf, Obj_Tree_A_01) are bit-exact. Those with a
  calculator differ by at most 1.2e-4 (Obj_TBox_A_01): Player_Child 90 of 309 bit-exact, Enemy_ReDead 23 of 85,
  Obj_Plant_MagicBeanLeaf 1 of 28 (`STOPGAP(skeleton-calculator)`). The log line is cut, so the other models are not
  listed one by one.
- On the handed-over locals, Player_Child is as exact as on the engine's records. Npc_Navi (5 of 22 bones) and the
  calculator skeletons Enemy_Peahat and Enemy_ReDead differ by up to 2: their records have a writer that is not
  hooked yet.

**The skinned draw.** `hr::Instance` takes a posed skeleton: `palette` and `shape_world`, both in world space with the
translation less the world offset. The mirror draw fills them from hr's pass on the handed-over locals:

- A smooth palette entry is the bone's world times the FSKL inverse model matrix, and a rigid entry is the bone's world
  (`hr::skeleton_palette`). The engine's matrix buffer write is not traced, so the multiply is the pass's (I).
- A shape without skin weights is placed by its bone's world.
- A skinned shape gets the identity: its draw carries only the world offset. The game's skinned draws show the same, at
  (0, 150, 30) for Player_Child in `mirror_draw_14`.

In `mirror_draw_15`, the game draws Player_Child's 49 main-pass draws, and hr matches all of them at their world. Matched
game draws rise from 1560 to 1662. In the nld pixels that the pose changes (30423, with the game frame unchanged), hr's
difference to the game falls from a median of 1.6e-5 to 1.3e-8 (90th percentile 3.1e-4 to 1.3e-7). The pixels stay
above the strict rounding test.

A watch on Npc_Navi's bone 10 record (`mirror_draw_14`, `debug.watch` with the root `$navi`) saw no write after p784.
Navi's handover was exact in that run, so its single-bone difference in `mirror_draw_13` is a timing case, not a missing
writer. For Enemy_ReDead and Enemy_Peahat, the pass on the engine's records is near-exact but the handover is not. Both
have a calculator, and the calculator likely writes the record of its bone (I).

The pass alignment of the comparison is correct. Of hr's 78 passes, 64 are 64×64 passes with no game pass of that
size in the frame. One 1920×1080 pass has a single draw. The other 13 align. The game's unaligned passes are its post
and lighting passes, which the mirror draw does not run.

### The first in-game check

Compare the mirror with the zoo's scene for the same map, with nothing of the engine replaced:

1. Load a sample's map with the verify settings ([pass-manifest](pass-manifest.md)) and dump the mirror at the
   dump's present: one line per ModelUnit that is in a scene, with its name, implementer, group, node attachment and
   the world 3×4 of bone 0 (plus the cell offset).
2. Write the zoo's instance list for the same sample (`build/zoo/hrhost/zoo_placed <sample>`: each placed model's
   actor, model file and world 3×4; `meson compile -C build/zoo zoo_placed`).
3. Compare by name, then by nearest translation within 1 cm (the rule `verify.py inputs` uses for draws):
   - **names only in the game:** actors the map file does not place (the player, effects' models, pre-actor types,
     bake models), each a line to explain once;
   - **names only in the zoo:** placements the game has not created (the presence judge, streaming) or has hidden;
   - **matched pairs:** the matrix difference, which must be zero for static placements (the `euler-order` stopgap of
     [zoo-inputs](zoo-inputs.md) shows here first);
   - **counts per name,** which check instancing and the pre-actor rule.
4. `debug.modelwalk` already logs the engine's own view of the same objects (the chains at L+0x3290 and the
   population groups). Use it as the third column: the mirror must contain every model it lists.

The check passes when every difference is explained by a named rule. It needs no rendering. Step 3 is
`work/handover/tools/integration/mirror_vs_zoo.py <run>/log.txt <zoo_placed output>`; step 4 is
`work/handover/tools/integration/mirror_vs_modelwalk.py <run>/log.txt`. The first results are in "Stage 1 as
implemented".

## Draws recorded by game code itself

Some code outside agl and gsys records draws through the engine's immediate helpers instead of through models. The
upper seam must answer each of these. The list is every caller of `draw_state_blend` 0x802a2fc0,
`draw_viewport_scissor` 0x802a46e0, `draw_texture_handle` 0x80104de0, `shader_program_bind` 0x802a1760, `dta_alloc`
0x8005ed00 and `vbuf_dynamic_map` 0x80105e80 that lies in a cold range other than agl and gsys (C for the call
sites; the hot region's unlabelled callers cannot be classed and are not listed). Marks: C read, I inferred,
U unknown.

**The game's gfx module (0x83180000..0x83200000).** These are full-screen passes that engine pass functions call.
Each binds one program, its blocks and textures, and draws the shared quad (`f_809f0900`).

| Function | Called from | Object | Program | What it draws | Gate |
|---|---|---|---|---|---|
| `f_831e4fe0` | `pass_copy_color_buffer` 0x80697c28 | `[scene+0xb88]` (init `f_80dda8d0`) | `game_over_filter` | the game-over filter over the scene colour, around the screen point of the world position `[[g_84c9e740]]`+0x29c | object byte +0x11 bit 0 |
| `f_831fb660` | `pass_copy_color_buffer` 0x80697c00 | `[scene+0xc68]` (init `f_80c55bd0`) | `white_balance` | a white-balance pass from the view's texture +0x3b78 | object byte +0xbc bit 0 and `[scene+0xb98]`+0x6c bit 0 |
| `f_831f7f00` | `pass_copy_color_buffer` 0x80697b54 | `[scene+0xc10]` | a variation of its set (`shadow_pre_pass_merge`, `shadow_pre_pass_write_back`) | writes the shadow pre-pass back, then frees its transient target | object byte +0x22 |
| `f_831e5990` | `pass_local_shadow` | the light object of `render_light_visibility_readback` (+0xa48 its program set) | a variation chosen by +0xb84 and +0xc0d (name U) | a full-screen pass with three textures and the env block | object word +0xc08 == 0 |
| `f_831fa8f0` | `pass_scene_pipeline` | U (it holds two fog packs at +0xd48 and +0xdbc) | a variation per mode 0..2 (name U; I: the water volume fog) | a full-screen fog pass | object byte +0x18 |
| `f_831f9820` | `pass_snapshot` | — | none | viewport, scissor and clear for the snapshot target | — |
| `f_831afe70` ← `f_831b02a0` (a vfunc) | U | an object with a drawer at +0x180 | none here | sets a blend state, then `f_831e7970` and `f_831e7a40` | byte +8, +0x180 set, +0x190 bit 2 |
| `f_831e7b10` ← `f_831eb8c0` (a vfunc) | U | an object with a position (vfunc +0x38) | the line drawer `f_83552fc0` | three axis lines of length 3 or 10 from a point: an edit gizmo (I: debug) | +0xf0 set, +0x132 bit 0, per-view bits +0x131 and +0x148 |

**Other game code (0x82200000..0x83480000).**

| Function | Reached through | What it does | Mark |
|---|---|---|---|
| `vegetation_draw_list_dispatch` 0x82c222a0, `vegetation_grid_draw_list_dispatch` 0x82c22820 | `cull_pass_calls_a` | bind the vegetation compute programs: the foliage draw lists ([foliage](foliage.md)) | C |
| `f_82bcb880`, `f_82bcb930` | vtable entries (0x84b36050) | set a blend state, then draw the object's +0x60 member (`f_82bdde00`, `f_82bdde90`); skipped when `[g_84ea2de0]`+0xa38 bit 1 is set or the object's word +0x34 bit 6 is clear. What the member draws is U | C for the calls |
| `f_8325a8f0` | a vtable entry (0x84bbcf40) | sets the viewport and scissor from a layer's fields: no draw of its own | C |
| `f_833ab7b0` ← `f_8342b6d0` (a vtable entry, 0x84c11020) | a UI-side class next to the map code | renders into its own target (the view it registers is named "countup"): target, viewport, one program, draws. What the picture is, is U (I: a map or counter texture for the UI) | C for the calls |
| `f_833330b0`, `f_83336250`, `f_83337850` ← `f_83379730`, `f_83379e70` (vfuncs) | U | set a blend state for debug text (sound information: "(Sound: %s)", "Abs.Hi: %.3f") | I: debug only |

**The engine:: module (0x83ac0000..0x83c66200).**

| Function | What it does | Mark |
|---|---|---|
| `movie_player_update` 0x83b7c710, `movie_renderer_copy_frame` 0x83b82250, `movie_renderer_draw_ndve` 0x83b83360 | the movie player: its own targets (`dta_alloc`) and blits ([movie-player](../direct/movie-player.md)) | C |
| `f_83aca6a0`, `f_83aca900` ← `f_806836e0` | "tera::update_grid" and "tera::update_frame": allocate transient targets for the terrain updates | C for the calls |
| `f_83acbdf0` (a vtable entry, 0x84cd90b8) | binds one of two programs and draws a quad (`f_809f0900` with the +0x1f0 geometry). What it is, is U | C for the calls |
| `f_83be7070` (a vtable entry, 0x84c93d60) | viewport, scissor and render-target set-up for a layer | C |

**Vfx3 and the ui library** call `draw_texture_handle` (`f_81256bc0`, `f_81256eb0`, `f_81256f60`, `f_81269c40`;
`ui_material_setup`, `ui_text_draw`, `f_8155f830`) and Vfx3 maps the dynamic vertex buffers (`f_8124dcc0`,
`f_8124dd90`). They are the effect and UI drawers, which stay on their own path.

**What the seam needs.**
- The gfx-module rows are part of the 3D frame: the pass functions that call them are among those the cut removes,
  so the renderer must draw the game-over filter, the white balance, the shadow pre-pass write-back, the light
  object's full-screen pass and the fog pass itself, from the same objects' gates.
- The two debug drawers and the gizmo need no answer unless a run shows their gates set.
- Open: the object and program names of `f_831e5990` and `f_831fa8f0`; the classes behind the vtable entries
  0x84b36050, 0x84c11020 and 0x84cd90b8; and the hot unlabelled callers of the six helpers (for example
  `f_8043f950`, `f_835b1bf0`, `f_8360f9a0`, `f_80947380`, `f_80a25570`), which this list does not class. Run
  request: one site at each helper's entry logging the guest lr chain once per distinct caller, in a Hyrule Field
  frame and on the map screen, gives the live set.

## The environment at the seam

Where game logic hands the environment to the graphics engine, as calls a seam can stand on. Per
[responsibility.md](responsibility.md), the blended palette values are the Game's, and the derived environment words
and the adapted exposure are Ours. Marks: C = read in the code, I = inferred, U = unknown.

### The env set: loading and switching

An env set is one row of a scene's env file: a name and one parameter object per environment type (the
`gsys::EnvSetParam` field visitor `f_8357e250` names them: AreaEnv, Bloom, DoF, ColorCorrect, LightMap, Shadow,
ShadowPrePass, Light, Sky, Cloud, AutoExposure, HDRCompose and others). The env sets live on the scene, not on a
global.

**Loading (C).** `model_scenes_boot_create` 0x80e55a50 makes the two model scenes at boot, each through
`model_scene_create` 0x80c7aa20(mgr = `[g_84c9e880]`, args); `model_scene_create_args_init` 0x8338f5a0 fills args:

| Scene | Index args+0xc | Name args+0x48 | Env file args+0x78 | First env set args+0xa8 |
|---|---|---|---|---|
| Main | 0 | `Main` | `GameScene` | `Master_Field` |
| UI | 1 | `UI` | empty (no file) | `UI` |

`model_scene_create` makes the scene S (`f_80c7bbb0`, stored at entry +0 of `[mgr+0x58]`, 0x60 bytes per index).
With a file name it loads `Env/GameScene.Nin_Ounce_NVN2.genvb` (formats `%s.%s.genvb`, `Env/%s`; `f_80c7b180`) and
builds the env sets into the env manager E = S+0x1c8 (`f_80c772a0`, `f_80c7b220`). It then finds the first set by
name (`env_set_find_by_name` 0x80c7b0c0) and applies it (`env_set_apply`(E, index, 1, 0), 0x80c7aebc).

**The apply call (C).** `env_set_apply` 0x80c7b590(E, set, reset, data set d):

- The data set D = `[E+0x670]` + 0x6e0·d (count `[E+0x668]`, out of range takes 0); the set row R =
  `[D+0x538]` + 0x278·set (count `[D+0x530]`, out of range takes 0). Byte R+0 marks a used row; R+8 is its name.
- Unless the row has a transition object `[R+0x260]` with b`[R+0x270]` ≠ 1 (then that object's virtual +0 runs
  instead; U), each of the 64 env object slots k takes the row's parameters: the object O = `[D+0x300+8k]` gets
  P = `[R+0x60+8k]` through its virtuals +0x70, +0x80, +0x90(O, P, D+0x6b0) and +0x78, and E+0x688+8k = P.
- With `[R+0x140]` set, the engine scene's `[[E+0x18]+0x3b68]`+0xb80 virtual +0x50 takes a value from it (U).
- D+0x588 = set: the active set index. `[E+0x890]`'s listener is called with (`[E+0x18]`, set, d); E+0x898 counts
  the applies. `[E+0x18]` is `[S+0x1e0]`, the engine scene.
- With reset bit 0 set, `f_80c7b330` runs before and `f_80c7b510`(S) after.

**Who switches the set (C unless marked).** `env_set_apply` has five callers:

| Caller | When | Scene | Set |
|---|---|---|---|
| `model_scene_create` 0x80c7aebc | scene creation | the new scene | args+0xa8 by name, reset 1 |
| `wm_env_scene_apply` 0x803eda78 | the WorldMgr's first apply after it selects a WorldParam (wm env +0xd60 == 1, +8 bits 4 and 8) | Main (`[[g_84eb50a8]+0x58]` entry 0) | by name, from the wm env's virtual +0x178 (U: which WorldParam field), reset 1 |
| `seq_apply_env_set_exec` 0x832db328 | the event command SeqExecuteApplyEnvSet (params: ModelSceneType +0x28, EnvSetName +0x30; `f_80bda7c0`) | the scene of ModelSceneType | by name, reset 0; first it releases the scene's 64 env objects at S+0x850 and sets bit 0 of w`[[S+0x1e0]+0x3580]` and h`[[S+0x1e0]+0x33bc]` |
| `seq_apply_env_set_ui_exec` 0x83bcbe84 | the same command's second class (EnvSetName +0x28) | UI (`[[g_84c9e880]+0x58]`) | by name, reset = the name differs from the active set's |
| `env_file_reload_poll` 0x8035cdec | a timer: reloads the env file and re-applies the active index | that scene | D+0x588 (I: a development reload) |

`wm_mgr_update` 0x803ec480 (the WorldMgr's update, run by the job `wm_mgr_update_job` 0x803ec2a0 that
`f_80b24350` installs; thread and stage U) selects the WorldParam first: `wm_world_param_select` 0x803edb40(wm, name =
wm+0x9a8, or the override at wm+0x3898 when w`[wm+0x38d4]` ≥ 0) loads
`Work/WorldMgr/WorldParam/<name>.game__wm__WorldParam.gyml` when the name changes and makes the wm env object
`[wm+0x578]`. `wm_env_scene_apply` 0x803ed930(`[wm+0x578]`, frame input) is called at 0x803ecf78 when bit 2 of
b`[wm+0x4d1]` is set.

**Recommended hook (C).** `env_set_apply` at 0x80c7b624 (the store of D+0x588): x21 = E, w20 = set, w23 = reset,
w19 = d, x24 = D, x26 = R. hr takes the scene (S = E − 0x1c8; Main is entry 0 of `[[g_84eb50a8]+0x58]`), the set's
name (R+8) and its row R. From R, hr reads the 64 parameter objects
(R+0x60+8k) by type: ShadowPrePass gives the four `aglshpp` parameters (`STOPGAP(shadow-prepass-host)`), Sky the sky
file, Light the `aglenv` light set. Simpler and equivalent for the Main scene: hr keeps the name and looks the row up
in its own copy of `GameScene.genvb` (Ours to load per responsibility.md).

Run request: hook 0x80c7b624; log S, the set name and d per call, from boot to Hyrule Field and into a building.
Expect `Master_Field` at boot. Also log the string `wm_env_scene_apply` gets from the virtual +0x178 (x0 after
0x803ed9b8) with the WorldParam name at wm+0x598 (U: the field).

### The main view's camera binding

The main view takes its camera from its layer L: `[L+0x78]` (the framework camera V) and `[L+0x80]` (the projection
P) ("The camera handover"). Game logic binds a camera to a layer by name, through the camera manager M =
`[g_84c9e888]` (C):

1. **The request.** A game camera component's update (`camera_component_layer_update` 0x8019c540, vtable entry
   0x84c932a8) holds a layer name (string at +0x3a0), the camera slot it wants bound (+0x39c) and the slot bound now
   (+0x398 = `camera_layer_bound_slot`(M, name), 0x8019c9f4). When they differ, it calls
   `camera_layer_bind_request` 0x83b16b00(M, slot +0x39c, &name, priority 0) at 0x8019cb98; a second path calls it
   with slot +0x398 and priority 1 (0x8019cd88).
2. **The binding index.** `camera_layer_bind_request` hashes the name (`murmur3_32`) and looks it up in the scene
   manager's 32 layer groups (`[[g_84eb50a8]+0x38]`, mask +0x108, sorted hash arrays; the group's +0x38 is the binding
   index b, below 16). If the priority ranks at least as high as the binding's (w`[B+0x10]`, B = M+0x30+0x18b) and
   the pending request's (w`[M+0x1b4+8b]`), both ranked through the table `g_84ca2628`, it stores (slot, priority)
   at M+0x1b0+8b.
3. **The flush.** `camera_layer_bind_flush_a` 0x83b16660 or `_b` 0x83b16a80 (M's virtuals at 0x84c7dcb8 and
   0x84c7dcc0; one returns at once, by bit 0 of b`[[g_84eb1920]+0x1d3]`) calls `camera_layer_bind` for each pending
   binding and resets its request to (−1, 3).
4. **The bind.** `camera_layer_bind` 0x83b166e0(M, slot, b, priority) checks the slot's camera handle
   (M+0x230+0x20·slot: object +8, id +0x10 against the object's +0x48). The layer is
   L = `[[g_84ea1cf0]+0x28]`[`[B+8]`] with the binding B = M+0x30+0x18b. With the slot's holder H = `[slot+0x18]`, it
   stores L+0x78 = `[H+8]` (0x83b16888) and L+0x80 = `[H+0x10]` (0x83b16890), then B+0xc = slot (0x83b16894).

H is the same pair the game camera C hands over (`[C+0x18]`+8 = V, +0x10 = P; I: that the slot's holder is the
camera's `[C+0x18]`). `layer_camera_get` 0x83b17390(M, layer index) reads a layer's camera with the engine's rule
(`[L+0x1f0]`+8 when h`[L+0x8a]` has bit 1 and one of bits 0 and 5, else `[L+0x78]`, else the default 0x84ea1c80);
`camera_component_layer_update` calls it with index 0 when no slot is bound. I: the main view's layer
`[pipeline+0x5f0]` is entry 0 of `[[g_84ea1cf0]+0x28]` (same fields, same rule).

The bind is a store, not a per-frame call: it runs once per switch, then the layer keeps V and P.

**Recommended hook (C for the site).** 0x83b16894 in `camera_layer_bind`: x9 = L, x11 = V, x10 = P, w1 = the slot,
x8 = B. hr records L → (V, P). The main view's camera is the V bound to the main layer; hr then takes the view and
projection that `camera_view_loop` hands over for that V. This replaces `STOPGAP(camera-main-binding)` (the engine's
take of `[L+0x78]`). The other writers of `[L+0x1f0]` and h`[L+0x8a]` are not traced (U).

Run request: hook 0x83b16894 and 0x8035a2d4; log L, V, P, the slot and b per bind, and per frame the main view's L
and `[L+0x78]`. Confirm that every V the engine takes was bound to that L first, and that L is entry 0.

### Time of day, weather and the palette blend

The WorldMgr (`game::wm`, game code) blends the palettes, keeps the clock and the sun, and writes the results into
the engine scene once per frame. The engine does not blend (C unless marked).

**The chain, once per frame.** `wm_mgr_update` 0x803ec480(wm = `[g_84c9e898]` (`[g_84e9eab0]` in the cloud shadow row), frame), in the job
`wm_mgr_update_job`:

1. **The request block.** Game logic writes its wishes into the request block: wm+0xde8 + 0x11a0·w`[wm+0x3128]`,
   under the mutex wm+0x490. The writers are the timeline and flowchart actions (the `HoldWmSet*`, `ExecuteWmSet*`
   and `OneShotWmSet*` strings: EnvPalette, FixedEnvPalette, EnvPaletteAreaUnique, Weather, the transitions, the
   cloud shadow). The cloud shadow setters are in "Lights, projectors, decals and screen filters" above: `f_834723b0`, `f_83474560`.
   `wm_mgr_update` flips w`[wm+0x3128]` (0x803ec5d0) and reads the other block, Q = wm+0xde8 + 0x11a0·(1 − w`[wm+0x3128]`).
2. **The input.** `scene_env_wm_input_build` 0x803eb170(`[wm+0x578]`, frame input, Q) builds the wm input on its
   stack. It takes the clock t (seconds, input +0x14) from the clock object `[env+0xd48]` (word +0x28, or +0x58)
   ([palette-chain.md](palette-chain.md)) and the WorldParam's sun fields. It then calls
   `scene_env_wm_update`(W = `[wm+0x578]`+0x10, input, Q).
3. **The blend state.** `scene_env_wm_update` 0x803ce120 builds a palette request (sp+0x178) from Q and the input.
   It hands the request to `wm_palette_select_update` 0x803d2930(P = W+0x60, request) at 0x803ce6a0, which:
   - loads the requested palette by name (`f_81209810`; name at request +0x18, its hash at +0x10) into P+0x18, with
     P+0x10 the base;
   - keeps a second requested palette (request +0x130 / +0x138) at P+0x170..;
   - steps the weight P+0x28c towards 1 by request +0x710 × a rate from the table 0x83f382ec (index request +0x248,
     or the constant 0x83e60fb4 when bit 0 of request +0x71c is set);
   - resets the weight to 0 or 1 when the name is unchanged or the transition is off (request +0x714 < 0).

   I: which request field is the weather and which the time table's palette. The strings name a Bluesky / Cloudy
   time table per world (`ResEnvPaletteTimeTable`) and weather influence params (`ResWeatherInfluenceParam`).
   `scene_env_wm_update` also writes the clock W+0x864 (from input +0x14), the sun vector W+0xb2c..+0xb34
   ([palette-chain.md](palette-chain.md)), EV and 2^−EV (W+0x6b4, +0x6c0), the cloud scroll (`env_cloud_scroll_update`,
   W+0x2f0) and the wind (W+0x12ac.., that is `[wm+0x578]`+0x12bc, 8 words, read by `vegetation_ctx_update`).
4. **The blended value.** No pass stores a blended palette. Every reader calls `scene_env_value_get` 0x803da5b0(P,
   index, 0) or `scene_env_color_get` 0x803e2380 under the mutex P+0x28. It reads palette A = `[P+0x20]` (else
   `[P+0x10]`) and palette B = `[P+0x18]`, each through the palette's virtual +0x38, and mixes them by w = P+0x28c.
   The mix depends on the index (`f_803e7020`): mode 0 is A + w·(B − A), mode 2 steps at w > 0.5, and mode 4 mixes in
   log space. Indices 0x56, 0x57, 0x65 and 0x66 read B only; 0x5b reads the base only.
5. **The hand-over to the engine.** `wm_env_scene_apply` → `scene_env_wm_apply` 0x803da7d0(W, Q), under the mutex W+8,
   writes the engine scene E = `[[g_84c9e740]]+0x1e8`. It writes:
   - the exposure words (`exposure_env_set`);
   - the white balance (`[E+0xc68]`+0xc0/+0xc4);
   - `[E+0xca8]`+0x208 / +0x248 from palette values 0x7c / 0x7d;
   - the main light direction `[E+0xc98]`+0x6c0 = −normalize(W+0xb2c..);
   - the hour E+0xeb4;
   - the global fog param set and the volume fog bytes.

   `sky_static_param_from_wm` 0x83470d00(W) fills the sky's static parameters from palette values. These four
   functions are the readers of the blend: `scene_env_wm_apply`, `scene_env_wm_update`, `env_volume_fog_set_fill`
   and `sky_static_param_from_wm`.

**What is whose.** By [responsibility.md](responsibility.md):

- **The Game's:** the palette values (the getters above), the clock (W+0x864) and the sun vector (W+0xb2c).
- **Ours:** EV' (W+0x6b0, the adapted exposure) and everything `scene_env_wm_apply` derives into E (the
  block words). Note that EV' is computed in `scene_env_wm_update` (`scene_env_value_adjusted` index 0xd), on the
  game side of the line.

**Recommended hook (C for the site).** The entry of `scene_env_wm_apply` 0x803da7d0, x0 = W, in the WorldMgr job. At
that point the frame's blend state is final. hr calls the game's getters itself:

- `scene_env_value_get`(W+0x60, i, 0) and `scene_env_color_get`(W+0x60, i) for the palette indices hr uses
  (ExposureValue 0, BgDifIntensity, FogColor 0x4c, SkySunColor 0x3b, the white balance 0x2e / 0x2f, the sky
  parameters 0x3c..0x3e and 0x6b..0x71);
- it copies W+0x864 (clock), W+0xb2c..+0xb34 (sun vector), W+0x8a4 (the sky's minimum elevation) and W+0x2f0
  (cloud scroll) and W+0x12ac (wind).

hr then derives its words itself, which replaces `STOPGAP(mirror-draw-env)`'s fixed sun and `STOPGAP(weather)`. The
getters take the mutex P+0x28 themselves. hr must call them on that thread, or copy the values out there.

Run request: hook 0x803da7d0; per frame log t (W+0x864), w (P+0x28c), the names of `[P+0x10]`, `[P+0x18]` and
`[P+0x20]` (the palette's name field, U), and values 0, 0x3b and 0x4c through the getters. Do it in Hyrule Field
across a dawn, and across a weather change (rain). The result names the weather field and confirms that the
getters match the block words the zoo derives.

### The environment contract

Implemented in `games/oot/patches/model_mirror.c` (`mirror_env_apply`, `mirror_world_param`) and `hr/mirror.cpp`
(`Mirror::env_palette`, `mirror_palette_scene`, `mirror_sun_travel`, `mirror_sky_values`, `mirror_fog_palette`). At the entry of `scene_env_wm_apply` 0x803da7d0 (x0 = W, once a frame on
the game thread), the hook calls the game's blended getters on W+0x60 through `guest_call_f` / `guest_call_f4`
(runtime/hos.h). It also calls the flag the way the apply reads it, and copies the words of the wm update. hr's
in-game draw takes these values in place of BlankScene's fixed sun.

**Index to field (C).** The getters are the palette class's virtuals: +0x38 the scalar `env_palette_value_get`
0x80478a60, +0x48 the colour `env_palette_color_get` 0x803e3ca0, and +0x30 the flag `env_palette_flag_get` 0x803e7840.
Each case of their switches tests one field's inherit byte (palette+0x24d + k) before it reads the field. The field
visitor `scene_env_palette_fields_visit` 0x834552c0 names each field's getter, and that getter tests the same byte, so
the byte joins the index to the name. The mix mode is the value `f_803e7020`(index) returns, read from the game's own
mode table. The hook logs it once per run (mirror_draw_33). In the mode column, 0 is A + w·(B − A) and 4 mixes in log2
space.

| Kind | Index | Field | Offset | Mode | hr's use |
|---|---|---|---|---|---|
| value | 0 | ExposureValue | +0x10c | 0 | `ev` (the log only; EV and EV' come from W) |
| value | 1 | ExposureShadowCorrect | +0x108 | 0 | `adaptation` |
| value | 2 | ExposureBakeLightCorrect | +0xfc | 0 | `adaptation` |
| value | 6 | BgDifIntensity | +0x70 | 4 | `sun_intensity` |
| value | 7 / 8 / 9 / 0xa | CharaLightIntensity / SubCharaLightIntensity / FieldObjCharaLightIntensity / AddSpecLightIntensity (inherit bytes +0x257..+0x25a; the visitor's getters `f_83457540`, `f_834576f0`, `f_834578a0`, `f_83457a50`) | | | the light set (`apply_lights`; HF: 0, 0, 0.5, 0.4) |
| value | 0xc | DirectionalLightBounceScale | +0xb8 | 0 | env 0x220 |
| value | 0xd | SkyLightBounceScale | +0x1f4 | 0 | env 0x224 |
| value | 0xe | SkyLightAdhocScale | +0x1f0 | 0 | `sky_adhoc` |
| value | 0x2e | WhiteBalanceTemperature (clamped by the getter) | +0x23c | 0 | tonemap rows |
| value | 0x2f | WhiteBalanceTint | +0x240 | 0 | tonemap rows |
| value | 0x30 | BloomClampedLuminance | +0x78 | 0 | bloom |
| value | 0x31 | BloomThreshold | +0x84 | 0 | bloom |
| value | 0x32 | BloomIntensity | +0x80 | 0 | bloom |
| value | 0xf | SkyCubeMapCoef | | 5 | the sky (`SkyValues`) |
| value | 0x12 | VolumeFogMainLightScale | | 0 | the volume fog |
| value | 0x13..0x16 | VolumeFogProbeBakeLightScale, ProbeSkyLightScale, ProbeBounceLightScale, DynamicLightScale | | 0 | the volume fog |
| value | 0x3c / 0x3d / 0x3e | SkyRParam_rayleigh_amplifier / mie_symmetrical / mie_amplifier | +0x200 / +0x1fc / +0x1f8 | 4 / 0 / 0 | the sky |
| value | 0x43..0x47 | SfParam_near / far / density / attenuation / horizontal | | 0 | the sky |
| value | 0x4d / 0x4e | FogStart / FogEnd | | 0 | the sky |
| value | 0x53 | CubeMapFogDensityScale | | 0 | the sky |
| value | 0x81 | SfParam_oppositionscale | +0x178 | 0 | the sky |
| value | 0x4f / 0x50 | AfParam_attenuationForGrd / ForSky | +0x54 / +0x58 | 0 | `af_grd`, `af_sky` |
| value | 0x5e | RainExposureRate | +0x160 | 0 | env 0x370 |
| value | 0x74 | HemiLightIntensity | +0x14c | 4 | the hemisphere ambient |
| value | 0x7e | HumidityWetRatio | +0x150 | 0 | env 0x374 |
| colour | 5 | BgDifColor, or the colour of BgDifTemperature (`math_color_temperature_to_rgb`) when BgDifUseTemperature | +0x60 / +0x74 | | `sun_color` |
| colour | 0x3b | SkySunColor × SkySunColorIntensity (BgDifColor × BgDifIntensity with SkySunColorNoUse) | +0x204 | | the sky's sun |
| colour | 0x6b..0x71 | SkyArbitraryColor* | | | the sky |
| colour | 0x4c | FogColor | +0x114 | | `fog_color` |
| colour | 0x52 | CubeMapAmbientColor | +0x9c | | env 0x460 (`cube_ambient`; the apply also stores it in the exposure object +0x3a8) |
| colour | 0x72 / 0x73 | HemiLightColorTop / Bottom | +0x13c / +0x12c | | the hemisphere ambient |
| flag | 0x75 | HemiLightIsEnableExposureLink | +0x245 | B only | the ambient × 2^−EV' (W+0x6bc), 0x803dac1c |
| flag | 0x10 / 0x11 | VolumeFogIsEnabled / VolumeFogDisableScatterFog | +0x249 (0x11) | | the volume fog; the sky fog's clear flags |
| flag | 0x18 / 0x19 | VolumeFogEnableFog1 / 2 | | | the volume fog's two sets |

The other scalar indices, for later work, are 3 / 4 ExposureBakeLightMin / MaxLuminance, 0xb SpecularIntensity and 0x17 (a VolumeFog* light scale).
They continue with 0x37 / 0x38 / 0x39 Caustics*, 0x3a SSRIntensityScale, 0x48 CloudShadowRate, 0x49 DepthShdowStrength, 0x4b LocalDepthShadowBlurWidth, 0x51
AmbientIntensity and 0x7f / 0x80 LocalDepthShadowDgnAoRatio / PlayerAoScale. Indices 0x1b..0x2c read the fog layer objects (inherit bytes +0x26d /
+0x26f). The other colour indices are 0x76..0x79 EffectCloudColor0..3. The other
flag indices are 0x4a LocalDepthShadowOverwrite and 0x7a IsExposureLow.

**The words (C).** W+0x6b0 EV', W+0x6b4 EV, W+0x6bc 2^−EV' (`scene_env_wm_update`'s), W+0xb2c..+0xb34 the light vector,
W+0x8a4 its least elevation, W+0x2ec the weight and W+0xb5c the sky's clock blend (the sky's +0x860). The rendering
mode is the engine scene's byte `[[g_84c9e740]]`+0x2e5 (`STOPGAP(mirror-rendering-mode)`).

**The fog sets (C).** For each set whose flag (0x18, 0x19) is on, the hook calls `env_volume_fog_set_fill` 0x803da300
(W, set, index) as the apply does at 0x803db7f4 / 0x803db84c. The set starts from the apply's stack defaults
(`hr::VolumeFogSet`), in a buffer below the hook's stack pointer. The 0x74 bytes of both sets follow the words.

**The WorldParam (C).** `mirror_world_param` hooks the entry of `wm_world_param_select` 0x803edb40. Its name argument
is the file's path, `Work/WorldMgr/WorldParam/<name>.game__wm__WorldParam.gyml`, once a frame. hr loads that WorldParam
once per name for the volume fog's distances, noise and resolution scale. hr's sun travel is −normalize(W+0xb2c, max(W+0xb30,
sin W+0x8a4), W+0xb34), the apply's main light direction. EV' is the game's, so `STOPGAP(ev-adapted)` does not apply to
the in-game draw.

**In Hyrule Field (mirror_draw_33, present 1500).**

| Input | Value |
|---|---|
| EV / EV' | 14 / 13.988 |
| Weight | 1 |
| Sun travel | (0.0445, −0.6727, −0.7385) |
| Sun colour (BgDifTemperature) × BgDifIntensity | (1.146, 0.970, 0.864) × 110000 |
| HemiLightIntensity, flag 0x75 | 100, set |
| White balance | 6200 / −0.1 |

The sky's LUT is exact against the game's (`sky_lut` 0.00 %, mirror_draw_35). The light set is the env set's files
(`read_light_set`) with these intensities. The env cube runs as the zoo builds it (mirror_draw_38). Not handed over
yet: the cloud scroll (W+0x2f0), the wind, the volume fog's run-time state (`STOPGAP(mirror-fog-state)`), the
VolumeFogArea records and the height map (`STOPGAP(mirror-fog-areas)`). The getters and the hook run on the game thread, so
the flag call at 0x75 does not take the mutex W+0x88 that the apply takes around it. That thread is also the only one
that changes the palettes.

### The models' lighting at the seam

The baked light probes, each model's probe point and the model bakes come from these calls (C). hr streams the probe
and bake files itself; the positions and the per-model words are the game's.

| Input | Hook | What hr takes |
|---|---|---|
| The probe folder | `f_80fd2c00` entry, from `f_80845540` under `bake_scene_stream_update` 0x8083fba0 (at 0x80845bd4) | `[x1]`, the path `Bake/Probe/Scene/<map>`; hr loads the map's probes once per folder (`hr::Probes`) |
| The probe streaming's position | 0x80840638 in `bake_scene_stream_update`, after MapQuery `[[g_84c9f3e0]]` vfunc +0x98, then +0x30(0) | x0 (x, y), x1 (z); NaN x is none. The probes load for it |
| The bake grid's position | 0x8083fc9c, the same call in the grid mode | The bake files' reference (x, z) (`hr::Bake::Stream`); hr loads the files again when its 125-unit cell changes |
| A shape user param | `shape_user_param_write` 0x800a8ae0 entry (unit, index, 16 bytes) | Index 6 is the probe slot {slot, 0, 0, 0} (`model_probe_point_update` 0x8050d9f0). Index n = `[[g_84ca75f0]+0x120]` is the bake words {0, c4 +0x84, c4 +0x88, 0} (`shape_bake_words_set` 0x83b0e050, `shape_bake_words_reset` 0x83b0dc10) |
| A probe point | `probe_points_set` 0x82d03360 entry (manager, slot, point) | The slot's point (x, y, z), stamped each frame by `model_probe_point_update` at 0x8050e1d4 |
| A pre-actor instance's bake words | `f_83b0dcd0` entry (I, words) | The two words `[x1]`, `[x1+4]` for the instance record I, written at index n of its buffer |

The unit of `shape_user_param_write` is the ModelUnit the mirror keys its models by (the RTTI cast of
`model_probe_point_update` returns the object itself). A frame's instance takes its unit's slot and the slot's point,
and its unit's bake words; a pre-actor instance takes the words of its record. When any instance has a handed-over
slot, the renderer uses those slots and points and gives the others none (`hr::Instance::probe_given`); otherwise it
allocates its own (`STOPGAP(probe-slot-owner)`, the zoo).

The bake's map is the probe folder's (`STOPGAP(bake-stream-base)`). Its WorldAabbMin / Max and IsEnableBakeTextureLOD
come from the GameBancParam chain (`load_map`). The words select records by the game's slots, so hr's slot order
(`STOPGAP(bake-load-order)`) must match the game's.

**In Hyrule Field (mirror_draw_40, present 1500).** 812 units had shape params (3462 writes), 362 probe points (44545
stamps) and 2246 instance records had bake words. Of 1128 drawn instances, 58 had a probe slot with its point, 57 had
unit bake words and 1005 had instance bake words. Both positions were (−0.045, 150.609, 32.164). hr loaded 12 bake
files; the game's words name slots 0 to 10 and 12, and none lies beyond hr's records.

| Region (scene target, red) | Game | hr, mirror_draw_39 | hr, mirror_draw_40 |
|---|---|---|---|
| Link's body (x 900..1010, y 720..900) | 0.102 | 0.0935 | 0.0953 |
| A shadowed pillar (x 0..150, y 300..900) | 0.0787 | 0.0292 | 0.0738 |

### Lights from game logic

What is traced so far (the rows in "Lights, projectors, decals and screen filters" above, C unless marked):

- **On / off.** `light_component_set_on` 0x82dfa2c0(component, on, index or −1) sets bit 0 of b`[O+0x2f0]` and bit 1
  of w`[O+0x48]` (dirty) for each light object O of the component's list (component+0x40, node +0x10 = O). It has
  two callers: the AI action ExecuteChemicalSetLightSourceOn (`f_82685250`) and `f_82750f10` (via `f_82750ec0`).
- **Per frame, the player.** `light_component_player_update` 0x82dfa480 (from `actor_player_calc` at +0x1184) sets
  bit 4 of w`[O+0x268]` on every light of the player's list when the player state asks for it, and marks them
  dirty. I: a visibility or shadow flag, from the state bits it tests (`[[actor+0x270]+0x460]`, +0x2b0).
- **Creation (U).** The rig classes are registered by name (`f_80fba530`; LocationalLightRig at `f_80fba4f0`). An
  actor names its rig in `game__gfx__LocationalLightRigSetting` (LocationalLightRigName +0x30, IsDrive +0x28, Color
  +0x40; field visitor `f_80c6d210`). Its ActorInfo has HasLightRigBone (byte +0x69 of the row,
  `actor_info_row_parse` 0x805cae4c). The call that creates the rig's objects into component+0x40 is not found.
- **Bone follow (U).** The update that writes a light's position from the bone is not found. The world position of
  O and its reader are U.

**Recommended hooks.**

- On / off: the store at 0x82dfa31c (x8 = O, w9 = the new byte). hr takes (O, on). This is C for the site.
- Creation and position: the light object's own update. Find it from the LocationalLightRig class's constructor
  (registered at `f_80fba4f0`) and its vtable. Until then, hr loads the rigs as data (Ours by responsibility.md
  row 11) and treats every actor rig as on unless the store above says otherwise.

Run request: break on 0x82dfa31c and log the caller, O and its vtable. Break on writes to O+0x2f0 bit 0 from any
other site. Watch O's first 0x360 bytes across two frames of a moving torch-carrying actor: the words that change
with the bone are the position, and the writer's PC is the bone-follow hook.

## The foliage at the seam

The inputs the foliage needs from the game, per input: the call, its arguments, and whose value it is. **Take**
means game logic owns the value and hr reads it at the seam. **Ours** means hr computes it (from the files, the
camera or its own settings). The facts on the UboCtx words are in [foliage.md](foliage.md), STOPGAP(foliage-ctx);
the cut path is in "The grass cut contract" above.

Names: the foliage manager F = `[g_84c9f2c8]`; the culling context C = `[F+0xf0]` (the `arg0` of
`vegetation_ctx_update`); C's objects a = `[C+0x330]` and b = `[C+0x338]`. Each `g_` here is a literal-pool slot that
holds the variable's address, so the code loads once more: F = `[[g_84c9f2c8]]`, the step object `[[g_84eb4b20]]`, the
world manager `[[g_84c9e898]]` (C, `cull_frame_begin` and `vegetation_ctx_update`'s loads).

### The per-frame entry

`cull_frame_begin` 0x805879e0(C, a1 view keys, a2 key count) is tail-called by `f_805879d0`, slot 0x84b44d38 of a
vtable. Its caller is U statically; the label calls it the main thread's culling preparation (I). Per frame it:

1. copies 0x32 bytes of `[F+0x140]` to C+0x2a98 (the flags passed as arg2 of `vegetation_ctx_update`);
2. sets C+0x2a3c = `[g_84eb4b20+0x10]` (the step rate) and increments the frame counter C+0x2a40;
3. steps b (`cull_object_b_frame`) and resets the GPU lists (`cull_gpu_lists_reset([C+0x340])`);
4. calls `vegetation_ctx_update(C, view, C+0x2a98)` for each view of C+0x2a0 (count C+0x298, stride 0x498) whose
   id (view+4) matches a key in a1 (stride 0x830).

Hook: after `cull_frame_begin` returns. By then the game has written every **take** input below for the frame.

### The inputs

| Input | Where the game writes it (C unless marked) | Whose |
|---|---|---|
| Wind (UboCtx +0x70..+0x8c) | W = `[[[g_84c9e898]]+0x578]`: when W's vfunc +0x148 is the default `[g_84cad020]`, the 8 words at W+0x12bc..+0x12d8 (0x80588a48..0x80588a64), else that vfunc (x1 = 0, then 1); the WorldMgr's env object ("Time of day, weather and the palette blend") | Take (the mirror takes the default case only) |
| Step rate, frame count (+0x64, +0x68) | `[g_84eb4b20+0x10]`; the counter is the foliage's own | Take the rate; the count is ours |
| Flags (arg2, +0x60 bits) | `[F+0x140]` (0x32 bytes); the writer of F+0x140 is U | Take (I) |
| Contact points (+0x2b0..+0x4bf) | `f_8058f340`(C, record): see "The contact lists" | Take |
| Contact segments | `f_8058c800`: see "The contact lists" | Take |
| The player point and boxes (+0xc0..+0x12c, +0x1a0..+0x1bc) | C+0x348..+0x3a0. No writer found in the foliage code (0x80570000..0x805a0000, 0x82bf0000..0x82c45000, 0x80c40000..0x80cc0000): U | Take (I: the point is the centre the contact lists sort by) |
| +0xa0 | `f_803a8c20` returns +0x87c of a parameter object (the inherit-chain getter pattern: own value when flag +0x8e7 bit 0 is set, else the parent's), picked by an id match at 0x80588344 | Take (I: a data parameter) |
| +0xa4 | a byte of the `[g_84c9e180]` table: U | U |
| The view (+0x90..+0xbc, +0x160..+0x168, +0x1e0..+0x1e8, +0x230..+0x2af, `cFrustums`) | the view entry: +0x28 direction, +0x34 / +0x38, +0x230 planes, +0x2bc cascades, +0x3dc sun, +0x3ec matrices | Ours: from the camera (see "The main view's camera binding") and the sun vector (W+0xb2c) |
| Turf and Stone parameters (+0x138..+0x14c, +0x1d0..+0x22c) | `[b+0xc20..]`, copied from the Turf and Stone files | Ours: from the files |
| The LOD object (+0x178..+0x1fc, +0x200..+0x214) | defaults stored at 0x80587ed4..; docked against handheld | Ours: hr's setting |
| The parameter blocks (STOPGAP(foliage-blocks)) | packed once at load: `vegetation_res_lists_load` and `vegetation_shoot_param_pack`, both from `f_82c20a40` (slot 0x84b44810 of F's vtable) | Ours: from the files; no per-frame game input |

### The contact lists

Two double-buffered lists of things that bend the grass. The game writes the back buffer (1 − slot) under the
list's mutex; `vegetation_ctx_update` reads the front buffer under the same mutex.

- **Points.** `f_8058f340`(C, record). The record: position +0..+8, word +0xc, halfword +0x10, byte +0x12. The list:
  C+0x3d0 + 0x800·buffer, slot `[C+0x3c8]`, mutex C+0x3a8, capacity `[list+0x28]`. The node stores the record and
  its squared distance d² to the point C+0x348. When the list is full, the record replaces the farthest node if it is
  nearer. When no node takes it, d < 15 and `[[C+0x2a90]+0x150]` is set, `f_8058cac0` runs (I: a debug path).
- **Segments.** `f_8058c800`(id, F, p0, p1, flag a, flag b). The node: p0 +0..+8, p1 +0xc..+0x14, id +0x18, d²
  (from p0) +0x1c, flag bytes +0x20 and +0x21. The list: C+0x13f8 + 0xb20·buffer, slot `[C+0x13f0]`, mutex C+0x13d0.
  Callers: `f_803a13e0` and `f_803a1860`, which build p0 and p1 from two bones (the skeleton's vfunc +0x78 by bone
  index), and two inlined copies in `f_8058cb20` (0x8058d450, 0x8058d740).
- **The writer.** `f_8058cb20`(actor component) pushes both kinds. Its one caller is `player_movement` 0x82c415e0
  (+0xb80); I: every actor with a foliage contact setting runs it, not only the player.
- **The buffer swap.** No store to C+0x3c8 or C+0x13f0 was found in the foliage code: U.

Hook: hr keeps the game's C and reads the front buffers under the two mutexes after `cull_frame_begin`, the way
`vegetation_ctx_update` does (0x80589390..0x8058975c, 0x80589764..). Hooking the push calls is not needed.

### The placement files

The call chain (C):

1. `f_832f3760` (slot 0x84bd2398 of a task vtable) matches the stage resource by the key "Main" and calls
   `gpu_scratch_blocks_create`(resource+0x28, …). Besides the scratch blocks its label names, the function builds the
   foliage scene arguments.
2. `gpu_scratch_blocks_create` takes the stage's Banc path ("Work/Banc/…", "….bcett.json"), splits it, and calls
   `f_80c61e40`(F, args). args+0x20, +0x130 and +0x240 are three name strings (I: the field and section names); args+0x18
   is a reference-counted stage object (+0x164).
3. `f_80c61e40` copies the names (args+0x240 to F+0x1a0) and the per-kind enable bits into F+0x30 bits 5..11 from the
   stage object's getters (`f_80c62140`, `f_80c61b80`, `f_80c620e0`, `f_80c61be0`, `f_80c63810`, `f_80c621a0`,
   `f_80c61d50`), then calls `f_80c62200`(C, args) when C exists.
4. `f_80c62200` stores the stage object at C+0x2a90, calls `f_80c64d60`(a, args) and tail-calls
   `cull_scene_blocks_init`(b, args).
5. `cull_scene_blocks_init` requests the files: `foliage_unit_placement_file_load` twice (b+0x628, b+0x670: LowTree,
   Ornament; arguments: slot, out, args+0x20, args+0x130) and `foliage_placement_file_load` six times (b+0x878,
   +0x9a8, +0xad8, +0xc08, +0xd38, +0xe68; arguments: slot, out, args+0x20, args+0x130, args+0x240, the kind's
   enable bit). Then `cull_task_block_fill` and `f_80c63e70` repack each file.

**Streaming and unload.** The loads run once per stage load. No other caller exists, so there is no per-tile
streaming of placement files (C for the call graph). The per-stage unload is U; the manager's destructor
`f_82c22030` frees C+0x2ad8 and C+0x2b00 and drops C+0x2a90.

Hook: the entry of `f_80c61e40` (x0 = F, x1 = args). hr takes the three names and the enable bits, and loads and
packs the files itself (Ours).

### The cut path

"The grass cut contract" above has the contract. `grass_cut_task_notify` 0x82c23d00 has one caller,
`grass_cut_task_match` 0x82c248a0, inside b's frame step. hr calls it for each hit item in its own step, before the
game's next frame reads the item's bit 0. hr also queues the record on the listener `[b+0x18]`.

Run requests for the foliage seam ([run-requests](run-requests.md) A24, D2):

- Trace the caller of slot 0x84b44d38 (break on 0x805879d0, log LR and the thread).
- Watch C+0x348 and C+0x3c8: the writers' PCs are the player point and the buffer swap.
- Watch F+0x140 for its writer.
- Break on 0x80c61e40 at a stage change and log the three names and F+0x30.

## The effect system at the seam

The design: emitter state comes from the game; simulation and drawing are hr's. The game decides which emitter sets
(esets) exist, where they are and when they fade. hr takes that state at the seam, runs the emitters
([vfx.md](vfx.md) "Recipe: CPU emission", [vfx-sim.md](vfx-sim.md)) and draws them per pass. Names: the vfx manager
V = `[g_84ca2bc8]`; the Vfx3 system Y = `[V+0x1030]`; an eset E. C unless marked.

### Who creates esets

Almost every eset comes from an ELink2 asset event ([vfx-sim.md](vfx-sim.md) "The ELink"). Game logic emits a key
(`searchAndEmit`, `f_804609e0`) on an actor's ELink user, or the user's `Always` call plays. The ELink containers
resolve to asset events, and the asset event starts its eset:

- **Start.** `elink_ptcl_asset_start` 0x8012dae0(asset) takes the mutex Y'+0x2290 (Y' = the ptcl system wrapper)
  and calls `ptcl_eset_create_id` 0x8012f400(&handle, Y', resource id, eset id, group). I: Y' is Y (both hold the
  resources at +0x670 and the eset pool). That function tail-calls
  `vfx_system_eset_create_id` 0x812ac220(…, 0). The ids are the asset's packed halfwords (`[sp+0x12c]`); the group
  is the asset's byte. On failure it logs "[key:%s] ptclSys->createEmitterSetID(AssetName=%s) failed".
- **What the create does.** `vfx_system_eset_create_id` picks the resource Y'+0x670 + `[Y'+0x688][resource]`·0x1a8,
  then the eset resource by id (`f_81274f70`). It takes a free eset (`f_812bae00`(Y'+0x648)) and calls
  `vfx_eset_create`. Then it sets the ids (`f_812711f0`) and enters the eset in the group's list (Y'+0x38 + group·0xc;
  slots `[Y'+0x20]` + group·0x18).
- **The handle.** The asset keeps it at asset+0xb8 (0x14 bytes). `vfx_handle_is_alive` 0x8012b940(handle) and
  `vfx_handle_eset` 0x8002a590(handle) → E are its accessors. 76 call sites use `vfx_handle_eset`: most of them are
  the ELink asset code (0x80120000..0x80140000); the others are listed below.
- **Recreate (I).** `vfx_system_eset_recreate` 0x812abfa0(…, Y', E, resource, eset id) rebuilds an existing eset in
  place: same matrix (E+0x70..+0xa8), same slot E+0x5c. It is reached from `f_812abd60` ← `f_83ad34a0`; that caller
  is not read.
- **Other direct users** of E (U): `f_800d3f10`, `f_80849f70`, `f_8297bb40`, `f_82be6450`, `f_83755ab0`..`f_83758ab0`,
  `f_83b54cb0`, `f_83b56230`, `f_83bee890`, `f_809d0f60`, `f_80bf0530` (also a `vfx_eset_set_matrix` caller),
  `f_80040cd0`, `f_82be8800`.

### What the game updates per frame

- **The matrix.** `elink_asset_matrix_update` 0x8013b4f0 → `vfx_eset_set_matrix` 0x8012ba70(E, 3x4) every frame
  while the eset lives (the rule is in vfx-sim.md "The eset's matrix"). The setter fills E+0x70..+0xa0 (axes and
  translation), E+0x2b0 (the column lengths) and E+0x270..+0x290 (the normalised axes).
- **Colour and alpha.** `elink_ptcl_asset_color_set` 0x80125f60(asset, rgba, mask): mask bit 0 stores rgb at
  asset+0xf0..+0xf8 and sets asset+0x141 bit 1; bit 1 stores alpha at +0xfc and sets bit 2. The asset's update copies
  these onto E (I: E+0x320..+0x32c, which `vfx_eset_color_get` 0x805ea910 reads for c14 +0x170). The game-side caller
  is `f_80ccc230` (vtable 0x84c3e368).
- **A driver's fade (I).** `f_8012f420` and `f_801367c0` set asset+0x138 = (1 − d+0x1c) × d+0x18 from a driver
  object d = `[[asset+0x18]+0xd0]` and asset+0x141 bit 3, and copy asset+0x13c to `[E+0x380]`+0x40. They apply only
  when the eset resource's byte +0xa is negative.
- **Curve params.** The asset params with reference type 2 (Alpha, RotationY, ShaderParam0..7, EmissionRate) follow
  ELink properties (vfx-sim.md "Curve params").
- **The ELink properties** that pick the trees (weather, area, water rate) are game state (vfx-sim.md "The runtime
  rules").

### Kill and fade

- `vfx_eset_fade` 0x8012f6e0(E, immediate). If E+0xb1 is already set, nothing happens. When immediate is 0 and E's
  bit (index E+0x5c) is set in the bitset `[E+0x48]` (I: the eset is being calculated), it sets E+0xb2 = 1 (a
  deferred fade). Otherwise it sets E+0xb1 = 1 and fades each emitter (`f_812616b0` over E+0xc0, count E+0xc8, when
  E+0xd0 == 1). `vfx_calc_job` calls it twice (I: the deferred fades).
- The asset's stop, `elink_ptcl_asset_stop` 0x8012f5a0 (vtable 0x84c3e1d0, I for the role): it calls the ELink
  system's callbacks (`[[g_84ea40e0]+0x1248]` vfunc +0x48 and the user's +0x118 one). When the handle is alive, E+0x18
  == 1 and E+0x1a bit 0 is clear, it calls `vfx_eset_fade`(E, 0) and sets asset+0x30 = 4. When asset+0xb0 == 2 it
  takes `f_80137190` instead.
- The other callers of `vfx_eset_fade`: `f_807642a0`, `f_812abbf0` (tail) and `vfx_system_eset_recreate`.
- An eset is drawable while E+0x18 == 1 and E+0x1a bit 0 is clear (the draw-list gates, vfx.md STOPGAP(vfx-tie)).
  Where E+0x18 is cleared when the emitters finish is not read (U).

### The per-frame update and its thread

- `vfx_calc_job` 0x8007f340 runs each system's calc (vtable +0xd8) with the step in s0. Its callers are the job
  scheduler (`job_scheduler` 0x8007fe60 +0x5fc, `job_queue_drain` 0x8007f6c0 +0x2c8: worker threads),
  `f_8007f100` (from `module_stage_a_last_job_b` and `f_83b52550`), `f_812abc60` (tail-called by `f_835391b0`),
  `f_80adac20` and `f_83b55050` (vtables 0x84c825e0, 0x84cd9e48). The step per group is V+0x1420 + group·4, written
  by `vfx_step_write` 0x82bee380 (vfx-sim.md "Inputs a code-only run needs").
- The ELink asset update `elink_ptcl_asset_calc` 0x80128d70 (I: vtable slot 0x84c3e1b8) is where the asset reads
  its params and calls `vfx_eset_set_matrix` and `elink_ptcl_asset_start`. Its stage and thread are U.

### What the effect system reads from the scene

| Input | Where (C unless marked) | Whose |
|---|---|---|
| Camera | c13 `NnVfx3ViewParam`, built per draw from the pass's view by `vfx_view_param_build` and `vfx_view_param_finish` in `draw_method_dispatch` | Ours (the pass's camera) |
| Wind | `vfx_system_wind_set` 0x812ac520 from `f_832c4c40` (0x832c7234): the WorldMgr wind object's direction × speed → Y+0xea0 → c14 +0x1c0 | Take (the wind object, see "The environment at the seam") |
| Depth and colour | `vfx_core_texture_set` in `vfx_draw_by_method`: the view record's texture at +0xd60 (slot 0x1e), or at +0x3be0 for method 0x16 (slot 0x1d) | Ours (hr's depth) |
| Lights | no read found. The u7 block (`NnVfx3CustomShaderConstantBuffer3`) holds gsys values, writer U (vfx.md STOPGAP(vfx-cb3)) | U |
| Collision | the EmissionSettings rays against Phive (vfx-sim.md "The collision filter") | Take (the game's physics) or ours offline |
| Random seeds | the system TinyMT draws at `vfx_eset_create` and `vfx_random_property_init` (vfx-sim.md) | Ours (seeded the same way) |
| ELink properties | the global and local property arrays | Take |

### The draw entry per pass

`draw_method_dispatch` 0x8027c9e0(mgr, command context, group bytes, group count, method mask, view, flag) is the
one draw entry. It builds c13 from the view, builds the draw list for each group (`vfx_draw_list_build`), adds the
second core's group when flag bit 0 is set, sorts, calls `vfx_draw_method` 0x8027c880 → `vfx_draw` 0x81270d60, and
resets the list. Its twelve callers are the passes that draw particles:

| Caller | Pass | Method (DrawPass) |
|---|---|---|
| `vfx_draw_by_method` 0x8027bfe0 ← `pass_fog_water` | the fog pre-pass pair | 5, then 3 (fog.md) |
| `vfx_draw_by_method` ← `pass_reduce_prepass` | ReducePrePass | 0x16 |
| `scene_listener_draw` 0x80279e10 (phase 1) ← `pass_env_cube_capture_face` 0x80288e50 | the env cube faces | the `_1` variation of DrawPass 5 (vfx.md "The DrawPass values") |
| `pass_local_shadow` 0x80255be0 | local shadow maps | U |
| `water_surface_vfx_draw` 0x80278650 | the water sim's velocity target | group 0x10000 ("countup", water.md) |
| `f_80277e30` ← `pass_water_depth_copy` | before water | U |
| `f_8027b740` ← `pass_water`, `f_80279c60`, `f_802795c0`, `f_80279730` | the water passes | U |
| `f_8027c330` ← `pass_water_depth_copy`, `pass_water_caller`, `pass_vrs_bilateral`, `f_802795c0` | the scene particle passes (I) | U |
| `f_8027b1b0` ← `pass_sky_a`, `pass_sky_b` | U | U |
| `f_8027b4f0` ← `f_83be7070` | U | U |
| `pass_snapshot` 0x8065afe0 | the snapshot targets | `[view+0xf8]` |
| `pass_wet_mask` 0x80669b80 | wet_mask | U |
| `f_8047c660` (no static caller) | U | U |

The DrawPass → pass map for the scene passes (1, 7, 12, 13, 21, 26, 28) is in vfx.md "The DrawPass values and the
`_1` variation". Which wrapper carries which value is U for the rows marked so.

### Recommended hooks

1. **Creation:** after `ptcl_eset_create_id` 0x8012f400 returns in `elink_ptcl_asset_start` (0x8012e230). Take:
   the handle (asset+0xb8), E, the resource and eset ids, the group, and the key `[[asset+0x28]]`; the asset name is
   the `getAssetName` value the failure message prints. Cover the
   direct users above separately; until they are read, take every eset by walking Y's group lists instead.
2. **Per-frame state:** after the ELink update and before `vfx_calc_job`. For each live E (E+0x18 == 1), read the
   matrix E+0x70..+0xa0, the colour E+0x320..+0x32c, the fade bytes E+0xb1 / E+0xb2 and the asset params hr's
   simulation needs.
3. **Fade:** the entry of `vfx_eset_fade` 0x8012f6e0 (x0 = E, w1 = immediate). hr starts its own fade there.
4. **Simulation:** stop Y's calc (`vfx_calc_job`'s vtable +0xd8 call) once hr runs the emitters. Until then the
   game's calc can keep running for the state that is not yet ported.
5. **Drawing:** replace `draw_method_dispatch` 0x8027c9e0. Every vfx draw goes through it, with the pass's view
   and method. hr records its own particle draws for that pass there.

Run requests for the effect seam ([run-requests](run-requests.md) A18, B3, C3):

- Break on 0x812ac220 for a scene load and a sword swing; log the caller's LR, the ids and the group. The swing
  shows whether actor effects go through the ELink path.
- Trace the callers of 0x8012f6e0 and the writer of E+0x18 for a one-time eset until it ends.
- For each `draw_method_dispatch` caller, log w4 (the method mask) and the view's +0xbc in one HF frame. That fills
  the method column.
- Watch E+0x320 for its writer, which closes the colour path.

## Presenting hr's picture

This is stage 2 of B1: hr's final image replaces the 3D layer's output, and the UI stays on the engine's path over
it. Marks: C (read in code), I (inferred), U (unknown).

### The layers

agl's layer renderer R = `[g_84ea1cf0]` holds the layers by id at `[R+0x28]` (count R+0x20). `layer_register`
0x80f8f5b0 stores a layer there and gives it three job entries: kind 0 (R+0x38), kind 1 "Layer(SubDraw)" (R+0x48)
and kind 3 "Layer(GPUCalc)" (R+0x58). It stores the id at layer+0x94 and the display index at layer+0x8f (C).

| Layer | Id | Made by | Mark |
|---|---|---|---|
| Main_3D_0 (the Main scene) | 0 | `model_scenes_boot_create` → `layer_3d_create_named`(0, 0) → `layer_3d_create` 0x81194640 (0x8f0 bytes, `layer_3d_ctor`) | C |
| UI_2D | 5 | `f_83b71980` → `layer_2d_create` 0x831e0b40 ("UI 2D") | C for the name; I that it takes id 5 (the id comes from a config byte, +0xb64) |
| UI_3D_0 (the UI scene, CreateNdsr false) | 6 | `model_scenes_boot_create` → `layer_3d_create_named`(2, 1) | C |
| UI_2D_Overlay | 7 | `gfx_system_init` → `layer_2d_create` (fixed id 7, 0x831de788) | C |
| Tool 2D, Tool 2D Super | 0x10..0x1f | `f_83b71980` (+0xa3c, +0xb28) | C for the range; debug tools (I) |

The ids come from the table 0x83f31470 = {0, 5, 6, 7}; the names come from the string table `[g_84ca9b90]` (C). A
2D layer is the base class: 0x888 bytes, vtable 0x84ba9c48 (`layer_base_create` 0x80f8f010). A 3D layer adds the
scene L at +0x888.

### The composition order

All layers draw into one image: the frame buffer. It is #649 in the captures, at the frame size F (2048 × 1152 at
the defaults, [render-targets](../direct/render-targets.md)).

1. **Stage C, the layer phase.** Each layer records its lists, step by step (C, "The three roots of 3D recording").
2. **The draw phase, on the main thread.** `frame_proc_draw` 0x802eb020 runs in this order (C):
   1. `frame_gate_primary` (+0xb4).
   2. The draw method tree (+0xfc). It runs `frame_draw_tv` → `pass_draw_main_screen` → `layer_lists_caller` →
      `layer_lists_call_caller` 0x807ccda0, which sorts the display's lists by their key and calls them in one
      `CallCommands` (0x807cd418). The key is id × 0x102 + 0xffff + step (0x8008181c), so every step of
      Main_3D_0 runs before UI_2D, UI_3D_0 and UI_2D_Overlay.
   3. `pass_final_blit` 0x80285b00. `frame_proc_draw` calls it as vfunc +0x30 of `[x19+0x1a0]` at 0x802eb14c, with
      the window target `[x19+0x180]`.
3. **The window copy.** `pass_final_blit` copies the frame buffer to the window texture (O, 2560 × 1440 at the
   defaults). Its program depends on the window format a2+0x68: 0x25, 0x3d or 0x29 (C for the branches; which
   NVN format each code is, is U). The host then presents the window texture.

The blitter is display+0x528, vtable 0x84c1ff40 (+0x30 = `pass_final_blit`). `pass_draw_main_screen` stores it in
the window holder's +0x1a0 (0x802ab8cc..0x802ab904) when b`[[[R']+0xc0]]+0x7d1` bit 2 is set, with R' =
`[g_84ca6bc0]` (C). The blitter's source is `[a0+0x20]`. It has a size at +0x48 and +0x4a and a texture id at
+0x70. That this source is #649 is C-run ([pass-manifest](pass-manifest.md) row 66), not traced in code.

### Where the 3D layer writes the frame buffer

The 3D layer's last step is `layer_step_kind9` 0x802702e0. With V as the view, it runs (C):

1. `pass_aa` (+0x128) runs SMAA. When the render size equals the output size, SMAA writes the frame buffer itself
   (`games/oot/patches/ndsr.c`).
2. `layer3d_frame_output` 0x8027aa60 (+0x19c, its only caller) takes the view's output entry
   E = `[L+0x1b70]`+0x10 + 0x53d8·view and writes E+0x40 (a render buffer) at the viewport E+0x18. It takes one of
   three paths:
   - the NDSR upscaler: `ndsr_layer_draw` → `ndsr_stage_pass` → `pass_smaa_output`, which runs the network or the
     host's upscaler from the render size S to the output;
   - `f_80a252c0` when b`[L+0x1b60]+0x9a0` is set and `[L+0x1b58+0xea0]` > 0;
   - `f_836c4530`, a plain copy.
   It then composites an optional overlay (`f_83559a40`, `f_83559ab0` with E+0x2e0 and E+0x3b78) and calls
   `f_80273520` and `f_80278ef0`.
3. Raises hook +0x70 with stage 2 (+0x1d0), then ends the view's list (`f_80270700`) and the depth grid object's
   frame (`f_802731c0`).

**Dynamic resolution.** The 3D scale moves only S (`dynres_update` 0x8007c120, bit 0xc of the scheduler). The
upscale in item 2 maps S to the frame size, and the frame buffer's size does not change in play
([render-targets](../direct/render-targets.md)).

**Colour.** The frame buffer holds the tonemapped (`pass_copy_aa`, hdr_compose) and anti-aliased picture. The UI
blends over it, and `pass_final_blit` reads it. Its NVN format and whether its alpha is read are U (run request
below).

### What the UI reads of the 3D picture

- **It draws over it.** The UI's Layout2Shader MergeShader draws into #649 (C-run, [post-chain](post-chain.md)).
  So hr's picture must be in the frame buffer before UI_2D's lists run.
- **`pass_pause_texture` 0x8006ec60.** This is the base layer's vfunc +0x48, not a 3D-only pass. Both vtables hold it:
  0x84ba9c90 for the 2D layer and 0x84c2ba38 for the 3D layer. `layer_list_record_post` calls it directly when a
  layer has not overridden the slot (0x8006d3bc..0x8006d3d0, C). It is a per-layer frozen picture: a snapshot of
  the layer's own render target, drawn back in later frames. Its branches (C, a0 = the layer, a1 = the step
  context):
  - **Capture.** When h`[layer+0x884]` has bits 2 and 9 set (0x8006ef5c), it frees any old snapshot. It then
    allocates "pause texture" from the DTA into layer+0x878. Finally it draws the step target's colour into the
    snapshot, with source `[[a1+0x18 or a1+0x20]+0x20]`+8 and target `[a1+0x48]` (0x8006f418..0x8006f5f0).
  - **Show.** While layer+0x878 is set and bit 3 is clear, it draws the snapshot into the step's target
    (0x8006f2f8..0x8006f3e4).
  - **Release.** With bit 3 set, it frees the snapshot (0x8006f7e8).
  - **Second drawer.** `f_835a2090`(`[layer+0x360]`, …) draws whenever layer+0x360 is set (U what).

  For the Main 3D layer the step target is the frame buffer (I), so the pause background is a snapshot of the frame
  buffer as it stands at that step. Under stage 2 that includes hr's copy only if the capture runs after step 9 (U:
  which step context reaches +0x48, run request). Who sets +0x884 bits 2, 3 and 9 is U.
- **Capture panes and the save picture.** `ui_serialize_capture` 0x80bd1820 walks a layout pane chain from
  `[[g_84c9e2a8]+0x70]+0x150` and serializes that pane's texture through `texdata_serialize_jpg` →
  `texdata_copy_to_buffer` (C). `ui_capture_draw` 0x8154ee50 only draws a pane's material (C). Which code fills
  the capture pane's texture, and from which image, is U (I: a copy of the frame buffer).

UI_3D_0 is a second 3D layer: the UI scene's models. A stage 2 hook keyed on the Main scene's L leaves it on the
engine (C: it is a separate layer with its own L).

### The replacement point

**Recommended: after `layer3d_frame_output` returns in `layer_step_kind9` (0x80270470).** Only for L = the Main
scene and the main view. Record onto that list (`[a1+0x58]`) a draw that copies hr's final image into E+0x40's
colour target at the viewport E+0x18. Why there:

- It is after every engine write to the frame buffer: SMAA in `pass_aa`, and the upscale or copy (C).
- It is before every UI list. The 3D layer's step 9 sorts before every UI layer's step 0 (C, key above).
- Steps 2 and 3 of `layer_step_kind9` still run, so the list end, the depth grid frame and hook +0x70 stay intact.
- The engine still renders in stage 2, so the replaced picture can be compared with the engine's in the same frame.

**What hr must provide:** an image at E+0x18's size (the frame size), already tonemapped and anti-aliased, in the
frame buffer's format and colour space, as the engine leaves it after step 9. The copy can also be a draw that hr
records with its own back end, if the host orders it on the same queue before the layer lists' `CallCommands`
(I: the host translation must keep that order).

**Alternatives, not recommended:**

- Replacing `pass_final_blit`'s source would drop the UI, which is drawn into #649.
- Replacing `layer3d_frame_output` leaves SMAA writing the frame buffer at a ratio of 1.0. It also drops the
  overlay composite.

### Run requests

The open ones are tracked, grouped into game runs, in [run-requests](run-requests.md).

| Unknown | Run |
|---|---|
| The frame buffer's format, size and texture | `debug.trace` at 0x80270470: `[[L+0x1b70]+0x10]+0x40` and +0x18 (16 words); drawlog of the last 3D draw and of `pass_final_blit`'s source |
| That the blitter's source `[a0+0x20]` is E+0x40's colour | `debug.trace` at 0x80285b00: x0, `[x0+0x20]`, `[[x0+0x20]+0x48]:4`, `[[x0+0x20]+0x70]:4` |
| UI_2D's id | `debug.trace` after 0x83b722ec: `[x0+0x94]:4` |
| Which picture the pause background and captures use | `debug.trace` at 0x8006f46c (`dta_alloc` of "pause texture"): x19 (the layer), `[x19+0x94]:4`, `[x22+0x48]`, while you open the pause menu; `debug.watch` on that layer's +0x884:2; at 0x80bd22b0 (x1) when you save |

Results from `mirror_draw_40` (HF, presents 0 to 1759), which `layer3d_frame_output` path runs:

- Path A (0x8027abf8) runs once per present from present 809, the first frame of the 3D layer, to the end of the run.
  Three presents had two hits. Its caller is `layer_step_kind9` (lr 0x8027abcc, < 0x80270480), on the main thread
  and the module workers.
- Paths B and C did not run. 0x8027ac98 and 0x8027aed0 are branch targets, so the sites are at the next
  instructions, 0x8027ac9c and 0x8027aed4, which those paths always reach.

## Retiring the engine's frame

Stage 3 of B1 stops the graphics node's work. The table below lists what that work produces, and whether game logic
reads any of it. R is the scene list of "Frame order and threads"; the bits are the graphics node's type word.

### The node's work and what depends on it

| Bit | Work | Side effects game logic reads | Mark |
|---|---|---|---|
| 0 | GPU timing: `f_8007a490`, `f_8007d0d0`, `f_8007a8f0` (timestamps); `f_8007a490` also adds the system model to a walk list | none found: the timings feed dynamic resolution (readback row 8) | C for the calls; I for "none" |
| 1 | `f_80672260`: the display, HDR and scale settings, then `layer_display_update` 0x806731c0 (+0x228), which rebuilds each display's layer array. Then `layer_jobs_build` 0x80072960, which takes the layer jobs from that array | none: renderer state. This is where the layer enable takes effect (below) | C |
| 2 | `f_80764040`, `f_80763da0`: system ticks and `f_8007f690` | not audited | U |
| 3 | `job_calc_runner` 0x800998a0: see the next table | **bone world matrices** | C |
| 5 | `f_800738e0` → `f_80074b60` (+0xe60), which calls the readers of readback rows 6, 7 and 8 | exposure, light visibility, timing: render state only | C for the calls |
| 6 | `f_8007e200`: the projection shadow items, block flushes | none found | I |
| 8 | `job_phase_per_list` 0x800766e0 per L: `ubo_view_small_block_write`, `view_slots_shadow_bind`, `dynres_ratio_listener` and eleven more | none found: block writes | C for the callees; I for "none" (not every callee audited) |
| 9, 10 | sorts the job entries; records the render jobs (`render_job_record`) | none: command memory | C |
| 0xb | `f_8007b2d0` per view: `f_8007b3c0`, `f_83572590` (beside row 12's debug reader `f_83572370`) | none found | I |
| 0xc | `dynres_update` per L: the 3D scale | none found | I |
| 0xd | `job_scheduler_sibling` | not audited | U |
| 0xe | `f_80272be0`: `dta_free`, `desc_register_view`, one indirect call | none: target and descriptor bookkeeping | C for the callees |
| 0xf | the layer phase: every layer's lists, the UI layers' too | the step functions' state ("State the pass functions advance"); the camera block's previous-frame copy | C |

`job_calc_runner`'s work (C for the calls, from `re callees`):

| Work | Function | Game logic depends on it |
|---|---|---|
| The pose apply and the skeleton world pass | `group_calc_job` 0x835afcb0 (two sites) → `group_anim_apply_job` 0x802c6a30 → the world pass `f_815001c0` | **yes.** Game code reads bone world matrices through ModelUnit vfunc +0x78 and 17 inlined copies ("What game logic reads back from a ModelUnit"), and `model_unit_calculator_calc` calls game delegates during this pass |
| The material, texture-pattern and visibility animation | ModelUnit +0x2a0, inlined in `cull_cpu_shapes` (0x8009bc34) | no: engine-internal (above) |
| The CPU cull, shape lists, block writes | `cull_cpu_shapes`, `cull_population_worker`, `cull_view_setup`, `scene_population_sort` | none found: the walk lists are game-to-engine requests |
| The depth grid read (readback row 1) | `report_reader_a` (+0x4e0), `depth_grid_frame_begin` | the vfx occlusion test only (row 1) |
| Dynamic resolution state | `dynres_a` (+0x80) | none found (I) |

**Results game logic reads that come from elsewhere.** These do not run under the node's bits, but they read GPU
results that the engine's frame produces. They must be answered by hr ("What game logic needs from the renderer"):

- the grass cut and the gather lists (rows 4 and 5): read in `cull_frame_begin` (caller U);
- the occlusion query nodes (row 11): `occl_query_job` is a job of the logic graph (vtable entry 0x84aaae18);
- the depth picks (row 10): `f_80706470` has no direct caller;
- the save picture (row 16).

Each one needs a producer once the frame stops. If its GPU writer stops, its reader gets stale or zero data.

### How to stop the work

| Switch | What it stops | Assessment |
|---|---|---|
| Clear the layer's enable bit h`[layer+0x88]` bit 0 (`layer_enable_set` 0x811945c0) | all of the layer's recording, its per-frame view update and its dynres step (below) | A switch the game already uses. The world pass keeps running |
| The game's suspend: `SeqExecuteSuspend3DLayer` (exec `f_832e5250`) → `layer_suspend_mask_collect` 0x83b70320 → `layer_suspend_apply` 0x80528d80 | the same bit, for every enabled layer with hash 0x62a726db (below) | The safest form of the switch. It is not keyed on a scene |
| Mask the node's type word | the scheduler branches on w23 (from w28 at 0x80080028) and w21 = `[[x27+0xd0]+8]` (0x80080978): clearing bits 5 to 0xf skips each phase | One patch at the load. Bit 3 must keep its world pass (below) |
| Replace the eight step functions and `render_job_record` | all 3D recording ("The smallest replacement set") | Already designed. It leaves the calc bits and the UI intact |

**What a disabled layer stops (C unless marked).**

- **Its recording.** `layer_display_update` 0x806731c0 empties each display's layer array (display+0x7d8 = 0,
  0x8067327c). It appends a layer only when (h`[layer+0x88]` & 3) == 3, with bit 4 clear and h`[layer+0x884]`
  bit 0 clear (0x80673740..0x806737d0). `layer_jobs_collect` 0x80072f80 makes the kind 0 and kind 1 jobs from that
  array only, and `layer_jobs_build` 0x80072960 copies them into the scheduler's layer phase (graph +0x500). So a
  disabled layer runs no `layer_list_record_post` and no step function. Its list is also not called, because the
  display's call array (+0x828) is filled by `layer_list_record_post`.
- **Its per-frame calc.** The layer's vfunc +0x38 is called only for an appended layer. For the 3D layer that is
  `f_80674820`: the viewport, and `f_80674b40` → `view_render_size_update` for its scene view.
- **Its dynres step.** `dynres_update` tests both bits (0x8007c580).
- **What keeps running.** `job_calc_runner` walks the scenes in its mask `[a2+0x200]` and calls `group_calc_job`
  for every walk-list group with g+0x241 bit 2 (0x8009a7a4..0x8009a84c, 0x8009ac74..0x8009acb0). No layer flag is
  read on that path. So the pose apply and the world pass go on. Who writes `[a2+0x200]` is U. Whether the scene's
  render jobs (bits 8 to 10) still run is U.
- **The game's own use.** `layer_3d_create_named` creates the 3D layers disabled (`layer_enable_set`(layer, 0));
  the game enables them later. `layer_suspend_apply` 0x80528d80 (vtable slot 0x84c844d8, caller U) reads the
  request word +0x118:
  - bit 0: `layer_enable_set`(layer, 0) for every layer in the mask +0x110;
  - bit 1: `layer_enable_set`(layer, 1) for the same layers (set by `f_83b70400`, the resume);
  - bit 2: copies the mask +0x114 into b`[layer+0x8e9]` bit 3 (U what that does).

  Two functions fill the mask:
  - `layer_suspend_mask_collect`: the enabled layers whose owners carry the hash 0x62a726db;
  - `layer_suspend_by_id` 0x80e9f810: owners holding a given id, disabled at once. Its callers are `f_80e01af0`
    and `f_80e9f7a0`.

**Recommended.**

1. Stop the 3D recording with the replacement set. Gate it on the Main scene's L, so that UI_3D_0 stays on the
   engine. Or disable Main_3D_0 with `layer_enable_set`: that is one call, the game already does it, and the world
   pass keeps running. Before you rely on it, check what still runs for the scene: its render jobs and its view's
   render size (run requests).
2. Then clear bits 5, 6, 8, 9, 0xb and 0xc for the Main scene's L. Each bit's phase loops over the scene list R,
   so a per-scene mask is a patch in each phase loop, not in the type word (I).
3. Keep bit 3, or run `group_calc_job` for every group yourself: it is the only work in the node that game logic
   reads back.
4. Keep bit 0xf for the UI layers.

### Run requests

The open ones are tracked, grouped into game runs, in [run-requests](run-requests.md).

| Unknown | Run |
|---|---|
| Bits 2 and 0xd: what they write | static: `re dec` `f_80764040`, `f_80763da0`, `job_scheduler_sibling` and audit their stores |
| What the hash 0x62a726db selects, and which owners hold it | `debug.trace` at 0x83b70380 (x0, w0) when a cutscene suspends the 3D layer |
| Whether a disabled scene's render jobs (bits 8 to 10) still run | `debug.trace` at `render_job_record` with the scene pointer while the Main layer is suspended |
| The writer of the calc runner's scene mask `[a2+0x200]` | static: the stores to +0x200 in `job_scheduler`'s caller chain |
| What +0x8e9 bit 3 (the suspend's bit 2 path) does | static: the readers of b`[layer+0x8e9]` |
| Whether stage C setters run before or after the world pass | `debug.trace` at `group_calc_job` and at ModelUnit +0x70 / +0x80 with the thread id, six frames |

## What hr must answer

This section lists what game logic reads from the renderer once the engine's frame is off (stage 3 of B1). The
readbacks are ours: hr does not reproduce the engine's blocks, formats or latencies, only the value game logic
consumes. T marks a traced fact (C), I an inference, U an unknown. The engine-side detail of each row is in "The
engine's GPU results and their CPU readers".

### Priority for stage 3

The rows are ordered by what breaks gameplay first when its answer is missing.

| # | What | Breaks when missing | hr's cost under the recommended plan |
|---|---|---|---|
| 1 | Bone world matrices, bounds, shape items, visibility | held items, attachments, effects and physics targets at the origin or stale, from the first frame | none while bit 3 (`job_calc_runner`) keeps running on the engine's ModelUnits ("How to stop the work"). Owed only if hr replaces the ModelUnit |
| 2 | The grass cut | cutting grass does nothing: the items and actors registered under it never get their event (T), and no drop follows (I) | a CPU test of each cut request against the registered items, then two calls |
| 3 | The AI occlusion query | AI that asks "is the target visible" gets a stale answer forever (T for the stale read) | a visibility test of a cylinder against hr's depth, written into one byte |
| 4 | The depth picks | each registered item gets a stale record every frame (T); who registers is U | hr's depth at a screen point, per item |
| 5 | The foliage gather lists | no gameplay reader found; the count shifts the global random sequence (T) | none until a reader is found: leave the counts at 0 |
| 6 | The save picture and captures | the save file's picture is stale or black (I) | none if the capture copies the frame buffer after hr's copy (U) |

No reader found stalls when no answer arrives. The serializer's `nvnQueueFinish` waits for the queue, which keeps
running for the UI (I). The risk is stale data: three readers re-read a GPU-written slot that nothing rewrites
(rows 3, 4 and, for its count, 2).

### 1. Model-side queries

**Who asks.** These are direct and inlined callers of the ModelUnit slots. The inlined copies are found by the
default-pointer table entry (`re xref`), T.

| Query | Slot, default | Game-side readers (T for the sites, I for the system from callers and strings) |
|---|---|---|
| Bone world matrix | +0x78 `f_803a1360` (table 0x84ca30b0, 26 sites) | `actor_update_a` → `f_80187c20` and `f_801881a0` (rigid-body targets: "target_mtx"); `actor_update_b` and `player_movement` → `f_80162aa0`; `player_movement` → `f_807ae470` (7 sites), `f_807ad650`, `f_807ad930`; `f_8011cad0` (AS property values); `f_802e4f40` (face animation: "Face_Eye_Blink"); `elink_ptcl_asset_calc` (effects); `foliage_actor_contacts_update`; `f_8018cdf0`, `f_800fb340`, `f_80930dd0`, `f_839f9590`, `f_8003d320`, `f_80120a70`. Engine-internal: `job_calc_runner`, `model_group_frame_update` |
| Bounds | +0x2f0 `f_80ba37a0` (no table entry) | virtual only: U |
| Shape items | +0x1e8 `f_80517330` (h`[mu+0xf4]`), +0x1f0 `f_80517340` (`[[mu+0x158]` + 8·k]) | ModelComponent set-up (`f_83b36330` → `f_83b0fb50` → `f_83b12650`); `actor_model_state_update` → `f_831e65d0`; `model_instance_setup`; `f_8088a160`, `f_80889e50`, `f_831f96e0`, `f_80984a00`, `f_80c55150`. The rest are engine draw and cull code |
| Bone visibility | +0x98 `f_835b5860`: bit k of `[mu+0xe0]` | `f_8071bae0` (one site, an AS node) and virtual callers |
| Material visibility | +0xf0 `f_835b5a00`: a material's render-info word ≠ 0 | virtual only: U |

**When.** The world pass runs in calc stage C (bit 3: `group_calc_job` from `job_calc_runner` and from
`model_group_frame_update` ← `cull_population_worker`, T). The readers above run in actor and player updates in
stage A. So stage A of frame N + 1 reads the matrices that stage C computed in frame N: **one frame old** (I from the
frame order). `model_unit_calculator_calc` also calls game delegates inside the pass ("What game logic reads back
from a ModelUnit"), and those need the matrices in the same pass.

**What form** (T):
- **World matrix:** 0x40 bytes a bone at `[[mu+0xf8]+0x20]`, columns, in world space less the cell offset
  mu+0x2d0..+0x2d8. The slot adds the offset back when h`[mu+0x2fc]` bit 8 is set.
- **Bounds:** a min / max box, float3 each. Initialised to ±FLT_MAX, then the union over the shape items of each
  shape's resource bounds, transformed by its bone's world matrix (`[SK+0x20]` + 0x40·bone, 0x80ba38c8). With argument
  bit 0 set, it skips shapes whose resource word +4 has bit 4 clear.
- **Shape items:** resource data, fixed after set-up.
- **Visibility:** bits that game code set itself (+0x90 for bones; the material word).

**What the engine computes it from.** All of it is CPU: the animation drivers, the world pass and the resource. No
row depends on a GPU result (T for the four getters and the bounds loop).

**hr's cheapest correct answer.** Keep the engine's ModelUnits and bit 3; then there is nothing to answer. If hr
replaces the ModelUnit, it owes all five, from its own skeleton evaluation:
- The world matrices must be ready before stage A reads them.
- The layout fields of "The ModelUnit layout the inlined copies freeze" must stay, or hr installs its own vtable so
  that every inlined guard falls back to the slot.

### 2. The grass cut (T unless marked)

**Who asks.** Pushers of the 0x3c-byte request ring b+0x20 (capacity +0x20, cells +0x28, read position +0x30;
b = `[mgr+0x338]`). Their code is U; the names point to the actors that swing at grass (I):
- "PlayerCutGrass" (`f_804caa80`);
- the AI behaviour "ExecuteBehaviorCutGrass" (vtable 0x849a1680);
- the movement-action parameter "IsCutGrass" (`f_807a1be0`, `f_80fc6470`, `f_828c2cd0`).

**When.** `cull_object_b_frame` runs from `cull_frame_begin`, on the graphics side. It pops one request a frame. The
answer to a request comes back in the same ring copy when it is current again: **two frames later** with b+0x64 = 2
(a ring with a fixed delay). The receivers are event-driven: nothing waits for a reply, so a same-frame answer is
acceptable (I).

**What form.** A hit is a registered item of list b+0x3f8 or b+0x490:
- position +0x10..+0x18, exactly equal;
- halfword id +0x40;
- state +0xc;
- owner +0x60, whose `[+0x18]` is an actor.

**What the engine computes it from.** A GPU test of the cut shape (corner, direction, length, kind) against the
placed grass. It returns up to 0x80 records a frame.

**hr's cheapest correct answer.** Pop the request yourself, at the same site, and test the cut shape on the CPU
against the two registered lists. For each item hit whose +0xc bit 0 is clear:
1. Call `grass_cut_task_notify` 0x82c23d00. This sets the bit and sends event 10, or deletes the actor.
2. Queue the record (position +0, id word +0xc, flags +0x10) on the listener `[b+0x18]` with `f_82c21c30`. Its
   readers are `f_82f142c0` ("DropParam": the drop, I) and `f_80c64d60` (from `foliage_ctx_scene_setup`).

The grass hit by a cut but not registered is hr's own: its visual cut is render state.

**If missing.** The CPU reads the count n only when it is non-zero and writes 0 back. With the GPU stopped, n stays
0, so nothing fires and nothing repeats. No item is ever cut.

### 3. The AI occlusion query (T unless marked)

**Who asks.** The AI query "QueryGenericIsVisibleByOcclusionQuery" (`f_82a27400`; vtable 0x84aaace0). Its ports
(`f_80e75580`):

| Port | Offset | Direction |
|---|---|---|
| Center (float3) | +0x30 | in |
| Radius | +0x38 | in |
| Height | +0x40 | in |
| IsVisible (bool) | +0x48 | out |

Which actors' AI use it is data (the AI files), U.

**When.** `occl_query_job` runs per evaluation in the AI's job, stage A (I). It reads the result posted two frames
earlier (one in the short mode): a three-slot ring with a fixed delay. AI logic of this kind tolerates the lag (I).

**What form.** IsVisible = (the query's sample count ≠ 0). Without a result the node keeps its last value, false
after construction.

**What the engine computes it from.** An occlusion-query draw of a shape built from Center, Radius and Height
(written into the component +0x80..+0x90) against the scene's depth.

**hr's cheapest correct answer.** Test the cylinder (Center, Radius, Height) against hr's depth of the current or
the previous frame: one sample count or a CPU test against hr's occlusion data. Write the answer where
`occl_query_result_read` 0x80825460 reads it, as Q+0x20 bit 0 (arrived) and bit 1 (visible), or replace that read.

**If missing.** The read keeps advancing its slots and reads the pool's last contents, so the answer freezes.

A related node, "InScreen" (ports CheckRadius, Position; `f_80c72b30`, `f_80f5aa10`), is a camera test (I: no GPU
path seen). It needs nothing from hr unless it reads the engine's view, which is not traced.

### 4. The depth picks (T unless marked)

**Who asks.** Items registered through the command ring at +0x150 of the pick object (`f_80701fa0` drains it,
from `f_80701dc0` ← `f_836eadb0`). The pushers and the items' classes are U.

**When.** `gpu_result_block_b_read_all` 0x80706610 runs from `f_80706470`, which has no direct caller (U when).
It reads the copy that is not current: **one or two frames old**, a two-copy ring.

**What form.** By the item's flag byte +8:
- bit 1: vfunc +0x18(qword);
- bit 0: vfunc +0x48(record);
- bit 2: vfunc +0x28 with the linear depth, then vfunc +0x38 with the world position at the screen point (item+0xc,
  item+0x10, 0..1).

An item without +0x2c bit 0 is unlinked after one read.

**hr's cheapest correct answer.** Call the same vfuncs with hr's linear depth and world position at the point. The
previous frame's depth is enough (I).

**If missing.** Stale records are delivered every frame: an old depth, or the near plane for zeroed memory. A
one-shot item still gets its single, wrong answer.

### 5. The foliage gather lists (T unless marked)

**Who asks.** The listener `[b+0x18]` (flag +0x1b8, reader U) and `f_8324af20` (← `f_8324a1b0`, which uses the
string "Main"). The latter reads entry names and distances, so it is a debug listing (I).

**When.** It uses the same two-copy ring as the grass cut: **two frames**.

**Form and source.** Up to 128 records a list, sampled from the GPU gather of nearby grass, leaves and undergrowth.
The sampling draws from the global random generator.

**hr's cheapest correct answer.** Nothing: with no records there are no entries and no random draws. Matching the
game's random sequence matters only for comparing runs with the game, not for gameplay (I). Re-check once the
listener's reader is known.

### 6. The save picture and captures

**Who asks.** `ui_serialize_capture` 0x80bd1820 (vtable slot 0x84bfdce0) when the game saves, through
`texdata_serialize_jpg` → `texdata_copy_to_buffer` (T). It is one-shot and synchronous (copy, `nvnQueueFinish`,
invalidate).

**What form.** The pane texture's texels, encoded as JPG (T).

**Source.** The texture that fills the capture pane is U (I: a copy of the frame buffer).

**hr's cheapest correct answer.** None, if that copy reads the frame buffer after hr's copy at step 9. Otherwise
hand the pane hr's picture.

### Run requests

The open ones are tracked, grouped into game runs, in [run-requests](run-requests.md).

| Unknown | Run |
|---|---|
| The grass-cut pushers | `debug.watch` on the cells `[b+0x28]` of b = `[[mgr]+0x338]`, with the guest lr chain, while Link swings at grass |
| Which AI uses the occlusion query, and how often | `debug.trace` at 0x808251a0: x0, `[[x0+0x30]&~3]`:12, the guest lr chain, once per distinct x0; a grep of the AI data for "QueryGenericIsVisibleByOcclusionQuery" |
| The depth pick items and when the read runs | the "Row 10" site at 0x807068e0, plus the thread id and the frame phase |
| The gather listener's reader | the "Rows 4 and 5" run (`debug.watch` on listener+0x1b8) |
| The capture pane's texture source | `debug.trace` at 0x80bd22b0 (x1 and its texture's address) when saving; then a watch on that texture's first writer |
| Callers of the bounds slot and the material visibility slot | `debug.trace` at 0x80ba37a0 and 0x835b5a00, six frames, with the guest lr chain |
| That the bone readers run in stage A of the next frame | `debug.trace` at 0x803a1360 and at `group_calc_job` with the thread id and frame counter |

## Unknowns and the runs that settle them

The open ones are tracked, grouped into game runs, in [run-requests](run-requests.md).

| Unknown | Run or static work |
|---|---|
| Direct reads and writes of ModelUnit and model-set fields from game code | a new debug switch: protect the ModelUnit and model-set allocations for N frames and log each faulting pc with its code range and the offset. This is the number that decides how much of the layout is frozen |
| Whether the 111 hot functions with inlined copies are game or engine code | the same run classes them by their callers at run time; statically, `re callers` chains up to a cold function |
| The callers of the pose setters (who animates) | `debug.trace` at 0x835b6280, 0x835b6300 and 0x835b63a0 with six frames |
| Who binds and drives the material animation object `[mu+0x168]` | `debug.watch` on `[mu+0x168]` of one animated model; static: the writers of +0x168 in the model set-up |
| The model group's six virtuals, its flag bytes, and how a ModelUnit is hidden or destroyed | static: the vtable 0x84c288a0 and its two game subclasses; ModelUnit slots +0 and +8 |
| The 14 unidentified subclassed bases | static: read one subclass each; or log the vtable of each object passed to the engine at run time |
| What the foliage ModelUnit (0x84b44a90) overrides, and the source of the foliage interaction records | static: its four non-stub slots; `vegetation_ctx_update`'s record writers |
| What game code reads of bounds, on-screen and occluded state | static: the remaining ModelUnit slots (+0x100..+0x1e0, +0x2f8) and their callers |
| A light rig's fields beyond the on bit; the scene's env set file; who starts a fade or asks for a decal | static: one light rig class (constructor 0x836c2170) and its vtable; `f_82750f10`; the readers of "EnvSetName"; the callers of the fader object's setters; "Footprint" 0x805e3e50 |
| The model name at creation, and the creating threads | `debug.trace` at `model_unit_init` 0x8051c740 (x0, `[x1]q`, six frames) during a map load |
| Callers of the bounds slot (+0x2f0) and any on-screen or occluded state read by game logic | not answerable statically for a virtual slot: log the callers at run time with `debug.trace` at 0x80ba37a0 (six frames). Then read the model group, the model component and the cull node for a visible flag |

## Reference: the engine's frame internals (not the seam)

This part describes the engine's own frame: where it records, what its draw lists and blocks look like, and which
pass each step records. It is not hr's data source. Use it to compare hr against the game (the verifier's game
side), to know what stops running when the engine's frame is retired, and to find a value's engine-side holder.

### The frame: where the game records the 3D scene

#### Frame order and threads

| Phase | Thread | Function | Mark |
|---|---|---|---|
| Calc stage A: actors, physics | BaseProcExecutor0-5 | `module_calc` 0x80706be0 runs the job graph once per stage (`job_graph_run_and_join` at 0x80706cd0, 0x80706ff0, 0x80707008) | C for the calls; C-run for which run is which stage ([frame-loop](../direct/frame-loop.md)) |
| Calc stage B | | | C-run |
| Calc stage C: the graphics node | main, ModuleSystemWorker1-5 | `job_scheduler` 0x8007fe60 | C |
| Wait for the present, acquire | main | `frame_wait_present_acquire` 0x81207a50 | C-run |
| Draw: the gate primary | main | `frame_proc_draw` 0x802eb020 → `frame_gate_primary` 0x802eb390 → `frame_draw_tv` 0x8066fc80 | C |
| Frame end: starts the next frame's logic | main | `frame_end_wait_and_gate` 0x8042cd20 | C-run |
| Submit and present | Presentation Thread | `frame_present_submit` 0x805902c0 | C-run |

`job_scheduler` runs a graphics node by the bits of its type word. R is the scene list `[g_84ea2780]` (the slot
`g_84ca9cc0` holds that variable's address): R+0x30 is the count, R+0x38 the scenes L. All C:

| Bit | Work | Site |
|---|---|---|
| 0 | GPU timing: `f_8007a490`, `f_8007d0d0`, `f_8007a8f0` | 0x80082770..0x800827c4 |
| 1, 2 | `f_80672260`, `f_80072960`; `f_80764040`, `f_80763da0` | 0x80080980, 0x80082808 |
| 3 | `job_calc_runner` 0x800998a0: the depth grid, the CPU cull, the block writes | 0x80081254 |
| 5 | `f_800738e0` | 0x80081060 |
| 6 | `f_8007e200`: the projection shadow items, block flushes | 0x80081654 |
| 8 | `job_phase_per_list` 0x800766e0 for each L | 0x80081384 |
| 9 | sorts each L's pointer array +0x3c30 (count +0x3c28) by the entries' +0x20 | 0x80081fd8 |
| 10 | the render-job loop: `render_job_record` 0x80084de0 | 0x80081518 |
| 0xb | per view: `f_8007b2d0` | 0x80082c58 |
| 0xc | `dynres_update` 0x8007c120 for each L | 0x800816a4 |
| 0xd, 0xe | `job_scheduler_sibling`; `f_80272be0` | 0x800812c0, 0x8008287c |
| 0xf | the layer phase: one job per layer | 0x800809d8 |

The phases run in the order calc (bits 3 to 9), render jobs (bit 10), then layers (bit 0xf), each joined before the
next (C-run, [frame-loop](../direct/frame-loop.md) "Inside stage C"). The patch `games/oot/patches/layer_ahead.c`
changes that order: it starts the 3D layer during the job phase. Remove it before you rely on the order.

#### The three roots of 3D recording

1. **The 3D layer's draw method.** The layer phase takes a job J per layer from the graph object: J+0x10 is the kind,
   J+0x18 the layer, J+0x20 the display's renderer (0x800817d0..0x8008183c). Kind 0 runs `layer_list_record_post`
   0x8006cd60, kind 1 `layer_gpu_cull_graphics` 0x8007d2e0, kind 3 `layer_list_begin_unused`, and kind 2 records the
   display's own list. The first three call `layer_item_step` 0x8006e160 for each render step 0 to 9.
   `layer_item_step` calls the draw methods registered for the step: a method M has a delegate at M+0x38
   (0x8006e320..0x8006e430).

   The 3D layer's constructor `layer_3d_ctor` 0x80f8ef70 installs one draw method whose target is
   `layer_3d_draw_method` 0x83613900 (0x80f8efb8). The layer holds the scene L at +0x888 and its view index at +0x8e8.
   The method dispatches on the step (C):

   | Step | Function | Records |
   |---|---|---|
   | 0 | `layer_step_kind0` 0x8006fe10 | the view's target set-up (`f_8006ff50`) |
   | 1 | `layer_step_kind1` 0x806dc280 | nothing itself: `ubo_view_camera_write`, a readback (`f_806dc370`); its listeners (`[L+0x178]` vfunc +0x48) and hook +0x88 are not read |
   | 2 | `layer_decals_static_shadow` 0x8006f9c0 | the worker list: GPU cull, foliage compute, sky LUT, env cube |
   | 4 | `pass_opaque_xlu` 0x80a47660 | the main 3D list (`pass_scene_pipeline` 0x80660320) |
   | 5 | `layer_scene_layers` 0x80070350 | water, translucent, indirect |
   | 7 | `layer_post_effects` 0x8027e840 | DOF, bloom, the tonemap |
   | 9 | `layer_step_kind9` 0x802702e0 | `pass_aa` 0x80270b10, key 0x20, the copy `f_8027aa60` |

   The method's body is inlined in `layer_item_step` (0x8006e35c..) and in the delegate's invoke
   `layer_3d_delegate_invoke` 0x8006f8b0. So each of the seven functions has exactly three callers, and no other code
   calls them (C: `re callers`). Hook the seven, not the method.
2. **`render_job_record` 0x80084de0.** It has two callers, `job_scheduler` +0x16e8 and `job_scheduler_virtual` +0x7ac
   (C). It records one chunk of one pass's sorted items for one view
   ([jobs](../direct/jobs.md), `work/assets/native/engine-jobs.md`). `games/oot/patches/eng_jobs.c` already replaces it
   with a `PATCH_FUNC`.
3. **The calc side** (bits 0 to 9, 0xb, 0xc). It records nothing into the 3D lists. It culls, writes the uniform
   blocks, builds the per-instance shape lists (`shape_list_build_instance` 0x806002e0, from `cull_cpu_shapes`) and
   runs the CPU readers.

The pipeline's hook listeners (`pass_scene_pipeline_entry`, the vegetation, depth copy, VRS and colour copy listeners)
are raised from inside the seven step functions, so they need no hook of their own. Hook +0x48 and hook +0x40 are
raised from the calc side (`f_807ce270` 0x807ce4a4, 0x807ce4dc) and do no pass recording (I for +0x40: 7 NVN calls a
frame, C-run).

#### The smallest replacement set

Replace these eight functions to remove all of the game's 3D pass and draw recording: `layer_step_kind0`,
`layer_step_kind1`, `layer_decals_static_shadow`, `pass_opaque_xlu`, `layer_scene_layers`, `layer_post_effects`,
`layer_step_kind9` and `render_job_record`. Each takes (L, step context, view index), so a menu's 3D view or a second
scene reaches the same hooks with another L or view (C for the arguments; which views exist in menus is U).

Three things outside the eight still record for the 3D scene, all U for when they run:

- `job_gpu_sync` 0x8007de00, called from the render-job loop (0x800815d8) and `layer_list_record_post` (0x8006dc18).
- `pass_pause_texture` 0x8006ec60, the pause background, called from `layer_list_record_post` +0x670.
- `shape_list_build_instance`, which records the precompiled per-instance lists in the calc job. Nothing calls those
  lists once the render jobs are gone (I).

#### What the UI needs when it stays on the old path

The UI is other layers' draw methods on the same `layer_item_step` path (`ui_layer_draw` 0x81557ca0,
`pass_ui_layer_b` 0x802650f0). It keeps working when you replace only the eight (C for the structure). It needs:

- **The NVN path alive** for its lists, the display's own list (kind 2: `pass_ui_layer_clear`), the gate primary and
  the present.
- **Our final image in the display's buffer.** The gate primary calls the layer lists sorted by slot+0x68
  (`layer_lists_call_caller` 0x807ccda0); the key is `[layer+0x94]` × 0x102 + 0xffff + step (0x8008181c). The 3D
  layer's last step writes the anti-aliased image (#649 in the captures), the UI lists draw over the same image, and
  `pass_final_blit` 0x80285b00 copies it to the window (C-run: [pass-manifest](pass-manifest.md) rows 65 and 66,
  [post-chain](post-chain.md)). The holder is display 0's render buffer `[[renderer+0x18]]+0x18`, renderer =
  `[[g_84ca6bc0]]` (`pass_draw_main_screen`, 0x802ab880; I that it is the same image).
- **Its textures**, from the game's texture manager.
- **Scene images it samples:** the pause background (`pass_pause_texture`), capture panes (`ui_capture_draw`
  0x8154ee50) and the save picture (`texdata_serialize_jpg` 0x80bd1d00).

#### State the pass functions advance

The step functions are not pure recorders. They also advance CPU state that later frames read. A replacement must
own each item:

| State | Where | Mark |
|---|---|---|
| The camera block's bytes, the previous-frame copy | `ubo_view_camera_write` 0x806dc520, from `layer_step_kind1` (0x806dc310) | C |
| The environment blocks' bytes | `ubo_env_block_write` 0x808a3050, on the first bind in a frame ([blocks-environment](blocks-environment.md)) | C |
| The 30 system texture slots per view | `system_texture_table_write` 0x80667d20 | C |
| The water sim's timer and reset bits | `water_surface_sim_gate` 0x80067160 ([water](water.md) "The gate") | C |
| The fluid's pending bit (+8 bit 3) | `fluid_sim_gate` 0x831f44f0 | C |
| The sky's bake request (bit 16) | `sky_bake_on_demand_gate` 0x80291850 | C |
| The env cube's face cursor (+0x1b8 = +0x1b9) | `pass_env_cube_capture` 0x80288d10 | C |
| The view flag +0x54dc bit 3 | `layer_step_kind9` (0x80270578) | C |
| A map hook with HyruleField_Adult and KakarikoVillage branches | `map_frame_hook` 0x8048d2f0 ([frame-passes](frame-passes.md) M2) | C, effect U |
| The vfx draw lists | `vfx_draw_list_build` 0x8027ce80, from `draw_method_dispatch` | C |
| Every other store in the pass functions | | U: audit each step's subtree before you cut it |

#### One point to read from

- **Inside stage C, where the game's own readers run.** The calc phase finishes the culling results, the instance
  matrices and the model blocks. The render-job phase and the layer phase only read them. A reader at the entry of a
  step function, or in place of `render_job_record`, reads at the same place in the task graph as the game's reader,
  so it has the same guarantees (C by construction). This is the read point to use.
- **The main thread in `frame_proc_draw`, before `layer_lists_call` 0x807cd380.** Stage C is joined and the frame-end
  stage has not started (C-run). It is the single point where the frame's task graph is quiet. The loader and
  placement threads still run (`actor_preactor_job` 0x80b1a950, the "PreActorModelCompose" queues, SceneLowPriority),
  and what locks they share with stage C is U.

Do not read after `frame_end_wait_and_gate`: the next frame's logic and calc jobs are then writing (the material
parameter writer `ubo_param_dirty_write` is seen writing during the GPU's frame, C-run
[pool-claims](../direct/pool-claims.md)).

### Engine-side holders of the scene data

Read the row's holder at the read point above unless the row says otherwise. "Calc" means a stage C calc job,
"actor" a BaseProc executor in stage A, "pass" a step function. A thread given for a writer that is reached only
through a vtable entry is I. The last column names the page with the layout.

| Data | Holder | Written by, when | Mark | Layout |
|---|---|---|---|---|
| Scenes and views | R = `[g_84ea2780]`: scenes `[R+0x38]`, count R+0x30. Views L+0x138, stride 0x5548, count L+0x130 | scene set-up | C (0x80081374, 0x80270300) | |
| Per-pass draw lists | L+0x3c18: entries of 0x28 bytes {job, queue, pass key, start, count}, count L+0x3c28. Queue+0x20 the sorted items, +0x2c their count; an item's +0x10 is the drawable | the appender is U; final when the render-job phase starts (the game reads them there) | C for the reads (0x800813fc..0x80081528) | `work/assets/native/engine-jobs.md` |
| Models | chains `[L+0x3290]`, count L+0x3298 (the previous frame's: `job_list_reset` copies +0x3288); node +0 model, +0x10 next. Population groups `[L+0x3258]` | `cull_group_node_add` 0x80ddc350 from the model components; thread U | C (`diag_trace.c` `diag_walk_frame`) | [shadows](shadows.md) |
| A model's shapes, items, materials | `[model+0x100]` (0x70 a shape), `[model+0x158]` items, `[model+0x38]` materials, name `[[model+0x78]+8]+0x14` | load | C | [shadows](shadows.md) "The per-cascade CPU cull" |
| Matrices and the skeleton | the matrix buffer `[[model+0xf8]+0x20]`: 0x40-byte column matrices | `model_world_matrix_set` 0x802ce300 (actor); the pose writer is U | C for the holder | [shadows](shadows.md), [blocks-camera](blocks-camera.md) |
| Instances | X = `[model+0x48]`: `[X+0x10]` + 8i, h`[X+0x22]`; world 3×4 at I+0x30 | `model_component_models_build` 0x82e78ec0 (actor), `actor_preactor_render_update` 0x83b0a9e0 (placement thread), rebuilt by `cull_cpu_shapes` (0x8009c78c, calc) | C | [shadows](shadows.md) "Instanced models", [pre-actor](pre-actor.md) |
| Shape, material and skeleton blocks | the block objects the per-instance shape list binds ([the recipe](#step-6-the-blocks-of-a-draw)) | `cull_cpu_shapes` (calc): `ubo_material_copy_write` 0x8009b7b0, `shape_list_build_instance` | C for the writers | `work/assets/native/engine-materials.md` |
| Animated material parameters | the material object M = `[[entry]+0x88]`; its dirty table | `ubo_param_dirty_write` 0x814f2c80 (calc); `model_component_calc` 0x82dfa8a0 sets the wind ratio (actor) | C for the writers, U for the table | [blocks-camera](blocks-camera.md) |
| Program choice | the shader selector: `g3d_shader_selector_update_variation` 0x80442f00 | caller and stage U | C | [program-selection](program-selection.md) |
| Camera | the 0x480-byte view records at `[pipe+0x18]`: matrices, planes, near, far, fovy | U for the main view's writer; a cull camera is set by `view_camera_set` 0x8035a410 from `f_807ce270` (0x807ce5b0, calc). The main camera object is `f_8035a0f0([g_84c9e888], "Main")` ([fluid](fluid.md)) | C for the holder | [blocks-camera](blocks-camera.md) |
| Environment | the procedural struct at item+0x20 of `[scene+0x990]` (0x8d0 an item); scene = `[[[g_84c9e740]]+0x1e8]` | `scene_env_procedural_update` 0x80494700 ← `scene_env_state` 0x80494360, the hook +0x48 listener (C-run) ← `f_807ce270` (0x807ce4a4) ← `job_calc_runner` (0x8009a708) (calc) | C for the calls | [blocks-environment](blocks-environment.md) |
| Palette, time, weather | the world manager `[[g_84c9e898]]`; env `[g_84c9e870]` | `scene_env_wm_update`, `scene_env_wm_apply`; stage U | C for the holders | [palette-chain](palette-chain.md) |
| Wind | W = `[[[g_84c9e898]]+0x578]`; scene+0xdec..+0xdf8, +0xeb8 | `f_803e9130` ← `f_803ec480`; stage U | C | [blocks-environment](blocks-environment.md) |
| Player | G = `[[g_84c9e740]]`: +0x29c..+0x2ac | `f_832c4c40`, the player's calc (actor; a vtable entry, 0x84bc1db8) | C | [blocks-environment](blocks-environment.md) |
| Lights | the light objects of the env block's members; the list at +0xab0 (count +0xaa8, mutex +0xa68) of `render_light_visibility_readback`'s object; bake lights `[[G+0x1e8]+0xc70]` | the CPU writers are U | C for the list | [lights](lights.md) |
| Sun shadow | V = `[L+0x3270]`; F = `[V+0xd60]` + c·0x15d0; the cascade records | `sun_shadow_split_update` 0x80492370 (calc) | C | [shadows](shadows.md) |
| Projection shadows | `[L+0x19c0]` + i·0x5d8, count L+0x19b8 | `proj_shadow_items_update` from `f_8007e200` (calc, bit 6) | C | [shadows](shadows.md) |
| Particles | the vfx manager `[g_84ca2bc8]`: the Vfx3 system at +0x1030 ([fog](fog.md)); CPU emitters' arrays; GPU emitters' records in Vfx3's pool | `vfx_calc_job` 0x8007f340 per eset, from a scheduler node (0x8008044c); the draw list at draw time (pass) | C for the calls; I that the node's object is that manager. The GPU records are GPU state | [vfx](vfx.md), [vfx-sim](vfx-sim.md) |
| Terrain | the tera manager `[g_84c9f1e8]`, config `[g_84e5e258]` | `tera_scene_view_setup` 0x80a39c40; `tera_ground_select` 0x807f75e0 at draw (a vtable entry) | C for the holders, U for the stage | [terrain](terrain.md) |
| Foliage | the culling objects a and b; mgr `[[g_84e42540]+0x120]`; UboCtx | `vegetation_ctx_update` 0x80587c80 ← `cull_frame_begin` 0x805879e0. The placement lists are GPU state | C | [foliage](foliage.md) |
| Water surface sim | `[scene+0xc58]` | `water_surface_sim_update` 0x8048d9a0 (calc); the images are GPU state | C | [water](water.md) |
| Fluid | `[scene+0xb68]` | `fluid_update`; the grids are GPU state | C | [fluid](fluid.md) |
| Volume fog | the fog object's clock, wind and frame | `volume_fog_update` 0x80491580 (calc); the history volumes are GPU state | C | [fog](fog.md) |
| Probes and bake | the bake records manager; probe slots | `model_probe_point_update` 0x8050d9f0 (actor; a vtable entry) | C | [light-probes](light-probes.md) |
| Exposure | the exposure object (`exposure_light_buffers_create` 0x80c54290): averages, EV′ | `exposure_light_readback` 0x80357060 (calc) from GPU sums | C | [palette-chain](palette-chain.md) |

Two kinds of data have no CPU holder: **GPU state** (foliage placement lists, GPU particles, the water and fluid
grids, the fog history, the env cube) and **results of passes** (the system textures). The renderer owns those; the
game only supplies their inputs.

### Recipe: read the game's draw lists

This is the data contract of the observer stage. All fields are CPU memory you can read at the hook unless the
"Where the bytes are" table says otherwise. `[x]` is the qword at x; h, w and b are 2, 4 and 1 bytes. C unless
marked.

#### Which hook sees which draws

| Hook | Draws it gives |
|---|---|
| `render_job_record` (x0 queue, x3 key, x4 context P, x5 range) | one chunk of one pass: the pass's job draws |
| a step function (x0 = L, w2 = view index) | the passes it records ([the step-to-pass map](#the-step-to-pass-map)); its job passes are the entries below; its inline passes go through `pass_key_draw` 0x8028a2a0 and `pass_draw_inline` 0x80681320 with the same queue and key layout (I: not read) |

You do not need both: the job entries are complete when the render-job phase starts, so one walk at the first step
function's entry gives every job draw of the frame.

#### Step 1: the job entries

For each scene L (`[R+0x38]`, R = `[g_84ea2780]`), the entries are `[L+0x3c18]` + 0x28·i for i < w`[L+0x3c28]`
(0x800813fc..0x80081528):

| Offset | Field |
|---|---|
| +0x00 | P, the render context (`render_job_record`'s x4) |
| +0x08 | Q, the draw queue (x0) |
| +0x10 | K, the pass key (x3), 0x80 bytes |
| +0x18 | w start, w count: the chunk's range in Q's items (count −1 = to the end, 0x80085d3c) |
| +0x20 | a size hint |

An entry is drawn only when w`[Q+0x2c]` > 0, w`[Q+0x14]` & w`[K+0]` != 0 and h`[P+0xc]` bit 0 is clear (0x80084e18).
Entries of one (Q, K) are chunks of one pass; draw them in ascending start.

#### Step 2: the pass of an entry

- K lies in a view V (L+0x138 + 0x5548·v): K = V + 0x3830 + 0xd0·i, where i is the pass index of
  [frame-passes](frame-passes.md) "Pass keys" (`pass_job_caller` 0x806688f0..0x80668918). So i = (K − V − 0x3830) /
  0xd0. The byte at V + 0x3828 + 0xd0·i bit 0 says the pass is on.
- w`[K+0]` is the pass's item mask. b`[K+4]` is the pass byte: the recorder copies it to its context +0x39
  (0x80085628).
- The queue of pass i is `[V+0x600]` + 0x100·q: q = 1 for the indices in the mask 0x1f6c27d00, 0 for 5 and 6 (5
  when h`[V+0x54dc]` bit 11 is set), 2 for 0x10, 3 for 0x12, 4 for 0 to 4 (0x80668920..0x80668d30).
- Q+0x30 / `[Q+0x38]` are the count and array of 0xe0-byte view records. The record of K is the one with
  w`[rec+0xc0]` = ~crc32(K, 0x70 bytes) and the same first 0x70 bytes (0x80668a78). It gives w`[rec+8]` (the view or
  cascade index), the rect +0x78, the viewport +0x90 and the depth range +0xa4 (`work/assets/native/engine-jobs.md`,
  C-run).

#### Step 3: the items of a chunk

Q's items are the pointers `[Q+0x20]` + 8·n, n < w`[Q+0x2c]`, already sorted: the queue order is the draw order.
The sort key itself is not needed and not read (U). For an item T (0x800894f4..0x80089584):

| Offset | Field |
|---|---|
| +0x08 | w mask: the item is in the pass when mask & w`[rec+0]` != 0 |
| +0x0e | h: bits 6 to 9 the LOD index; bit 4 a state flag (h`[SI+0x1e]` bit 2); bits 0 to 3 the state class (blend and depth: [state-audit RE-1](state-audit.md#re-1-opaque-materials-the-game-draws-blended-with-depth-write)) |
| +0x10 | SI, the shape item (the drawable) |

#### Step 4: the shape item

SI is a model's shape item (also `[[model+0x158]` + 8·k], [shadows](shadows.md)). When SI's vfunc +0x2c0 is the
default (`[g_84cb5dc0]`) and the LOD index is below (h`[SI+0x1e]` >> 4) & 0xf, the recorder draws it inline; any
other vfunc is a drawer of its own (foliage, terrain, vfx: see "Other drawables").

| Offset | Field |
|---|---|
| +0x08 | the model |
| +0x18 | h: the shape's index in `[model+0x100]` (0x70 a shape entry) |
| +0x1a | h: the material's index |
| +0x1e | h: bits 4 to 7 the LOD count |
| +0x2c + pass byte | b: the pass slot p, 0 to 22 (0xff: none). This is hr's `PassSlot` (`gsys_assign_type`; `shape_material_list_driver` 0x80443000) |
| +0x3b + p | s8: the program entry index (−1: the shape is not drawn in this slot) |
| +0x54 | w flags: the per-submesh path flags, bits 0, 1, 6 and 7, masked by the job ([shadows.md](shadows.md), "Recipe: per-submesh selection"); mask 0x51 is only the whole-mesh test; bit 5 a gating call |
| +0x58 | b: the state key. Bits 0-1 cull (1: back, or front with bit 3; 2: the reverse; 3: none; 0: both), bit 2 a polygon flag, bits 4-5 the polygon mode (0x8008fca8..0x8008fd20; the names of the NVN values are I) |
| +0x5a | s8: the environment block's index |
| +0x5c | h: the instance count; above 1 the draw is instanced |
| +0x5f, +0x60 | b stride, pointer: the program entries; entry e = `[SI+0x60]` + stride·index. `[e+0]` = 0 means no draw |
| +0x68 | SR, the shape resource |
| +0x70 | M, the material object: render state at M+0xd0.. (blend per target M+0x108.., blend colour M+0xe8) |
| +0x80 | the occlusion query object (gated draws) |

The shape resource SR (0x80089594, 0x800895f8, 0x80089fa8):

| Offset | Field |
|---|---|
| +0x08 | S, the bfres FSHP of the relocated file (magic at S+0, name string at `[S+8]`+2, `[S+0x10]` the FVTX, `[S+0x18]` the meshes of 0x38 bytes, local sphere S+0x40, I for the FSHP claim: `diag_trace.c` reads these fields) |
| +0x18 + 0x40·p | PRG, the program of slot p (0x80443944) |
| +0x20 + 0x40·p | the slot's location object |
| +0x28 + 0x40·p | the slot's vertex list (+0x50 the list handle) |
| +0x30 + 0x40·p | the slot's texture list (b +0x308 the count) |
| +0x3d + 0x40·p | b: p again when the slot is valid |
| +0x638 | pointer to the draw lists: 0x270 an LOD, +0x50 the handle, +0x58 bit 0 valid, w +0x268 the count |
| +0x69e | b: the geometry mode |
| +0x69f | b: 0 indexed, 1 mesh tasks (count w +0x6a4), 2 mesh tasks ((count + 31) / 32) |

#### Step 5: what hr needs for a draw

| hr needs | From the game | Mark |
|---|---|---|
| The model | its name: the string at `[[model+0x78]+8]`+0x14, or the char* there (`diag_trace.c` `walk_model`) | C-run |
| The shape | h`[SI+0x18]`; check with the FSHP name `[S+8]`+2 | C; that the index equals the file's shape index is I |
| The material | h`[SI+0x1a]` | C; the same I |
| The pass slot | p | C |
| The program | index = (PRG − `[SM+0x88]`) / 0x40, SM = `[PRG+0x28]`, the shading model in the relocated bfsha: its name is the string at `[SM+0]` (0x80442f7c, 0x80443818). This is the program index of `hr/bfsha.cpp` | C; the name's string layout is I |
| The LOD mesh | `[S+0x18]` + 0x38·LOD: the bfres mesh (index buffer +0x10, primitive +0x24, index format +0x28, first vertex +0x30, h submesh count +0x34) | C |
| Vertex and index data | from hr's own copy of the file; the game's are GPU addresses baked in the lists | |
| Meshlet data | from hr's own copy; the game gives only the task count w`[SR+0x6a4]` | |
| Render state | hr derives it from the render infos. To compare: SI+0x58, and M+0xd0.. | U for M's layout beyond blocks-camera.md |
| Instances | see "Instanced draws" | |
| Order | the item's index in Q | C |

hr selects a program by (material, skin count, slot). Use the game's index only to verify hr's choice: log a mismatch
and draw with the game's index.

#### Step 6: the blocks of a draw

k is the model's current copy: h`[model+0x14]` & 3 (0x80093c48). The binds below are what
`shape_list_build_instance` 0x806002e0 records for slot p and copy k.

| Block | Object | Bytes |
|---|---|---|
| Material (`gsys_material`) | ME = `[model+0x108]` + 0x80·material, or `[[model+0x110]` + 8·material] when `[model+0x110]` != 0 (0x806007a4). Buffer wrapper `[ME+0x40]` + 0x48·k, size `[ME+0x60]` (0x80600850) | wrapper |
| Shape (`gsys_shape`, 0x100) | wrapper `[[model+0x100]` + 0x70·s + 0x20] + 0x48·k, for each node N of the list `[SR+0x640]` (next `[N+8]`), s = h`[[N]+0x50]` (0x80600da0..0x80601794). When b`[SI+0x55]` bit 1 is set, the previous frame's block is bound too: s = h`[SI+0x18]`, wrapper index k − 1, or ((h`[model+0x14]` >> 2) & 3) − 1 when k = 0 (0x8060170c..0x80601734) | wrapper |
| Three model blocks | B = `[model+0x40]`: `[B+0x98]`, `[B+0xa0]`, `[B+0xa8]`, bound when h`[B+0xf8]` & 0xf != 0, at the locations w +0x28, +0x2c, +0x30 of `[location object+0]` (`f_80602830`) | block object, copy k |
| Eight model blocks | `[B+0xb8 + 8·j]`, j < 8, bound when h`[B+0xf8]` & 0xff0 != 0, at the location words w`[[location object+8]` + 8 + 4·j] (0xffffffff: none) (0x80600a40..0x80600a50) | block object, copy k % copies |
| Camera (`gsys_context`) | `[P+0x18]` + 0x480·w`[rec+8]` + 0x3e0 (0x80085990) | block object |
| Environment | `[P+0x598]` + 0xc8·(s8)b`[SI+0x5a]`, count w`[P+0x590]` (0x80093cf8) | block object |
| Per-view (`gsys_scene_material`) | E + 0xf2c8: `[E+0xf2c8]` + 0x88·view, count w`[E+0xf2c0]`; E is the object behind the slot `g_84c9e870` (two loads), view = w`[binder+0xb8]` (`sysbind_system` 0x80101f08..0x80101f2c) | block object |
| Instance block | `[I+0x10]`, element ((h`[I+0x88]` >> 2) & 3)·h`[I+0x84]` + (h`[I+0x88]` & 3) (`work/assets/native/engine-materials.md`, C-run) | block object |

Which model block is the skeleton is not read (U). Match it by location: a location word holds one byte per stage
(byte 0 the vertex stage, byte 2 the fragment stage, the top byte 0xfb to 0xff the stage group, 0xff in a byte =
unused), and that byte is the location L of hr's reflection (block at c(3 + L)). Take the block whose byte equals
hr's location of `gsys_skeleton`.

Material textures: per slot the texture list `[SR+0x30+0x40·p]` binds, for n < its count, the texture of ME through
`shape_model_texture_bind` 0x80602520: the texture object's pool id is w +0x68 and its sampler id h +0xf2
(`f_80298a70`'s arguments). hr uses its own textures by name; the ids serve only to compare.

#### Where the bytes are

| Kind | CPU address of the bytes | Pool class ([memory](memory.md)) |
|---|---|---|
| Block object (agl::UniformBlock, 0x88 bytes) | `[blk+0x18]` is the current copy's CPU address. In general: CPU base `[[[blk+0x38]+0x10]+0x100]` + `[blk+0x20]` + align(w`[blk+0x40]`, 0x100) × (h`[blk+0x48]` × copy + element), copy = b`[blk+0x4a]` >> 4, copies = b`[blk+0x4a]` & 0xf (`games/oot/patches/gpu_readers.c`, `ubo_object_bind_uniform`) | gsys heap 0x22: mapped (BAR). Readable, but uncached: about 24 MB/s |
| Buffer wrapper (0x48 bytes) | `[w+8]` is the NVNbuffer; the game maps it with `f_800a8df0(w)` (`nvnBufferMap`). Use the runtime's map of that buffer | the same |
| Vertex, index, list handles | GPU addresses and opaque handles: do not read | |

The mapped class makes block reads slow. A frame's shape and material blocks are about 1.3 KB a draw (0x100 +
0x3d0), so 2,500 draws cost about 130 ms through the BAR at the measured rate. Read the per-draw blocks only on
verify frames, or cache: a static model's blocks have one copy and do not change, and a material block changes only
when its dirty mask (`[ME+0x18]`, `ubo_material_copy_write` 0x8009b7b0) was set.

#### Instanced draws

- **A shape item with h`[SI+0x5c]` > 1** draws h`[SI+0x5c]` instances of the LOD mesh with `f_8029fef0`
  (0x80089fb8). Where its per-instance data lives is U.
- **An instanced model** (X = `[model+0x48]`) is drawn by an instance loop (`f_800715e0`, `draw_instance_loop`
  0x83670280), a drawable of its own. Per instance I = `[[X+0x10]` + 8·i], i < h`[X+0x22]`: skip unless h`[I+0x86]`
  bit 0, bit view of `[I+0x70]`, and no filter bit in `[I+0x80]`; then the instance block above and the LOD's draw
  list (`work/assets/native/engine-materials.md`, C-run; [shadows](shadows.md) "Instanced models").

#### Other drawables

A shape item whose vfunc +0x2c0 is not the default draws itself. Known vtables: the deformable model's drawable
0x84bfbd20 (the terrain, `draw_deformable_model` 0x80435bc0), the foliage drawers 0x84b41e78 and 0x84b41fe0
(`mesh_drawer_a`, `mesh_drawer_b`), and the culled-instance drawers (`mesh_drawer_culled_a` 0x82c02bc0). hr draws
these systems from their own inputs; the observer only needs to know the item exists and where it sits in the order.
Log the vtable of each unknown one.

#### Self-checks for the reader

Stop on the first failure; each catches a wrong offset:

- `[SI+8]`'s shape entry `[[model+0x100]` + 0x70·h`[SI+0x18]`] equals `[SR+8]`, and its first 4 bytes are "FSHP".
- b`[SR + 0x3d + 0x40·p]` equals p.
- (PRG − `[SM+0x88]`) is a multiple of 0x40 and below 0x40·h`[SM+0xe8]` (the program count, `g3d_shader_archive_setup`
  0x80796f08).
- The item's index of K's view record is found by the crc rule.

### The step-to-pass map

Rows are those of [pass-manifest](pass-manifest.md) "The frame's passes". "Via" is the call path from the step
function, read with `re callers` (C); the order inside a step is the manifest's recording order (C-run).

| Step function | Rows | Via |
|---|---|---|
| `layer_step_kind0`, `layer_step_kind1` | none | |
| `layer_decals_static_shadow` (list W) | 1 to 4 | hook +0x50 → `pass_vegetation_compute` 0x802910a0 → `cull_pass_calls_a`, `cull_pass_vegetation`, `cull_pass_calls_c` |
| | 5, 7, 8, 9, 10, 13 | `pass_vegetation_compute` → `pass_occlusion_depth`, `f_80291fc0`, `pass_sky_lut`, the sky_analyze dispatch, `pass_env_cubemap` |
| | 6 | `f_80684a40` ← `f_80684a10` (no static caller: U) |
| | 11 | `pass_env_cube_capture_gate` (0x8006fa98) → `pass_env_cube_capture_face` |
| | 12 | `pass_compute_242` (0x8006fba0) → `view_frustum_cluster_dispatch` |
| `pass_opaque_xlu` (list M) | 14 to 22, 26 to 32, 34 to 47, 49 to 51 | hook +0x58 → `pass_scene_pipeline` 0x80660320 |
| | 23, 24, 25, 33, 48 | its own: `f_8067fe20` → `pass_compute_12x1`, `job_occlusion_grid_dispatch`, `pass_opaque`, `pass_sun_shadow`, the colour keys through `pass_job_caller` |
| `layer_scene_layers` | 52, 56 | `pass_half_color` |
| | 53 | hook +0x60 → `pass_water_depth_copy` 0x802771e0 |
| | 54, 55, 57 | `pass_scene_layers_b`, `pass_job_caller` |
| `layer_post_effects` | 58, 60 | hook +0x68 → `pass_vrs_bilateral` 0x802740c0 → `pass_fog_type3` |
| | 59 | `f_8027f4c0` → `pass_dof_stage` → `pass_dof` |
| | 61, 62, 63 | `f_8027c330`, `pass_bloom_stage`, `f_8027f3a0` |
| `layer_step_kind9` | 64, 65 | `pass_aa` → `pass_smaa` 0x80270da0 (row 64's `pass_copy_aa` under it is C-run, `work/assets/native/engine-frame.md`) |
| the gate primary (not a step) | 66 | `pass_final_blit` |

The render targets:

- **Job passes** take their size, viewport and depth range from the view record (step 2 above). The record holds no
  target (C-run, `work/assets/native/engine-jobs.md`).
- **What a pass publishes** is in the view's system texture table: the 30 texture objects at P+0x20 + 8·slot
  (pool id w +0x68), written by `system_texture_table_write` 0x80667d20 (view, slot count) inside steps 4, 5 and 9
  (`work/assets/native/engine-materials.md`, C-run). This is the one place where the game names its pass outputs
  by slot.
- **The per-view render entry** is `[[L+0x1b70]+0x10]` + 0x53d8·view (count w`[[L+0x1b70]+8]`): +0x18 and +0x40 are
  the render buffer and target step 9 draws key 0x20 into (0x80270618..0x80270630); +0x1c0 is the depth grid
  object. V+0x520 / +0x528 replace them when the AA path is on (0x802705f4).
- **Every other target's holder is U.** The transient targets are allocated by name in each pass function
  (`dta_alloc`), so the DTA name is the stable identity ([pass-manifest](pass-manifest.md) gives the image per row).

The observer does not need the game's target objects to align: align by row, through the owner function of the
table above, and let the verifier join the game's dump items as it does today.

### Recipe: copy the block bytes

Copy the frame's shared blocks on the main thread in `frame_proc_draw`, before `layer_lists_call`: stage C is
joined, and every writer below has run. Do not copy them at a step function's entry: several are written during the
steps.

| Block | Holder | Current copy | Written |
|---|---|---|---|
| Camera `gsys_context` (c3, 0x3500) | `[P+0x18]` + 0x480·view + 0x3e0, a block object | `[blk+0x18]`; index b`[blk+0x4a]` >> 4 (two copies) | flipped by `ubo_model_scene_view_write` (calc); m0, m1 and others by `ubo_view_camera_write` in step 1; m3, m15 in bit 0xb; the cascade, projection and cube members during step 4 ([blocks-camera](blocks-camera.md) "Writers in frame order") |
| Environment `gsys_environment` (0x4240) | `[P+0x598]` + 0xc8·index, a block object (+0xc0 the first-bind flag) | `[blk+0x18]` | by the binder on the block's first bind of the frame (`ubo_env_block_write` 0x808a3050, from 0x80093d18): a block no draw bound this frame is stale |
| Per-view `gsys_scene_material` (c7) | `[E+0xf2c8]` + 0x88·view | `[blk+0x18]` | I: `ubo_view_small_block_write` 0x80075d40 in `job_phase_per_list` (calc); the writers are not read ([blocks-camera](blocks-camera.md) "Open questions") |
| Lights | no block of their own: members m0 to m7 of the environment block, the cluster header in the camera block (c3 +0x940) and the cluster storage the GPU writes ([lights](lights.md)) | | the storage is GPU state: hr runs its own cluster pass |

P is the render context of the job entries (step 1). The main scene and the env cube have different contexts, so
copy per P. The camera block's previous-frame member (m4) is the other copy's m0.

To avoid the slow BAR read of the camera block, read the writer's CPU-side source instead when you only need the
matrices: the view record's fields at `[P+0x18]` + 0x480·view + 0x00.. ([blocks-camera](blocks-camera.md) "Where
the camera block lives").

### Store audit of the step functions (partial)

The CPU state each step function writes outside command memory. The observer must leave all of it to the game; the
cut must reproduce it. Audited from the code: steps 0, 1 and 9, one level deep. Steps 2, 4, 5 and 7 are not audited
beyond ["State the pass functions advance"](#state-the-pass-functions-advance).

| Step | Store | Site | Mark |
|---|---|---|---|
| 0 | Runs only when h`[V+0x54dc]` bit 1 is set | 0x8006fe3c | C |
| 0 | Sets up the view's target and viewport and frees a transient target: it records | `f_8006ff50` (0x8006fff8, 0x80070028, `dta_free` 0x80070090) | C |
| 0 | `[V+0x520]`, `[V+0x528]` = the per-view render entry +0x3a00, +0x3e78, unless b`[[L+0x1b88]` + 0x278·view + 0x270] is 1 | 0x8006fecc, 0x8006fef0 | C |
| 0 | Copies the view's camera fields (V+0x68.., 0x1c0 bytes and more) into `[L+0x32f0]`'s per-view record, writes and flushes its block (+0x290) | `f_800700a0` 0x800700e4..0x80070334 | C |
| 0 | Raises hook +0x48 with stage 4; the listeners' stores are not read | 0x8006ff14 | U |
| 1 | Runs only when h`[V+0x54dc]` bit 0 is set | 0x806dc2b4 | C |
| 1 | The listeners `[L+0x178]` (count L+0x170), vfunc +0x48 | 0x806dc2d8 | U |
| 1 | `[L+0x32f0]`'s per-view record (0xf8 bytes at `[+0x90]`): flips its block's copy, reads the GPU result, stores +0xb0..+0xf4, restores the copy, updates flag byte +0 | `f_806dc370` 0x806dc3c4..0x806dc504 | C |
| 1 | The camera block's current copy; the view's previous-frame members | `ubo_view_camera_write` 0x806dc310 | C |
| 1 | Raises hook +0x88 | 0x806dc328 | U |
| 9 | Runs only when h`[V+0x54dc]` bit 0 is set; clears bit 3 after its three optional calls | 0x8027031c, 0x80270578 | C |
| 9 | Raises hook +0x70 with stages 0, 1 and 2 | 0x80270338, 0x8027045c, 0x802704e0 | C; listeners U |
| 9 | `system_texture_table_write`(V, 0x1a), then the key 0x20 job call | 0x80270660, 0x80270670 | C |
| 9 | Ends the view's list and the depth grid object's frame | `f_80270700` (render entry +0x1c0), `f_802731c0` | C for the calls, U for their stores |

### The engine's GPU results and their CPU readers

This is the engine's own readback path, kept for comparison. hr does not reproduce it (see "What game logic needs
from the renderer").

The list comes from a static scan of every reference to
`nvnMemoryPoolInvalidateMappedRange` (66 sites in 27 functions), `nvnBufferInvalidateMappedRange`,
`nvnTextureReadTexels`, `nvnCommandBufferCopyTextureToBuffer` and `nvnQueueFinish`, plus the report slots, which live
in uncached pools and need no invalidate ([pool-claims](../direct/pool-claims.md)).

| # | Result | GPU writer | CPU reader | Consumer | Mark |
|---|---|---|---|---|---|
| 1 | Occlusion depth grid (two 0x3970 slots) | `pass_occlusion_grid_gather` 0x8067d890 | `report_reader_a` 0x80365f00, in `job_calc_runner` (0x80099d5c) | CPU occlusion cull (`cull_cpu_objects`). No valid slot turns the cull off (C-run, `work/assets/native/readback.md`) | C |
| 2 | Depth analysis result (0x5b40) | the depth analysis compute ([post-chain](post-chain.md)) | `depth_grid_result_read` 0x80652a80 | the shadow focus distance ([shadows](shadows.md)); a delegate at DBX+0x3480 (target U) | C |
| 3 | GPU cull lists: six header counts, the list counts | the cull and placement compute (step 2) | `report_reader_b` 0x80362ff0 ← `cull_gpu_lists_reset` 0x80361c80 ← `cull_frame_begin` | the foliage drawers in the render jobs | C |
| 4 | Foliage gather lists (GatherLeaf, GatherUndergrowth, GatherTurf) | the gather compute | `actor_records_read_a` 0x82c1d750 ← `cull_object_b_frame` 0x80586fd0 | a sampled list of up to about 128 records per list for a listener object: see "Rows 4 and 5" below | C for the read |
| 5 | Grass-cut count and records | `cull_grass_cut_dispatch` 0x80582be0 | `cull_object_b_frame` | **game logic**: a registered actor gets a cut event or is deleted; see "Rows 4 and 5" below | C |
| 6 | Exposure sums A, B, C | `exposure_pass_sum_a` / `_b` / `_c` | `exposure_light_readback` 0x80357060 | the adapted exposure EV′, then the env block | C |
| 7 | Light visibility counters | `light_visibility_pass` 0x80658660 | `render_light_visibility_readback` 0x80354060 | a light's factor at +0x7ec | C |
| 8 | Timing: the dynres block, timestamp reports | `f_80291fc0`'s dispatch; reports | `dynres_gpu_timing_read` 0x8034f440; `f_8007a8f0` (`nvnDeviceGetTimestampInNanoseconds` at 0x8007a9b4) | dynamic resolution, GPU frame time | C |
| 9 | Occlusion report slots | `pass_occlusion_depth` 0x802ad740, the query draws, gated draws | `cull_cpu_occlusion_reader` 0x812342c0 | per-shape visibility | C-run, not re-read |
| 10 | Depth picks: 0x20-byte records per registered item | U | `gpu_result_block_b_read` 0x807068e0 ← `f_80706610` ← `f_80706470` | the item's vfuncs; see "Row 10" below. Who registers items is U | C for the read |
| 11 | Occlusion queries asked by game code | U (I: `cull_gpu_dispatch` 0x80364080) | `f_80825460` ← `f_808251a0`, a job (vtable entry 0x84aaae18) | **game logic**: a logic node's bool output; see "Row 11" below | C |
| 12 | `[scene+0x32f0]`'s per-view record and float grid | U | `f_806dc370` (from `layer_step_kind1`), `f_83572370` ← `f_807ce630` | the debug visualizer object (I): see "Row 12" below | C for the read |
| 13 | The env cube's 27 SH floats (seven 16-byte records) | U | `f_8353f4c0` ← `f_8353f470` ← `f_8353fd00` ← `env_cube_frame_setup` 0x8035e0dc | the cube object's SH block: render state. See "Rows 13 to 15" below | C for the read |
| 14 | Vfx3 GPU particle records | the Vfx3 compute | `f_812bd450` (0x812bd464) ← `f_812bccf0` ← four Vfx3 functions | none: the callers only write. See "Rows 13 to 15" below | C |
| 15 | The sun occlusion word | `pass_scene_dispatch` 0x8065fa70 | none found | another program's storage binding (I): see "Rows 13 to 15" below | I |
| 16 | The save picture and captures | a texture | `texdata_copy_to_buffer` 0x80bd22b0 (copy, `nvnQueueFinish`, invalidate) ← the JPG, PNG and TGA serializers ← `ui_serialize_capture` 0x80bd1820 | the save file's picture: **game data** | C |
| 17 | Texel reads | a texture | `texdata_cpu_copy_region` 0x8353d560; `terrain_read_texels` 0x83a6d540 ← `terrain_polish_readback` ← `terrain_tera_polish` 0x80d7e090 | U when they run | C for the sites |

#### Rows 4 and 5: the foliage gather lists and the grass cut (C unless marked)

Object b = `[mgr+0x338]`; `cull_object_b_frame` 0x80586fd0 runs once a frame from `cull_frame_begin`.

**The grass cut (row 5).** The ring at b+0x78 has b+0x64 copies (0x90-byte block objects); b+0x68 is the current
one. One block carries both directions: the CPU writes the cut request into it and the GPU writes the result into it.

| Step, each frame | Code |
|---|---|
| Flip b+0x68 (when b+0x64 > 1) | 0x80587180 |
| Read the count n (the block member at offset `[layout+0x34]`). When n != 0, write 0 back and flush | 0x805871d4..0x80587224 |
| For i < min(n, 0x80): the 0x20-byte record at member `[layout+0x64]` + 0x20·i | 0x805872c4..0x805873ac |
| Pop one request from the queue b+0x20 (0x3c-byte nodes) and write it into the same block: a corner, a float, a unit direction, a length, a word and a kind | 0x805873f0..0x80587844 |

So the GPU answers a request in the block it was written to, and the CPU reads that block again when it is current
again: **two frames later** with the two copies (I for "the dispatch binds the current copy"; the ring count is
b+0x64).

Each record: +0 a position (3 floats), +0xc a word, +0x10 flags, to +0x1f.
- **Flags bit 0 set: a registered item.** `grass_cut_task_match` 0x82c248a0 looks the record up in the task list
  b+0x3f8 when flags bit 1 is set, else b+0x490: an item matches when its position (+0x10..+0x18) equals the record's
  exactly and its halfword +0x40 equals the record's +0xc. Each match gets `grass_cut_task_notify` 0x82c23d00:
  item+0xc |= 1, and when item+0x60 is set, `f_82e39e40`: with A = `[[item+0x60]+0x18]` (an actor), the component
  `[[A+0x270]+0x1c0]` gets `f_803c8bb0`(component, 10, 0, 0), or, without that component, the actor is deleted
  (`f_800c6490`(A, 0)). The record is passed on (next bullet) only when a matched item's +0xc bit 0 was clear before.
- **Every record that passes** is copied into a free node of the listener `[b+0x18]` (0x20-byte nodes at +0xa8, free
  list +0xb0) and pushed on its queue +0x80 (`f_82c21c30`). The listener's class and what pops the queue are U
  (I: the cut effects, from the parameter names GrassCutEffectEmitRate and GrassCutBoost next to EnableGrassCut).

**Absent or zero.** With n = 0 nothing happens: no registered item is ever cut, so the actors behind them never get
the event (game logic changes). The request side keeps running. A feeder must write n and the records into the
copy that will be current two frames after the request, and must leave n = 0 otherwise: the CPU clears n only when
it read a non-zero value.

**The gather lists (row 4).** `actor_records_read_a` 0x82c1d750 runs for the three lists b+0x80, b+0x1a8 and b+0x2d0.
Each list has the same two-copy flip (list+0x14 copies, list+0x18 current), so the latency is two frames as well.
1. It reads eleven count words into list+0x30..+0x64 and writes 0 back to the block.
2. Only when the list's byte +0 is 1: n = the count at member `[layout+0x10]`, capped at 0x400. Each 0x40-byte
   record (member `[layout+0xa0]`) is kept with probability 128 / n (always when n ≤ 128), drawn from the global
   random generator `[g_84c9df08]` (xorshift, 0x82c1db84..0x82c1dba8). A kept record becomes a 0x44-byte entry of the
   double-buffered array list+0xc8 (count at list+0xbc..): a kind (0, 1 or 2), two flag bits, a position, two sizes
   scaled by the Res list tables `[[g_84c9f2c8]+0x120]`+0xbe8 / +0xbf8, and the rest of the record.
3. `cull_object_b_frame` then sets byte +0x1b8 of the listener `[b+0x18]` when the first list's array is not empty
   (0x80587548..0x80587564).

**Absent or zero.** No entries and the listener's flag stays clear. Note that the count changes how many numbers the
global random generator hands out, so a wrong count shifts every later random draw of the game.

What reads the entries and the flag is U (the listener's class). Run request: at 0x8058738c (x0 = listener + 0x80)
and 0x80587564 (x8 = the listener), log the listener and its first qword, once; then `debug.watch` on listener+0x1b8
and on the first list's count word, for the reader's guest lr chain.

#### Row 10: the depth picks (C unless marked)

`gpu_result_block_b_read_all` 0x80706610(x0, view) walks three pick objects (`[x0+8]`, +0x10, +0x18). Each has a
per-view record (0x158 bytes) with a list of registered items (+0x120, count +0x130) and a two-copy result block
(+0x80; the copy byte is +0x155). Per frame it reads the copy that is not current and then makes it current
(0x80706664, 0x80706680), so an item's result is **one or two frames old** (I: the GPU side writes the current copy).

For each item with byte +0x37 == 0, `gpu_result_block_b_read` 0x807068e0 takes the 0x20-byte record at slot
b`[item+0x35+copy]` and calls, by the item's flag byte +8:

| Flag bit | Call | Argument |
|---|---|---|
| 1 | vfunc +0x18 | the record's qword +0x10 |
| 0 | vfunc +0x48 | the record |
| 2 | vfunc +0x28, then vfunc +0x38 | the linear depth z = n / (1 − (1 − n / f)·d), d = the record's float +0x18; then the world position of the screen point (item+0xc, item+0x10, both 0..1) at that depth, through the view's inverse (record +0..+0x3c of the per-view record) |

An item without flag bit 0 at +0x2c is unlinked after one read; state +0x28 goes from 1 to 2.

**Absent or zero.** d = 0 gives z = n: the item is told the point lies on the near plane. An item is never told
"no result": every pending item gets its calls each frame. Who registers items (the commands of `f_80701fa0`'s
queue, +0x150) and what the vfuncs do is U. Run request: a site at 0x807068e0 logging x1, `[x1]` (the item's vtable),
b`[x1+8]`, f`[x1+0xc]`, f`[x1+0x10]` and the guest lr chain, once per distinct vtable.

#### Row 11: the game's occlusion queries (C unless marked)

`occl_query_job` 0x808251a0 is the per-frame function (vtable 0x84aaace0, slot +0x138) of a 0x50-byte logic node
(factory `occl_query_node_create` 0x80f26840, registered under the name hash 0x3396e549 by `f_81074250`; the name is
U). Its inputs are a position (`[node+0x30]`, 3 floats) and two words (`[node+0x38]`, `[node+0x40]`); its output is
the bool at `[node+0x48]`. Q = `[node+0x28]` is its query object.

Each frame:
1. It writes the inputs into the query's draw component (+0x80..+0x90) and appends the query to the view's list
   (`[[[g_84c9e880]]+0x58]` + 0x60·b`[Q+0x21]`, the array at +0x58 of its +8 object). It marks the next ring slot
   (of b`[R+0xe]`, R = `[Q+8]`) as state 1.
2. `occl_query_result_read` 0x80825460 advances the three slot states (Q+0x22..+0x24): 1 → 2 → 3, or 1 → 3 when
   Q+0x20 bit 2 is set (the list's byte +0x71 == 1). A slot at 3 is read: one u64 sample count at
   `[R+0x30]` + slot·h`[R+0xc]`·0x20 of the pool `[R+0x40]`. Then Q+0x20 bit 0 = 1 (a result arrived) and bit 1 =
   (count != 0).
3. When a result arrived, the node's bool is bit 1; otherwise it keeps its last value (node+0x20, 0 after
   construction).

So the result of the query posted at frame N is read at frame N + 2 (N + 1 in the short mode), and the node's
output is **visible = (sample count != 0)**.

**Absent or zero.** A count of 0 means "not visible". If the GPU side never writes, the pool keeps what it held:
feed a non-zero count for a visible point, and 0 only for a hidden one. Which logic uses the node is U. Run
request: a site at 0x808251a0 logging x0, the position at `[[x0+0x30] & ~3]`, the two words, b`[[x0+0x28]+0x21]`
and the guest lr chain, once per distinct x0.

#### Row 12: `[L+0x32f0]`'s per-view record

`f_806dc370` reads a 0x180-byte block only when the record's byte +0 bit 1 (a pending request, raised from bit 0)
or the object's byte +0x12 bit 1 is set (0x806dc3a4). It reads the other copy of a two-copy block:
- with the request bit: a qword +0x110, a word +0x118 and a word +0x11c into record +0xb8, +0xc0 and +0xb4; +0xb0 =
  (the word +0x11c != −1), and a valid result is also kept at +0xc4..+0xd4;
- with the object's bit: eight words +0x120..+0x13c into record +0xd8..+0xf4.

`[L+0x32f0]` is also the object of the debug passes `pass_visualize_debug` and `pass_visualize_opa_debug`. So this
is probably a debug pick (I). Without a request neither branch runs and nothing needs feeding. Who sets the
request bit is U; the run request of "Unknowns" (0x806dc370) settles whether it is ever set.

**The float grid** belongs to the same object: `f_807ce630`'s x0 is `[L+0x32f0]` (0x807ce48c), and it calls
`f_83572370`(`[x0+0xd8]`) only when that pointer is set (0x807ce778). `f_83572370` runs only when its object's byte
+0x48 bit 0 is set. For each of its items (0x328 bytes, count +0x38) it copies W × H floats (+0x188, +0x1a8) from
the item's block into the CPU array `[item+0x320]`; in mode 3 (+0x54) a negative value v becomes (v + K) / K, K the
float at 0x83e600e4. It then advances the blocks' copies and writes (100, +0x14c, +0x150) into its request block.
What reads the CPU arrays is U. With `[L+0x32f0]` or its +0xd8 null, or the bit clear, nothing is read.

#### Rows 13 to 15 (C unless marked)

**Row 13: the env cube's SH.** `env_cube_frame_setup` 0x8035d6a0 calls `f_8353fd00` (0x8035e0dc), which counts
cube+0x19c down and, when it reaches 0, calls `f_8353f470`(`[[cube+0x160]+0x10]`). That reads seven 16-byte records
(27 floats used: 9 SH coefficients × RGB) unless the object's word +0x710 is −1, and `f_8353f760` scales them into
the 0x70-byte block at object+0x69c (three 4-float rows, three 4×4-shaped groups and a last row with w = 1). So the
value is read a fixed number of frames after the cube pass that started the countdown (the count's writer is U).
- **Consumer:** the block at +0x69c. Its readers are not traced (I: the ambient SH of the env lighting). It is
  render state; no game logic was found on this path.
- **Absent or zero:** all-zero records give an all-zero SH block (and w = 1): no SH ambient from the cube.

**Row 14: Vfx3.** `f_812bd450` is the "begin write" half of a buffer wrapper: it invalidates the mapped range when
the buffer's byte +1 bit 1 is set. Its callers through `f_812bccf0` (`f_81299720`, `f_812a3dc0`, `f_812a87c0`,
`f_81298aa0` at 0x81298f28) only store into the buffer and then call `f_812bcce0` / `f_812bcd00` (the flush half).
None reads a value back. So no CPU code on these paths depends on GPU-written particle state, and nothing needs
feeding. The two direct callers `f_81236160` (+0x10ec) and `f_814e7dc0` (+0xfc) are not read (I: the same pattern).

**Row 15: the sun occlusion word.** No CPU reader was found: no invalidate site and no caller of
`ubo_object_invalidate` touches the item's Occlusion block. The storage name "Occlusion" is registered a second
time, with "cOcclusion", in `heap_graphics_rest` (0x80b7b3f4, 0x80b7b368), next to `sun_occlusion_program_bindings`
(0x80b69460). So another program binds the word on the GPU (I: the sun flare). Treat it as a GPU-to-GPU value: the
program that reads it must see min(1000 × alpha) around the sun, or 1000 after `pass_sun_occlusion_clear`.

#### The known rows: latency, absent value, and what still consumes them

Occlusion and depth culling are the renderer's own job, so for rows 1 to 3 the question is what else reads the
result.

| Row | Read at frame N | Zero or absent | Consumers besides the engine's cull |
|---|---|---|---|
| 1 Occlusion grid | the slot stamped N − 1, else N − 2 (`report_reader_a` 0x80365ff0, 0x8036639c) | no valid slot: the occluder is off and every test answers "visible" (`cull_cpu_objects` 0x80823d38) | the vfx emitter-set occlusion test ([vfx](vfx.md), when eset+0xb0 == 1). No game logic found |
| 2 Depth analysis | the block's stamp +0x58e4 is compared with N − 2 (DBX+0x10 bit 2 = fresh, 0x80652b0c), but the values are copied whatever the stamp. Runs only when DBX byte +8 bit 7 is set | every value is n + (f − n)·d with n, f from the block itself (+0x58f0, +0x58f4): an all-zero block gives 0 everywhere. The focus words DBX+0x2f3c.. are written only for count +0x58e0 > 0 | the delegate DBX+0x3480 (`f_831e3140`): the shadow focus distance and the 10-sample ring of the centre depth ([shadows](shadows.md), "Recipe: the focus distance"). A focus of 0 is not the NaN fallback, so the smoothed focus then falls to 0 (I) |
| 3 GPU cull counts | not re-read | not re-read | the foliage drawers' counts in the render jobs; none once those draws are ours (I) |
| 6 Exposure sums | the buffers' current copies; the CPU zeroes the headers after each read, so feed every frame | A = 1 − exposure[+0x310]; b = 0, so avgB tends to 1; C = 0: EV′ drifts to EV + value(1)·(1 − k) + value(2) ([palette-chain](palette-chain.md)) | EV′ and the env block: render state |
| 7 Light visibility | the current copy of each light's block (lights with +0x5f8 bit 14); the CPU writes 0 back after the read (0x803541e4) | factor = clamp(count / (12 · light+0x7f0), 0, 1) = 0 | the light's factor +0x7ec: render state (I for what it scales) |

The other invalidate sites read data the CPU wrote itself into cached pools, not GPU results (I, except the first):
`f_82c201c0` (a debug print of the cull lists, gated by `[[g_84e42540]+0x2b8]`, C), `cull_gpu_dispatch` (0x80364730),
`model_prev_transform_write`, `cull_cpu_shapes` (12 sites), `f_8007a8f0`'s own, `dta_alloc`, `dta_alloc_b`,
`dta_resize_a`, `f_80064c30`, `desc_reregister`, `desc_register_view`, `texview_mip_chain_register`,
`shape_list_build_scratch`, `_material`, `_vertex_scratch`, `frame_head_begin`, `tera_ground_node_test`,
`agl_span_invalidate` 0x80c4df00 (its callers: `f_809f43c0`, `f_80c4dda0`, `f_8353c2d0`, `terrain_write_texels`).

Results that stay on the GPU are no constraint: the sky and probe analysis, the light probe interpolator, the light
clusters, the water and fluid grids, the fog history.

### Runs and static work for the reference

The open ones are tracked, grouped into game runs, in [run-requests](run-requests.md).

Each row gives the sites to add to `games/oot/patches/diag_trace.c` or the switch to set. Use the verify settings of
[pass-manifest](pass-manifest.md).

| Unknown | Run |
|---|---|
| Which game code consumes the depth picks (row 10) | `debug.trace` at 0x807068e0: x1, `[x1+0]` (the item's vtable), `[x1+8]`, six frames |
| Who asks for occlusion queries (row 11) | `debug.trace` at 0x808251a0: `[x0+0x28]q`, `[x0+0x48]q`, six frames |
| What the gather records feed (rows 4, 5) | `debug.trace` at 0x82c1d750 and 0x80586fd0 with six frames; then `debug.watch` on the first actor record it writes |
| The targets of the depth analysis delegate (row 2) | `debug.trace` at 0x80652a80: `[x0+0x3480]q`, `[x0+0x3488]q` |
| The owners of rows 12 and 13 | `debug.trace` at 0x83572370, 0x806dc370 and 0x8353f4c0: x0, `[x0+0]q`, six frames |
| Whether Vfx3 reads GPU particles (row 14) | `debug.trace` at 0x812bd450 with `debug.vfxgpu=0`: x0, six frames |
| The display buffer our image must land in | `debug.guestlog=[[[[84ca6bc0]]+18]]+18:64` and the drawlog target of the last 3D draw and of `pass_final_blit`'s source |
| Who appends the job entries, and when they are final | `debug.watch=[[[[84ca9cc0]]+38]]+3c28:4` |
| Which threads change the model chains outside stage C | `debug.watch=[[[[84ca9cc0]]+38]]+3288:4,[[[[84ca9cc0]]+38]]+3250:4`; the log names the thread |
| Scenes and views in menus | `debug.guestlog=[[84ca9cc0]]+30:4,[[[[84ca9cc0]]+38]]+130:4` in the pause menu and the inventory |
| The stage of the palette, wind and terrain writers | `debug.trace` at 0x803ec480 and 0x80a39c40; the log names the thread |

| The reader's layout assumptions (the shape index equals the file's, the model name rule, the FSHP at `[SR+8]`) | run the observer's self-checks over the HF, Kokiri and Deku samples; they stop on the first wrong offset |

Results from `mirror_draw_40` (HF, presents 0 to 1759), when `job_gpu_sync` and `pass_pause_texture` run:

- `job_gpu_sync` 0x8007de00 runs three times per present from present 809 (942 of 948 presents), each time through
  `f_8007dcb0` (lr 0x8007dd54). The three callers are `pass_scene_pipeline` +0xea8 and +0x18e8 (under
  `pass_scene_pipeline_entry`) and `pass_vrs_bilateral` +0x328. It runs on the main thread and the module workers.
- `pass_pause_texture` 0x8006ec60 runs four to eight times per present from present 0, before the 3D layer exists.
  Every call comes from `layer_list_record_post` +0x674, which `job_scheduler` +0x19d0 calls, on the main thread and
  every module worker. The site's 4096-entry log was full at present 998, so later frames are not logged. The pause
  menu was not opened in this run.

Results from `mirror_draw_36` (HF, presents 1500 to 1505):

- `f_8029fef0` (the per-instance data of a shape item) ran 60 times. Each call came from `water_volume_draw_shape`,
  which `pass_closest_surface` calls from five sites. Each call had a count (w4) of 1. No call came from
  `render_job_record`, `draw_state_polygon` or the occlusion draws in this frame. The case h`[SI+0x5c]` > 1 needs a
  scene that draws instanced shape items through these callers.
- `draw_set_render_targets` ran about 222 times per frame pair, on the main thread and the module workers. Most
  holders are stack objects: `pass_rt_setup` builds a holder on the caller's stack for each pass. These passes reuse
  one heap holder:
  - `pass_env_cubemap_face`: 32 calls per frame pair (the faces and their mips).
  - `pass_bloom_detect` and `pass_bloom_blur`: 8 and 24 calls.
  - One holder serves 22 call sites, among them `pass_rt_setup`, `pass_dof`, `pass_copy_aa` and `f_802aaa80` /
    `f_802aae00`.
  - `pass_sky_lut` uses two holders; `pass_local_shadow_depth`, `pass_fog_half_depth`, `pass_water_depth_copy` and
    `scene_listener_draw` each use their own.

Static work that needs no run:

- Which of the model blocks at `[model+0x40]` is the skeleton palette, and the material object's render state
  layout (M+0xd0..).
- The store audit of each step function's subtree, before stage 3 cuts it.
- The appender of the job entries (L+0x3c18), if the watch above does not name it.
- Which asset textures only 3D materials use.

## The instance LOD at the seam

The mirror draw runs hr's instance LOD choice (`f_836b82e0`, [foliage.md](foliage.md) "Recipe: the spruce trees'
crowns") on words game logic hands over:

- **The unit's Q words.** At the entry of `model_lod_table_write` 0x80516d50 (M, mu): Q = `[[mu+0x78]+0x18]`, its
  +0x38, +0x3c, b+0x84, the kind b+0x87 and +0x88. The writer runs at the end of `model_instance_setup` and after
  `model_probe_point_update`.
- **Q+0x40 / +0x44.** At their store in `shape_block_lod_seed_write` (`stp` at 0x800a97e8; U = x26, the values w19 /
  w27): the placement's `GameModelController_LodStartDistCoef` / `_LodMaxLevelDistScale`. The HF spruces get 0.7.
- **The owner's words.** `[mu+0x88]` read at the same entry: w+0xe20, w+0xe30, b+0xe36, f+0xd84..+0xd90. In
  `sample_hyrulefield_child` one owner serves every unit: e20 0x458806, e30 0, e36 0, d84..d90 0, 0, −0, 1, as the
  batch19 walk.

`STOPGAP(lod-table)` still covers these words: their writers are not found, so they are taken as they stand when the
LOD writer runs. T is hr's, from files. With them the HF spruces and the lake spruces draw LOD 2 (index counts 3, 6, 87
and 81, as the game's drawlog), 76 instances in all.

**The world offset of a pre-actor instance.** `actor_preactor_render_update` calls `model_world_matrix_set_full`
0x80828170 with w3 = h`[mu+0x2fc]` bit 7 (0x83b0bce0..0x83b0bcf4). With the bit set, the instance's whole translation
goes into the shape block's world offset (c4 +0x40), so the mirror draw gives such instances the full offset
(`world_offset_split(true, ...)`). This took nld from 14.27 % to 11.26 % in `mirror_draw_44`.

**A model without an instance set** (an actor's, such as `Obj_Tree_A_01`) gets the same LOD rule from its
model-level record in `cull_cpu_shapes`: rec+0x60 = v.z of the model's sphere `[model+0x60]` (0x8009dec4..0x8009def0),
and the rule runs inline after it (0x8009e000.., the same owner test against `g_84caa3e0` / `g_84caa3e8`). That
sphere is the union of the model's placed shape records. Its unit's Q words come from the same writer:
`Obj_Tree_A_01` has kind 3, Q+0x44 1.3 and Q+0x88 0x1200841. Before this, hr gave such a model no view depth, so it drew
LOD 0. That meant the full leaf mesh, whose prepass fades the leaves out by distance (it discards when
min(albedo.a, fade noise + cell noise + min(0, max(1.5·sat((d − 65) / (34 − 65)) − 1.5, −1.5))) < 0.5, with
ns_param_color3 = (65, 34) and the same words as the game's blocks), and the billboard's degenerate LOD 0 stub. The result
was trunks without crowns. Now the far `Obj_Tree_A_01` units draw LOD 2 (the 108-index billboard) and the three near
ones LOD 0, so the crowns are drawn: nld 11.26 % → 9.54 % in `mirror_draw_45`. STOPGAP(lod-table): the record's near,
plane and occluder tests are not done (such a model is drawn), and the shape records go through the bind pose.

The `Land_HrlField_Tree_A_01` billboard (`billboard22`, VS `c15d67b2`) was not at fault: its VS turns the quad about
the world Y axis towards the eye minus the world offset (c3 +188 / +220, c4 +64 / +72, the model's z axis c4 +8 / +40),
and its mesh, formats (half4 / half2), LOD mesh bases and cull mode match the game's drawlog.
