# Environment block: writers the zoo does not reproduce

The environment block `gsys_environment` is the Model programs' fragment c6 (c4 in Foliage mesh stages). The archive
declares 1,824 bytes; the game binds 16,960. The layout, the writer of each member, the procedural struct's defaults,
the system texture slots and the captured reference words are in
[`tools/dump/block_layouts.json`](../../tools/dump/block_layouts.json). The zoo generates its offsets from that file
(`hr/gen_layouts.py`) and fills the block in `BlankScene::environment` (`hr/scene_inputs.cpp`).

The zoo writes only the main light, the exposure words, the shadow, ambient, fog and sky-fog words, and the hemisphere
colours. This page gives the game's writers for the rest: the light objects, the procedural struct's light set, and
the system texture binding.

Marks: C = read in the code or the bytes; W = writer read, no shader check; I = inferred; U = unknown.

## Where the block lives (C)

- The pipeline object holds `[+0x590]` environment blocks of 0xc8 bytes at `[+0x598]`. Each is an
  `agl::UniformBlock` with two copies, made in `ubo_view_env_blocks_create` 0x80c5b2b0. The last member's size comes
  from the creation config (`[cfg+0x10]` → `pipe+0x5d4`): 0x4030 for the 16,960-byte block.
- The block's own fields: +0x88 a short; +0x90 the user data pointer; +0x98 the user data size; +0xa0 a fill delegate
  (`g_84c29820`, default slot 0 `f_835c3bc0`, a bare `ret`).
- `ubo_env_user_data_set` 0x80dd9020 `(pipe, index, ptr, size)` installs the user data;
  `ubo_env_user_data_set_all` 0x80dd9060 broadcasts it to every pipeline. Both callers (`texdata_model_procedural`
  0x80ddbae0, `f_80dd91f0` 0x80dd96c4) pass the 0x630-byte procedural struct at item+0x20 (or +0x18) of the 0x8d0-byte
  items at `[scene+0x990]`. `f_80dd9970` sets its defaults.

## Recipe: `ubo_env_block_write` 0x808a3050

`ubo_env_block_write(pipe, index)` fills one block on its first bind each frame:

1. Look up the light objects by type in the pipeline's light set `[pipe+0x518]`.
2. Write members 0-6 and 8 from them (below).
3. Call the delegate at +0xa0.
4. Copy `[+0x98]` bytes from `[+0x90]` into member 9 (env 0x210..0x840: the procedural struct).

The light objects share this layout (W):

| Field | Contents |
|---|---|
| +0x60 | enabled byte (1) |
| +0x128 | colour, float4 |
| +0x150 | second colour, or the intensity in the ambient class |
| +0x178 | intensity |
| +0x198; +0x1a8 / +0x1b0 | vector; count / per-view array (hemisphere class) |
| +0x1c8 / +0x1d0, +0x1d8 / +0x1e0 | two per-view float3 arrays (directional class) |

`math_vec4_scale(color, intensity)` gives `color.rgba × intensity`.

| Member | Offset | Light type | Written value | Zoo |
|---|---|---|---|---|
| m0 | 0x000 | `g_84cb5788` (ambient) | colour × [+0x150]; (0, 0, 0, 1) with no object | writes (0, 0, 0, 1) |
| m1 | 0x010 | `g_84caa4c0` (hemisphere) | +0x00 colour × intensity, +0x10 colour2 × intensity, +0x20 `[obj+0x1b0][view]` (view space = view3x3 · m4) | not written |
| m2 | 0x040 | `g_84caa4b8` (directional), two entries | +0x00 `[obj+0x1d0][view]` (view space), +0x0c intensity, +0x10 and +0x20 colour × intensity. With no light, the direction defaults to `g_84c9e518` and the colour is not written | entry 0 only |
| m3 | 0x0a0 | `g_84caa4c8` (range), four entries | each blends two objects by w: +0x00 colour·(1 − w) + colour'·w (+0x178 scaled), +0x10 a normalised float3, +0x1c −start / (end − start), +0x20 1 / (end − start), +0x24 a weighted +0x158 | not written |
| m4 | 0x160 | hemisphere | `obj+0x198`, world space | not written |
| m5 | 0x170 | directional 0 | `[obj+0x1e0][view]`, world-space travel direction | written |
| m6 | 0x180 | directional 1 | the same for light 1 | not written |
| m8 | 0x1f0 | — | 32 bytes from `[g_84ca2bc8]+0x1a68` | not written |

The Model fragment stages read only m2 and m5 (and VS m6). Captured values for the unwritten members, both scenes: m1
+0x00 = +0x10 = (0.5, 0.5, 0.5, 1) although the Sage Room's HemiLightIntensity is 0 (I: another hemisphere object);
m4 = (0, 1, 0); m2[1] and m6 intensity 0; m3 entries all zero but +0x1c = +0x24 = 1.

## Recipe: the procedural struct's light set

`scene_env_procedural_lights` 0x80493480 fills the struct S (env = S + 0x210) from the light set at `scene+0x9a8`.
Each entry is a directional light object, stored as colour × intensity (+0x128 × +0x178) and the per-view direction
`[+0x1d0][view]` (C):

