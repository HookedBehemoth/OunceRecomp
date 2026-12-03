# Shims in libs, and when each can go

A **shim** is code in libs that exists only because the game made an object, not our code. Example: libs looks up a function's
address in a game object's table and calls it, instead of writing `object.Draw()`.

- **Read only.** Made from the code at `8322f519e`. Nothing was built or run.
- **Every place is in [shims.tsv](shims.tsv)**: kind, tree, file and line, name, section, when it can go, a note. 790 rows.
- **The short answer:** about 215 of the 790 places can be cleaned up now, without porting anything. About 380 follow a section. The rest (about 195)
  are game objects that stay, or need one more look. Most trees can become plain C++. Three need a table the game can call:
  layers, models and the environment. The 2D user interface needs one only at its edge.
- **Sections A to Y** are those of [nvn-ownership.md](nvn-ownership.md) (branch `wt/nvn-plan`). "passes" = drawing passes that are
  ours already. Places get their section from their file name. Functions in the call list get it from their own name.
- **A table** is a class's list of virtual functions (vtable): functions that are found through the object when they are called.
- **A hook** is our patch that runs in place of a game function. **A cast** asks an object whether it is of some class.
- **Proved** = read in the code or the game's image.
  **Assumed** = said so.

## 1. Totals

| Kind | Places | Can go now | Follows a section | Stays, or not decided |
|---|---|---|---|---|
| 1. Slot lookups in a game table | 127 | 16, and 9 more if no hidden class exists | 59 | 41, and 2 of the profiler |
| 2. Type tests: class or code compared | 81 | 3, if no hidden class exists | 16 (G); 55 go with their slot lookup | 7 |
| 2. A game table written into an object of ours | 38 | 38: one helper instead of copies | all end when no game code sees the object | – |
| 2. Type objects for a cast of a game object | 45 | – | – | 45 |
| 3. Call list: functions | 159 | 12, and 2 that move to the system list | 131 | 14 |
| 3. Call list: virtual functions | 62 | 1, and 7 more if no hidden class exists | 39 | 14, and the profiler's |
| 3. Call list: system | 41 | 7 (our own patch code) | 2 (end of the check) | 32 |
| 4. Twins | 25 | 3 | 22 | – |
| 5. Declared twice (60 places, 20 names) | 60 | 25 | – | 35: not compared yet |
| 5. Table field in a struct | 46 | – | 46, with the class | – |
| 5. Weak functions | 68 | 54 | 14, when their file is linked | – |
| 5. Stand-ins in hrhost | 38 | 38: a move, not a removal | – | – |

A **hidden class** is one the search could not see (section 3).

Rows of kinds 1 and 2 often belong to one place in the code: a lookup and a compare.
The 607 casts between struct types (`reinterpret_cast`) and the filler fields are not rows. Filler fields (`reserved`, `unk`, `pad` arrays):
gsys 2,763, agl 379, tera 203, vfx 117, game 86, g3d 66, sead 2. Many of them are honest unknown data, not shims.

By tree:

| Kind | agl | gsys rest | gsys models | gsys env | gsys foliage | vfx and gsys Vfx | tera | hrhost | others |
|---|---|---|---|---|---|---|---|---|---|
| 1. Slot lookups | 45 | 42 | 9 | 13 | 3 | 7 | – | 7 | 1 |
| 2. Type tests | 32 | 20 | 7 | 3 | 2 | 17 | – | – | – |
| 2. Tables written | 16 | 17 | 1 | 2 | – | – | – | 2 | – |
| 2. Type objects | 2 | 22 | – | 15 | 3 | – | – | 2 | 1 |
| 3. Functions | 26 | 101 | 5 | 14 | 3 | 1 | – | 9 | – |
| 3. Virtual functions | 21 | 17 | 6 | 3 | 1 | 10 | – | 4 | – |
| 3. System | 17 | 11 | 3 | 1 | – | 1 | – | 5 | 3 |
| 4. Twins | 5 | 1 | 2 | 1 | – | 16 | – | – | – |
| 5. Declared twice | 14 | 28 | 3 | 6 | 2 | 1 | 1 | – | 5 |
| 5. Table fields | 12 | 12 | 2 | 10 | 3 | 1 | 4 | – | 2 |
| 5. Weak functions | 3 | – | 3 | 28 | 21 | – | 13 | – | – |

