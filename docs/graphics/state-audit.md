# The fixed-function state audit

This page compares the fixed-function state that the game sets through NVN with the state that hr draws with. For
each piece of state it gives:

- **Legacy:** where the legacy path (`renderer/`, `runtime/nvn_native.c`) takes the game's value.
- **hr:** what hr does.
- **HF:** whether the captured Hyrule Field frame sets a value other than the default, and which.
- **Verdict:** `same`, `differs`, `ignores` (hr leaves the game's value out), or `n/a` (the game never sets it).

The evidence is the HF run `verify_hf_probe_P1` at present 1500 (2555 draws, 8074 drawlog lines), its texture
dump, and the zoo's `--dump-draws` record of `hyrulefield_child`. The rows marked "(`verify_hf_state`)" come from a
second run with the same settings (`debug.drawlog=1500`, the HF sample overlay, seed 0x5eed, 2645 draws), in which the
drawlog also writes each draw's depth bias, depth clamp, alpha to coverage, topology, restart, stencil ops, every colour
target's enable, equation and write mask, and the divisors of the streams the program reads (`renderer/vk_draw.cpp`
`drawlog`). The scripts are in `work/zoo/`: `state_stats.py`
(value counts per field), `state_pass.py` (state per pass), `state_who.py` (which draw carries a value),
`state_cmp.py` (the main pass per fragment program, game against hr), `sys_slots.py` (the system slots) and
`swz_sweep.py` / `swz_files.py` (the swizzles).

## Texture views