| Light set entry | Object (list index) | S offset | env offset | Zoo |
|---|---|---|---|---|
| [+0x00] | `dir_main` (0) | — (only the blend of [+0x40]) | — | — |
| [+0x08] | `dir_chara` (1) | — | — | — |
| [+0x10] | `dir_chara_sub` (2) | +0x350 / +0x360 | 0x560 / 0x570 (read by 2,367 programs) | written |
| [+0x18] | `dir_chara_field_obj` (3) | +0x330 / +0x340 | 0x540 / 0x550 | written |
| [+0x20] | `dir_chara_item` (5) | +0x370 / +0x380 | 0x580 / 0x590 | written |
| [+0x28] | `dir_chara_item_sub` (6) | +0x390 / +0x3a0 | 0x5a0 / 0x5b0 | written |
| [+0x30] | `cloud_proj` (4) | +0xa0 / +0xb0 | 0x2b0 / 0x2c0 | not written |
| [+0x38] | `dir_static_shadow` (7) | not read | — | — |
| [+0x40] (normalised and blended) | `dir_add_spec` (8) | +0x260 / +0x270 | 0x470 / 0x480 | written; 0x480 STOPGAP(add-spec-blend) |

**The slot rule.** `env_light_set_fill` 0x8049c200(mgr, scene+0x9a8) fills the entries from the agl EnvObj list
`[[mgr+0x3af8]]` (the first list; null when `[mgr+0x3af0]` is 0). It takes the type range for `g_84caa4b8` (+0x20:
{u16 start, u16 count} per type, objects at +0x30), and stores object i of that range, after a checked cast (vfunc
+0x58 for i < 3, +0x2c0 from i = 3, class `0x84babf18`; null when the cast fails or i ≥ count), at these entries: i =
0, 1, 2, 3 → +0x00, +0x08, +0x10, +0x18; 4 → +0x30; 5 → +0x20; 6 → +0x28; 7 → +0x38; 8 → +0x40. Then the hemisphere
range (`g_84caa4c0`) fills +0x58, +0x60, …. C for the index map; the callers are `texdata_model_procedural`
(0x80ddba54) and `env_static_shadow_update` (0x8049a7e0).

- **Which object is index i** (I): the order of `agl/EnvObjMgrParam/Main`'s EnvObj list, the projector included and the
  hemisphere (`dungeon_hemi`, a HemisphereLightParam) left out: `dir_main`, `dir_chara`, `dir_chara_sub`,
  `dir_chara_field_obj`, `cloud_proj`, `dir_chara_item`, `dir_chara_item_sub`, `dir_static_shadow`, `dir_add_spec`.
  Deku's 0x480 is `dir_add_spec`'s file direction to the bit, and 0x470 = 0.4 its palette intensity. The scene files (`HyruleField_Adult`,
  `KokiriForest`, …) add one projector each. The captured words agree: HF 0x550 = (0, −1, 0) is
  `dir_chara_field_obj`'s file direction, 0x580 = 10 ×4 is `dir_chara_item`'s Intensity, 0x5a0 = 1.5 ×4 is
  `dir_chara_item_sub`'s. The range's start and count are not read from the code.
- **So the rule does not depend on the scene.** The main light's direction is never in 0x550. The Sage Room's 0x550
  was `dir_chara_field_obj`'s direction there; HF's 0x540 = 0.5 ×4 is its colour × intensity after the palette (the
  file has 0.215; the palette's FieldObjCharaLightIntensity 0.5 replaces it, see the next item).
- **The stored value** (C for the four scenes' words): DiffuseColor rgba × Intensity, with no DiffuseColor (1, 1, 1, 1).
  `dir_chara_sub`'s alpha is 0, so Deku's 0x560 is (0.05, 0.05, 0.05, 0). The palette replaces the
  object's Intensity +0x178 (C; it is a store, not a product with the file's Intensity):
  - `env_chara_light_apply` 0x803dfa90 (called by `scene_env_wm_apply` on wm env +0x718, +0x780 and +0x7e8; k =
    its +0x38) writes object `[scene+0x9b0 + 8k]` for k < 3 (`dir_chara`, `dir_chara_sub`, `dir_chara_field_obj`):
    +0x178 = palette value 7 + k (CharaLightIntensity, SubCharaLightIntensity, FieldObjCharaLightIntensity) ×
    curve(r) (0x803dfb78). The curve is SceneShadingAnalyzerParam's CharaLightAutoExposureCurve (`f_803e5770`,
    evaluated by `f_8064a130`). Its input r comes from the shading analyzer A = `[scene+0xc00]`: when A+0x300 or
    A+0x304 is negative, r = |(A+0x2f8 − A+0x2fc) / (A+0x304 + A+0x300)|; otherwise r = 0 when both are 0, else 1.
    I: the captured words imply curve(r) = 1 in all four scenes. The colour +0x128..+0x134 and +0x198..+0x1a0 are
    copied only when the updater's byte +0x3c is set.
  - With an override palette set (wm env +0x448 / +0x450 / +0x578 / +0x580), `env_chara_light_apply_override`
    0x803e5420 runs instead and takes the override's fields (index table 0x83f38344).
  - `dir_add_spec` (`[scene+0x9e8]`): `scene_env_wm_apply` 0x803dacf8 stores +0x178 = palette value 0xa
    (AddSpecLightIntensity), or the override's value 0x36 when its flag 0x35 is set. The colour +0x128 = (1, 1, 1, 1),
    or the override's colour 0x3a when flag 0x39 is set. With flag 0x37 the override's direction 0x38 goes to
    `[scene+0x1548..]` and b`[scene+0x1554]` = 1 (the 0x480 exception below).
  So STOPGAP(light-palette-intensity) is closed except for the curve factor.
  The direction: the file's, normalised, in view space when ViewCoordinate is set, else the world direction through the
  view's 3×3.
