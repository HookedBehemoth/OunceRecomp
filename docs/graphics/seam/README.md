# The seam: where hr meets game logic

hr, our Vulkan renderer, replaces the game's graphics engine (agl, gsys and the game's gfx module) inside the game
process. The seam is where game logic (actors, components, the scene and weather managers, UI logic) calls into that
engine. Game-logic values cross it: an actor has a model in this state, the lights, the environment, the effects, the
foliage and terrain inputs. hr owns everything below: visibility and occlusion culling, LOD choice, list building and
sorting, every uniform block, the pass order, the draws, the render targets and the readbacks.

The only value hr hands back to game logic as such is the grass-cut event. Game logic also reads model queries, depth
picks, the AI occlusion query and the save picture; [What hr must answer](answers.md) lists them.

## Pages

| Page | Topic |
|---|---|
| [Models](models.md) | Model groups and ModelUnits: lifetime, per-frame hand-over, poses, visibility requests, the interface hr implements |
| [Camera](camera.md) | Where game cameras hand over view and projection, and how a camera is bound to the main view |
| [Environment and lights](environment-and-lights.md) | Env sets, time of day, weather and the palette blend, the palette getters, lights, model lighting inputs |
| [Foliage and terrain](foliage-and-terrain.md) | The two game modules hr replaces whole, and their inputs |
| [Effects and game-drawn passes](effects.md) | The Vfx3 emitter sets, screen filters and projectors, and draws that game code records itself |
| [Presenting hr's picture](presenting.md) | The layers, the composition order and where hr's image goes |
| [Retiring the engine's frame](retiring-the-engine-frame.md) | What the graphics node does, what game logic depends on, and how to stop it |
| [What hr must answer](answers.md) | What game logic reads from the renderer and how hr answers it |
| [Inputs and resources](inputs.md) | The uniform inputs as game-logic values; which loaded files game code still reads |
| [Taking over the engine state](takeover.md) | Every data path from the game into hr, classed; the B-now packages and what the wholesale phase must own |

Related pages: the engine's per-frame pass order is in [frame-passes](../frame-passes.md), the stand-in register is
[zoo-inputs](../zoo-inputs.md), ownership decisions are in [responsibility](../responsibility.md), and open runs are
in [run-requests](../run-requests.md).

## Conventions

These pages are static reverse engineering of `games/oot`. They hold reference for work not yet implemented.
Implemented behaviour is documented in the code.

| Mark | Meaning |
|---|---|
| **C** | Read in the code at the address given |
| **T** | Traced in the code; used in [What hr must answer](answers.md), same weight as C |
| **C-run** | Measured in an earlier run and cited |
| **I** | Inferred |
| **U** | Unknown |

- Function names are labels from `games/oot/labels.txt`; `f_<addr>` has no label.
- `[x]` is the qword at x; h, w and b are 2, 4 and 1 bytes.
- mu is a ModelUnit, g (or U) a model group, L a scene, SK the skeleton object `[mu+0xf8]`.

## How engine code and game code are told apart

The image has no type names and no symbol names for the game. Two layout facts delimit the libraries (C, from the
strings each function references and from the vtables' contents).

Cold code is in link order above 0x81240000. Below it, about half of the code is a profile-ordered hot region where
game and engine functions are mixed.

| Range | Library |
|---|---|
| 0x80020000..0x81240000 | hot code of every library, mixed |
| 0x81240000..0x814f8000 | Vfx3 |
| 0x81500000..0x81670000 | NintendoWare ui, text shaping |
| 0x81680000..0x82100000, 0x83800000..0x83a80000 | Havok, phive |
| 0x82200000..0x83480000 | game (the game's gfx module at 0x83180000..0x83200000) |
| 0x834bb000..0x836d0000 | agl and gsys |
| 0x83ac0000..0x83c66200 | the engine:: module framework (actor base, components, ModuleSystem) |

The vtables are in link order with no mixing: Vfx3 from 0x84880000, ui from 0x84890000, Havok to 0x84940000, game
0x84940000..0x84c10000, agl and gsys about 0x84c16000..0x84c40000, the engine:: module 0x84c70000..0x84ca0000 (20,201
pointer runs, classed by the cold functions each holds).

A hot function is classed when only one library's vtables name it. A hot function that no vtable names cannot be
classed, so every count that involves hot non-virtual code is an estimate. "Engine" here is agl and gsys: 7,575 cold
functions plus 435 hot ones known through engine vtables. The game's gfx module (render-side glue such as
`gfx_system_init`, `scene_resolution_update`, `fluid_sim_gate`) also stops running; it is counted separately because
its address range holds parameter classes too.

## The surface in numbers

Game logic reaches the engine through objects, not calls: about 28 engine base classes have game-side subclasses, and
game code holds engine objects and calls their virtuals.

| Measure | Value | Mark |
|---|---|---|
| Direct calls, reliably-game code into reliably-engine code | 39 caller-callee pairs, 20 entry points | C for the pairs; a lower bound |
| Labelled hot engine functions that game code calls directly | 24 of 527 | C |
| Direct entry points, extrapolated to unlabelled hot engine code | 100 to 300 | I |
| Upper bound: unclassed hot functions that game code calls | 3,257 (most are the game's own) | C |
| Direct calls from the engine into game code | 167 pairs, 29 targets | C for the pairs |
| Engine base classes with game-side subclasses | 28, with about 150 subclass vtables | C |
| ModelUnit virtual slots | 102; game subclasses override 2 (0x84b41960) and 4 (0x84c772e0) | C |
| ModelUnit virtuals with inlined copies | 30 (default table 0x84ca3078..0x84ca3160) | C |
| Functions holding such copies | 111 hot (unclassed), 18 game, 7 game-gfx, 3 engine | C |
| Direct field accesses to ModelUnit objects from game code | not countable statically (no types; the offsets are shared with other classes) | U |

The known direct entry points, by area:

| Area | Functions |
|---|---|
| Textures | `texres_request`, `texres_load_file`, `texres_init`, `texres_handle_release`, `texdata_make_alias`, `texdata_init_from_desc_b`, `texdata_init_jpg`, `texdata_cache_reject_per_frame`, `texheap_compaction_job_num`, `agl_texture_heap_create`, `gfx_res_texture_file` |
| Models | `model_resource_setup` 0x804558a0 |
| Drawing by game code itself | `draw_state_blend`, `draw_viewport_scissor`, `draw_texture_handle`, `shader_program_bind`, `dta_alloc`, `vbuf_dynamic_map` |
| Blocks | `ubo_object_init`, `ubo_object_set_copy`, `ubo_object_block_alloc_b` |
| Memory, terrain, resolution | `gfx_memory_pool_init`; `tera_ground_node_test`; `dynres_state_forward` |

Some game-side classes record draws of their own through engine helpers (the foliage and terrain drawers, debug and
2D drawers). They are part of the render stack even though they sit in the game's address range; see
[Effects and game-drawn passes](effects.md#passes-that-game-code-draws-itself).

## The subclassed engine classes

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

## How hr stands behind the engine

- **Behind the interfaces.** hr implements the engine's interfaces: ModelUnit, the model-like classes, the layers and
  the agl and gsys roots (the vtable contents and the non-virtual entry points). Game code keeps making every call it
  makes today. The ABI to keep: the 102 ModelUnit slots (most can be stubs at first), the fields the inlined copies
  touch, the fields game code reads directly (not counted yet), and the 20 to 300 direct entry points. The risk: a
  field game code reads directly that hr does not maintain shows up as a wrong value far from its cause. See
  [The interface hr implements](models.md#the-interface-hr-implements).
- **At the game-side component, where there is no interface.** The foliage and terrain drawers are game-range classes
  that record draws themselves, so hr replaces them as whole modules at their entries
  ([Foliage and terrain](foliage-and-terrain.md)). The game's gfx module is glue between the world manager and the
  engine: its inputs (palette values, areas) are the contract, and the module itself is replaced.
- **Fallback.** For an interface that cannot be kept, patch its callers for that interface only.
- The UI is a separate, later seam at the layer base: about 25 ui entry points are called from game code (I).

## Producers by area

Game-side code that feeds the engine, and the page that covers it.

| Area | Game-side producer | How it reaches the engine | Mark | Page |
|---|---|---|---|---|
| Models | actors' model components, the pre-actor manager | ModelUnit and model-group calls | C | [Models](models.md) |
| Camera | the camera manager `[g_84c9e888]` ("Main": eye, look-at, fovy; [fluid](../fluid.md)) | the framework camera objects bound to a layer | C | [Camera](camera.md) |
| Time, weather, palette | the world manager `[[g_84c9e898]]` (`scene_env_wm_update`, `scene_env_wm_apply`; [palette-chain](../palette-chain.md)) | palette values through `scene_env_value_get`; the game's gfx module turns them into the environment words | C | [Environment and lights](environment-and-lights.md) |
| Wind | the wind object `[[[g_84c9e898]]+0x578]` ([blocks-environment](../blocks-environment.md)) | read by `f_803e9130` into the scene | C | [Environment and lights](environment-and-lights.md) |
| Player | `f_832c4c40`, the player's calc: position, a parameter word, the judge point | writes G+0x29c..+0x2ac, G = `[[g_84c9e740]]` | C | [Inputs](inputs.md) |
| Fog areas, water, fluid areas | area actors register records (fluid: [fluid](../fluid.md) "Area registration"; fog: [fog](../fog.md)) | per-area records in the scene | C for fluid, I for fog | [Inputs](inputs.md) |
| Effects | the ELink system (`elink_component_init` 0x83bed740, `elink_instance_build` 0x83bf29b0; [vfx-sim](../vfx-sim.md) "The ELink") | Vfx3's own API (about 52 entry points called from game code, I: the count uses the propagated classes) | C for the ELink functions | [Effects](effects.md) |
| Terrain | the tera manager `[g_84c9f1e8]`; game code reads heights through `tera_ground_node_test` | a game-side drawer class | C for the read | [Foliage and terrain](foliage-and-terrain.md) |
| Foliage and grass | the foliage manager `[[g_84e42540]+0x120]` and the culling objects | game-side drawer classes; results back through the GPU lists | C | [Foliage and terrain](foliage-and-terrain.md) |
| Pre-actor placements | the placement manager `[g_84eb1940]+8` ([pre-actor](../pre-actor.md)) | builds ModelUnits and instance records itself | C | [Models](models.md) |
| Lights, projectors, decals, screen filters, fades | env sets, actor data, AI actions, the world manager | see the pages | C / I per row | [Environment and lights](environment-and-lights.md), [Effects](effects.md) |
| UI | game ui code builds layouts; NintendoWare ui draws them through `ui_layer_draw` 0x81557ca0 on the 2D layer (the game's "Layer2D" subclass of the agl layer base) | a separate seam at the layer base | C for the layer | [Presenting](presenting.md) |

## Open questions

Cross-cutting unknowns. Each page lists its own.

- Which ModelUnit and model-set fields game code reads or writes directly. This decides how much of the layout is
  frozen.
- Whether the 111 hot functions with inlined ModelUnit copies are game or engine code.
- The model group's six virtuals, its flag bytes, and how a ModelUnit is hidden or destroyed beyond the rows in
  [Models](models.md#model-lifetime).
- The 14 unidentified subclassed bases.
- What the foliage ModelUnit (0x84b44a90) overrides (its four non-stub slots).
- What game code reads of bounds, on-screen and occluded state: the remaining ModelUnit slots (+0x100..+0x1e0,
  +0x2f8) and their callers.
- The model name at creation, and the creating threads (`model_unit_init` 0x8051c740).
