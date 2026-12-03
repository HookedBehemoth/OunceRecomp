# Virtual calls while a frame is drawn

A **virtual call** goes through a table of functions that the game stored in an object. Our code asks the table which
function to run. This page lists these calls below the frame's draw entries: which can become a plain call of our code, and
how hard that is.

- **Read only**, at `526ab61ce`. Nothing was built or run. Every place is in [draw-virtuals.tsv](draw-virtuals.tsv): 123 places, 74 kinds.
- **Counts per frame** are "Deku Tree / Hyrule Field", from the `call back` lines of two logs of 2026-12-03 (runs `l88_dk`, `l88_hf`). "0" means the
  log does not list the call. The log cannot say which code was called: its addresses belong to a build that was replaced.
- **Classes** come from the game's image, by the method of [shims.md](shims.md). Its blind spot holds here too: a class that overrides every function was not seen.
- Left out: effect set-ups (`vfx_EngineVirtuals`), resolution, display settings, glyph textures, heaps. They do not draw.

## Result

| Total per frame | Deku Tree | Hyrule Field |
|---|---|---|
| All virtual calls | about 780 | about 1,170 |
| Of them "is this function object empty?" (rank 2) | 273 | 495 |
| Of them calls of a function object (stay) | 252 | 187 |
| Of them effects (section G) | 133 | 320 |
| The rest | about 120 | about 170 |

**Three things are the main work:**
1. The "is it empty?" question needs no call at all (rank 2).
2. Effects go with section G.
3. The rest is mostly one or two small functions each.

## Best first

"Missing" is instructions of game code that libs does not have yet.

| Rank | What | Per frame | Missing | What to do |
|---|---|---|---|---|
| 1 | **The pipeline's listener.** One class, one table (0x84c847f0). 5 of its functions are libs' `PipelineListener::Send`: libs calls the table, our hook catches it, libs runs again | 25 / 25 | 163 (3 small functions) | Call `Send` directly. 5 virtual entries and **5 hooks** go |
| 2 | **Is a function object empty?** The empty class is one table (0x84c2a0c8); its function returns 0. Three names in the address list (`pNoShapeDraw`, `pEmptyShapeDelegateVtable`, `pEmptyDelegateVirtuals`) are this same table | 273 / 495 | 0 | Compare the table's address. Assumed: every other class answers 1. One name in place of three |
| 3 | **A model's shape count.** 2 functions, each reads one field | 11 / 15 | 0 | Read the field, by the known code |
| 4 | **Lens flare draw.** 4 tables, one function, ours and hooked | 0 / 0 | 0 | Direct call. The hook goes |
| 5 | **Render buffer begin and end.** 2 functions each; the second is the window's | 4 / 4.75 | 26 | Switch of two. On `wt/shims-now`, "end" is one helper already |
| 6 | **Layers.** 3 tables. 8 of 13 slots have one function for all. The pre-draw leads back through our hook | 6 / 6 | 7 | Direct calls; drop 8 last branches; the pre-draw's hook goes |
| 7 | **Projection values, look-at cameras** | 17 / 9 | 56 + 137 | Switch on 4 tables; libs has the sead classes |
| 8 | **Branches for classes that do not exist:** block bind, alignment, barrier, flush, target update, shape item draw, foliage dispatch. None is in either log | 0 / 1 | 2 | Delete them, or make them fatal. The one real call is `depth_target_changed`: libs has its code |
| 9 | **Model draws** (items without a shape), **water matrix**, **block shapes** | 18 / 57 | 189 | 10 tables, 7 functions known: three do nothing, one is ours, one (0x8067c110) draws the occlusion grid |
| 10 | **Environment objects:** the cast and the block data | 12 / 10 | 38 | Cast: compare with a list of 20 tables. Six are outside classes |
| 11 | **Foliage objects** (is it ready, update), **occlusion queries** | 24 / 24 | 261 and 228 | Port with sections E and H; the classes are known |
| 12 | Calls that stay: registered callbacks, layer items, work items, parameter casts | about 280 / 215 | – | Game logic or unknown code behind them |
| 13 | **Anti-aliasing output, GPU time stamps** | 3 / 3 | 315 and 182 | Hook higher (hooks.md, group 5); time stamps with section C |
| 14 | Not searched: decal items, cube targets, curves, shadow entries | under 2 | ? | Find the classes first |
| G | **Effects.** Renderers: 10 tables, 5 of them draw. Resources: 10 tables, 6 of them bind. Renderer modules: 3 tables found | 133 / 320 | 619 + 538 + 841 | Ours takes over the classes |
| T | Fonts and panes of the 2D interface | not listed | ? | With the 2D interface |

Two answers to open points of shims.md:
- A profiler **is** set: `profiler_end` runs once a frame.
- The seven "dead" branches ran in neither log. That is support, not proof: two scenes only.

## Who vanishes when libs makes the class

| Goes completely | Keeps a table the game can call | Stays |
|---|---|---|
| Listener, blocks, targets, render buffers, projections, look-at cameras for our own faces, queries, foliage objects, effect renderers, resources and modules, lens flares | Layers, shape items, models, environment objects, 3 hooks of the 2D interface | Registered callbacks, parameter casts, work items until section D, function pointers that the game hands to effects (draw order, sort, pass), profiler until section C |

## Not determined

- Which of the several codes of `work_item_camera` (5), `listener_draw` (4) and `delegate_invoke` (8 and 9) did how much.
- The classes of block shapes, water models, fonts, pane contents and the rank 14 rows. One code was seen for block shapes and water models.
- Whether the unmerged branches change counts: the plant draws' branch adds one hook on a function object (0x82c015e0) and 3 entries
  to the call list; the terrain branch had no commit yet.