- **env 0x470 / 0x480** (`scene_env_procedural_lights` 0x80493714..0x8049384c, C). 0x470 = `dir_add_spec`'s
  colour × intensity (HF 0.4 ×4). 0x480 = normalise(lerp(d_main, d_ss, `[scene+0x1530]`)), d = the light's
  `[+0x1d0][view]` direction, w term 0. Exceptions: when byte `[scene+0x1554]` == 1, 0x480 = `[scene+0x1548..]`
  through `f_831f5b80`; when byte `[g_84e5e258]+0x2e5` is 1 or 6, 0x480 = d_ss unblended. With no
  `dir_add_spec` object neither word is written (d_ss is its direction). The writer of `[scene+0x1530]` is U; the field
  captures have weight 0 and Deku has d_ss (STOPGAP(add-spec-blend)).

`scene_env_procedural_update` 0x80494700 stores directly, as env offsets: 0x22c, 0x240-0x25c, 0x270, 0x280-0x284,
0x290, 0x350-0x37c, 0x3e0-0x40c, 0x440-0x44c, 0x490-0x4a8, 0x4b0-0x4fc, 0x5c0-0x5d4, 0x5f0-0x60c, 0x7f0-0x83c. The
sources it reads: the scene's environment object (for example `scene+0xd58` / `+0xd68` → env 0x490 / 0x4a0),
`[scene+0xc98]` (the sky, fields 0x880-0x9cc), `scene+0xba8`, and `scene+0xebc..+0xec8` (→ env 0x270).

Captured words the zoo does not produce: env 0x2a0-0x2ac, 0x4b0-0x4bc and 0x730-0x7a0 change every frame
(wind and the caustics clock, I).

**The hemisphere colours, env 0x490..0x4ac (C).** `scene_env_wm_apply` 0x803dab88..0x803dac74 stores them at
`scene+0xd58..+0xd74`, and `scene_env_procedural_update` copies them (0x804985a0..0x804985c0):

- env 0x490..0x49c = palette colour 0x72 (rgba) × s, and env 0x4a0..0x4ac = palette colour 0x73 (rgba) × s.
- s = palette value 0x74. When bit 0 of the palette's flag 0x75 (the palette's vfunc +0x30) is set,
  s = value 0x74 × `[wm+0x6bc]`, which is 2^−EV' ([palette-chain.md](palette-chain.md)).
- By the values, 0x72 / 0x73 / 0x74 / 0x75 are HemiLightColorTop, HemiLightColorBottom, HemiLightIntensity and
  HemiLightIsEnableExposureLink (I for the names).

So with the exposure link set, these words follow EV', not EV: they are exact only when the zoo's EV' is.

**Words only a few programs read (C).** The Land_HrlField_FarWheat programs read these, and the zoo leaves them 0.
All are `scene_env_procedural_update` stores; env = the listing's `x28` offset + 0x1f0:

| env | Value | Hyrule Field captured |
|---|---|---|
| 0x210..0x218, 0x21c | the translation column of the 3×4 at `[[x25+0x18]]` (+0x3c, +0x4c, +0x5c): the view camera's world position; then 1 (0x8049864c..0x80498668) | (−0.045, 152.0, 28.33), 1 |
| 0x280 | a = `[[scene+0xb90]+0x18]` × `[[scene+0xb90]+0x28]` (0x80494c80) | not flagged |
| 0x284 | 1 / a, or 1e6 (`g_83e60c64`) when a ≤ 1e-5 (0x80494ca0..0x80494cbc) | 1e6 |
| 0x390..0x3ac | `scene_env_height_map_params` (cHeightMapParam0 / 1, as `hr/foliage.cpp` computes them) | (−500, −40, 100, …), (1/900, 1/690, 100, …) |
| 0x408 | 1 when `[scene+0xe20]` bit 41 is set, else 0 (0x804983a8..0x804983bc) | 1 |
| 0x40c | 1 when `[scene+0xe20]` bit 40 is set, else 0 (0x804983c0..0x804983cc) | 1 |
| 0x430..0x43c, 0x700..0x70c | the ModelSceneEnvParam words of [shadows.md](shadows.md) STOPGAP(shadow-env-words) | 0.001, 0.0005, 2, 0; …, 1 |

The setters of `[scene+0xe20]` bits 40 and 41 are not traced (U). The same draws' c3 +0x3170..+0x31a8 words hold
pointers and stale bytes in the capture: they are not inputs.

## Recipe: the player and wind words (env 0x230..0x2ac)

The plant and web vertex stages read these words for bending. `scene_env_procedural_update` stores them at
0x80494bbc..0x80494c6c and 0x804982c0..0x80498350. G is the game object `[[g_84c9e740]]`; the scene is `[G+0x1e8]`. C
unless marked:

| env | Value |
|---|---|
| 0x230..0x238 | G+0x29c..+0x2a4, a position (below; captured (0.09, 100.15, 0)) |
| 0x23c | G+0x2a8, a PlayerGameParam value (below; captured 1.17) |
| 0x240..0x25c | `[scene+0xb68]` +0x2860..+0x287c, 32 bytes |
| 0x260 | the wind speed `scene+0xdf8` |
| 0x264..0x26c | the wind direction `scene+0xdec..+0xdf4` |
| 0x2a0 / 0x2a4 | `scene+0xeb4` and `scene+0xeb4` / 24 |
| 0x2a8 | the wind clock `scene+0xeb8` (below) |
| 0x2ac | G+0x2ac |