- **tera, g3d and game_\* have almost no shims, because nothing of them is linked** (40, 8 and 12 files, 0 bytes in the module). The shims appear when
  they are wired in. So wire them as plain C++ from the start.
- **ui2d is not on this branch** (it is on `wt/ui`). Section 3 says what the game's side looks like.
- Link data comes from the link map of commit `4ddd0d09e`. The only difference in that map should be ui2d (assumed).
- In the module: agl 42 of 61 files, gsys 133 of 257, vfx 17 of 38, sead 3 of 5, util 5 of 7.

## 2. The call list

**159 functions.** Where the called function belongs:

| Where | Entries | When |
|---|---|---|
| Leads back to our own code through a hook | 11 | **now** |
| A plain function that libs has already (`util_hash_murmur64a_cstr`) | 1 | **now** |
| Passes and helpers of section U | 73 | with the passes |
| A | 14 | after A |
| D 6, G 6, V 5, B 4, E 4, Q 4, R 4, M 3, I 1, O 1 | 38 | after that section |
| Virtual, but in the function list | 8 | as the virtual ones |
| Callbacks that other code registers | 3 | stay |
| Game logic outside | 9 | stay |
| A setting, no game function | 2 | move to the system list |

**The 11 that lead back.** libs calls the game's function. A hook on that function calls libs again.
`pass_job_caller`, `vfx_draw_scene_method`, `pass_wet_mask`, `pass_skin_shading`, `pass_key_draw` (18 places), `desc_texture_slot_b`, `desc_texture_slot_c`,
`desc_register_texture`, `render_job_record`, `pass_occlusion_grid_gather`, `pass_sun_shadow`.
- `pass_sun_shadow` is called only while the check runs. It goes with the check.
- `render_job_record`: its hook also keeps `eng_jobs.c`'s job table. That must move or go first.
- `pass_occlusion_grid_gather`: the hook falls back to the game for unknown classes (`spine_depth_gather_is_translated`).
- `gsys_vfx_compute` is hooked too, but the hook runs the game's function. It is not one of them.

**Small ones.** 50 of the 159 have fewer than 70 instructions. Good and easy ones: `reflection_view_end`, `object3100_view_end`, `view_item_object90_end` and
`post60_view_end` only free textures; `gbuffer_bind`, `scene_cull_gate`, `pass_extra_depth`, `pass_depth_grid_late` and `post_pass_at` mostly call functions that are ours.

**Game logic outside (stay):** `game_data_bool`, `wm_global_param`, `grass_cut_owner_tell`, `actor_model_list`, `light_actor_restart`, `map_frame_hook` and the three
`resource_handle_*`. The map hook draws, so it is also listed as work in remaining-calls.md.

**62 virtual functions.** Which class each call can reach was looked up in the game's image. Results in section 3.

**41 of the system list:** 11 system functions (locks, waits, threads), 11 of our renderer, 10 settings: these stay. 7 are our own patches' code
(`dta_free`, `dta_alloc_at`, `job_work_place` and others): they can be called directly once that code is in libs. 2 go with the check.

## 3. The trees: who makes the objects, and who plugs in

**How it was found.** 19,109 runs of code pointers were read from the image. Two tables that share functions are one family. Functions that name a table's address are
its constructors. A table outside a tree's range that holds the tree's functions is an **outside class**.
**Blind spots:** a class that overrides everything shares nothing, and would not be seen. Calls from game code through a table were not traced.

