# The fixed-function state audit

This page compares the fixed-function state that the game sets through NVN with the state that hr draws with. For
each piece of state it gives:

- **Legacy:** where the legacy path (`renderer/`, `runtime/nvn_native.c`) takes the game's value.
- **hr:** what hr does.
- **HF:** whether the captured Hyrule Field frame sets a value other than the default, and which.
- **Verdict:** `same`, `differs`, `ignores` (hr leaves the game's value out), or `n/a` (the game never sets it).

The evidence is the HF run `verify_hf_probe_P1` at present 1500 (2555 draws, 8074 drawlog lines), its texture
dump, and the zoo's `--dump-draws` record of `hyrulefield_child`. The scripts are in `work/zoo/`: `state_stats.py`
(value counts per field), `state_pass.py` (state per pass), `state_who.py` (which draw carries a value),
`state_cmp.py` (the main pass per fragment program, game against hr), `sys_slots.py` (the system slots) and
`swz_sweep.py` / `swz_files.py` (the swizzles).

## Texture views

| State | Legacy | hr | HF | Verdict |
|---|---|---|---|---|
| Swizzle, file textures | `vk_pool.cpp` texture view: the view's swizzle over the texture's, through the store's channel map | `TexStore`: the prepared store's channel sources | 671 named textures, every game swizzle equal to the store's sources | same |
| Swizzle, system targets | as above | per slot in `Renderer` | The mask's (G, A, B, R) is in hr (`STOPGAP(shadow-mask-swizzle)`). `gsys_user2` (#1741, R16 array) binds view swizzle (R, R, R, 1): check that the captured texture's view carries it | same, one to check |
| Alpha of X formats | forced to ONE | per format | `gsys_color_buffer` R11G11B10F: alpha reads 1 | same after the fix below |
| Format | the texture's, or the view's | the store's, or the target's | Never reinterpreted (7562 bindings with a full view, 6674 without one) | same, except the scene colour (below) |
| Levels, layers | the view's range | whole image | Never a subset | same |

## Samplers

| State | Legacy | hr | HF | Verdict |
|---|---|---|---|---|
| Min / mag / mip filter | `vk_pool.cpp` `sampler_key` | material: the BFRES record; system: per slot | Material: same. `gsys_projection0/1`: min 3 (linear, mipmap nearest) against hr's mipmap linear | differs, fixed below |
| Wrap U / V / W | `sampler_key` | as above | Same on every slot compared (projection 0 REPEAT, projection 1 CLAMP_TO_EDGE, cascades CLAMP_TO_BORDER) | same |
| LOD clamp, LOD bias | `sampler_key` plus the user's bias | material: `STOPGAP` bias −0.5 | Material bias −0.5 matches | same |
| Anisotropy | `sampler_key`, capped by the setting | material: capped at 2 | 2 | same |
| Compare | `sampler_key` | the compare twin, always LEQUAL | The game uses LEQUAL only | ignores, no effect in HF |
| Border colour | custom colours become black | per slot | No custom border in HF. `gsys_gbuffer_shadow` border (0, 0, 0, 0): hr binds a neutral there | same |
| Reduction (min / max) | `sampler_key` | not supported | 0 (average) everywhere | ignores, no effect in HF |

## Blend and colour output

| State | Legacy | hr | HF | Verdict |
|---|---|---|---|---|
| Blend enable, colour equation | `set_dynamic`, per target | `fixed_state` off; on for `translucent` materials with a blend mode | 84 of 92 main-pass fragment programs match. Water programs 4618c6bb, 58df647b, 8303d631, eb9f0660 differ only in the equation with blend off | same for those |
| Blend on opaque materials | as the game sets it | opaque, EQUAL, no write | d938c0e6, e0079929 (eye inners of `Enemy_Guay`, `Npc_Hylia`; `ReductionCliff` `SoftEdge_RN1`, mode opaque, option `gsys_gbuffer_after_fx` 1): SRC_ALPHA / 1−SRC_ALPHA, depth write, LEQUAL. c14f6097: blend on | differs, rule to RE |
| Alpha equation, targets 1..7 | `set_dynamic` | as target 0 | Not in the records: the extended drawlog adds it | open |
| Blend constants | `set_blend_color` | per pass | Bloom upsample ONE / CONSTANT_COLOR (1, 1, 1, 1) matches. Env cube filter CONSTANT_ALPHA 0.2 (history) against hr's first-frame weight | same; cube by design |
| Write mask | `set_dynamic`, ANDed with the components the program writes | all components | Same per pass | same |
| Logic op | ignored | off | not set | n/a |
| Alpha test (`SetAlphaRef`, alpha func) | ignored | none | not set (programs discard) | n/a |
| Alpha to coverage | `set_dynamic` | off | Not in the records: the extended drawlog adds it | open |

## Depth and stencil

| State | Legacy | hr | HF | Verdict |
|---|---|---|---|---|
| Depth test, write, func | `set_dynamic` | per pass; model draws from render infos | Main pass: prepass LESS with write, colour EQUAL without write, as in the game. c06a1c7c (eye outers): the game writes depth, hr does not | same; c06a1c7c differs, rule to RE |
| Depth bias, its clamp | `set_polygon_offset_clamp`, `offset_en` | none | Not in the records: the extended drawlog adds it | open |
| Depth clamp | `set_depth_clamp` | off | Not in the records: the extended drawlog adds it | open |
| Depth bounds | ignored, logged once | none | not logged in the run | n/a |
| Depth mode | `depth_minus_w`: clip z −w..w converted in the last stage | the same conversion (`hr/translate.cpp`) | near = −w | same |
| Window origin | upper left | upper left, viewport flipped | upper left | same |
| Stencil | `set_dynamic`, `set_stencil` | off; tie mark only | stencil test 0 on every draw | same |

## Rasterizer and input assembly

| State | Legacy | hr | HF | Verdict |
|---|---|---|---|---|
| Cull | `set_dynamic` | model: `gsys_render_state_display_face` | Same per pass. The mask target's two local depth shadow draws (fs da501c0f, c04435cb: G\|B MIN, GEQUAL, front cull) are not drawn by hr | same; the two draws are missing work |
| Front face | `set_dynamic` | CCW | 1 on every draw | same |
| Polygon mode | `set_dynamic` | fill | fill on every draw | same |
| Line width | fixed 1, logged if not 1 | 1 | not logged | same |
| Rasterizer discard | `set_rasterizer_discard` | off | 0 on every draw | same |
| Topology, restart | `set_dynamic`, `set_primitive_restart` | triangle list, no restart | Not in the records: the extended drawlog adds them | open |
| Vertex strides, formats | the stream state | the BFRES buffers | Same mechanism (UINT fetch, conversion in the program) | same |
| Divisors | a divisor makes a stream instance rate | always per vertex | Not in the records: the extended drawlog adds them | open |
| Sample count | `set_dynamic` | 1 | 1 on every draw | same |
| Sample mask | all ones (`SetSampleMask` ignored) | all ones | not logged | same |
| Conservative raster | ignored | off | not set | n/a |

## Viewport, scissor, depth range

| State | Legacy | hr | HF | Verdict |
|---|---|---|---|---|
| Viewport | `set_dynamic`, y flipped | the whole target, flipped | equal to the target on every draw | same |
| Scissor | `set_dynamic` | the whole target | equal to the target on every draw | same |
| Depth range | `set_dynamic` | 0..1 | 0..1 on every draw | same |

## Clears and load / store ops

| State | Legacy | hr | HF | Verdict |
|---|---|---|---|---|
| Depth clears | the pass's load op with the clear value | load op clear, 1.0 | Every depth clear is 1.0 | same |
| Shadow mask clear | as above | (1, 1, 1, 1) | #4213 (1, 1, 1, 1) | same |
| Water targets | as above | the captured values (`a.clear`) | 5e4 on the front depth, 0 elsewhere | same |
| Scene colour | the game's load op | cleared to `TargetDesc::clear` (0.02, 0.02, 0.03, 1) | Not cleared: #4605 has no clear at p1500 (the sky covers every pixel) | differs, no effect where the sky draws |

## The scene colour format

The game's scene colour (#4605) is R11G11B10F (drawlog format 122) and its half-size copy `gsys_color_buffer`
(#4229, 960x540) is R11G11B10F with swizzle (R, G, B, 1). hr makes both, and `fog_src_`, as `TargetDesc::color`
(RGBA16F). Verdict: differs.

- **Fixed:** `gsys_color_buffer` (`half_`) is now R11G11B10F (`kHalfFormat`). The blit clamps negatives, quantizes to
  the format's mantissas and reads alpha 1.
- **Left:** the scene colour itself and `fog_src_`. The tie mark reads the colour target as RGBA16F words
  (`Renderer::make_tie_mark` checks it), so changing `TargetDesc::color` needs that reader changed first.

## Fixes made

| Fix | Files | Golden delta | Against the game (HF, pixels that changed) |
|---|---|---|---|
| `gsys_color_buffer` R11G11B10F | `hr/renderer.cpp` | `scene_zoo_static` 230049 px, `scene_hyrulefield_child` 42395 px, others 0 | `scene` 9270 px: mean \|d\| 0.4217 → 0.4172; `bloom_mask` 661 px: 0.0434 → 0.0427 |
| Projection samplers mipmap nearest (`STOPGAP(proj-sampler-filter)`) | `zoo/main.cpp`, `zoo-inputs.md` | `scene_hyrulefield_child` 46816 px with the first fix, `scene_hyrulefield_adult` 9779, `scene_kokiri_day` 7792, `scene_seed_kokiri_day` 10832 | `scene` 41080 px: 0.37425 → 0.37424; `bloom_mask` unchanged |

## Bindings that hr leaves neutral

These are bindings, not state, but the audit found them:

| Slot | Game | hr | Game draws |
|---|---|---|---|
| `gsys_depth_buffer` | #4179 D32F, nearest | depth 1 | 10 |
| `gsys_normal_modify` | #4218 480x270 RGBA8 | black | 783 |
| `gsys_gbuffer_material_id` | #579 512x512x64 RGB10A2, repeat | black | 590 |
| `gsys_gbuffer_shadow` | #604 RGBA16F, border (0, 0, 0, 0) | opaque black | 8 |
| `gsys_user0` | #459 256x256 RGBA16F | opaque black | 27 |
| `gsys_user5` | #4226 | opaque black | 6 |
| `gsys_static_depth_shadow` | #11 4x4 RGBA8 placeholder | depth 1 | — |