- **The wind words.** `f_803e9130` 0x803e95a8..0x803e9638 runs on the world manager's wind object W =
  `[[[g_84c9e898]]+0x578]`:
  - The speed W+0x1320 follows W's vfunc +0x138, limited per update to the range [old − 0.05, old + 0.02].
  - The direction W+0x1324..+0x132c is written by W's vfunc +0x140.
  - Both are copied to scene+0xdf8 and +0xdec..+0xdf4.
  - W's vtable (0x84c12040 and three copies) holds `wind_direction_get` 0x803e9970 at +0x140 and `wind_speed_get`
    0x803e9ad0 at +0x138.
  - **Direction.** It is W+0xe94..+0xe9c when W+0xe80 bit 0 is set, else W+0xea0..+0xea8.
  - **Speed** at a position p (the local at x29−0x30 in `f_803e9130`, I: a camera position):
    - when W+0xe90 ≥ 0, it is W+0xe90;
    - otherwise g₁ + W+0xec4 · (g₂ − g₁), with gᵢ = `wind_gust_speed`(S = W+0xe78, p, dᵢ), d₁ = W+0xeac and
      d₂ = W+0xeb8.
  - **`wind_gust_speed` 0x803e9b40**(S, p, d) (C), with v = S+0x14 and t = S+0x10:
    1. a = clamp(v / 15, 0, 1) and φ = −0.022295 · (d.x·p.x + d.z·p.z) + 7t.
    2. A = S+0x240[i] and B = S+0x340[i], with i = trunc(63a) (0 when i > 63). Δ = 1.6129 · (B − A).
    3. f = 1. When Δ > 0.01:
       - g = 1.4285714 · clamp(a − 0.3, 0, 1);
       - h = clamp(2 · min(a, 1 − a), 0, 1);
       - q = clamp(0.48387 · (0.23333·h·(1 − h·cos 4πφ·cos 6πφ·cos 10πφ) + g·(1 + 0.6·g·sin 14πφ·sin 6πφ·sin 10πφ)),
         0, 1);
       - f = (q − 1.6129·A) / Δ.
    4. The result is v · (0.7 + 0.3·(f + (1 − f) · clamp(v − 15, 0, 1))).

    The writers of S+0x10 / +0x14, the two 64-entry tables and W+0xe80..+0xec4 are U.
- **scene+0xeb4, the hour.** `scene_env_wm_apply` stores (float)wm+0x864 · (1 / 3600) to x22+0xeb4 at 0x803dd124.
  wm+0x864 is the clock t in seconds (`scene_env_wm_update` 0x803ce194, from input +0x14; see `palette-chain.md`). So
  env 0x2a0 = t / 3600 (hours) and 0x2a4 = t / 86400. x22 is the scene `[G+0x1e8]` (loaded at 0x803dce88). The
  captured 12 in all seven samples is consistent with t = 43200 (noon).
- **env 0x240..0x25c, the fluid grid words.** `[scene+0xb68]` is the fluid object (`fluid.md`). `fluid_update`
  0x8048b8a0 writes +0x2860..+0x287c at its end (0x8048cb08..0x8048cb5c), after the cUBO copy. V is the view
  record `fluid+0x80`; N = 32 (64 with fluid+8 bit 23). The grid values are the ones V held when `fluid_update`
  started, before this update's stores (C):

  | env | fluid | Value |
  |---|---|---|
  | 0x240 / 0x244 | +0x2860 / +0x2864 | old V+0x15e0 / N and old V+0x15e4 / N (the grid ints, saved at 0x8048bc6c) |
  | 0x248 | +0x2868 | 1 / N (0x8048c744) |
  | 0x24c | +0x286c | old V+0x15d8, the grid centre y (saved at 0x8048ba18) |
  | 0x250 | +0x2870 | area record +0x18, the record that cUBO uses (index +0x2898 when byte +0x289c is set, else +0x8c; record 0 when the index is ≥ 4) |
  | 0x254..0x25c | +0x2874..+0x287c | 0 |

  `fluid_update` returns at once unless fluid+0x30 == 1, and then these words keep their old values.
- **The wind clock.** Each update, 0x80498304..0x80498338 computes eb8 += speed · (1 / 120) · step, with step =
  `[[arg1]+0x3b40]` (I: the frame step that also drives the caustics clock). Above 10000 it subtracts 10000.
- **The G words.** The watch run `work/oot/runs/watch_hf` found the writers. C unless marked:
  - **G+0x2a8.** `player_param_env_words_set` 0x80a634d0 (from `f_832c4c40` +0x1884) looks up the
    `game__player__PlayerGameParam` component of its actor argument (`f_80a63560`, hash 0x6b7e094a) and stores word 0
    of its sub-struct at +0x3d0 (`f_80621d80`: the file's own when its override bit +0x58d is set, else the parent's).
    It also sets G+0x2ed from the argument's +0xf6. The field is **PlayerHeight** (I): it is the only value in
    `Player/PlayerGameParam/Player_Child.game__player__PlayerGameParam.bgyml` (Pack/Actor/Player_Child) that equals the
    captured 1.17, and the only one in `Player.game__player__PlayerGameParam.bgyml` (Pack/Actor/Player_Adult) that
    equals the adult 1.68. The registration that names +0x3d0 is U.
  - **G+0x29c..+0x2b0.** `f_832c4c40` (a vtable function, pointer at 0x84bc1db8) stores them at
    0x832c6e1c..0x832c6e30: +0x29c..+0x2a4 = the object O's +0x31c..+0x324 (copied to the stack at 0x832c4e90 /
    0x832c4ea4), +0x2ac and +0x2b0 from two locals (sp+0x220, sp+0x1f8). The local sp+0x220 has one writer,
    0x832c53d0: it is the float at P+0x188c, where P = `[[O+0x270]+0x358]` (0x832c5310..0x832c5330). The same
    P supplies +0x1b18, +0x1b20 and +0x1bbc to other locals. (I: a player component; its class is U.) O is
    `f_8022e220(f_8039cca0(…), 0, &flag, 1)` (0x832c4dd8). That O is the player actor, and the eased +0x2a0 is O's
    y, is I. O+0x31c..+0x324 is the actor position that `actor_pose_from_matrix` 0x80156ae0 writes from its 3×4
    argument's translation (+0xc, +0x1c, +0x2c), with the rows at +0x328..+0x344 and the velocity (Δ · 60 / s0) at
    +0x3a0..+0x3a8. Its callers are `player_movement` (+0x15c) and `f_83af3580` (+0x160).
  - The watch also saw `f_80d465e0` (under the job workers) write the position; it has no direct store to G, so the
    store is in a callee (U).