| State | Legacy | hr | HF | Verdict |
|---|---|---|---|---|
| Swizzle, file textures | `vk_pool.cpp` texture view: the view's swizzle over the texture's, through the store's channel map | `TexStore`: the prepared store's channel sources | 671 named textures, every game swizzle equal to the store's sources | same |
| Swizzle, system targets | as above | per slot in `Renderer` | The mask's format and swizzle come from the env set's four `aglshpp` parameters (RGBA8 (G, A, B, R) in every env set; the in-game host: `STOPGAP(shadow-prepass-host)`). `gsys_user2` (#1741, R16 array) binds view swizzle (R, R, R, 1): check that the captured texture's view carries it | same, one to check |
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
| Alpha equation, targets 1..7 | `set_dynamic` | as target 0 | (`verify_hf_state`) The alpha equation differs from the colour one on 300 draws, for example SRC_ALPHA / 1−SRC_ALPHA with alpha ONE / ZERO or ZERO / 1−SRC_ALPHA. Target 1 blends on 165 draws (mostly with write mask 0). hr's scene colour has no alpha, so the alpha equation of target 0 has no effect there | same for target 0; other targets per pass |
| Blend constants | `set_blend_color` | per pass | Bloom upsample ONE / CONSTANT_COLOR (1, 1, 1, 1) matches. Env cube filter CONSTANT_ALPHA 0.2 (history) against hr's first-frame weight | same; cube by design |
| Write mask | `set_dynamic`, ANDed with the components the program writes | all components | Same per pass | same |
| Logic op | ignored | off | not set | n/a |
| Alpha test (`SetAlphaRef`, alpha func) | ignored | none | not set (programs discard) | n/a |
| Alpha to coverage | `set_dynamic` | off | (`verify_hf_state`) 0 on every draw | same |

## Depth and stencil

| State | Legacy | hr | HF | Verdict |
|---|---|---|---|---|
| Depth test, write, func | `set_dynamic` | per pass; model draws from render infos | Main pass: prepass LESS with write, colour EQUAL without write, as in the game. c06a1c7c (eye outers): the game writes depth, hr does not | same; c06a1c7c differs, rule to RE |
| Depth bias, its clamp | `set_polygon_offset_clamp`, `offset_en` | none, except the static coarse map (`STOPGAP(static-bias)`) | (`verify_hf_state`, as constant / clamp / slope) Enabled on 404 draws. Cascades (1600², D16): 325 draws with (0, 0, 0), 51 with (6, 0, 7). Foliage local shadow (2432²): (0.2, 0, 7). The 1024² depth pass: (0.2, 0, 7) on 17 draws, (100000, 0, 5) on 1. Main pass: (−5, 0, −0.5) on 5 draws (fs 540bec5d `Water_Kokiri_WaterFall_A`, 9c0cc728 `Player_Child_Eyeshadow_01`, c4511b55 `Tree_GenericBroadleaf_Branch_B`); depth-only fs 3654588c at 1920x1080 and 960x540 likewise | differs, rule to RE (below) |
| Depth clamp | `set_depth_clamp` | on for the cascades (`layer >= 0`, the static layers too) | (`verify_hf_state`) On for 512 draws: the cascades (1600²), the env cube faces (128², c0 122), the 256x144 depth pass and a 480x270 c0 122 pass. Off at 2432² and 1024² | same for the cascades; check hr's cube and static layers |
| Depth bounds | ignored, logged once | none | not logged in the run | n/a |
| Depth mode | `depth_minus_w`: clip z −w..w converted in the last stage | the same conversion (`hr/translate.cpp`) | near = −w | same |
| Window origin | upper left | upper left, viewport flipped | upper left | same |
| Stencil | `set_dynamic`, `set_stencil` | off; tie mark only | Stencil test 0 on every draw. (`verify_hf_state`) Ops set to compare 7 on 283 draws, reference 0, masks 0xff: no effect with the test off | same |

## Rasterizer and input assembly

| State | Legacy | hr | HF | Verdict |
|---|---|---|---|---|
| Cull | `set_dynamic` | model: `gsys_render_state_display_face` | Same per pass. The mask target's two local depth shadow draws (fs da501c0f, c04435cb: G\|B MIN, GEQUAL, front cull) are not drawn by hr | same; the two draws are missing work |
| Front face | `set_dynamic` | CCW | 1 on every draw | same |
| Polygon mode | `set_dynamic` | fill | fill on every draw | same |
| Line width | fixed 1, logged if not 1 | 1 | not logged | same |
| Rasterizer discard | `set_rasterizer_discard` | off | 0 on every draw | same |
| Topology, restart | `set_dynamic`, `set_primitive_restart` | triangle list, no restart | (`verify_hf_state`) Strips (Vulkan 4) on 277 draws, 116 of them with restart: the main pass's fs 00b53cb1, abcfa60e, e44eaa18 (`MaterialAlb`), 76525ac5, ccd39db9, 59847407 (with restart), the vfx's quads (fs 59ba30fc, 63556c08, …, `Smoke_Fog_00_Fia` at 960x540), and 11 env cube draws. Point list (0) on 2 draws | same where hr draws its own lists of the same triangles; the vfx and the restart draws to check against hr's index buffers |
| Vertex strides, formats | the stream state | the BFRES buffers | Same mechanism (UINT fetch, conversion in the program) | same |
| Divisors | a divisor makes a stream instance rate | always per vertex | (`verify_hf_state`) No stream that a program reads has a divisor | same |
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
| Scene colour | the game's load op | Loaded (cleared to 0 once at creation). ZOO-ONLY: a frame without the sky (the model items) clears to 0 | Not cleared: #4605 has no clear at p1500 (the sky covers every pixel) | same (fixed) |

## The scene colour format

The game's scene colour (#4605) is R11G11B10F (drawlog format 122) and its half-size copy `gsys_color_buffer`
(#4229, 960x540) is R11G11B10F with swizzle (R, G, B, 1). Verdict: same after two fixes.

- `gsys_color_buffer` (`half_`) is R11G11B10F (`kHalfFormat`). The blit clamps negatives, quantizes to the format's
  mantissas and reads alpha 1.
- `TargetDesc::color` is R11G11B10F, so the scene colour and its copy `fog_src_` are too. Every draw into it stores
  without negatives and with the format's precision, and a blend's DST_ALPHA reads 1. The tie mark keeps its own
  images in RGBA16F. `read_post` reads the scene colour as 4-byte texels.

## Fixes made

| Fix | Files | Golden delta | Against the game (HF, the unprobed run `verify_hf_batch15`) |
|---|---|---|---|
| `gsys_color_buffer` R11G11B10F | `hr/renderer.cpp` | `scene_zoo_static` 230049 px, `scene_hyrulefield_child` 42395 px, others 0 | On the pixels that changed: `scene` 9270 px, mean \|d\| 0.4235 → 0.4189; `bloom_mask` 661 px, 0.0435 → 0.0428; `bloom_level1` 3109 px, 0.00672 → 0.00662 |
| Projection samplers mipmap nearest (`STOPGAP(proj-sampler-filter)`) | `zoo/main.cpp`, `zoo-inputs.md` | `scene_hyrulefield_child` 46816 px with the first fix, `scene_hyrulefield_adult` 9779, `scene_kokiri_day` 7792, `scene_seed_kokiri_day` 10832 | On the pixels that changed: `scene` 41080 px, 0.04713 → 0.04713; `bloom_level1` 104 px, 0.00945 → 0.00941 |
| Scene colour R11G11B10F, loaded instead of cleared | `hr/renderer.h`, `hr/renderer.cpp` | Every golden: scenes 1.10M..1.96M px (mostly by one level), the 11 model items about 230000 px each (their background is 0 now) | `scene`: pixels beyond the formats' rounding 81.47% → 71.49%, mean \|d\| 0.03108 → 0.03110. `bloom_mask` 54.01% → 66.03%, `bloom_level1` 65.82% → 81.76% (mean 0.00684 → 0.00763). The scene is darker by about half a unit in the last place in every channel (median −0.98%, −0.73%, −1.49% for R, G, B): consistent with this GPU rounding toward zero on the store to R11G11B10F (inferred from the shift, not measured), which applies to the game's target on this GPU too. The zoo was already darker than the game in R and G before the change, and the shift adds to that |
| Cascade 0 depth bias (6, 0, 7) (`STOPGAP(cascade-bias)`) | `hr/renderer.cpp`, `zoo-inputs.md` | `scene_hyrulefield_child` 163442 px, `scene_hyrulefield_adult` 97267, `scene_kokiri_day` 244513, `scene_seed_kokiri_day` 249497, `scene_zoo_static` 3255, others 0 | On the pixels that changed: `scene` 35477 px, mean \|d\| 0.02008 → 0.00509; `bloom_mask` 4849 px, 0.00079 → 0.00035; `bloom_level1` 8299 px, 0.00327 → 0.00305 |

## Requests to RE

Each request names the draws, the state the game sets, and where the decision probably sits. The draw keys are
`codes <vs>/<fs>` and `ls <list> dn <draw>` in the drawlog of `verify_hf_probe_P1` (or `verify_hf_state`).

### RE-1: opaque materials the game draws blended, with depth write

| fs | Game draw | hr's draws | Material | Game state | hr state |
|---|---|---|---|---|---|
| d938c0e6665734cb | ls 260998 dn 1 (1 draw) | `Npc_Hylia_MU_Ingo_Child`, `Npc_Zora_ZN_001`, `Npc_Hylia_MU_004`, … `Eye_Inner*` / `Mt_Eye_Inner` | eye inner, xlu 0 | blend SRC_ALPHA / 1−SRC_ALPHA, depth test, write, LEQUAL, cull back | opaque, EQUAL, no write |
| e0079929c149f5ea | ls 260997 dn 172 | `Land_HrlField_ReductionCliff_A_01` `Mt_Land_LakeHrl_CliffEdge_A_02_SoftEdge_RN1` | mode opaque, blend_mode none, option `gsys_gbuffer_after_fx` 1 | as above | as above |
| c14f609780b8eec2 | ls 261006 dn 0 | `Land_HrlField_CastleGate_A_01` `Mt_Land_Hrlcastle_BlackFade`, `Land_HrlField_HidingHoleJoint_A_04` `Mt_FadeBlack1` | xlu 0 | blend SRC_ALPHA / 1−SRC_ALPHA, write, LEQUAL | no blend, write, LEQUAL |
| c06a1c7c902a60fe | ls 261004 dn 0 | `Enemy_Tektite_Blue` `Eye_Outer` / `Mt_Lens` | xlu 1 | blend ONE / ONE, depth write, LEQUAL | blend ONE / ONE, no write |

All four game draws sit in job lists recorded at lr 0x8008533c (kind 2). ls 260998, 261004 and 261006 are their own
lists (call chain 80089640 or 800790c8 → 80085ea4 → 8008154c), apart from the main opaque list 260997
(8008d978 → 80086694 → 8008154c). Ask:

1. Which function picks the blend and depth state of a material's draw (the one that writes NVN's
   `ColorState` / `BlendState` / `DepthStencilState` for a model draw), and from which inputs: the render infos
   (`gsys_render_state_mode`, `gsys_render_state_blend_mode`, `gsys_depth_test_write`, …), the option
   `gsys_gbuffer_after_fx`, or a pass-level override?
2. Why these draws are in separate lists (260998, 261004, 261006): which layer or pass puts a material there?

**Answered (in part).** C unless marked.

**Who writes the state.** No load-time object holds a model draw's blend and depth state. The recorder builds it per
draw item from four inputs. The same rule is in three places: the queue drawer `draw_state_polygon` 0x8008b3e0
(0x8008b850..0x8008b928, vtable 0x84c298a0; the label is a misnomer), `draw_occlusion_gated` 0x8008d640, and the
inline item path of `render_job_record` (0x80086054..0x80086124). The inputs are:

- c = h`[T+0xe]` & 0xf, the item's state class.
- F = the context's pass flags qword ctx+0: the job's flags, with bit 6 OR-ed in from b`[V+0x46a]` bit 2
  (0x8008562c..0x80085698).
- k = the pass byte ctx+0x39 (`PassSlot`: 4 silhouette, 5 dilate, 8 depth shadow).
- M = the pass's channel mask ctx+0x70 and blend target mask ctx+0x61.

The rule (the context fields are what `draw_state_polygon` binds at 0x8008b994..0x8008cd60):

| Context field | Value |
|---|---|
| +0xf0 depth test | F bit 5 clear |
| +0xf1 depth write | ((c & 6) == 0 and F bit 5 clear) or F bit 2, and always 0 when F bit 3 is set |
| +0x154 depth func (NVN) | LEQUAL (4), or GEQUAL (7) when F bit 6 is set. LESS (2) / GREATER (5) when M = 0. k = 4: NOTEQUAL (6), no write. k = 5: LESS / LEQUAL, write on. F bit 5: ALWAYS (8) |
| +0xf4 blend enable mask | b ctx+0x61 when c & 6 != 0 or F & 0x1f000 != 0, else 0 |
| +0x118 + 6·t (src, src α, dst, dst α, eq, eq α) | the job's table, built at job start (0x800857bc..0x8008589c). Target 0 is SRC_ALPHA / 1−SRC_ALPHA, ADD, unless F bits 13..16 pick another |
| +0x5c bit 0 ("material state") | c & 6 != 0 and F bit 18 clear. Bit 1: F & 0xc == 0 |

When ctx+0x5c bit 0 is set, `draw_material_bind` 0x8008fc00 (0x80090498..0x800907e8) applies the material's own
state, M' = `[SI+0x70]` (render state at M'+0xd0, written by `model_render_state_from_render_info` 0x80451d60).
It does this only when the mode b`[M'+0x159]` & 7 is 2 or 5:

