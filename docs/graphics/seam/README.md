# The seam: where hr meets game logic

hr replaces the game's graphics engine (agl, gsys and the game's gfx module) inside the game. The seam is where game logic calls
that engine. Game-logic values cross it: models and their state, lights, weather, effects, foliage and terrain inputs.
hr owns everything below: culling, LOD, lists, uniform blocks, passes, draws, targets and readbacks.

hr hands one event back, the grass cut. Game logic also reads model queries, depth picks, the AI occlusion query and the save
picture: [What hr must answer](answers.md).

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
| [Wiring libs into the game](wiring.md) | The systems of libs that hr does not run yet, their inputs and the order |
| [Remaining calls](remaining-calls.md) | Which game functions libs still calls in a frame, and what each does |
| [GPU memory](gpu-memory.md) | Which game functions read or write memory the GPU uses, and who owns each |
| [The pass functions](pass-list.md) | The drawing passes to translate, in packages with sizes |

Related: [frame passes](../frame-passes.md), [stand-in values](../zoo-inputs.md), [ownership](../responsibility.md),
[run requests](../run-requests.md), [engine code libs still lacks](remaining.md).

## Conventions

These pages are reverse engineering of `games/oot`, for work not done yet. What is done is documented in the code.

- **C** read in the code; **C-run** measured in a run; **I** inferred; **U** unknown.
- Names are labels of `games/oot/labels.txt`; `f_<addr>` has none. `[x]` is the qword at x; h, w and b are 2, 4 and 1 bytes.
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

A hot function can be classed only when the vtables of one library alone name it. So every count that involves hot code is an
estimate. The game's gfx module (`gfx_system_init`, `scene_resolution_update`, `fluid_sim_gate`) also stops when hr takes over.

## The surface in numbers

Game logic reaches the engine through objects, not calls: it holds engine objects and calls their virtual functions.

- **Direct calls** from sure game code into sure engine code: 20 entry points, 39 pairs (C). Guess with hot code: 100 to 300. Game
  code directly calls 24 of the 527 labelled hot engine functions (C).
- **Calls back** from the engine into game code: 29 targets, 167 pairs (C).
- **Engine base classes with game subclasses:** 28, with about 150 subclass vtables (C).
- **ModelUnit:** 102 virtual functions; game subclasses override 2 (0x84b41960) and 4 (0x84c772e0). 30 are also inlined, in 139
  functions (default table 0x84ca3078..0x84ca3160) (C). Direct reads of its fields cannot be counted (U).

The known direct entry points:

| Area | Functions |
|---|---|
| Textures | `texres_request`, `texres_load_file`, `texres_init`, `texres_handle_release`, `texdata_make_alias`, `texdata_init_from_desc_b`, `texdata_init_jpg`, `texdata_cache_reject_per_frame`, `texheap_compaction_job_num`, `agl_texture_heap_create`, `gfx_res_texture_file` |
| Models | `model_resource_setup` 0x804558a0 |
| Drawing by game code itself | `draw_state_blend`, `draw_viewport_scissor`, `draw_texture_handle`, `shader_program_bind`, `dta_alloc`, `vbuf_dynamic_map` |
| Blocks | `ubo_object_init`, `ubo_object_set_copy`, `ubo_object_block_alloc_b` |
| Memory, terrain, resolution | `gfx_memory_pool_init`; `tera_ground_node_test`; `dynres_state_forward` |

## The subclassed engine classes

The image has no type names, so a class is named only where a string or a known function identifies it.

| Base vtable | Slots | Game subclasses | What it is | Ours? |
|---|---|---|---|---|
| 0x84c28cc8 | 102 | 2 | gsys ModelUnit | yes |
| 0x84c29358 | 97 | 5 (first 0x84b44a90) | a ModelUnit without a skeleton, for foliage: its slots are stubs (0x82c22b00..0x82c22e30) | yes |
| 0x84c288a0 | 6 | 2 | the model group (`model_group_create`) | yes |
| 0x84c27760 | 18 | 1 ("Layer2D") | the agl layer base; the 2D layer attaches here | yes |
| 0x84c2bb18 | 3 | 3 | the layer draw-method delegate (`layer_3d_delegate_invoke`) | yes |
| 0x84c20b58, 0x84c2a290 | 29, 33 | 1 each, in the gfx module | the agl and gsys root objects | yes |
| 0x84c24f38 | 17 | 2 ("gsys__ModelSceneShadowParam") | a parameter-set base | hr reads it |

Framework classes that stay: 0x84c1f440, 0x84c20c90, 0x84c1b150 (parameter and xml objects), 0x84c36a18 (tasks), 0x84c1acb8 (heap),
0x84c1a998 (tables), 0x84c289b0 (jobs). Not identified: the callback classes 0x84c2e3d0, 0x84c1fc68, 0x84c36af8, 0x84c29008, 0x84c2bb68,
0x84c28ae8, and 0x84c23778, 0x84c23970, 0x84c206f8, 0x84c3d7d8, 0x84c1b080, 0x84c20990, 0x84c2e420.

## How hr stands behind the engine

- **Behind the interfaces.** hr implements ModelUnit, the model-like classes, the layers and the roots, so game code makes the same
  calls as today. What must stay: the ModelUnit slots, the fields that inlined copies and game code read, and the direct entry
  points. The risk: a field hr does not keep gives a wrong value far from its cause. See [Models](models.md).
- **At the component, where there is no interface.** Foliage and terrain drawers record their own draws, so hr replaces them whole
  ([Foliage and terrain](foliage-and-terrain.md)). The gfx module's inputs are its contract; the module is replaced.
- **Fallback:** patch the callers, for that interface only.
- **The UI** is a separate, later seam at the layer base (about 25 entry points, I).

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

- Which ModelUnit and model-set fields game code reads or writes directly, and whether the 111 hot functions with inlined
  copies are game or engine code.
- The model group's virtual functions and flag bytes, and how a ModelUnit is hidden or destroyed beyond [Models](models.md).
- The unidentified base classes; the four non-stub slots of the foliage ModelUnit (0x84b44a90).
- Callers of ModelUnit slots +0x100..+0x1e0 and +0x2f8; the model name and the threads at `model_unit_init` 0x8051c740.
