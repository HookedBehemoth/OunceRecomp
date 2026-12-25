# Virtual calls while a frame is drawn

A **virtual call** goes through a table of functions that the game stored in an object. Our code asks the table which
function to run (a `GUEST_VIRTUAL` or `GUEST_CODE` declaration, [the typed boundary](../../boundary.md); each call is
counted under its name by `libs/src/guest/guest_CallCounts.cpp`). This page lists the calls below the frame's draw entries that are
left, and what each needs.

- Every place is in [draw-virtuals.tsv](draw-virtuals.tsv), at its place now. Counts and classes are from `526ab61ce`.
- **Counts per frame** are "Deku Tree / Hyrule Field", from the `call back` lines of two logs of 2026-12-03 (runs `l88_dk`, `l88_hf`).
  "0" means the log does not list the call.
- **Classes** come from the game's image: the tables of functions in it that share functions with a class's known table.
  A class that overrides every function was not seen.
- Left out: effect set-ups and heaps (`vfx_EngineHeap.cpp`, `vfx_ResourceFile.cpp`), resolution, display settings, glyph
  textures, the display frame's listeners (`agl_DisplayFrame.cpp`). They do not draw.
- Where libs knows every class, it now compares the table's code address and ends the game with `engine::Fatal` for any
  other class (blocks, targets, layer jobs, shape items, model items, occlusion queries, environment
  objects' casts, cube face cameras). A hidden class would show there.

## What is left

| Rank | What | Per frame | Missing | What to do |
|---|---|---|---|---|
| 2 | **Is a function object on?** `engine::IsBound` tests the table for the known empty kinds. Left: `cube_filter_curve_is_on` | few | 0 | Find its empty table |
| 9 | **Water matrix** | 0 / 2 | 0 | libs has `GetWorldMatrix`: a direct call after section Q |
| 10 | **Environment objects' block data** | 4 / 2 | 6 | Two codes can be called: 0x83546500 (6) and a pure one. A direct call for the local light |
| 12 | Calls that stay: registered callbacks, layer items, work items, parameter casts | about 280 / 215 | – | Game logic or unknown code behind them |
| 13 | **Profiler, SMAA output** | 1 / 1 each | 182 and 315 | The profiler with section C; the SMAA output stays a delegate |
| 14 | Not searched: decal items, cube targets, the cube filter's curve, shadow entries | under 2 | ? | Find the classes first |
| G | **Effects**: function pointers the game hands over (draw key, sort, pass draw, bind) | 81 / 104 | – | They stay pointers |
| T | Fonts and panes of the 2D interface | not listed | ? | With the 2D interface |

A profiler **is** set: `profiler_end` runs once a frame.

## Who vanishes when libs makes the class

| Goes completely | Keeps a table the game can call | Stays |
|---|---|---|
| Water models, the curves, decal items, cube targets | Layers, environment objects, 3 hooks of the 2D interface | Registered callbacks, parameter casts, work items until section D, function pointers that the game hands to effects (draw order, sort, pass), the profiler until section C |

## Not determined

- Which of the several codes of `work_item_camera` (5) and `delegate_invoke` (8 and 9) did how much.
- The classes of water models, fonts, pane contents and the rank 14 rows. One code was seen for water models.