- **Open (U):**
  - the registration naming PlayerGameParam +0x3d0, and the identity of O;
  - the writers of W+0xe78..+0xec4 (the wind state the vfuncs read) and the position p.

## Recipe: the wet, cloud-fade and caustics words

`scene_env_procedural_update` 0x80494700 writes these words. The Model FS `96f6b8e9adb4ffe1` reads 0x374..0x37c,
0x3d0 / 0x3d4, 0x4b0..0x4cc and 0x4f0; it does not read 0x370 or 0x4d0..0x4ec. The zoo's FS `a83142e5912ee3ab` is
byte-identical. The zoo writes them (the caustics clock from a sample).
In the table, "scene" is the listing's `x19`; env = the listing's `x28` offset + 0x1f0. P is the
ModelSceneEnvParam (`[[scene+0xd28]+0x150]`, with the `$parent` fallback; the file is in
[shadows.md](shadows.md) STOPGAP(shadow-env-words)). C unless marked:

| env | Value | Kokiri / Deku / HF captured |
|---|---|---|
| 0x370 | `[scene+0xdcc]` = palette value 0x5e RainExposureRate (0x80494ce8) | 0.4 / 0 / 0 |
| 0x374 | `[scene+0xdd0]` = palette value 0x7e HumidityWetRatio (0x80494cf0) | 0.5 / 0 / 0 |
| 0x378 | P RainFallIntensity (+0x15c) × clamp(v, 0.5, 1), v = `[scene+0xe58]` × `[scene+0xe5c]` / 1080 (0x80494cc0..0x80494d3c) | 0.2 ×3 |
| 0x37c | 0 | 0 |
| 0x3d0 | `[scene+0x1528]` = GameBancParam SceneShadowSetting.CloudShadowFadeInStart (0x804985c8) | 10 / 0 / 0 |
| 0x3d4 | 1 / `[scene+0x152c]` = 1 / CloudShadowFadeInRange (0x804985d4) | 0.05 / inf / 0.02 |
| 0x4b0..0x4b8 | P CausticsDir (+0xbc) × t / P CausticsFrameCycle (+0xc8) | (1.694, 8.469, 1.694) |
| 0x4bc | P CausticsUVScale (+0xe0) | 0.3 |
| 0x4c0..0x4c8 | P CausticsColor (+0xa4) × `[scene+0xe78]` (CausticsIntensity) | 150000 / 130 / 1e6 |
| 0x4cc | min(`[scene+0xdc4]`, `[scene+0xdc8]`); `[scene+0xdc8]` = 0 in rendering mode 1 (GameBancParam RenderingMode `Dungeon`), else 1, see [shadows.md](shadows.md) "The rendering mode" | 1 / 0 / 1 |
| 0x4d0..0x4d8 | P CausticsReflectionDir (+0xcc) × t / P CausticsReflectionFrameCycle (+0xd8) | (−0.381, −1.906, 0.381) |
| 0x4dc | P CausticsReflectionUVScale (+0xdc) | 0.2 |
| 0x4e0..0x4ec | P CausticsColor × `[scene+0xe7c]` (CausticsReflectionIntensity) | 1 / 300 / 150000 |
| 0x4f0 | `[[scene+0xc60]+0x29c]` | 0 ×3 |

The sources, C unless marked:

- **The palette values.** `scene_env_wm_apply` stores them through `scene_env_value_get`.
  - 0x5e is ResEnvPalette +0x160 and 0x7e is +0x150. The getters are `f_8345dbd0` and `f_8345dd50` in
    `scene_env_palette_fields_visit`.
  - The store at 0x803dd058 writes `[scene+0xdd0]` every apply. The one at 0x803de1d4 writes `[scene+0xdcc]` with
    `[scene+0xdd4]` = min(2 × value 0x65, 1).
  - Kokiri's HumidityWetRatio 0.5 is `KokiriForest_Noon`'s. Its palettes set RainExposureRate to 0. The 0.4 matches
    `Kokiri.game__wm__ResWeatherInfluenceParam` (I). How a weather influence enters `scene_env_value_get` is not read.
- **RainFallIntensity.** It is not in `Default.bgyml`, so it takes the class default: 0.2, the default value
  `g_83f2819c` that the ModelSceneEnvParam field visitor `f_831c3660` passes with +0x15c (0x831c5044). The reader
  (0x80494cf4..0x80494d30) takes P = `[[scene+0xd28]+0x150]` and follows the same `$parent` chain as
  `model_component_calc`'s ChemicalParam (`blocks-camera.md`): the value is read from the first object on the chain
  whose byte +0x1f1 bit 0 is set, or from the last one (the loop 0x80494cfc..0x80494d2c, 0x80497520..0x8049754c).
  `[scene+0xe58]` is the BaseResolution-clamped frame size (`display_base_resolution`).
  `scene_resolution_update` writes `[scene+0xe5c]` at 0x831f3f48 (the run's lr 0x831f3ee4 is the call to
  `dynres_config_update` just before it). The store is `[scene+0xe58]` · s / `[scene+0xe50]` (0x831f3f08..0x831f3f48),
  where s is chosen in this order:
  - when `[scene+0xe20]` & 0x18 is nonzero: s = 0.5 if bit 4 is set, else 0.75;
  - otherwise, when `[scene+0xe2c]` bit 3 is set: s = the float in the low word of `dynres_config_update`'s return.
    Byte 4 of that return sets the bit: 0 sets bit 3, and 1 sets bit 0 instead (0x831f3ee4..0x831f3f04).
  - Otherwise the word is not written.

  The capture's 1.0 → 0.75 (p7–13) → 1.0 fits the first case for a few frames, then the second (I). `[scene+0xe50]` is
  not named.
