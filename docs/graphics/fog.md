# Fog: every pass that fogs the frame, its gate, and its inputs

C = confirmed (code or a capture), I = inferred, G = guess. Addresses are guest addresses; "env" is the environment
block (`gsys_environment`, the composite's c4, [blocks-environment.md](blocks-environment.md)); "item" is one 0x8d0-byte
procedural item at `[scene+0x990]` (env offset = item offset + 0x1f0); "sky" / P is the agl sky object `[scene+0xc98]`
and its "sky" parameter values (value = param + 0x18, `sky_lut_set_construct` 0x80cfc060); "wm" is the wm environment
object (`scene_env_wm_apply`'s x19). Written 2026-11-25 (deep RE, then "Deep RE 2" the same day).

**Summary of what fogs a frame (C):**

- **The sky fog** (scatter fog + "adhoc" normal fog) is computed in the composite from env 0x640..0x68c. Its words are
  traced to the palette below (section 2). In all three samples the normal fog's alpha (env 0x68c) is **0**, so only
  the scatter fog (density env 0x668: Kokiri 0.85, Hyrule Field 1.6, Deku 0) acts.
- **The ground fog, haze banks and clouds** are **vfx** (NintendoWare Vfx3 emitters placed by the scene's banc as
  `EftLoc_*` effects). The game draws them into the 960x540 pre-pass pair (DrawPass 5 and 3) and the reduce buffer
  (DrawPass 22 / 21). The composite then applies them (section 4). The zoo clears these targets, so it loses all of them.
- **The Deku / Kokiri ground fog** also has a **fluid fog** (`pass_fluid_fog`, prog `128f711b`), which draws into the same pair
  from the fluid simulation (section 5).
- **The volume fog** (froxels) is built and run by the zoo (post-chain.md 3a); its open inputs are in section 7.

## 1. The passes, in GPU order

| # | Pass | Recorder (address) | Gate | Writes | Details |
|---|---|---|---|---|---|
| 0 | fluid simulation (7 compute dispatches, 512x512 grids) | `pass_fluid_sim` 0x802adf20 | the fluid object `[scene+0xb68]`: +0x30 == 1, +8 bit 3 | the fluid grids (fluid fog's c2+0x20 is the 512x512 id 865 in both samples) | frame-passes.md M7e. C: all 7 keys dispatched in sample_dekutree and sample_kokiri_day (6f2a263d, 0f3a461a, 45ab4d73, a95d2355, 14058c1a, 9273a012, 35de103a), 5 in hyrulefield (the log stops before the last two, U) |
| 1 | volume fog froxel chain: 879, 881, 882, 889 (async compute, kind 5) | `f_802b22a0` (frame-passes.md M27a); set-up `gfx_volume_fog_init` 0x80b64d80 | the palette's VolumeFogIsEnabled (I: the zoo's gate) | set A / set B 128x72x96 volumes | post-chain.md 3a (C: run by the zoo) |
| 2 | fog pre-pass depth " Depth For FogPrePass " | `pass_fog_prepass_depth` 0x8028a7f0 | fog object +0x18 == 1, +0x38 bit 0 clear | `cWaterDepth` D32 1920x1080 (water key draws) | frame-passes.md M27i |
| 3 | fog half depth | `pass_fog_half_depth` 0x80289590 | as 2 | `cHalfNLD` 960x540 R32F | frame-passes.md M27i |
| 4 | **ReducePrePass** (vfx DrawPass 0x16 = 22) | `pass_reduce_prepass` 0x8027a310 → `vfx_draw_by_method` 0x8027bfe0 (w3 = 0x16) | the fog gates, `[[g_84ca2bc8]+0x13ee]` bit 6, `vfx_group_has_emitters` 0x8027be40 for group 0x400000 | fog view +0x310, 960x540 RGBA16F, cleared (0, 0, 0, 1) | section 6 |
| 5a | fluid depth "Fluid 2dVolume New Depth" | `pass_fluid_depth` 0x802ad020 from `pass_fog_water` 0x8028b20c | fog +0x19 == 1 and the fluid object set | a 960x540 depth (prog `0e5d6287`, c0 -1) | C (Deku rt 37, Kokiri rt 41) |
| 5b | **FogPrePass pair: vfx DrawPass 5** | `pass_fog_water` 0x8028b110 → `pass_rt_setup` 0x8028bc1c (clear flags 3, 3; colour fog +0x28 = (0, 0, 0, 1)) → `vfx_draw_by_method` 0x8028bc3c (w3 = 5) | the fog gates; section 4 | both pair targets bound together (section 4) | section 4 |
| 5c | **fluid fog** | `pass_fluid_fog` 0x80295650 from 0x8028be98 (and 0x8028c428) | section 5 | the pair, no clear (`pass_rt_setup` flags 0, 0 at 0x8028be7c) | section 5 |
| 5d | **FogPrePass pair: vfx DrawPass 3** | `pass_fog_water` → `pass_rt_setup` 0x8028c0f0 (flags 0, 0) → `vfx_draw_by_method` 0x8028c114 (w3 = 3) | as 5b | the pair | section 4 |
| 6 | **composite TYPE 2** (fog_pre_pass variation 2, `2407c9a1…`) | `f_802a7380` (`[scene+0xb80]`, the fog object: `fog_object_ctor` 0x80dd9800, `fog_object_init` 0x80dd9ae0) | every frame | the scene colour, in place | section 3, post-chain.md 3 |
| 7 | **fog TYPE 3**, the reduce-buffer composite | `pass_fog_type3` 0x802a54e0 < `pass_vrs_bilateral`+0x404 | fog +0x18 == 1, +0x38 bit 0 clear, fog view +0x10 (pass 4's target) set | HDR colour, ONE + dst·SRC_ALPHA | section 6, post-chain.md 10 |

Besides these, every Model / foliage FS applies its own distance fades from env 0x3c8..0x3f0
(blocks-environment.md), and `sky_draw` 0x802a5e20 fogs the sky from its own view block (sky.md; its +0x70..+0xb0 are
the same sky params as section 2). The sky draw has no clouds: the clouds of Hyrule Field are the DrawPass 5 vfx
(section 4).

## 2. The env sky-fog words (0x640..0x68c): writer and every source (C)

**Writer:** `scene_env_procedural_update` 0x80494700 (from `scene_env_state`), for each view, into the item
`x28 = [scene+0x990] + i·0x8d0` (i = the view byte `[x25+8]` when below the count `[scene+0x988]`, else 0;
0x80494a38..0x80494a4c).

1. It first fills **item+0x600..+0x64c (env 0x7f0..0x83c)**, in B14 (0x80494a78..0x80494b84) or B230 (0x80495a80).
2. It then copies them, reordered, to **item+0x450..+0x49c (env 0x640..0x68c)** at 0x804986b8..0x80498748: env 0x640
   ← 0x7f0, 0x650 ← 0x810, 0x660 ← 0x800, 0x670 ← 0x820, 0x680 ← 0x830 (8 bytes each step). The captures hold both
   copies with the same values (sample_kokiri_day env 0x640..0x68c = 0x7f0..0x83c reordered, C).
3. `ubo_env_user_data_set` copies the item into env m9 (blocks-environment.md).

**Gate (the distance-fog switch).** B14 runs only when all of these hold (0x80494a50..0x80494a74):
- sky `+0xbc0` has bits 2 **and** 6 (`bics wzr, 0x44, w9`);
- the sky's first view set `[sky+0x528]` has byte +0 == 1 and byte +2 == 1.

Otherwise B230 writes the "fog off" defaults.

| env | item | B14 (the sky is on) | B230 (off) | sample_kokiri_day / dekutree / hyrulefield_child |
|---|---|---|---|---|
| 0x640 | +0x600 | `1 / (P[0x8a0] − P[0x880])` = 1 / (scatter_fog_far − scatter_fog_near) | 0.0005 (0x3a03126f) | 6.667e-5 / 6.667e-5 / 0.0005 |
| 0x644 | +0x604 | `P[0x880] · that` (near / (far − near)) | 0.00005 (0x3851b718) | 0 / 0 / 0 |
| 0x648 | +0x608 | `P[0x860]` (= wm+0xb5c, `scene_env_wm_apply` 0x803dbd30..34; the name is U) | 0 | 0 |
| 0x64c | +0x60c | `[scene+0xde8]` = palette **SfParam_oppositionscale** (value 0x81, ResEnvPalette +0x178; stored at 0x803dbf50) | 0 | 3 / 3 / 3.5 |
| 0x650 | +0x620 | `1 / (P[0x940] − P[0x920])` = 1 / (adhoc_fog_far − adhoc_fog_near) | 1 | 1/600 in all three |
| 0x654 | +0x624 | `P[0x920] · that` | 0 | 0 |
| 0x658 | +0x628 | **the switch:** `[scene+0xe34]` bit 17 clear ? 1 : 0 (0x80494b48..0x80494b60) | 0 | 1 |
| 0x65c | +0x62c | 1.0 | 0 | 1 |
| 0x660 | +0x610 | `fmaxnm(max(P[0x8e0], 0), eps)`: scatter_fog_atten | 1 | 15 |
| 0x664 | +0x614 | `max(P[0x900], 0)`: scatter_fog_horz | 1 | 2.4 |
| 0x668 | +0x618 | `max(P[0x8c0], 0)`: **scatter_fog_density** | 0 | 0.85 / **0** / 1.6 |
| 0x66c | +0x61c | the view set's +0xb74 = −sqrt(sat(1 − (Rg / (Rg + (y + altitude_offset)/1000))²)) (`sky_atmosphere_block_write`, sky.md) | 0 | −0.0062 / −0.0057 / −0.0069 |
| 0x670 | +0x630 | `fmaxnm(max(P[0x960], 0), eps)`: adhoc_fog_atten_grd | 1 | 1 |
| 0x674 | +0x634 | not written by B14 (B230 writes 0, the 64-bit store at 0x80495acc) | 0 | 0 |
| 0x678 | +0x638 | `fmaxnm(max(P[0x980], 0.5), eps)`: adhoc_fog_atten_sky | 1 | 1 |
| 0x67c | +0x63c | `1 − min(max(P[0x9a0], 0), g_83e61200)`: 1 − adhoc_fog_atten_minscale_sky | 0 | 0.7 |
| 0x680..0x688 | +0x640..+0x648 | `P[0x9c0..0x9c8]`: adhoc_fog_color.rgb | (1, 0, 1) | 0 |
| 0x68c | +0x64c | `P[0x9cc]`: adhoc_fog_color.a | 0 | **0** |

- **The switch's bit 17.** No setter was found. `re field 0xe34` / `0xe36` show only these:
  - the constructor-like `f_80eca420` zeroes the byte +0xe36 (0x80eca878);
  - `gfx_scene_ext_setup` 0x80b64718 sets bit 27.
  - So in every sample the switch is 1 whenever B14 runs (C: 1 in all three captures). The bit's meaning is U.
- **`eps`:** 0x35a00000 (1.19e-6), loaded at 0x80494b28 for the `fmaxnm`s.

**Implemented (zoo slice 49):** `sky_fog_words` / `sky_set_b74` (zoo/render/sky.cpp) write env 0x640..0x68c and the
item copy 0x7f0..0x83c as above; all 40 words equal the captures bit for bit in sample_kokiri_day, sample_dekutree,
sample_hyrulefield_child and texdump2_sage. Two clears after the copy are in the code (C, scene_env_procedural_update):
env 0x68c = 0 when the volume fog object's (`[scene+0xc50]`) byte +0x1274 is 1 (0x804987a4..0x804987b0), env 0x668 = 0
when its byte +0x1275 is 1 (0x804987b4..0x804987c0 → 0x80498b70). `scene_env_wm_apply` stores both (0x803db968): +0x1274
= 1 when the palette's VolumeFogIsEnabled (flag getter `f_803e7840` index 0x10, +0x24c) holds and wm+0xcf8 bit 4 is
clear; +0x1275 = 1 there when **VolumeFogDisableScatterFog** (index 0x11, +0x249) holds (0x803db1b8..0x803db1dc). So the
zoo's VolumeFogDisableScatterFog rule is the code's (Deku's and Sage's 0x668 = 0 while their item +0x618 = 0.85), and
Sage's 0x68c = 0 is the other clear (its item +0x64c is 0.7).
Stopgap left: SfParam_oppositionscale's default 3 when no palette has the field (the ResEnvPalette constructor not traced).

**The sky params, from the palette** (`scene_env_wm_apply` 0x803da7d0, block 0x803dbd1c..0x803dbe80; gate `[scene+0xe20]` bit
1 and `[scene+0xc98]` set, 0x803dba00..0x803dba0c). The palette indices are those of `scene_env_value_get` 0x803da5b0,
which blends the active palettes by +0x28c (palette-chain.md). The names are the ResEnvPalette fields at the offsets
that `env_palette_value_get` 0x80478a60 returns, matched to `env_palette_fields` (block_layouts.json):

| P | param name (`sky_lut_set_construct`) | from | ResEnvPalette field (case → offset) |
|---|---|---|---|
| 0x860 | (unnamed word before `scatter_fog_near`'s object, zeroed 0x80cfc604) | wm+0xb5c | U |
| 0x880 | scatter_fog_near (default 1000) | value 0x43 | SfParam_near (+0x174, case 67 at 0x8047a7c0) |
| 0x8a0 | scatter_fog_far (8000) | value 0x44 | SfParam_far (+0x16c, 0x8047aba0) |
| 0x8c0 | scatter_fog_density | value 0x45, clamped ≥ 0; **0 when wm+0xcf8 bit 0** (B817 0x803dedb0) | SfParam_density (+0x168, 0x804790b0) |
| 0x8e0 | scatter_fog_atten (2.5) | value 0x46, ≥ 0 | SfParam_attenuation (+0x164, 0x8047aef4) |
| 0x900 | scatter_fog_horz | value 0x47, ≥ 0 | SfParam_horizontal (+0x170, 0x8047ae48) |
| 0x920 | adhoc_fog_near (1000) | `[scene+0x9f0]`+0x118 (below), or `f_803e57d0(wm+0x448, 9)` when `f_803dfcd0(wm+0x448 or wm+0x578, 8)` | FogStart (+0x128, case 77) |
| 0x940 | adhoc_fog_far (8000) | `[scene+0x9f0]`+0x138, or `f_803e57d0(wm+0x448, 0xb)` when `f_803dfcd0(…, 0xa)` | FogEnd (+0x124, case 78) |
| 0x960 | adhoc_fog_atten_grd | value 0x4f, ≥ 0 | AfParam_attenuationForGrd (+0x54, 0x804798b4) |
| 0x980 | adhoc_fog_atten_sky (0.5) | max(value 0x50, 0.5) | AfParam_attenuationForSky (+0x58, 0x8047afa0) |
| 0x9a0 | adhoc_fog_atten_minscale_sky (0.5) | the constant 0.3 (0x3e99999a, 0x803dbe6c) | — |
| 0x9c0..0x9cc | adhoc_fog_color | `[scene+0x9f0]`+0x178..+0x184 | FogColor (colour getter `f_803e2380` index 0x4c; C by value against Sage's 0x680) |

**`[scene+0x9f0]`** is a 0x1b0-byte object. `gfx_scene_ext_setup` 0x80b646cc makes it (constructor `f_80cff920`).
`scene_env_wm_apply` 0x803dad38..0x803db11c fills it each frame:
- **+0x178..+0x184 (adhoc_fog_color).** FogColor (`f_803e2380` 0x4c), then two adjustments:
  - lerped towards the constants `g_83e610b8`, `g_83e60bf4`, `g_83e6021c`, `g_83e6103c` by `wm+0xaf8` when > 0 (clamped
    ≤ 1);
  - then the area transition `wm+0xc80` (0..1) towards a target (`wm+0xc84..+0xc94`). Its curve is chosen by
    `f_803e7020(0x4c)`: 0 / 2 / 4 / 5 are a step at 0.5 or a pow curve, 0x803dadc4..0x803daed0.
  - The alpha can instead come from `f_803e57d0(wm+0x448, 7)` when `f_803dfcd0(…, 6)`.
  - **+0x184 = 0 when wm+0xcf8 bit 0** (0x803daf0c..0x803daf34).
- **+0x118 (adhoc near).** FogStart (value 0x4d), lerped towards −25 by wm+0xaf8, then the transition to wm+0xc90.
- **+0x138 (adhoc far).** FogEnd (value 0x4e), lerped towards 600 (0x44160000) by wm+0xaf8, then the transition to wm+0xc94.
- **`[scene+0xdbc]`** = max(value 0x53 CubeMapFogDensityScale (+0xb0), `g_83e6140c`) (0x803db138).
  - `scene_env_procedural_update` 0x8049496c..0x80494998 multiplies the second sky's (`[scene+0xca0]`, the cube capture's)
    adhoc alpha by `[scene+0xdb0]` (2^-EV, `exposure_env_set`) × `[scene+0xdbc]`.
- **wm+0xaf8** = wm+0xaf0 when > 0, else wm+0xaf4 (`scene_env_wm_update` 0x803ce850..0x803ce860). Its sources are not
  traced.
- **The transition targets.** wm+0xc84..+0xc94 are copied from a record at x20+0x9f0..+0xa00, and wm+0xc80 ramps by
  wm+0x870 × rate (`scene_env_wm_update` 0x803d0f94..0x803d1038). The record's owner is not traced (I: an area fog
  override).
- **wm+0xcf8 bit 0** (zero the scatter density and the adhoc alpha): no writer found. `re field 0xcf8` shows only
  `scene_env_wm_update`'s RMWs of bits 9, 10 and 16..19.
  - Correction (deep RE 5): the zoo's "VolumeFogDisableScatterFog → 0" **is** the code's rule. It is the env 0x668
    clear after the copy (`scene_env_procedural_update` 0x804987b4..0x804987c0 → `str wzr, [x28, #0x478]` at
    0x80498b70 when the fog byte +0x1275 is 1), and +0x1275 is set from the flag getter's index 0x11 in
    `scene_env_wm_apply` (stored with +0x1274..+0x1277 by one `str w8, [x27, #0x1274]` at 0x803db968). See the
    "Implemented" note above. The earlier "(G)" here was wrong.

**Interpolation over time of day:** `scene_env_value_get` blends the active palettes by +0x28c (palette-chain.md). The
palettes are `Pack/EnvPalette.pack` → `WorldMgr/ResEnvPalette/<name>`, with `$parent` fallback through the field visitor
`scene_env_palette_fields_visit` 0x834552c0.

## 3. The composite (TYPE 2): what it computes from those words (C, IR of `2407c9a14d62a1d6`)

`work/irexec/irexec work/shadercensus/m0/oot.seed --key 2407c9a14d62a1d6 --ir | work/handover/tools/irssa.py`
(%-names below are that output's).

- **The switch.** `c4[0x658] != 0` (`FPUnordNotEqual32 0, c4[1624]`, IR %377) selects the block that computes the sky fog.
- **The scatter fog.**
  - Let `d` = the view distance (%318), `y` = the view ray's normalised y (%428), and `t_s = 1 − sat(d·c4[0x640] − c4[0x644])`.
  - LUT: `cSkyInScatter` (c2+0x48) at `u = 1 − (2/π)·acos(sat(−0.5·dot(ray, sun) + 0.5))` (the polynomial acos) and
    `v = 0.5·(2^(log2 t_s · c4[0x664])·(1 − c4[0x66c]) + c4[0x66c]) + 0.5`.
  - Amount: `sat((1 − 2^(log2 t_s · c4[0x660])) · c4[0x668])` (%569).
- **The normal (adhoc) fog.** `N = sat((1 − t_n^c4[0x670]) · (1 − c4[0x67c] · sat(y)^c4[0x678]) · c4[0x68c])`, with
  `t_n = 1 − sat(d·c4[0x650] − c4[0x654])`. Its colour is c4[0x680..0x688] (%590, %597, %612). The scatter term is
  weighted by `1 − N` (%606).
- **The sky pixels** (depth ≥ 0.9999). A second form (%907..%1016) uses:
  - `c4[0x64c]` (SfParam_oppositionscale) as `(0.5·dot + 0.5)·(c4[0x64c] − 1) + 1`;
  - `c4[0x668]·1.17647`;
  - `30 / max(c4[0x660], 0.1)`;
  - and `c4[0x648]`, which lerps the ray's origin (`p + (−p − c3[t])·c4[0x648]`, %670..%689; meaning I).
- **The volume and pre-pass steps** are as post-chain.md 3: `X·2^-(f·Mul) + f·Add`, then
  `out = FogPrePass.w · (BeforeWater.w · X + BeforeWater.rgb) + …`. The final colour is `%1623·(%220·X + %216.xyz)
  + (sky ? %207.xyz : 0)`: %216 / %220 are the pre-pass sample, %207 the other.
- **The zoo runs this shader as is**, so the composite is exact once its inputs are (sections 2, 4, 5).
  **Implemented (zoo slice 53):** sampler locations 4 = cWaterVolumeMask and 5 = cSkyInScatter as post-chain.md 3
  (the zoo had the sky LUT at 4 and Black at 5).

## 4. The pre-pass pair: which vfx draw into it, and how the game decides per scene (C)

**The draw call.** `vfx_draw_by_method` 0x8027bfe0 (x0 the fog object, w3 = the method) draws the vfx emitters whose
**DrawPass** channel equals w3. Its gate:
- fog +0x1a == 1 (0x8027c004);
- the view's byte +0x54de has bits 0 **and** 1 (0x8027c014..0x8027c024);
- `[[g_84ca2bc8]+0x13ec]` has bit w3 (0x8027c044);
- `vfx_group_has_emitters([[g_84ca2bc8]+0x1030], 0 or f_8007f690(), 1 << w3)` (0x8027c06c / 0x8027c08c).

The method numbers are the emitter's DrawPass values (vfx.md "DrawPass values"; `ptcl.py`'s `DRAW_PASS_NAMES`):

| method | `pass_fog_water` step | DrawPass name |
|---|---|---|
| 5 | 5b, the first draw after the clear | `sky_cloud+cubemap` (the `_1` variation also goes into the env cube) |
| 3 | 5d, after the fluid fog | `mid_fog_half` |
| 22 (0x16) | ReducePrePass (pass 4) | `fog_prepass`; 21 is `fog_prepass+half` (also the half-res particles) |

**The targets.** `pass_fog_water` allocates "FogPrePass AfterWater" and "FogPrePass BeforeWataer" (`dta_alloc`
0x8028b254 / 0x8028b290; BeforeWater stored at fog view +0, 0x8028b294). It copies both into the RT object's colour
slots at fog view +0x580 and +0x5d0 (0x8028b2b4.. and the memcpy to +0x610 at 0x8028b3f0).
- So the vfx draw with **both** targets bound as c0 / c1. Which slot each emitter's FS writes is decided by its shader
  (I: the slots are not followed per emitter).
- The depth slot (+0x790.., from the view record x25+0xcf8.., 0x8028b97c) is the half-res depth (I).

**The per-scene decision is data.** The emitters come from `EftLoc_*` effects placed in the scene's banc
(`Banc/<Scene>/<Scene>_{Child,Adult}_{Static,Dynamic}.bcett.byml.zs`). DrawPass counts per file (`ptcl.py` on
`romfs/Effect/<name>.Nin_Ounce_NVN2.vsetb.byml.zs`; C):

| Scene (banc file) | Effects | DrawPass 5 / 3 / 22 emitters |
|---|---|---|
| HyruleField Child Static | `EftLoc_Hyrule_Fog_DeathMountain_00` | 6 / 7 / 0 |
| | `EftLoc_Hyrule_Fog_HyruleCastle_00` | 0 / 21 / 0 |
| | `EftLoc_Hyrule_Fog_HyruleLakeArea_00` | 29 / 0 / 0 |
| | `EftLoc_Hyrule_Fog_Kokiri_00` | 6 / 1 / 0 |
| | `EftLoc_Hyrule_Fog_ZoraArea_00` | 5 / 7 / 0 |
| | `EftLoc_Hyrule_MorningFog_CameraEnvEffect_00` | 0 / 2 / 0 |
| HyruleField Child Dynamic | `EftLoc_HyruleField_KokiriFog_00` | 0 / 1 / 0 |
| KokiriForest Child Dynamic | `EftLoc_KokiriForest_MidFog_00`..`_07` | 0 / 2-3 each / 0 |
| | `EftLoc_KokiriForest_DekuArea_Fog_00`..`_02` | 0 / 4, 3, 6 / 0 |
| | `EftLoc_KokiriForest_WaterFall_DryIce_00`..`_04` | 0 / 4, 6, 2, 2, 2 / 0 |
| | `EftLoc_KokiriForest_WaterFall_DryIceGround_00`, `EftLoc_DekuTree_Fog_HideFace_00` | 0 / 0 / 1 each |
| KokiriForest Child Static | `EftLoc_KokiriForest_WaterFall_00` | 0 / 0 / 1 |
| InsideTheDekuTree Dynamic | `EftLoc_DekunoKiSama_HoleFx_00`..`_05` | 0 / 6, 4, 2, 5, 3 (01..05) / 0 |
| LostWood Child Dynamic | `EftLoc_LostForest_DryIceHint_00` / `_01` | 0 / 4 / 0; 0 / 0 / 2 |

**Checked against the samples' drawlogs** (kind 3, lr 0x8007b0c8, 960x540, present 1500; C for the draws). The
hyrulefield_child rt → method mapping below replaces the earlier GPU-order inference (which read rt 41 as method 5); it
is vfx.md §8's, made by matching every draw's code keys and c14 / record blocks to the effect files (I by that match):
- **hyrulefield_child.**
  - rt 41: 3 draws, the ReducePrePass, DrawPass 22: the static `Env_Fog_00/01/02` (`Single_Smoke`).
  - rt 42: 164 draws, the pair, method 5 (DrawPass 5; HyruleLakeArea, DeathMountain, Kokiri, ZoraArea, the static
    clouds; 113 not identified).
  - rt 44: 36 draws, the pair, method 3 (DrawPass 3; HyruleCastle, HrlField_Desert, ZoraArea SubPrt, KokiriEntrance).
  - So in Hyrule Field the ReducePrePass **does** draw (the DrawPass 22 emitters come from the static banc, which the
    per-file table above does not list for HF).
  - No fluid fog.
- **kokiri_day.**
  - rt 40: 6 draws (`Glow_Sphere_00_Fi`, `Smoke_DryIce_00_Fca`): the ReducePrePass.
  - rt 41: fluid depth `0e5d6287`. rt 43: fluid fog `128f711b`.
  - rt 44: 13 draws (`Smoke_Fog_00_Fia`), the MidFog, method 3.
- **dekutree.**
  - rt 37: fluid depth. rt 39: fluid fog.
  - **No HoleFx draw at this camera.** Its ground fog in this frame is the fluid fog alone (section 5).

What the vfx need (simulation, shaders, render state, bindings) is in vfx.md. The zoo has Navi's glow only.

Deep RE 9 (vfx-sim.md 1): all 164 rt 42 draws are identified by code keys; the 113 above are the Zora River waterfall
eset `Env_Hyrule_Fog_ZoraRiver_00` (107, created by the model `Land_HrlField_ZoraRiverFar_A_01`'s ELink user, not a
banc EftLoc), the sun `Obj_Sun` (1) and shared keys of HyruleLakeArea. The DP 22 static `Env_Fog_00..02` are
continuous ground-emitted emitters with RandomType 0 (vfx-sim.md 2-4: channel values, the captured particle sets, the
seed patch point 0x8127e494). The fluid fog's determinism (its only RNG draws, the patch point 0x8048c7cc, T's
origin, recentring) is fluid.md 5b. Deep RE 9b (vfx-sim.md 2a / 2b / 4): the Env_Fog esets come from the ELink user
`Camera`; their particles are the circle shape's divisions (count, angles and every random draw read) kept only where
a vertical ray (y + 1 to y − 600) hits the game's collision with normal y ≥ 0.05, at hit y + HeightOffset; the vfx
step is read per group at vfx mgr +0x1420 (patchable at 0x8007f238 / 0x8007f930 / 0x800803fc).

## 5. The fluid fog (the Deku / Kokiri ground fog) (C for the gates and the draw)

`pass_fluid_fog` 0x80295650 (x0 the fluid object `[scene+0xb68]`, x1 the pass context, w2 the view) draws one
`nvnCommandBufferDrawMeshTasks` (0x80295b38) with geometry mode 1, into the bound pair, without a clear. Gate:

1. fluid +8 has bits 9 and 10 (`bics 0x600`, 0x80295658), bit 12 (0x8029568c) and bit 6 (0x802956d4);
2. fluid +0x88 != 0;
3. `[[g_84e5e258]+0x1e8]` (the scene) has +0xc00 and +0xb60 set;
4. the active area record `fluid+0xa0 + k·0x220`, with k = byte +0x289c ? [+0x2898] : [+0x8c] (when k < 4, else
   record 0), has byte +0x1fe == 1 (0x802956d8..0x80295710).

**Bindings** (`f_802a67c0` slots 1, 5, 6, 7, 8, 9, 0xa, 0xb, 0xc, 0x10; ubo binds at 0x80295a98..0x80295b10;
`ubo_env_block_write` 0x80295c18 for the env).

**The capture** (sample_dekutree / kokiri_day `128f711b`, task+mesh, c0 97):
- u7.3 and u1.5 = 0x124cb6a00; u1.3 = the camera block; u1.4 = the env block;
- s1.0 = 0x124e70000+0x980000, s1.1, s1.2 = 0x120681f00+0xc0, s1.3 = 0x823c0580+0x40;
- c2+0x20 = the 512x512 fluid grid (id 865); c2+0x28 = a 560x500x20 array (Deku) / `KokiriForest_Child` 1360x1000x8
  (Kokiri); then the 960x540 half depth and the fluid depth.

**The fluid's areas** (Deep RE 3, C; fluid.md 3): each area actor reads its parameters in `fluid_area_param_init`
0x80ebd5d0 and registers its 0x219-byte record into slot Priority (`fluid_area_register` 0x81141960); the active area
is the enabled record with the largest Priority. Deep RE 7 (C): the "actor" is a Vfx3 VolumeRenderer, its
parameters are emitter channels (`<emitter>/VolumeRenderer/<Name>`, FarmHash64); the samples' areas are
`Env_2DVolume_KokiriForest_00` and `Env_2DVolume_InsideDekuTree_00` in `Effect/static` (values and the capture check
in fluid.md 3a). The sim, the cUBO and the depth draw are in fluid.md 4-6; the warm-up the zoo needs in fluid.md 5a.

## 6. The reduce buffer and fog TYPE 3 (C for the gates)

- **ReducePrePass.** `pass_reduce_prepass` 0x8027a310 clears fog view +0x10's target to fog +0x28 and draws DrawPass 22
  emitters (and 21's main pass). It records only when `vfx_group_has_emitters` finds group 0x400000 (bit 22).
  - In the samples the emitters are the waterfall / dry-ice effects of section 4's table.
  - The Kokiri rt 40 draws are this pass (I).
- **TYPE 3.** `pass_fog_type3` 0x802a54e0 composites that buffer into the HDR colour. It has the same gate plus fog
  view +0x10 set, binds slot 8 = fog view +0x310, and blends ONE + dst·SRC_ALPHA (post-chain.md 10).
- **cReducedBuffer.** M37c's sun occlusion (`pass_scene_dispatch` 0x8065fa70) reads `cReducedBuffer` = fog view
  +0x28, so these vfx also occlude the sun.

## 7. Volume fog inputs that the zoo still stands in for

Still untraced:
- The probe data behind ProbeReference (post-chain.md 3a "Open"; light-probes.md).

The noise, the SceneContext writer and its clock, and `cGlobalFogParams` are traced in 7b (deep RE 5).

The env words 0x5f0..0x60c come from the same item (`scene_env_procedural_update` writes env 0x5f0..0x60c directly,
blocks-environment.md). The zoo's values match the captures.

### 7a. Traced in deep RE 4 (C unless marked)

- **The fog object `[scene+0xc50]`** (`gfx_volume_fog_init` 0x80b64d80).
  - Texture objects have stride 0xc0:
    - `+0x30/+0xf0` and `+0x1b0/+0x270`: B10G11R11 ping-pong pairs.
    - `+0x330/+0x3f0`: R16F.
    - `+0x4b0/+0x570`: 64x36x96.
    - `+0x630/+0x6f0`: 64x36x48.
  - Views at `+0x7b0/+0x8a8/+0x9a0/+0xa98/+0xb90` (stride 0xf8).
  - The SceneContext ubo is at `+0x11c8`.
  - The current set is `fog+0x28 & 1`. The views given to the rest of the frame take the other set (water.md 6a).
- **The fog's system slots.** `pass_scene_pipeline` publishes fog `+0x7b0/+0x8a8/+0x9a0/+0xb90` as view slots
  11/2/27/28 (0x80661ab0..0x80661b10), gated on fog `+0x18 == 1`. Every forward draw then reads the accumulated
  volumes through them (water.md 6a).
- **Area parameters.**
  - `f_831d4040` visits the VolumeFogCommonParam fields.
  - `f_831d2870` visits the area param struct: `+0x38` Fog1Params, `+0x40` Fog2Params, `+0x48` NoiseParams names.
  - `f_82849ab0` resolves a FogParams name to its resource at `a0+0x20`.
- **The 882 binder `f_80297a60`.**
  - HeightMap = view slot 26 (user2).
  - SceneContext is bound at 0x80297cdc.
  - The noise volume: see 7b (C now).

### 7b. Traced in deep RE 5 (C unless marked)

- **View `+0x8a8`'s base is fog `+0x1b0`** (the second B10G11R11 pair, `+0x1b0/+0x270`). `add x28, x19, #0x1b0`
  (0x802b35dc) → `str x28, [sp, #0x10]` (0x802b3c74) → `ldr x26, [sp, #0x10]` (0x802b50d8) → the set select
  `umaddl x9, w8, #0xc0, x26` (0x802b5764) → `str x8, [x19, #0x8a8]` (0x802b5778). No other store to sp+0x10 and no
  other write of x28 lies between (asm scan 0x802b35dc..0x802b50d8). So the three published volumes are
  `+0x7b0` ← `+0x30` pair, `+0x8a8` ← `+0x1b0` pair, `+0x9a0` ← `+0x330` pair, each the non-current set.
- **The noise (#582 / id850) is noise generator 2.** `texdata_noise_generators` 0x809eb4a0 stores generator 0
  (caustics, 512x512x64) at `[holder+0x10]+0`, generator 1 (cellular, 64³) at `+0x1e0` (0x809eb5dc), generator 2
  (gradient "flow fBm", 64³, frequency (2, 2, 2), type +0x288 = 2) at `+0x3c0` (0x809eb680). The 882 binder loads
  `[[[scene+0xbd0]+0x10]+0x3c0]` when the count `+8` > 2 (0x80297c14..0x80297c2c) and binds its view `+0x160`
  (sampler `+0x1ea`) at texture name slot 12 (`[prog+0x70]+0xc0`, 0x80297c3c..0x80297c74). This settles
  post-chain.md 3a's "gen 2 by creation order" (C). The view system slot 12 (`view_system_slots_env_write`
  0x80350460..0x8035047c) is generator **0**'s view `+0xf8` (the caustics volume), not the fog noise.
  - Next to it, 882's texture slot 13 is `[scene+0xc60]`'s view `+0x200` (0x80297c80..0x80297cc0); the object at
    scene+0xc60 is not identified (U).
- **The SceneContext writer is `volume_fog_update` 0x80491580** (from `scene_env_procedural_update` +0xb8). It fills
  a CPU copy at `[fog+0x1250]` (0x39e0 bytes) and copies it into the SceneContext ubo's current copy (the copy
  nibble flipped at 0x80492178, `memcpy(…, [fog+0x1250], 0x39e0)` at 0x80492228, flushed at 0x80492280..). Every
  word of post-chain.md 3a's table, with its source (S = the CPU copy, a2 = the view, `[a2+0x18]` its camera):

  | S | written at | source |
  |---|---|---|
  | +0x00..+0x2f, +0x30 | 0x80491a44..0x80491a58 | `[a2+0x18]+0x00..+0x2f` (view matrix rows), the constant row `g_83e40770/78` |
  | +0x40..+0x7f | 0x80491a64..0x80491a84 | `[a2+0x18]+0x1a8..+0x1e7` (projection) |
  | +0x80..+0xbf | 0x80491a8c..0x80491a9c | `[a2+0x18]+0x30..+0x5f` (inverse view rows), the constant row |
  | +0xc0 | 0x80491aa0 | `math_mtx44_inverse([a2+0x18]+0x1a8)` |
  | +0x100..+0x17f | 0x80491ab8..0x80491b00 | last frame's S+0x00..+0x7f, kept at fog `+0x10e8..+0x1167` (refreshed 0x80491b34..0x80491b7c) |
  | +0x180 | 0x80491e70 | `max(fog+0x1258, g_83e60aac)` (fog +0x1258 from `scene_env_wm_apply` 0x803db970) |
  | +0x184 | 0x80491e7c | fog `+0x125c` (wm_apply 0x803db920) |
  | +0x188 | 0x80491e74 | **the clock** fog `+0xc88`: `+= [per-core g_84eb4b20 rec]+8` (the frame dt) each frame while `[a1+0x3b40] > 0` (0x804919d0..0x804919d4) |
  | +0x18c | 0x80491e78 | fog `+0x11a8`: fog `+0x126c` when byte `+0x1268 == 1` (0x80491b78); else unchanged when `[scene+0xb28]` is 0 (0x80491b98); else k = the number of the 28 words `[[scene+0xb28]+0x18]+0x6f54+0x10·i` below fog `+0x1264`, and k·`g_83e613d4` ≤ fog `+0x1260` ? max(v − r, 0.5) : min(v + r, 1), v the old value, r = fog `+0x11a4` × dt (0x80491bac..0x80491e34) |
  | +0x190..+0x198 | 0x80491ec0..0x80491ec8 | (fog `+0x1278/+0x127c/+0x1280` when byte `+0x1277`, else `[scene+0x9a8]+0x128/+0x12c/+0x130`) × `[scene+0x9a8]+0x178` |
  | +0x19c | 0x80491e88 | fog `+0x1288` |
  | +0x1a0..+0x1a8 | 0x80491f30..0x80491f38 | normalize(`[scene+0x9a8]+0x198..+0x1a0`), 0 below `g_83e604ac` |
  | +0x1ac | 0x80491f3c | fog `+0x11ac` = **last frame's** S+0x18c (0x80491f44), not 1 / z power |
  | +0x1b0..+0x1bc | 0x80491f4c..0x80491f68 | fog `+0x128c` (8 bytes), `+0x1294`, `+0x1298` (wm_apply 0x803db93c..0x803db948) |
  | +0x1c0 | 0x804918ec | the area fog count fog `+0x10c8` (not a light count) |
  | +0x1c4 | 0x80492080 | the frame counter fog `+0xc8c` (`+= 1` at 0x804915e8) |
  | +0x1c8 | 0x804920e0 | history on: (fog `+0x1c` < 1 and none of [S+0x200 changed (0x80491f74..0x80491fd8), `g_84eb7648+0x490` bit 1, the camera moved > 5 between last and this frame's inverse views (0x80492098)] ? the previous fog `+0x19` byte (1 when fog `+0x18` is 0; 0x804918f4..0x80491908) : 0) & (fog `+0x24` >> 1) |
  | +0x1cc | 0x80492110 | 0 |
  | +0x1f0..+0x1f8 | 0x8049204c..0x80492060 | **the wind**: fog `+0x1198..+0x11a0` `+= dt·[g_84c9e870]+0x46c · ([g_84c9e870]+0x478, +0x47c, +0x480)` (0x804919ec..0x80491a1c) |
  | +0x1fc | 0x80492064 | the exposure ratio: m = exp2(`[scene+0xda8]`)·s14 (s14's source U), kept at fog `+0x11c4`; 1, or when m and the last m both exceed 10, exp2(last EV − EV)·m / last m (0x80491ff0..0x80492038) |
  | +0x200..+0x208 | 0x8049206c..0x8049207c | fog `+0x1180` (when `[[g_84ca2e00]+0x20] == 1`) or `+0x118c` (0x80491f78..0x80491f98); +0x20c = 0 |
  | +0x210..+0x3af | 0x80492114 | `f_803b1910(fog+0xc90)`: the **global fog record** (below) |
  | +0x3b0..+0x5df | 0x80492128..0x80492168 | `f_803b1a20` of fog `+0xe30/+0xea4/+0xf18/+0xf8c/+0x1000` (5 water fog param sets) |
  | +0x5e0 + i·0x1a0 | 0x804918c8 | `f_803b1910` of the area fog volumes, sorted by (+0x60, +0x1c, +0xc, +0x2c) (0x80491794..0x804918b0) |

- **`f_803b1910` (one 0x1a0 fog record from a param set P).** +0 = byte P+0x70 | P+0x71 << 1 | P+0x72 << 2
  (0x803b1930); +4 = P+0x64; +0x10..+0x6f = P+0x00..+0x5f (two 3x4 matrices); +0x70 = `powf(P+0x60, g_83e60564)`,
  +0x74 = P+0x68, +0x78 = P+0xb4, +0x7c = P+0x6c; +0x80..+0xbf = the noise rows from P+0x74..+0xb0 only when bit 0 or
  bit 1 (0x803b1998); +0xc0 = `f_803b1a20(P+0xb8)` (Fog1), +0x130 = `f_803b1a20(P+0x12c)` (Fog2).
- **`cGlobalFogParams` (S+0x210) = the global record's +0.** P = fog `+0xc90`, filled in `scene_env_wm_apply` from a
  local struct (sp+0x10): +0xc90..+0xcf4 by the stores at 0x803db8e4..0x803db90c, +0xcf8..+0xe2f by
  `memcpy(fog+0xcf8, sp+0x78, 0x138)` (0x803db910). So bit 0 = sp+0x80 = the byte `+0x171` of the world param
  resource `[[wm+0x30]+0x150]` (after its `$parent` walk, 0x803db53c..0x803db554); bits 1 and 2 (sp+0x81/0x82) are
  zeroed at 0x803db3f8..0x803db3fc and not written again there. The field name of +0x171 is U. Sage's 1 = bit 0.
  The Fog1 / Fog2 sets are sp+0xc8 / sp+0x13c, whose first bytes are the palette flags 0x18 / 0x19
  (`env_palette_flag_get`, 0x803db7cc / 0x803db824) and, when set, `f_803da300(…, 0 / 1)` fills them.

### 7c. Noise generator 2: the render (C, Deep RE 9b / 10, checked in `fn` / `asm`)

- **Texture:** the gradient vtable (`g_84c1f9a8`, `texdata_noise_gradient_ctor`) slot +0x60 `noise_gradient_create_3d`
  0x809e5fb0 names it from the table at 0x84c1fa28 by type +0x288 (**2 "グラディエントノイズ[フローfBm]"**) and calls
  `noise_tex3d_create` 0x809e60a0 (gen, agl fmt 1, 64, 64, 64, flags 0): `gfx_texture_info_init(gen+0x38, …)`,
  **R8_UNORM (agl 1 → NVN 1, table 0x83f4848c), 64³, 1 level**; the view at +0xf8. It draws nothing.
- **When:** `noise_gen_holder_render` 0x80291c60 (from `pass_vegetation_compute` 0x8029172c, holder
  `[scene+0xbd0]`, gated on `[x21+0x54dc]` bit 2): per generator whose dirty word +0x218 != 0: vtable +0x78 (empty for
  gradient), clear +0x218, **vtable +0x70 (render)**, then `f_80939bd0` copies the texture into the slot's own when
  slot+0x1d0 != 0. `texdata_noise_base_ctor` 0x80cfe3d0 sets +0x218 = 1 (0x80cfe468) and only the parameter setters
  set it again (none runs per frame): **rendered once, on the first pass_vegetation_compute after load.** Generator 2
  is the slot at +0x3c0 (0x80291cf4..0x80291e6c).
- **Program:** `noise_gradient_render` 0x80653910 (vtable +0x70; cellular f_80653810, caustics f_80653650) loads agl
  technique entry 220 `noise_gradient` (`[[[g_84caa4a8]]+0x10]+0x6e0`, 0x80653948; table 0x84c23b58). Options
  RENDER_TYPE (4) x IS_RENDER_CUBEMAP (2): type 2, not a cube = **variation 4: VS `4bb0450e0636233b`, FS
  `03342c9e55ab5a69`** (variation index at 0x8065397c; I for the runtime factor w22 = 2, the only value that gives a
  type-2 non-cube variation).
- **Uniforms:** FS c4 `GradientNoiseParam` (ubo_ring 0x806539f0): +0 value_scale = gen+0x2a8 = `g_83e6014c` = **4.4**,
  +4 feature_intensity = gen+0x2c8 = `g_83e605e8` = **0.8** (0x806539b4..0x806539d8); +8 / +0xc are not read by the FS.
  FS c3 `ProceduralNoiseCommon` (0x24 bytes per slice, 0x80653ce8..0x80653d44): coord_scale (2, 2, 2) (gen+0x238 /
  +0x240; the FS takes exp2 → 4), +0x0c = **(z + 0.5) / 64**, coord_offset (0, 0, 0) (gen+0x260 / +0x268, base ctor
  0x80cfe51c / 0x80cfe520), +0x1c / +0x20 = 0. FS p = (uv.x·2^c3[0] + c3[0x10], uv.y·2^c3[4] + c3[0x14],
  c3[0xc]·2^c3[8] + c3[0x18]).
- **Draw:** `noise_render_common` 0x80653a60, per slice z = 0..63: colour target = the texture's layer z, mip 0;
  viewport 64 x 64; blend off, write mask 0xf; agl's fullscreen triangle (the buffers `pass_sky_lut` uses,
  0x80653e3c..0x80653e9c); VS pos = 2·aPosition, uv = aTexCoord. FS output R = G = B = the clamped fBm, A = 1.
- The volume fog binds the generator's own view (gen+0x160, 0x80297c2c..0x80297c74).

## 8. Gap → recipe (fog)

| Gap in the zoo | State | Recipe |
|---|---|---|
| R1 env 0x640..0x68c | **ready** | section 2 word by word. Read the palette values 0x43..0x47, 0x4d..0x50, 0x53, 0x81 and FogColor; P[0x9a0] = 0.3; switch = 1 when the sky bakes. Drop the VolumeFogDisableScatterFog rule; check Deku's palette SfParam_density (0 → exact; else wm+0xcf8 bit 0 is set there, U). |
| R2 env 0x64c | **ready** | SfParam_oppositionscale (3 in Kokiri / Deku, 3.5 in Hyrule Field), not the constant 3 |
| R3 FogPrePass pair (HF haze and clouds, Kokiri MidFog, Lost Woods dry ice) | needs vfx | draw the scene's `EftLoc_*` emitters with DrawPass 5 then 3 into both pair targets after the (0, 0, 0, 1) clear (section 4). Without the vfx simulation, a stopgap is the captured pair textures (capture question F1). |
| R4 fluid fog (Deku / Kokiri ground fog) | **ready** | fluid.md: the object and textures (1-2), the area records and values (3, 3a), the cUBO (4, 4a, 4b), `pass_fluid_sim` (5) with the reset and warm-up (5a), `pass_fluid_depth` (6), then `pass_fluid_fog` (section 5). Recipe: work/handover/re-deep.md Deep RE 7. Stopgap: the captured pair (F1). |
| R5 ReducePrePass + TYPE 3 | needs vfx | DrawPass 22 / 21 emitters into fog view +0x310, then `pass_fog_type3` |
| R6 volume fog stand-ins | **implemented** (zoo slice 57) except ProbeReference and the water sets (S+0x3b0) | 7a/7b: bind the previous-set volumes (`+0x30`, `+0x1b0`, `+0x330` pairs) to slots 11/2/27/28 for every forward draw; build SceneContext word by word from 7b's table (clock = Σ dt, wind = Σ dt·speed·dir, history bit, global record from fog +0xc90); the noise is generator 2: render it once at load with 7c's recipe (`noise_gradient` variation 4, 64 slices into R8_UNORM 64³, c3 / c4 as listed); ProbeReference stays open |

## 9. Capture questions (verification only)

- F1: the pair's two 960x540 RGBA16F images after `pass_fog_water` (texdump), per sample; this also settles which
  slot (c0 / c1) each emitter kind writes.
- F2: the rt index → image mapping of rt 40 / 41 / 44 (the drawlog lines cut off before the target list).
- F3: Deku's palette chain (SfParam_density), or wm+0xcf8 in memory, for the 0 density.
