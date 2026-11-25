# VFX simulation of the scene fog emitters: continuous emitters, DrawPass 5 identification (Deep RE 9)

This page is the RE side of the continuous vfx emitters and the per-draw identification of the fog pre-pass draws. The
emission code itself (EmissionTimeBased, the particle-init order, the TinyMT draw order, death, the live list) is in
vfx.md 3a and is not repeated. C = read in the listing or the file at the cited place; I = inferred; U = unknown.
Captures: work/oot/runs/sample_hyrulefield_child (present 1500, drawlog + blockdump).

Scratch tools used (in this agent's scratchpad, not kept): a channel namer (the vfx_channel_names.py method restricted
to the emitter's module types, FarmHash64 "<emitter>/<Module>/<id>"), `ptcl.py --keys` over all 1435 effect files
(a 26099-line key index: vs/fs code pair -> file, eset, emitter, variation, DrawPass), and a blockdump record reader.

## 1. DrawPass 5 (HF rt 42): all 164 draws identified (C by code keys)

Every one of rt 42's 164 draws has a vs/fs code pair that occurs in exactly one effect file's DrawPass 5 renderer
(`ptcl.py --keys` over romfs/Effect, matched against the drawlog lines `kind 3 rt 42`). Per eset:

| Draws | Effect file / eset | Emitters drawn | Kind |
|---|---|---|---|
| 107 | `Land_HrlField_ZoraRiverFar_A_01` / `Env_Hyrule_Fog_ZoraRiver_00` | TopSplash_fall_Onetime ×30, BottomSplash_fall_Onetime ×30, TopSplash_fall_Loop ×21, BottomSplash_fall_Loop ×21, Middle_Smoke ×5 | continuous (below) |
| 7 / 6 / 5 / 6 / 4 / 1 | `EftLoc_Hyrule_Fog_HyruleLakeArea_00` / `Env_Hyrule_Fog_HyrleLake_00` / `_01` / `_02` / `_SubPrt_00` / `_01` / `_02` | Single_Smoke{L,C}_* | single-particle (vfx.md 8) |
| 6 | `EftLoc_Hyrule_Fog_DeathMountain_00` / `Env_Hyrule_Fog_DeathMountain_00` | Single_SmokeR_Front{L,R}_09..15 | single-particle |
| 6 | `EftLoc_Hyrule_Fog_Kokiri_00` / `Env_Hyrule_Fog_Kokiri_00` | Single_SmokeR_{Left_00, Center_00/01, Right_00/01/02} | single-particle |
| 5 | `EftLoc_Hyrule_Fog_ZoraArea_00` / `Env_Hyrule_Fog_ZoraArea_00` | Single_SmokeR_Front{L,R}_09..11 | single-particle |
| 6 | static / `Env_Basic_Cloud_Final_00` | Tex00..02, Near_Tex00..02 | clouds (not read) |
| 1 | static / `Env_CloudSetSky_00` | FarCloud | cloud (not read) |
| 2 | `EftLoc_DeathMountain_Cloud_Far_00` or `EftLoc_DeathMountain_CloudRed_Far_00` / `Env_Cloud_DeathMountain_AdultFar_02` | Smoke_Thick_Long, Smoke_Thick_Top (same keys in both files: c14 decides) | not read |
| 1 | `EftLoc_DeathMountain_Cloud_Far_00` / `Env_DeathMountain_Cloud_MidRange_00` | CloudFar_00_04 | not read |
| 1 | `Obj_Sun_A_01` / `Obj_Sun` | Sun | not read |

- The 113 "not identified" of vfx.md 8 are the Zora River waterfall (107), the sun (1) and keys shared by several
  emitters of HyruleLakeArea (counted under their eset above).
- **The waterfall and the sun are not banc EftLoc effects**: they are ELink users named after a model / object.
  `Land_HrlField_ZoraRiverFar_A_01` (ELink "Always" -> `Env_Hyrule_Fog_ZoraRiver_00`), `Obj_Sun_A_01` ("Sun" ->
  `Obj_Sun`) (C, `tools/dump/elink.py`). So the zoo's "every EftLoc_* of the banc" misses esets that models and objects
  create through their own ELink user. 30 instances of the waterfall eset are drawn (I: one per placed model; the
  per-instance c14 would say where).
- The ZoraRiver emitters (C, channels): `*_fall_Onetime` one-time (duration 100, interval 50, rate 15, lifespan 800 −30%,
  CubeVolume; Top RandomType 2 seed 1, Bottom RandomType 0); `*_fall_Loop` continuous (interval 15, rate 1, lifespan
  800 −30%, RandomType 0); `Middle_Smoke` continuous (interval 60, duration 250, LineEvenlyDivided 4, lifespan 300,
  RandomType 0). Why 21 of 30 Loop and 5 of 30 Middle_Smoke are drawn is not read (I: emitters with no live particle
  are not drawn, or culled).

## 2. The continuous fog emitters: channel values (C, from the files)

| | `Env_Fog_00` (static, DP 22) | `Env_Fog_01` / `_02` (static, DP 22) | `Env_HyruleLake_Fog_00` FarSmoke / NearSmoke (`EftLoc_Hyrule_MorningFog_CameraEnvEffect_00`, DP 3) |
|---|---|---|---|
| EmissionTimeBased Rate / RateRandom % | 5 / 30 | 1 / 0 | 8 / 0 |
| Interval / RandomEmissionInterval | 150 / 100 | 700 / 200 | 250 / 150 |
| Duration / StartFrame / IsOneTime | 1 / 0 / false | same | same |
| ParticleLifespan / LifespanRandom % / infinite | 400 / 30 / false | 1000 / 30 / false | 500 / 30 / false |
| Randomness RandomType / RandomSeed | **0** / 1 | **0** / 1 | **0** / 1 |
| Shape | CircleEvenlyDivided: radius 10, arc 360, start arc 0 (random start: true), EmissionPositionRandom 6, EmitterEmissionType 1, DivideNum 35, DivideNumRandom 30 | same, radius 75 / 125, EmitterEmissionType **0** | radius 45, arc 220, start 180 (random false), PositionRandom 4, type 1, DivideNum 16, random 0 |
| EmissionSettings | **EnableGroundEmission true**, HeightOffset 0, DisableIndoors false | same | EnableGroundEmission true, **OnlyOnWater true**, DisableIndoors true, HeightOffset 1.5 |
| Physics | AirResistance 0.97, Gravity 0, GlobalWind WindImpact 0.005 | same | same |
| FadeIn / FadeOut | 10 / 100 (alpha type 1), IsStoppingEmissionEnabled | same | 10 / 200 |
| ParticleFollowType | 1 | 1 | 1 |
| EmitterTransformPosition | 0 | 0 | (0, 0, −60) |
| record stride / birth / life offsets | 0x100 / +0xec / +0xfc | same | same |

`EftLoc_HyruleField_KokiriFog_00` (eset `Env_KokiriForest_Fog_Hyrl_00`, DP 3, blend additive): CircleVolume shape, no
EmissionSettings module; values not tabulated here. Neither it nor MorningFog is drawn in sample_hyrulefield_child
(rt 44's 36 draws are all identified without them, vfx.md 8), so for that sample only Env_Fog_00..02 matter.

**EmissionSettings is a game (gsys) module, not a Vfx3 core one**: its resource vtable is at 0x84b3b0e0 with the
channel cache `vfx_emission_settings_res_init` 0x82be7a40 at slot +0x68 (C: it caches 21 channel pointers at +0x30..
+0xd0 by name, "EnableGroundEmission" at +0x38 (0x82be7a74), "DestroyOnGroundContact" +0xc8, "EnableFixedHeight"
+0x90). **Its emitter-side hook (the ground ray) is not found yet** (the vtable's other slots read are type-info
helpers: 0x82be7fd0 / 0x82be8080 / 0x82be81c0 return guarded statics).

## 3. The captured particle sets (HF, present 1500; C from blockdump)

The three DP 22 draws (rt 41): prog ec00c0166e0a650f = `Env_Fog_00` (64 records, s9 0x4000), 86c5b9b4d483897d =
`Env_Fog_01` (192 records, 0xc000), c3592e30bdcc1072 = `Env_Fog_02` (192). All three: c14 world translation
(−0.04, 152.00, 28.33), c14 +0x16c = 1091.354, instance `BasicChannels/Time` (+0x7c) = **1092.354**.

| | Env_Fog_00 | Env_Fog_01 | Env_Fog_02 |
|---|---|---|---|
| EmitterRandomValueX..W (inst +0x6c) | 0.173236 0.843895 0.166148 0.207740 | 0.776192 0.923396 0.511894 0.883098 | 0.633352 0.954732 0.515125 0.270126 |
| batches (birth: count) | 0: 2, 237.267: 2, 458.267: 1, 613.267: 1, 976.354: 3 | 0: 24, 719.267: 20 | 0: 15, 829.354: 16 |
| lifespans | 294..398 (= 400·(1 − r·0.3)) | 704..994 | 700..991 |
| positions (record +0x80) | radius 2..18 around the emitter, y −1.4..−4.2 | on a ring of radius ~75 ± 6, y −0.4..−8.2, with gaps | ring ~125 ± 6, y −9.6..+2.6, gaps |
| velocity | |v| < 5e-5 | same | same |

Read from this (I unless marked):
- **The schedule** follows vfx.md 3a: Env_Fog_01 / _02 batch gaps 719.267 and 829.354 are within 700 + [0, 200]; the
  Env_Fog_00 gaps 237.267, 221, 155 within 150 + [0, 100] (C, consistent), but 976.354 − 613.267 = 363.087 is not: a
  batch at ~[763, 863] left no record (I: every particle rejected, e.g. by the ground test, or the count rounded to 0).
- **Batch counts are below DivideNum** (24 / 20 / 15 / 16 of 35 ± 30%) and the rings have **gaps**: particles are
  dropped per division (I: EmissionSettings' ground emission rejects divisions with no valid ground; the positions' y
  vary with the terrain under each point). C that the records hold these positions; U the rule.
- **The emitter time is fractional** (births 237.267, 976.354; t = 1092.354): the calc step was not 1.0 on some frames
  (vfx.md 3: the calc job's float step). So t is not "frames since creation" exactly; it is the sum of the steps.
- These esets were created 52.0 time units later than the HyruleCastle fog esets (t = 1144.35, vfx.md 8) (C, values).
  Which code creates the static `Env_Fog_0N` esets is not read (no ELink user found by name).
- ParticleFollowType 1: positions are emitter-relative (I: the emitter follows the camera / player; its world
  translation is c14 +0x30..+0x38).

## 4. What a code-only reproduction would need, and the patch points

A continuous emitter's particle set at time t depends on (C for each source):
1. **The seed.** RandomType 0: `vfx_random_property_init` 0x8127e430 draws the seed from the system TinyMT
   (`f_81277640([x20])`, its vfunc +0x30 with w1 = −1, `blr x8` at **0x8127e494**; the result stored at module +0x38
   at 0x8127e4fc, then `vfx_random_seed` on +0x40). The system TinyMT is seeded 0x12345678 once (vfx.md 3), so the
   seed depends on every Randomness module created since boot, in order. **Patch point**: `PATCH_AT(0x8127e494,
   word(0xd63f0100), instead, x0, …)` (the `blr x8`; mode instead on a BLR: the call is not made) returning a known seed (e.g. a hash of the eset / emitter name, or a creation
   counter) in capture mode; x19 = the Randomness module instance, x20 = the creation context (its +0x18 the parent,
   used by RandomType 1 at 0x8127e4f0). The zoo then seeds the emitter TinyMT the same way.
2. **The emission times**: t's steps (the vfx calc job's float step; the capture mode's fixed step makes them 1.0, I)
   and the eset's creation frame (log it: `vfx_eset_init` 0x8126f660 or the emitter create `vfx_emitter_init`
   0x8125b9c0).
3. **The ground positions** (EmissionSettings EnableGroundEmission): from the game's collision; the zoo has no
   Havok. Until the module's hook is read, the y of each particle and which divisions are dropped can only come from
   the capture's records (STOPGAP: load s9's records for the DP 22 draws).
4. **The wind** (GlobalWind, WindImpact 0.005): the captured velocities are ~0, so for these samples positions are
   birth positions (I: drift < 0.05 over the lifespans).

## 5. Open (next steps)

| Gap | Next |
|---|---|
| EmissionSettings' emitter-side hook (ground ray, division drop, HeightOffset) | find the instance vtable (the resource's +0x2c0-style accessor gives the module; search code reading the resource's +0x38 pointer), or `re callers phys_hknp_world_cast_ray` from the 0x82be.. range |
| EmitterShapeCircleEvenlyDivided's +0x3c0 shape hook (division angle, position jitter, the draw order of its randoms) | its vtable (module type hash in the file; find by the channel names "EmitterDivideNum", "EmissionPositionRandom" via `re xref`) |
| Who creates the static Env_Fog_0N esets, and when | xref the eset name strings / the ELink users that name them |
| The ZoraRiver waterfall's 30 instances (which models, positions) | the per-draw c14 translations against the HF banc's `Land_HrlField_ZoraRiverFar_A_01` placements |
| Capture-only: Env_Fog particle y and the dropped divisions | the records themselves (blockdump s9) |