- It copies the blend colour (+0xe8) and the blend-enable mask (+0xe4) when non-zero.
- Unless F bit 16 is set, it copies the 8 targets' blend functions (+0x108.., 6 bytes each, from the
  `gsys_color_blend_*` infos).
- It copies the material's depth test, write and func (+0xe0, +0xe1, +0x144) only when the mode is 5 and ctx+0x5c
  bit 1 is set. A changed state key (+0x154 against ctx+0x98) triggers the copy.

The mode byte (render state +0x89 & 7) comes from `gsys_render_state_mode`: `opaque` 0, `mask` 1, `translucent` 2,
`custom` 5. For translucent and custom, `gsys_pass` = `seal` makes it 3 and `xlu_water` makes it 4
(0x804529a0..0x804529b0, 0x80454978..0x80454cbc).

So for the four draws:

- Blend on with SRC_ALPHA / 1−SRC_ALPHA is the job's default table on a class with c & 6 != 0.
- ONE / ONE (c06a1c7c) is a material table, copied for mode 2 or 5.
- Depth write with blend needs F bit 2 on their job, or mode 5 with `gsys_depth_test_write` true.
- LEQUAL is the default func, not the material's.

**Still open (U).** Who writes the class nibble. `cull_cpu_shapes` writes h`[T+0xe]` (0x8009fd5c..0x8009fd98) as:
the LOD index << 6, | (h`[SI+0x1e]` bit 2) << 4, | b`[[[model+0x38]+8]` + 0x14·h`[SI+0x1a]` + 0x10] & 0xf. That is a
0x14-byte record per material of the model's material set. Its writer and its link to the mode are not found. Also U:
who sets the job flags F, and so which jobs have bit 2.