- **CloudShadowFadeIn.** The field visitor `f_831cdf50` names +0x3c Start and +0x38 Range. `f_80839fc0` (tail-called
  from `scene_rendering_mode_apply`) copies them to `scene+0x1528` / `+0x152c`. KokiriForest_Child sets 10 / 20 and
  HyruleField_Child 0 / 50. InsideTheDekuTree sets neither, so the class default applies (0 / 0, I).
- **The caustics clock t = `[scene+0xd80]`.** `f_8049a790` adds the frame step `[arg1+0x3b40]` each frame
  (0x8049a814..0x8049a824). It subtracts L when t ≥ L, where:
  - L = ReflectionFrameCycle × FrameCycle × |1 / (the product of Dir's and ReflectionDir's components, a 0 taken
    as 1)|;
  - with the defaults, L is 9e7, so t does not wrap in practice;
  - t is 1524.5 in Kokiri, 1513.4 in Deku and 1531.5 in HF at present 1500 (I: about one per frame).
- **The override.** When `[scene+0xe80]` == 1, `[scene+0xe84]` (u32 as float) replaces FrameCycle and
  `[scene+0xe88..0xe90]` replaces Dir (0x80498f80). The writer is not read.

**What the FS does with them (C for the reads, I for the meaning).**
- **The wet term** (the SPIR-V near %2965..%3137):
  1. wet = sat(max(max(0, s × c5[0x328]), max(m, env 0x374)) + env 0x37c). Here m is the max of a sampled pair,
     and s is a sampled value.
  2. When c5[0x324] != 0, the albedo moves toward a darkened copy by sat((wet − 0.45) / 0.55). The 0.45 matches
     MinValidWetRatioAlbedo.
  3. env 0x378 scales the same s × c5[0x328] (%3292).
  - The tunnel wall's c5 has 0x324 = 0.775 and 0x328 = 1. So with the game's 0.5, the wall's albedo is wetted, and
    with the zoo's 0, it is not.
- **The caustics.** env 0x4b0..0x4cc feed the caustic sample; its form is not traced.
- **env 0x4f0.** The FS also reads it. It is `[[scene+0xc60]+0x29c]` (0x804980f4); its source object is not read.
  It is 0 in every capture (the word at 0x4f4 is 0.15 / 0.17 / 0.12).
- **The vertex path.** The zoo draws the tunnel wall with VS `59a6bbb603ae0214`; the game uses task+mesh
  `98a50f9353dce7ec`. Their N·L inputs to the shared FS are not compared (U).

The zoo binds system textures by sampler name. The game binds by slot:

1. `g_84c274d0` holds 32 `{char*, u64 length}` names.
2. The shading-model setup (the loop at 0x8017f178, inside `vfx_boot_effect_setup`) matches each name against the
   program's sampler dictionary and stores its location byte per stage (0xff none) at `table+8+4*i`.
3. `draw_material_bind` loops i = 0..29 (`cmp x21, #0x1e` at 0x800939ac) over the program's slot mask and binds
   `table[view_ctx[+0x189+16*i]]` at that location (0x80093a98).
4. `system_texture_table_write` 0x80667d20 fills the handles from the view's 30 texture objects at `ctx+0x20+8*i`.

Names 30 and 31 (`gsys_lightmap_diffuse`, `gsys_lightmap_specular`) are matched but not bound by this loop. The view's
texture objects carry their formats and samplers (+0x68 texture id, +0xf2 sampler id, +0xc0..+0xe6 sampler
parameters); those are not decoded. The captured formats, sizes and samplers per slot are in the JSON
(`system_textures.observed_*`).

### Recipe: slot 26 `gsys_user2` is the scene height map (C)

The far models (FarWheat, MiddleMountain, FarMountain, Rock_C_04, all `o_far_material`) sample `gsys_user2` as a
texture. It is the scene's height map, not a shadow map: the same handle that the water sim reads as cHeightMap
(`ctx+0xf0` = `ctx+0x20+8*26`, [water.md](water.md)). In the HF capture (verify_hyrulefield_child, present 1500),
both use handle 0x19500816. That handle is texture id 2070, `HyruleField_Child`: 1800×1380, 8 layers, NVN format 0x6
(R16_UNORM, `Tex/HyruleField_Child.bntx`). Its sampler is 405: min 5, mag 1, wrap 5/5/5, border 0.

1. **Load.** `scene_height_map_load` 0x80843bd0 runs on the scene's "Main" stage:
   1. It walks up to the stage whose +0x3c5 bit 0 is set and reads that stage's HeightMapParam (`[stage+0x168]`).
   2. If its `FtxbName` (`f_8048f3f0`) is non-empty and `[scene+0xbe0]` exists, `f_80843f20(g_84eb3030, FtxbName, 0)`
      requests the texture by name (0x80843e1c).
   3. `f_80793250` builds a descriptor from the texture. `texture_object_assign` 0x809eded0 copies the descriptor
      into `[scene+0xbe0]`+0x10.. and sets its +0xa bit 0 (0x809ee080).
   - The scene is `[[g_84e5e258]+0x1e8]`.