| Tree | Verdict | After |
|---|---|---|
| nn::vfx and gsys Vfx | plain C++, if section G takes the two factories | G |
| agl blocks, targets, queries | plain C++; objects the game makes keep one table it can call | L for blocks, H for queries, N for targets |
| agl layers | **with a table the game can call** | A |
| gsys models | **with a table the game can call** | I |
| gsys env (lights, fog, weather) | **with a table the game can call** | D |
| gsys foliage | plain C++ inside; its one stub model needs a table | E |
| tera | plain C++ | F |
| ui2d | plain C++ for panes; **with a table** for three hooks of the game's UI | T |
| g3d | plain C++ (no shim in libs; not linked; the game's tables not searched) | I |
| sead projections and cameras | plain C++ values; stay where the game keeps its own | D |
| sead heaps, delegates, parameter casts | **must stay named calls** | never, or at the end |
| game_\* | **must stay named calls** into game objects | – |

**The effects (nn::vfx, gsys Vfx).** Counted only; the class list is another agent's.
- Proved: 91 tables lie in Vfx3's own range and 26 in the game's. The 26 are the engine's extra parts (renderers, resources, modules) and are outside Vfx3.
- Proved: they are made by three factories: `f_8087d0b0` (Vfx3's resources), `f_8087cbf0` and `f_8087d550` (the extra ones). The first two are reached through pointers in tables.
- Proved: the six resource classes that libs tests for exist, and three more it does not name (0x84b3c458, 0x84b3cd80, 0x84b3e3b0). It treats them as "Other: draws nothing". Not
  checked here whether they draw.
- Constructors: none is ours. They are in section G's area. Assumed, as nvn-ownership.md lists only functions that call NVN.
- **The module links the game-object twin every time.** The clean `Draw`, `SetupDraw`, `DrawMethod`, `BuildDrawList`, `WriteGpuData` and `DispatchCompute` are not in it.

**agl.** Proved in the image:

| Class | Tables | Made by |
|---|---|---|
| Uniform block | 1 (0x84c201c0) | 29 functions or more, game code among them (models, blocks: sections L, I) |
| Storage block | 2 (0x84c1aab0, 0x84c52418) | 13 and 9 functions or more. They differ in two slots libs does not call. The second is outside agl |
| Color target, depth target | 1 each (0x84c1fff0, 0x84c20020) | many passes, on the stack; several are ours |
| Render buffer | 2 (0x84c1ff98, 0x84c1ff40) with the same begin and end | 133 functions; the second in `f_80ec7b30` |
| The window's buffer | 0x84c17078, other begin and end | `f_8348fcc0` (section Y) |
| Viewport, draw holder | 1 each (0x84baa208, 0x84c1aa38), and the holder's base | many passes, on the stack |
| Occlusion query | 4 (0x84c22b88, be8, c68, cc8) | agl and gsys code only (`f_80c4d990` to `f_80c4dd60`) |
| Layer job | 1 (0x84c227d0) | `f_80c533b0` |
| Layer | 4 seen (two of them only in part): agl's, one more of agl, the 3D layer 0x84c2b9f0, and **the game's 0x84ba9c48** (`layer_base_create`, from `layer_2d_create`) | the last is outside: **the table must stay** |

So `block_bind_stage`, `block_alignment`, `storage_block_barrier`, `storage_block_flush` and `render_target_update` test for classes, and every known class passes
the test. Their last branch (the call into the game) is then dead code. `depth_target_changed` has the same single class; libs has the code in `agl_TextureSampling.cpp`.
A hidden class is possible, see above. A fatal message instead of the call would show one.
Layers also call items: those are delegates of game code and stay.

**gsys models.**
- Model unit: 3 tables. gsys' 0x84c28cc8; **two outside:** 0x84b41960 (`f_80df0000`, from `cull_gpu_objects_create`) and 0x84c772e0 (`f_809dc6a0`, the engine's module
  framework). They change 2 and 4 of 102 functions. The main class's own constructors (`model_unit_construct`, `f_8051b820`, ...) are called by actor code.
- Stub models (no real model): 8 tables. One base in gsys and 7 derived; 5 outside gsys' range (0x84b44a90, 0x84bab5c0, 0x84bab8e0, 0x84c78b50, 0x84c78e70). Each changes 3 to 5 functions.
- Shape items: 4 classes, all gsys. libs knows all four draws. The fallback is still used: `occl_grid_item_callback` goes through it (remaining-calls.md).
- Game code calls the 102 functions (models.md: 30 of them inlined in 139 places). Not repeated here. So: plain C++ inside, a table outside.

**gsys env.** The environment objects' base (function `f_8355c340`) is in 17 tables, its neighbor `f_8355c4a0` in 20. **Six of them are in the game's range** (0x84bab0c8, 168, 208, 2a8, 348
and 0x84bac550; `gfx_param_nodes_ctor`, `cubemap_unit_pool_init`). libs' `env_object_cast` and `env_object_block_data` reach them. No constructor is ours.

**gsys foliage.** 16 kinds of object (0x84b41da8 to 0x84b424b0) and a base, all made from `cull_gpu_objects_create`. Outside classes: none found. The "dispatch" function is the
same empty one in all 17. "Is ready" is the shared one in 8 of 16. Constructors are in section E's load, not ours yet.

**tera.** One drawable (0x84bfbd20, `f_80cefb20`); a sibling (0x84c78048) shares two small functions. Resources are made by `tera_resource_create` and the loaders (section F). Outside classes: none
found by name. 21 tables hold a function with a tera label; unlabelled ones were not searched.

**ui2d.** 28 tables in the library's range. 8 of them are set in one function, `ui_pane_build` 0x81549620: the panes (assumed from its name). Outside: one drawer 0x84c41a60, made inside `f_802f3ae0` (the cut of section T), and
0x84c41fb0 and 0x84c945a0, made by `f_80f6a3b0`. **No game subclass of a pane was found.** The layout class above it (0x84c41970, 0x84c419b8) is the game's and stays.

**sead.** Four projection classes (0x84c18c70, cf0, d70, df0) and two look-at cameras were found; constructors are passes and view code. No outside class found. Heaps and delegates: every module of the game has its own.

## 4. Twins

| Twin | Clean version | Version for game objects | Linked |
|---|---|---|---|
| Effects: 16 rows | virtual methods in `vfx_*.cpp` | `*Engine*` names, `EngineDispatch`, two `MeshPrimitive::` calls around the table | the game-object one |
| Recording of shape lists | `gsys_JobRecord.cpp` | `gsys_RenderJob.cpp` | RenderJob is; whether JobRecord's parts are used was not worked out |
| Block binds | `BindBlockAt` (`agl_BlockBind.cpp`) | `BindBlockStage` (`agl_DrawRecord.cpp`): the same test | both |
| Texture view registration | `agl::RegisterTextureView` | `gsys::TextureViewManager::RegisterView`, through three hooked game functions | both |
| `Ask...` functions (4) | the virtual method | `AskAlignment`, `AskCpuRead`, `AskWriteElement`, `AskWorldMatrix` | the Ask one |
| One object, two names | `agl::DrawHolder`, `agl::RenderManager` | `agl::JobHolder`, `gsys::TextureViewManager` | both |

The unlinked rest of libs (229 files) is mostly not a twin: it is code for sections not wired in yet.

## 5. Leftovers of the switch and the check

Counts only; another task removes them. Each number is a line (`!api`) or a mention.

| File | `!api` | `guest_orig` | `spine_check` |
|---|---|---|---|
| frame_spine.c | 79 | 133 | 98 |
| frame_spine_draw.c | 74 | 107 | 75 |
| frame_spine_blocks.c | 22 | 42 | 64 |
| frame_spine_read.c | 5 | 10 | 36 |
| frame_spine_foliage.c | 1 | 2 | 29 |
| eng_jobs.c | – | 3 | 8 |
| spine_check.c and .h | – | 4 | 56 |
| cull_lists.c, list_kinds.c, oot_probes.c | – | 1 | 8 |

In libs the check has two lines: `gsys_Layer3DOpaqueXlu.cpp` (`is_checking`) and `gsys_MaterialBind.cpp` (`check_shape`).

## 6. Cleanups, best first

Size is the work: **S** hours, **M** a day or two, **L** more. These are guesses.

**Now, without any port**

| # | Cleanup | Removes | Size |
|---|---|---|---|
| 1 | Call our own functions, not the game's that are hooked: 8 of the 11 at once (all but `render_job_record`, `pass_occlusion_grid_gather`, `pass_sun_shadow`) | 8 call list entries, about 30 places, a trip through the game each call | S |
| 2 | One `record::EndBuffer`, in place of its copies | 13 copies of the same 6 lines, 13 slot lookups | S |
| 3 | `TextureViewManager::RegisterView` → `agl::RegisterTextureView` | 3 entries of list 1, 7 stand-ins, a struct declared twice | S |
| 4 | Give `Viewport` (and the local buffers and targets) a set-up function that writes the table | 38 writes of a table, 28 of them the viewport's | S |
| 5 | Weak functions: make the 4 linked ones normal, delete the other bodies in linked files | 54 weak functions | S to M: libs' unit tests may need some bodies (not checked) |
| 6 | Dead last branches of block, target and foliage tests → fatal | 7 virtual entries, 9 lookups and their tests (if no hidden class exists) | S |
| 7 | Structs declared twice: one header each for `World`, `SystemTextures`, `PipelineList`, `GraphicsDevice`, `FrameTimer`, `LayerRenderer`, `SystemPrograms` | 25 places, 7 names | M |
| 8 | `util_hash_murmur64a_cstr` → `CalcResourceNameHash` (libs has the same function) | 1 entry; links one small file | S |
| 9 | Move the 38 stand-ins of hrhost beside their classes, and the 8 virtual and 2 settings entries into the right list | order only | M |
| 10 | Port the tiny functions that only free a texture or call ours (section 2) | about 10 entries | S |
| 11 | The 7 system entries that are our own patches' code (`dta_free` and others): direct calls | 7 entries | M |

After 1 comes `render_job_record` (move the job table first) and `pass_occlusion_grid_gather` (list the classes first).

**After a section**

| After | What goes | Size |
|---|---|---|
| G | 16 twins, 16 type tests, 11 virtual entries, 6 functions: the whole `*Engine*` set | L |
| A | 14 functions, the layer job, the target stack; layers keep a table the game can call | M |
| passes (U) | 73 functions, mostly small ones | L, in many small steps |
| I | shape items and the model draws; model units keep a table (102 functions) | L |
| D | environment tests, cameras, projections; the six outside classes keep a table | M |
| H | the query classes: 4 virtual entries and their tests | S |
| E | the foliage objects | M |
| L, N | `Ask...`, blocks and targets as plain classes, if the game's 214 callers use ours | M |
| F, T, W | nothing to remove if wired as plain C++ | – |

**At the end**

- Casts to game parameter classes (45 type object rows): they go only if game objects reach libs as plain values.
- Delegates and listeners (14 virtual entries and 3 functions): they go when nobody else registers one. Not planned.
- `GetVirtual`, `IsEngineObject` and the call list itself.

## 7. What was not determined

- Game calls **into** our objects through a table: not traced for any tree. Constructors and outside classes were.
- Whether any of the branches called "dead" ever runs: nothing was run.
- Constructors are given as functions that name a table's address. Inlined copies and base class steps are among them.
- Which of the 35 "declared twice" places are truly the same object (cameras, NVN view wrappers, `BlendState` of two libraries and others).
- Who registers the listeners and delegates.
- Whether a profiler is ever set (`pProfiler`). If not, its three entries can go now.
- Objects reached only by fields (no table) with a wrong owner: not searched.