What is known about that record (C). `model` is `[SI+8]`, the ModelUnit, and `[mu+0x38]` is the material set:

- It is 0x38 bytes, built by `f_8050fdb0` in `f_80516f10` (0x80517170) from `model_unit_init` (0x8051cebc).
- Its +8 array holds one 0x14-byte record per material. The constructor sets +0 and +8 to 0, h+0x10 to 0xff00 and b+0x12
  to 0xff (0x80510028..0x80510038). So the class byte starts at 0.
- `model_shape_flags_from_material` 0x80518380 writes only the word at +0. It sets 26 flag bits, each from a bit of the
  material's render state (`[[[mu+0x108]+0x80·i]+0x88]` +0x15d, +0x160, +0x161, +0x208, +0x209; for example +0x15d = 2
  sets bit 7). It then marks +4 bit 1 and M+0x21 bit 0 dirty (0x8051856c..0x80518590).
- `f_80520520` and `model_variant_flag_set` write +4 and the 0xc-byte variant entries, not +0x10.

No store to +0x10..+0x13 of a record was found: the scans covered scaled-index stores (×0x14, x + 4x) and nibble
inserts at +0x10. The writer is probably a bulk copy or a computed address (I). **Run request:** watch byte +0x10 of
`[[mu+0x38]+8]` for one of the four materials from model load to the first draw, and log the PC. Tracked as B4 in [run-requests](run-requests.md).