2. **Bind.** `view_system_slots_env_write` 0x803503c0 runs per view, with x0 = `[scene+0xbe0]` (`dynres_update`
   0x8007cd00..0x8007cd14). If ctx+0xa bit 1 is clear, it writes slot 26 at 0x8035054c:
   - `[scene+0xbe0]`+0x10 when that object's +0xa bit 0 is set;
   - else `[g_84ea1ba8+0x20]`, if non-null. The Sage capture binds Black2DArray here: RGBA8 (0, 0, 0, 255),
     0x41cb1c00 (I, from the capture).

   The layer and the mapping come from env 0x390 / 0x3a0 (cHeightMapParam0 / 1, `scene_env_height_map_params`).

## Recipe: env 0x2d0..0x7a8, field by field

env = S + 0x210, and item = S − 0x20 (the 0x8d0-byte items at `[scene+0x990]`), so env = item offset + 0x1f0. Every
writer below loops over all items (count from vfunc +0x228 of `[[x28]+0x58]` in `scene_env_wm_apply`). W is
`scene_env_wm_apply`'s x19 (the WorldMgr env object + 0x10). C unless marked:

| env | Writer | Value |
|---|---|---|
| 0x2b0 / 0x2c0 | `scene_env_procedural_lights` | light set [+0x30], the table above |
| 0x2d0..0x34f | not found | the stride-32 table (below) |
| 0x350..0x37c, 0x3c0..0x40c, 0x410..0x44c | `scene_env_procedural_update` | the recipes above |
| 0x470 / 0x480 | `scene_env_procedural_lights` | `dir_add_spec` and the blend, above |
| 0x490..0x4ac | `scene_env_procedural_update` | the hemisphere colours, above |
| 0x4b0..0x4ec | `scene_env_procedural_update` | the caustics words ("The wet, cloud-fade and caustics words"); HF 0x4d0 = (−0.372, −1.86, 0.372, 0.2) and 0x4e0 = 150000 ×4 are CausticsReflectionDir × t / cycle and CausticsColor × CausticsReflectionIntensity |
| 0x4f0, 0x4f4 | `scene_env_procedural_update` (0x804980f8, 0x804982f4) | 0x4f0 as above; 0x4f4 not traced |
| 0x518, 0x520, 0x538, 0x53c | not found in `scene_env_procedural_update` | HF 0.5, 1.05, 0.001, 20: U |
| 0x540..0x5b0 | `scene_env_procedural_lights` | light set [+0x18], [+0x10], [+0x20], [+0x28], above |
| 0x5c0..0x5d4, 0x5e0..0x5ec, 0x5f0..0x60c | `scene_env_procedural_update` (0x80494bdc.., 0x80498640.., 0x8049810c..) | not traced field by field |
| 0x610..0x70c | `scene_env_procedural_update` (0x804986d0..0x80498798) | 0x620..0x638 = 0; 0x640..0x680 eight qwords; 0x700..0x70c the ModelSceneEnvParam words |
| 0x720..0x76f | `scene_env_wm_apply` (memcpy at 0x803dcf9c) | 0x50 bytes from W+0xa08 |
| 0x770 | `scene_env_wm_apply` (0x803dcf00) | float(W+0x864, the clock in seconds) × 1/86400 (`g_83e60a10`): the day fraction. Skipped when byte W+0x850 == 1 |
| 0x780..0x788 | `scene_env_wm_apply` (0x803dcd08..0x803dcd18) | W+0xb7c, +0xb80, +0xb84. Only when `[G+0x1e8]` exists and its byte +0xe20 bit 1 is set |
| 0x790..0x79c | `scene_env_wm_apply` (0x803dcf68..) | W+0x9e0, +0x9f0, +0x9f4, +0x9e4 |
| 0x7a0..0x7ac | `scene_env_wm_apply` (0x803dcf8c..) | W+0x9e8, +0x9f8, +0x9fc, +0x9ec |

The writers of W+0x9e0..+0x9fc, W+0xa08..+0xa57 and W+0xb7c..+0xb84 are not traced (U). By position next to the sun
vector W+0xb2c, W+0xb7c may be a second sky direction (I).

**The stride-32 table at env 0x2d0 (U).** `scene_env_procedural_init` 0x80dd9970 zeroes S+0xc0..+0x15f, which is env
0x2d0..0x36f. `scene_env_procedural_update` writes from env 0x350, so the table is 0x2d0..0x34f: four 32-byte entries
(I). HF has 0x2d0 = (0.3385, 0.0651, 0.0091) and 0x300 = (15, 15). No store to item+0xe0..+0x15f was found in
`scene_env_procedural_update`, `scene_env_wm_apply`, `scene_env_procedural_lights` or the other item writers
(`exposure_env_set`, `scene_env_state`, `f_80dd86d0`, `texdata_model_procedural`). The indexing texel's texture
and slot are not traced.

**Words that differed from the captures.** With the light set, caustics, day fraction and the handed-over words
written, these words of the range differed from the four captures (HF child, Kokiri, Deku, HF adult; `verify.py
inputs`, bank c6). Their writers, from `scene_env_procedural_update` 0x80494700 (code offset = env − 0x1f0) unless
marked:

