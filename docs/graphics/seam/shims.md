# Shims in libs, and when each can go

A **shim** is code in libs that exists only because the game made an object, not our code. Example: libs looks up a function's
address in a game object's table and calls it, instead of writing `object.Draw()`.

- Made from the code at `8322f519e`; at the trim, the rows whose code is gone were dropped and the places of the others
  were moved to where the code is now. Nothing was built or run.
- **Every place is in [shims.tsv](shims.tsv)**: kind, tree, file and line, name, section, when it can go, a note. 396 rows.
- **Sections A to Y** are those of [nvn-ownership.md](nvn-ownership.md). "passes" = drawing passes. Places get their section
  from their file name. Game functions get it from their own name.
- **A table** is a class's list of virtual functions (vtable). **A hook** is our patch that runs in place of a game function.
  **A cast** asks an object whether it is of some class.
- "Call list" in the kinds is what libs still calls in the game: the `GAME_FN` lines of
  `games/oot/patches/image_symbols.h` and `libs/include/engine/engine_CallList.h` (functions), the names given to
  `engine::CallVirtual` (virtual functions), and the executable's functions in `hrhost/hr_host.h`
  (`HR_HOST_EXE_IMPORTS`, system).
- Most trees can become plain C++. Three need a table the game can call: layers, models and the environment. The 2D user
  interface needs one only at its edge.

## Totals

| Kind | Places | Can go |
|---|---|---|
| 1. Slot lookups in a game table | 35 | most stay: parameter casts, delegates, listeners; the rest after U, D or Q |
| 2. Type tests: class or code compared | 39 | with their slot lookup, or when the class is ours |
| 2. A game table written into an object of ours | 8 | when no game code sees the object |
| 2. Type objects for a cast of a game object | 44 | stay |
| 3. Call list: functions | 94 | 50 with the passes, the rest after a section; 8 stay (game logic) |
| 3. Call list: virtual functions | 20 | see [draw-virtuals](draw-virtuals.md) |
| 3. Call list: system | 16 | stay: settings, waits and the worker index |
| 4. Twins | 10 | after their section |
| 5. Declared twice (20 names) | 60 | now: one header each (not compared yet whether all are the same object) |
| 5. Table field in a struct | 43 | with the class |
| 5. Weak functions | 16 | when their file is linked |
| 5. Stand-ins in hrhost | 11 | a move beside their class, not a removal |

Rows of kinds 1 and 2 often belong to one place in the code: a lookup and a compare. Casts between struct types
(`reinterpret_cast`) and filler fields (`reserved`, `unk`, `pad` arrays) are not rows; many of the fillers are honest
unknown data.

Where every class of the image is known, libs compares the table's code and ends with `engine::Fatal` for any other
(blocks, targets, layer jobs, shape items, model items, occlusion queries, environment objects, cube face cameras). A hidden
class (see below) would show there.

## The call list's functions

- **Lead back to our own code through a hook:** `render_job_record` (its hook, `eng_jobs.c`, also keeps the job table) and
  `pass_occlusion_grid_gather` (the hook falls back to the game for classes libs does not know). `gsys_vfx_compute` is called
  too.
- **Small ones** that only free textures or call ours: `reflection_view_end`, `object3100_view_end`, `view_item_object90_end`,
  `post60_view_end`. Good first ports.
- **Game logic outside (stay):** `game_data_bool`, `wm_global_param`, `grass_cut_owner_tell`, `actor_model_list`,
  `light_actor_restart` and the three `resource_handle_*`.

## The trees: who makes the objects, and who plugs in