**Run request:** for the four materials, log the class byte above, the mode b`[M'+0x159]`, and the context's F at
`draw_state_polygon` / `render_job_record` for their lists.

**Why separate lists (I).** The drawlog's list ids are the recorder's job lists (lr 0x8008533c). One job is one
chunk of one (queue, key) entry ([injection.md, "Recipe: read the game's draw lists"](injection.md#recipe-read-the-games-draw-lists)).
The three lists reach their draws through the inline path. That path is `draw_occlusion_helper` 0x80078fc0, at
0x80085ea0, when the shape item's vfunc +0x58 is the default `[g_84cb5dc0]`, or `render_job_record`'s own
CallCommands at 0x8008963c. The main list 260997 goes through the queue drawer vfunc at 0x80086690
(`draw_occlusion_gated`). So the lists differ by the drawer the entry uses, or by being a separate chunk or pass of
the sorted queue. Which pass key each list carries is in the drawlog (the entry's K), not in the code.

### RE-2: the mask target's local depth shadows

The mask pass (1920x1080, #4213) has two draws hr does not make: fs da501c0f (the foliage shadow, from the 2432²
D32F map #4279/#4314) and fs c04435cb (from the 1024² map #4215). Both: write mask G | B, blend MIN, depth GEQUAL,
cull front. Their depth passes carry depth bias (0.2, 0, 7) (one draw at 1024²: (100000, 0, 5)). Ask:

1. Which object owns the 2432² and the 1024² maps, and what places their views (the light matrix the mask draw
   reads)?
2. Which casters go into each map (the 2432² map draws `Foliage_Turf_Alb` with fs 91d8621e and d7fb6538)?

**Answered (in part)** in shadows.md, "Recipe: what a light hands over" (C):

1. The maps belong to the light objects L in the local shadow manager M's list `[M+0xab0]` (M is `pass_local_shadow`'s
   a0). The map is L's depth sub-object L+0x100, sized L+0x5e8 by `light_local_shadow_update`. That function also
   places the view: an orthographic look-at from the box centre along D (the sun's direction by default) with up
   (0, 0, 1), and near / far / x / y fitted to the box's corners. cShadowMatrix is the bias × P × V at L+0x248.
2. The casters draw in pass 8, cascade 0. The turf drawer draws its main instance list there when drawer+0xc bit 2 is
   set. Which models go into the player light's job, and the AABB sources, are U (run request in shadows.md).

### RE-3: depth bias

**Answered (in part)** in [shadows.md, "Recipe: the depth bias"](shadows.md#recipe-the-depth-bias-polygon-offset):
the local maps' (0.2, 0, 7) and (100000, 0, 5) are `local_depth_shadow_ctor` constants chosen per shape flag (C); the
cascades read a per-view table. Cascade 0's (6, 0, 7) is a code constant that `scene_env_procedural_update` writes
into that table's slot while the static depth shadow updates (C); cascades 1 and 2 read P's pair, 0 / 0 in the run.


| Pass | Draws | Bias (constant, clamp, slope) |
|---|---|---|
| Cascade 0 (rt 19, job lists 263631..263636) | all 51 | (6, 0, 7) |
| Cascades 1 and 2 (rt 20 and 21, job lists 263637..263648) | all 325 | enabled, (0, 0, 0) |
| 2432² and 1024² (the mask's local shadows, RE-2) | 19 of 20 | (0.2, 0, 7), no depth clamp |
| 1024² | 1 | (100000, 0, 5) |
| Main colour pass | 1: fs 9c0cc728 (`Player_Child_Eyeshadow_01`) | (−5, 0, −0.5) |
| Depth-only 1920x1080 and 960x540 (rt 32, rt 40) | 11: fs 8c76bc51 (8), 3654588c (3) | (−5, 0, −0.5) |

The bias is per cascade, not per program. The −0.5 on the samplers of `Tree_GenericBroadleaf_Branch_B` and
`Water_Kokiri_WaterFall_A` is their LOD bias, not a depth bias. The parameters are `game::gfx::PolygonOffset`
values (reflected by `f_82d7c800`, `f_82d7c940`, `f_82d7dcb0`; type name at `0x83d0717e`).

hr takes cascade 0's bias as `STOPGAP(cascade-bias)`. hr has no draws in the main-pass rows (Link and the depth-only
1920x1080 and 960x540 passes are not drawn), so it sets no bias there.

Ask: which function sets the polygon offset per draw, and from what (a render info such as a depth-offset value, the
shadow caster's kind, or the foliage system)? Which object owns the `PolygonOffset` parameters, and which file they load from.

### RE-4: the system slots hr binds as neutrals

For each image in the table below: which pass writes it in the frame, and which object owns it. `gsys_user0` and
`gsys_user5` are hr's own images (the sky LUT, the fog pre-pass's AfterWater) when the sky or the pre-pass ran. The
draw dump of `hyrulefield_child` shows the neutral on all 104 `gsys_user0` and 27 `gsys_user5` records; check whether
the records come from a pass that runs before the sky (the bindings are taken at `draw_one`).

**Answered (in part).** The view's slot table T holds slot s's texture object at T+0x20+8s and a dirty byte at
T+0x188+0x10s (bit 0 cleared on write). Every writer below skips the write when T+0xa bit 1 is set. Slot numbers are
the name table 0x84c274d0's order (C for the table and every row):

| Slot | Writer (store) | Object | Gate |
|---|---|---|---|
| 4 `gsys_static_depth_shadow` | `pass_scene_pipeline` 0x806627ac; `pass_opaque_xlu` 0x80a47838 | `[R+0xba8]`+0x8e8 (the static depth shadow); xlu: R'+0x1568 | `[R+0xba8]`+0xc0d bit 7, else the default `[[[g_84ca2d50]]+0x40]` (0x80663034); xlu: three float compares R'+0x1914.. against +0x1920.. |
| 12 `gsys_gbuffer_material_id` | `view_system_slots_env_write` 0x80350470; `f_8360d180` | `[[[scene+0xbd0]+0x10]]`+0xf8 | none beyond T+0xa |
| 13 `gsys_gbuffer_shadow` | `view_system_slots_env_write` 0x803504ac; `pass_water_depth_copy` 0x80277744; `f_8360d180` | the water surface sim record ([water.md](water.md)) | sim timer > 0 |
| 19 `gsys_depth_buffer` | `pass_opaque` 0x8066873c (saves the old object at T+0x2b0); `f_8067fe20` 0x8067ff20 | the view entry (stride 0x53d8) +0x5128; `f_8067fe20`: its list entry +0x2e0 | restored from T+0x2b0 by `f_8028c510` 0x8028c63c and `pass_opaque_xlu` 0x80a480fc, so it is bound only between those points |
| 23 `gsys_normal_modify` | `pass_scene_pipeline` 0x806630b0 (saves the old at T+0x2f0) | `[[scene+0xb60]+0x10]` + 0x318·view + 0x208, the inner-mask object's record (+0 and +0xf8 are `cInnerMaskLinear` / `Nearest`, [light-probes.md](light-probes.md)) | T+0x2f0 = 0; `pass_vrs_bilateral` 0x8027469c restores the old object |
| 24 `gsys_user0` | `pass_vegetation_compute` 0x80291700; `view_system_slots_env_write` 0x80350418 | `[[scene+0xc98]+0x528]`+8, the sky LUT | `[[scene+0xc98]+0xbc0]` bit 2; the env write also needs bit 5 or 6 |
| 26 `gsys_user2` | `view_system_slots_env_write` 0x8035054c | the height map ([blocks-environment.md](blocks-environment.md#recipe-slot-26-gsys_user2-is-the-scene-height-map-c)) | — |
| 29 `gsys_user5` | `pass_scene_pipeline` 0x80662d2c | `[[R+0xb80]+0x10]` + 0xb90·view + 0x120, the fog prepass object's per-view record (the object `pass_fog_prepass_depth` takes) | `[R+0xb80]`+0x18 = 1 and +0x38 bit 0 clear |

R is `pass_scene_pipeline`'s x21, the scene. The draws read the slots through a handle table:
`system_texture_table_write` 0x80667d20 (35 callers) takes a snapshot of every slot's handle into buffer w1 when it is
called. So a record gets the object a slot held at the last snapshot before its job, not at `draw_one`. I: the 27
`gsys_user0` and 6 `gsys_user5` records with the neutral come from snapshots taken before 0x80291700 / 0x80662d2c in
the frame, or in a frame where the gate was off. **Run request:** at each `system_texture_table_write` call, log w1,
the caller, and the slot 24 and slot 29 objects. Then match the records' table index. Tracked as A22 in [run-requests](run-requests.md).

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