| env | Captured | Writer and source |
|---|---|---|
| 0x350..0x358 | (0.235273, 0.0586068, 0.0618838) in all four | C: at 0x80495fd8..0x80495ff8, each word moves toward its target by the weight w = `[scene+0xdd4]` (x += w × (target − x)). Target = C.rgb × 10^(8·C.a − 7) + (1 − M.rgb) × 10^(8·M.a − 7), with C at +0x3c and M at +0x70 of the water fog object O. O is `[data+0x38]` (flag +0x1d6) of the ModelSceneEnvParam data `[[scene+0xd28]+0x150]`; its fields use the `$parent` fallback. I: the values are exactly those of `Default.game__gfx__ModelSceneEnvParam`'s WaterFogParam entry with WaterFogType `Fishing` (1447827492): Color (0.84706, 0.91765, 0.95294, A 0.62), MulColor (0.094118, 0.8, 0.788235, A 0.8). They are not the file's FishingWatermTurbidityParam values, which the visitor pairs with flag +0x1d6. Why that entry is used is U |
| 0x35c | 0 | C: moves to 0 by the same weight (0x80496004) |
| 0x360, 0x364 | 2, — | C: 0x80496038..0x804960e0 moves 0x360 toward O+0x68 (flag +0x9b) and 0x364 toward O+0x38 (flag +0x9c) by w; 0x368 and 0x36c move to 0. I: 0x360 = that entry's FarDensity (2) |
| 0x3c0, 0x3c4 | 0x3c4: 0.05 (HF, Deku), 0.1 (Kokiri) | C: `[scene+0x1508]` and `[scene+0x150c]` (0x80498358..60). `scene_env_wm_apply` stores them at 0x803dcc8c / 0x803dcc90 from the WorldParam: StaticDepthShadowClampMin (+0x10c) and StaticDepthShadowClampMax (+0x108, flag +0x19e), with `$parent` fallback. KokiriForest_Child sets ClampMax 0.1; HyruleField_Child and Dungeon do not set it, so 0.05 is the class default (I: the captures) |
| 0x3e0..0x3ec | — | C: with the static shadow on (b`[[sp+0x98]+0x22d]` == 1 and b`[scene+0xe35]` & 0x60 == 0): e = max(StaticDepthShadowEndDist, 1e-7) and b = max(BakeShadowStartDist, 0), both from ModelSceneEnvParam. Otherwise e = 1e-7 (g_83e61094) and b = 0. Then 0x3e0 = max(b, 0), 0x3e4 = e, 0x3e8 = b, 0x3ec = e |
| 0x3f0..0x404 | HF and Deku (1/8192, 1/8192, —, 0.5, 1e-7, 5) | C: written on both paths, so also with no static shadow. With sb = `[scene+0xba8]`: `[sb+0xc20]` = e (0x8049852c); 0x3f0 = 0x3f4 = `[sb+0xb88]` × 8.138021e-5 (g_83e60944); 0x3f8 = `[sb+0xba4]`; 0x3fc = `[sb+0xba8]`; 0x400 = e; 0x404 = `[sb+0xc24]` + e. sb is the LocalDepthShadow object. `local_depth_shadow_ctor` 0x80d05a10 sets +0xb88 = 1.5 (0x80d05ba0), +0xba4 = 0 (0x80d05c0c), +0xba8 = 0.5 (0x80d05c20) and +0xc24 = 5 (0x80d05c70), and no other store to them is found (C for the constants). So 0x3f0 = 0x3f4 = 1.5 × 8.138021e-5 = 1/8192, 0x3f8 = 0, 0x3fc = 0.5 and 0x404 = 5 + e, matching the captures |
| 0x450 | Kokiri 1, Deku 1 | C: `[scene+0x1534]` (0x804985f8). Its writer is not found by an immediate-offset store scan (U) |
| 0x454 | Kokiri 0.2, Deku 0.5 | C: 0x8049861c: 0.2 (g_83e60998) when the rendering mode b`[[g_84c9e740]+0x2e5]` is 0, else 0.5. Kokiri and HF are mode 0 and Deku is mode 1 (see [shadows.md](shadows.md) "The rendering mode") |
| 0x4f4 | Kokiri 0.15 | C: `[scene+0xeb0]` (0x804982f4), stored by `scene_env_wm_apply` 0x803dd104 from palette value 0x3a. I: SSRIntensityScale, by the palette visitor's field order (the field after CausticsShadowAffectedRatio, 0x39) |
| 0x500, 0x508 | Kokiri 1, −0.5 | U: no store at code offsets +0x310 / +0x318 in `scene_env_procedural_update` |
| 0x710 | u32 1000 | U: not stored by `scene_env_procedural_update`, which writes 0x708 and 0x70c at 0x80498784 / 0x80498798 |

Run request: in Hyrule Field, write-watch item 0 of `[scene+0x990]` at +0xe0..+0x15f, +0x328..+0x34c and +0x5f0..
+0x5f8 for two frames and log each writer's PC and LR. Read W+0x9e0..+0xa57 and +0xb7c at the same time. In FS
`6d777b494c130e88`, log which texture's texel forms the table index. Tracked as A23 in [run-requests](run-requests.md).
The words still U in the table above are tracked as G3.

## Open questions

- The light classes' names (`g_84caa4b8`, `g_84caa4c0`, `g_84caa4c8`, `g_84cb5788`), and which asset fields feed
  +0x128, +0x150, +0x178 and the per-view arrays.
- Member 7 (0x190, float4[6]): no writer found.
- The roles of the system texture slots the common opaque program does not use (0, 2, 3, 6, 10, 11, 13-17, 21, 24, 27-29). Slot 26 is the height map (see above). Slot 25
  (`gsys_user1`) is noise generator 1's 3D texture, sampled by the tree leaf and billboard prepass programs
  (`foliage.md`, "Recipe: the spruce trees' crowns").