**How it was found.** 19,109 runs of code pointers were read from the image. Two tables that share functions are one family.
Functions that name a table's address are its constructors. A table outside a tree's range that holds the tree's functions is
an **outside class**. **Blind spots:** a class that overrides everything shares nothing, and would not be seen. Calls from
game code through a table were not traced.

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
| g3d | plain C++ (the game's tables not searched) | I |
| sead projections and cameras | plain C++ values; stay where the game keeps its own | D |
| sead heaps, delegates, parameter casts | **must stay named calls** | never, or at the end |
| game_\* | **must stay named calls** into game objects | – |

**The effects (nn::vfx, gsys Vfx).** 91 tables lie in Vfx3's own range and 26 in the game's: the engine's extra parts
(renderers, resources, modules), outside Vfx3. They are made by three factories: `f_8087d0b0` (Vfx3's resources),
`f_8087cbf0` and `f_8087d550` (the extra ones); the first two are reached through pointers in tables. Besides the six
resource classes libs names, three more exist (0x84b3c458, 0x84b3cd80, 0x84b3e3b0); whether they draw was not checked.

**agl.** In the image:

| Class | Tables | Made by |
|---|---|---|
| Uniform block | 1 (0x84c201c0) | 29 functions or more, game code among them (models, blocks: sections L, I) |
| Storage block | 2 (0x84c1aab0, 0x84c52418) | 13 and 9 functions or more. They differ in two slots libs does not call. The second is outside agl |
| Color target, depth target | 1 each (0x84c1fff0, 0x84c20020) | many passes, on the stack |
| Render buffer | 2 (0x84c1ff98, 0x84c1ff40) with the same begin and end | 133 functions; the second in `f_80ec7b30` |
| The window's buffer | 0x84c17078, other begin and end | `f_8348fcc0` (section Y) |
| Viewport, draw holder | 1 each (0x84baa208, 0x84c1aa38), and the holder's base | many passes, on the stack |
| Occlusion query | 4 (0x84c22b88, be8, c68, cc8) | agl and gsys code only (`f_80c4d990` to `f_80c4dd60`) |
| Layer job | 1 (0x84c227d0) | `f_80c533b0` |
| Layer | 4 seen (two of them only in part): agl's, one more of agl, the 3D layer 0x84c2b9f0, and **the game's 0x84ba9c48** (`layer_base_create`, from `layer_2d_create`) | the last is outside: **the table must stay** |

Layers also call items: those are delegates of game code and stay.

**gsys models.**
- Model unit: 3 tables. gsys' 0x84c28cc8; **two outside:** 0x84b41960 (`f_80df0000`, from `cull_gpu_objects_create`) and
  0x84c772e0 (`f_809dc6a0`, the engine's module framework). They change 2 and 4 of 102 functions. The main class's own
  constructors (`model_unit_construct`, `f_8051b820`, ...) are called by actor code.
- Stub models (no real model): 8 tables. One base in gsys and 7 derived; 5 outside gsys' range (0x84b44a90, 0x84bab5c0,
  0x84bab8e0, 0x84c78b50, 0x84c78e70). Each changes 3 to 5 functions.
- Shape items: 4 classes, all gsys. libs knows all four draws.
- Game code calls the 102 functions ([models](models.md): 30 of them inlined in 139 places). So: plain C++ inside, a table outside.

**gsys env.** The environment objects' base (function `f_8355c340`) is in 17 tables, its neighbour `f_8355c4a0` in 20. **Six
of them are in the game's range** (0x84bab0c8, 168, 208, 2a8, 348 and 0x84bac550; `gfx_param_nodes_ctor`,
`cubemap_unit_pool_init`). No constructor is ours.

**gsys foliage.** 16 kinds of object (0x84b41da8 to 0x84b424b0) and a base, all made from `cull_gpu_objects_create`. Outside
classes: none found. The "dispatch" function is the same empty one in all 17. "Is ready" is the shared one in 8 of 16.
Constructors are in section E's load, not ours yet.

**tera.** One drawable (0x84bfbd20, `f_80cefb20`); a sibling (0x84c78048) shares two small functions. Resources are made by
`tera_resource_create` and the loaders (section F). Outside classes: none found by name. 21 tables hold a function with a
tera label; unlabelled ones were not searched.

**ui2d.** 28 tables in the library's range. 8 of them are set in one function, `ui_pane_build` 0x81549620: the panes (guess
from its name). Outside: one drawer 0x84c41a60, made inside `f_802f3ae0` (the cut of section T), and 0x84c41fb0 and
0x84c945a0, made by `f_80f6a3b0`. **No game subclass of a pane was found.** The layout class above it (0x84c41970,
0x84c419b8) is the game's and stays.

**sead.** Four projection classes (0x84c18c70, cf0, d70, df0) and two look-at cameras were found; constructors are passes and
view code. No outside class found. Heaps and delegates: every module of the game has its own.

## Twins

| Twin | Clean version | Version for game objects |
|---|---|---|
| Effects' GPU data | `Emitter::WriteGpuData`, `EmitterSet::WriteGpuData` | `WriteEngineGpuData` |
| Recording of shape lists | `gsys_JobRecord.cpp` | `gsys_RenderJob.cpp` |
| Block binds | `BindBlockAt` (`agl_BlockBind.cpp`) | `BindBlockStage` (`agl_DrawRecord.cpp`): the same test |
| Texture view registration | `agl::RegisterTextureView` | `gsys::TextureViewManager::RegisterView`, through hooked game functions |
| `Ask...` functions (3) | the virtual method | `AskAlignment`, `AskCpuRead`, `AskWorldMatrix` |
| One object, two names | `agl::DrawHolder`, `agl::RenderManager` | `agl::JobHolder`, `gsys::TextureViewManager` |

## Cleanups that need no port

| Cleanup | Removes |
|---|---|
| `TextureViewManager::RegisterView` → `agl::RegisterTextureView` | a twin, a struct declared twice |
| One `BindBlockAt` in place of `BindBlockStage` | a twin |
| Structs declared twice: one header each for `World`, `SystemTextures`, `PipelineList`, `GraphicsDevice`, `FrameTimer`, `LayerRenderer`, `SystemPrograms` and the others in the table | 60 places, 20 names |
| Move the 11 stand-ins of hrhost beside their classes | order only |
| Port the small functions that only free a texture (above) | 4 game calls |
| `render_job_record`: move `eng_jobs.c`'s job table into libs, then call ours | one game call and a trip through a hook |

After a section: G takes the effects' twins and type tests; A the layers (they keep a table the game can call); the passes (U)
50 game calls, mostly small ones; I the model draws (model units keep a table); D the environment tests, cameras and
projections (the six outside classes keep a table); H the query classes; E the foliage objects; L and N blocks and targets as
plain classes, if the game's callers use ours.

At the end: casts to game parameter classes (they go only if game objects reach libs as plain values); delegates and
listeners (when nobody else registers one; not planned); `GetVirtual`, `IsEngineObject` and the call list itself.

## What was not determined

- Game calls **into** our objects through a table: not traced for any tree. Constructors and outside classes were.
- Whether any of the branches that now end in `engine::Fatal` is ever reached by a hidden class.
- Constructors are given as functions that name a table's address. Inlined copies and base class steps are among them.
- Which of the "declared twice" places are truly the same object (cameras, NVN view wrappers, `BlendState` of two
  libraries and others).
- Who registers the listeners and delegates.
- Objects reached only by fields (no table) with a wrong owner: not searched.
