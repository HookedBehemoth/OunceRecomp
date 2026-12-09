# The hooks, and where a higher hook is better

A **hook** is our patch that runs in place of a game function and calls libs (`PATCH_FUNC` in
`games/oot/patches/frame_spine*.c`, `ui_spine.c`, `pools.c`; each calls an entry of `hrhost/hr_host.h`). This page asks of
each hook: would a hook one or more levels above replace several hooks with one?

- Every hook that was analysed and is still there is in [hooks.tsv](hooks.tsv): 143 rows, with its game function, its callers
  and the result. The column `hook` is the patch's place now; the other columns (callers, reads, lines) are from `526ab61ce`.
- Not in the table: the hooks added since, in `frame_submit.c` (section A), `terrain_spine.c`, the effect hooks in
  `frame_spine.c` and the block hooks in `frame_spine_blocks.c` (`blocks_*`).
- **Live caller**: a game function that can still run. It is live if a table or a variable points to it, if code takes its
  address, if libs calls it, or if another live function calls it. A function we hook ends the search, because its own body
  does not run. "Live" is on the safe side: many of these functions never run in a normal game.
- **Blind spot:** a hook in the middle of a function is not seen. The frame's job loop (`job_scheduler`) has one that skips
  its drawing parts, so its drawing calls look live but are not.

## Result

| Group | Hooks | Result |
|---|---|---|
| 1. The pipeline's listener | 1 | `scene_listener_draw`: goes when libs' `Send` knows the callback's code |
| 2. View block update | 13 | **one hook function**, but 7 copies in the game (below) |
| 2b. Other block writers | 4 | partly with 2 |
| 3. Environment update | 7 | **one hook** at `scene_env_procedural_update`; large code missing |
| 4. Layers | 6 | 2 more may go (below) |
| 5. Anti-aliasing | 1 | `ndsr_layer_draw`, in place of `pass_smaa_edge` and `pass_smaa_output` |
| 7. Resolution | 5 | 2 of 5 are inside another hook |
| 8. Jobs and readings | 4 | stay |
| 9. Drawing helpers | 62 | stay until the leftover draws are ported |
| 10. Passes with one or two game callers | 9 | `pass_xlu_zprepass` goes next (below) |
| Effects | 3 | with section G |
| 2D interface | 15 | stay at this level |
| Called through a table or registered | 6 | stay |
| Memory pools | 1 | stay: the memory level |
| In the middle of a function | 6 | 3 go when the job loop is ours |

## What is left of the steps

- `pass_xlu_zprepass` has one caller in the game, the pipeline's own items. When libs draws those items, the hook goes.
- `layer_list_record_post`, `layer_item_step` and the layer job (`job_scheduler_sibling`) have callers only in the two job
  loops. `job_scheduler` skips them already; `job_scheduler_virtual` was never called in two scenes
  ([frame-spine](frame-spine.md)). If it is never called, 2 more hooks go.
- Small functions not ported yet:

| Function in the middle | Size | Hook that goes |
|---|---|---|
| `linear_depth_steps` | 389 | `pass_nld_levels`, `pass_nld_level` |
| `color_copy_` texture part, first, middle | 410 | with `pass_fog_half_depth` (834): `pass_key` |
| `post_pass_at`, `pass_gbuffer_blend`, `pass_before_xlu`, `pass_silhouette` | 142 | most callers of `pass_jobs` |

**View block update.** One function of the engine exists 7 times in the game, because the compiler copied it: `f_80074b60` (912), `dynres_ratio_listener` (800), `dynres_update` (940),
`dynres_a` (1,255), `lyr_hook_30_gpu_timing` (1,049), `dynres_state_forward` (1,048), and parts of it in `f_831f25a0` (386) and `env_blocks_view_bind` (334). **13 hooks and 38 memory reads** become
one libs function and up to 8 hooks.
- Missing: about 4,400 instructions in 18 functions below it, the largest `f_8002b300` (1,026), `f_80356530` (714) and `f_80357ec0` (595), plus the function's own body.
- Which copies run was not measured. That is the first step: if one or two run, this is the best next step.
- Why not higher: the callers (`draw_queues_build` and game listeners) build the cull queues. That is section H.

**Environment update.** Hook `scene_env_procedural_update` (5,131): 6 of the 7 hooks go. libs has a port of it in
`gsys_Env.cpp` (`gsys_Env.h`, "The environment update"). Missing below it: `light_local_shadow_update` (2,691),
`sun_shadow_split_update` (680), height map parameters (778) and small ones. It has 62 virtual calls into game parameter
objects: those stay.

**Resolution.** `resolution_update` (0x80825aa0) and `resolution_restart` (0x831f41d0) have no live caller but the hooked
`scene_update` (0x831f3200), so they can go. `scene_update` and `display_update` stay: they are called from the game's
update, and read the most game memory of all hooks (10 and 9 reads). Named structs would help there, not a higher hook.

## Where a higher hook is not possible now

| Hooks | Why |
|---|---|
| Drawing helpers (62) | The 50 most used had **1,078 live callers** in the game. Most others are optional filters, debug draws or set-ups. Each needs its leftover callers first |
| `pass_draw_inline` | `pass_local_shadow` (5,961) has its own copies of 14 hooks' work |
| Textures and samplers (about 20 of the helpers) | The level of the texture registry. Higher is every user of a texture |
| 2D interface | Its callers are the game's layout and text update, which no port covers. `ui_glyphs_*` could become one at `ui_text_glyphs_rebuild` (524 instructions, 34 functions called): not worth it |
| Readings of GPU results | The game logic waits for the answers. The hook is at the answer already |
| Memory pools, buffers | The lowest level on purpose |
| `material_bind`, `env_block_write` | Copies of the shape draw outside `render_job_record` still call them |

## Not determined

- Which of the live callers really run. A count per caller in one run would settle the layers and the view block update.
- Calls by code addresses that are computed, not stored or taken in one step.
- The instructions "missing" are the called functions' own sizes; what those call was not added.
