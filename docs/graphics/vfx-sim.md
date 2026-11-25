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
| EmissionSettings | **EnableGroundEmission true**, HeightOffset 0, **DisableIndoors true, DisableOnWater true** (the rest false) | same | EnableGroundEmission true, **OnlyOnWater true**, DisableIndoors true, HeightOffset 1.5 |
| Physics | AirResistance 0.97, Gravity 0, GlobalWind WindImpact 0.005 | same | same |
| FadeIn / FadeOut | 10 / 100 (alpha type 1), IsStoppingEmissionEnabled | same | 10 / 200 |
| ParticleFollowType | 1 | 1 | 1 |
| EmitterTransformPosition | 0 (rotation 0, scale 1, IsRandomWidthUpdateEnabled false) | same | (0, 0, −60) |
| record stride / birth / life offsets | 0x100 / +0xec / +0xfc | same | same |

`EftLoc_HyruleField_KokiriFog_00` (eset `Env_KokiriForest_Fog_Hyrl_00`, DP 3, blend additive): CircleVolume shape, no
EmissionSettings module; values not tabulated here. Neither it nor MorningFog is drawn in sample_hyrulefield_child
(rt 44's 36 draws are all identified without them, vfx.md 8), so for that sample only Env_Fog_00..02 matter.

## 2a. EmissionSettings: the ground ray and how a particle is dropped (C unless marked, Deep RE 9b)

EmissionSettings is a game (gsys) module, not a Vfx3 core one. **Its vtable starts at 0x84b3ae30** (taken by
f_80875dc0 at 0x80875e3c / 0x80875ed8; the dtor pair 0x82be7300 / 0x82be7310 at +0x280 as in the other module
vtables; Deep RE 9's "0x84b3b0e0, slot +0x68" was a mid-table address). Slots:
- **+0x318** `vfx_emission_settings_res_init` 0x82be7a40 (the emitter-start hook, as Randomness' +0x318): caches the
  channel pointers: +0x30 DisableIndoors, +0x38 EnableGroundEmission, +0x40 DisableOnWater, +0x48 OnlyOnSoil, +0x50
  OnlyOnStone, +0x58 OnlyOnLava, +0x60 OnlyOnWater, +0x68 OnlyOnGrass, +0x70 IgnoreWater, +0x78 IgnoreKinematic, +0x80
  IgnoreDynamic, +0x88 HeightOffset, +0x90 EnableFixedHeight, +0xa0 InheritActorInitialVelocity, +0xa8
  XZVelocityInheritRatio, +0xb0 YVelocityInheritRatio, +0xb8 InheritSpeedLimit, +0xc0 AlignRotationToInitialVelocity,
  +0xc8 DestroyOnGroundContact, +0xd0 EmitXLinkOnGroundContact (0x82be7a54..0x82be7cbc).
- **+0x358** `vfx_emission_settings_particle_init` 0x805eb620: the **particle-init hook** (vfx.md 3a step 5: called
  per new particle in module order; returning 0 kills the particle at once, birth = −1, life = 0).
- +0x360 `vfx_emission_settings_frame` 0x805eaf90 (the per-frame hook): returns at once unless DestroyOnGroundContact
  `[+0xc8]` == 1 (0x805eafc0..0x805eafd4): a no-op for Env_Fog_0N (Deep RE 10).

**The ground emission branch** (`[+0x38]` == 1, 0x805eb664..0x805eb670 → 0x805eb700):
1. The particle's emission position (the shape's output, from the batch info x1 = x20: `[x20+0x28]` + index `[x20]`)
   is taken to world space through the emitter matrix (`f_8003d220([x2+0x10])` at 0x805eb710, `f_805eabe0` at
   0x805eb72c).
2. **Bounds**: rejected unless |x| < 5000 (`g_83e60fec`) and |z| < 4000 (0x457a0000) (0x805eb830..0x805eb854).
3. **A vertical ray** from (x, y + 1, z) to (x, y − 600, z) (0x805eb858..0x805eb880: `fmov s1, #1.0`, 0xc4160000 =
   −600), built by `f_80128c70` and cast through the physics world `[[g_84c9df00]+0xc0]` (vfunc +0x30, then the query's
   vfuncs +0x70 / +0x78, 0x805eb888..0x805eb8fc). The collision filter word is **0x364**, or 0x344 when IgnoreWater is
   set (0x805eb820 / 0x805ec554). So it hits the **game's collision** (Havok static and, unless ignored, kinematic /
   dynamic bodies), not the height map or the depth buffer.
4. **No hit** (result byte sp+0x50 != 1, 0x805eb910..0x805eb918): rejected.
5. IgnoreKinematic (+0x78) / IgnoreDynamic (+0x80): rejected when the hit body's flags (+0x70 bit 6 / bit 7) say so
   (0x805eb928..0x805eb954, 0x805ec560..0x805ec594).
6. DisableOnWater (+0x40): rejected when the hit material (sp+0x78) < 0x2c and in the set 0x803f0000000 (0x805eb958..
   0x805eb974 → 0x805ec30c).
7. OnlyOn* (+0x48 soil = bit 0, +0x50 stone 1, +0x58 lava 2, +0x60 water 3, +0x68 grass 4): when any is set, the hit
   material's class (2 → grass 0x10; 7 → lava 4 when the sub-material is 0x13 else stone 2; in 0x80270000000 → water
   8; 0x1f → lava 4; 1 → soil 1; else 0) must be in the mask (0x805eb978..0x805eb9c8). All false for Env_Fog_0N.
8. **Slope**: rejected when the hit normal's y (sp+0x64) < 0.05 (`g_83e60ab0`, 0x805eb9d0..0x805eb9dc).
9. Accepted: **y = hit y + HeightOffset** (`fadd s0, s0, s8`, s8 = [+0x88] loaded at 0x805eb708), back to the emitter's
   local space (the inverse at 0x805eba18..0x805ebb50) and written as the particle position (`f_8003d280` at
   0x805ebb78).

So a rejected division leaves a **dead record** (allocated by the slot allocator, then birth −1), which is why the
captured live lists have dead entries between live ones, and why batches have fewer particles than the shape emits.
No emitter-random draw is made in this branch (I: no call through the random object between 0x805eb700 and
0x805ebb78).

**The other branches, in the hook's order** (Deep RE 10; each gate `ldr x8, [x19, #off]; ldrb; cmp #1`): after the
ground branch (`b` back at 0x805ebb7c):
1. **EnableFixedHeight** `[+0x90]` (0x805eb674 → 0x805ec6f0): the world position (`vfx_particle_world_pos`
   0x805e4a40) is written back with **y = FixedHeight** `[[+0x98]]` (`vfx_particle_set_world_pos` 0x82be7d00).
2. **DisableIndoors** `[+0x30]` (0x805eb688 → 0x805ec08c..0x805ec290): the world position again (after the ground
   branch placed it); a ray **from (x, y + 1, z) up to (x, y + 50, z)** (`fmov s0, #1.0` and 0x42480000 at
   0x805ec1fc..0x805ec238) with a filter info whose layer word is **3 (Player)** (0x805ec23c..0x805ec248) and whose
   mask is **0x360** (0x805ec200 / 0x805ec208: Water, GroundHighRes, GroundHighResRough, GroundStaticTree; not
   GroundObject), cast by `vfx_emission_ray_cast` 0x805efbc0. **A hit kills the particle** (`tbz w22, #0` at
   0x805ec288, else return 0). **Env_Fog_0N have it set**: a particle is also dropped under a tree or overhang
   within 49 units.
3. InheritActorInitialVelocity `[+0xa0]` (0x805eb69c), only with an owning actor (`[[x2+8]+0x380]`); false here.
4. DestroyOnGroundContact `[+0xc8]` (0x805eb6bc → 0x805ec33c): another ray whose result is cached at module +0xd8
   (0x805ec504) for the per-frame hook (U beyond that; false here).
Then return 1 (0x805eb6d0).

**The collision filter** (C, Deep RE 10): the query's filter info (vtable `[g_84cd7580]+0x10`, at query+0x128) holds
+8 = the query layer (4 Character for the ground ray), +0x10 = the target-layer mask (0x364 / 0x344 / 0x360), +0x18 /
+0x28 sublayer masks, +0x20 layer-hit mask. The game filter (vtable 0x84c74480) `phys_filter_body_test` 0x80253750
accepts a body only when (0x80253b80..0x80253bf0): the global layer matrix row of the query layer has the body's
layer bit, **mask & (1 << body layer)** (0x80253ba0), the body's own query mask has the query layer, and the
sublayer masks agree. Layers (names at 0x83f10210, offsets 0x83f1031c): 0 Object, 1 SmallObject, 2 GroundObject,
3 Player, 4 Character, 5 Water, 6 GroundHighRes, 7 GroundHighResSmooth, 8 GroundHighResRough, 9 GroundStaticTree,
10 HitOnlyGround, 11 CharacterSight, 12 CameraSight, 13 CameraBody, 14 NoHit, 15 CustomReceiver, 16 Fluid, 17 Smoke,
18 Gas, 19 LowTree, 20 IK, 21 CameraAlphaCtrlCheck. So **0x364 = layers 2, 5, 6, 8, 9**.

**The collision data** (C for the decode and placement, checked against the capture; `tools/dump/phive.py`):
`phys_phive_static_compound` 0x80715ae0 loads `Phive/StaticCompoundBody/<map>/<prefix>_X<i>_Z<j>.Nin_Ounce_NVN2.bphsc`
(0x807169cc / 0x8071757c) for a 4 x 4 block of tiles around the nearest tile corner (0x80715c58..0x80715d84). HF:
16 x 16 tiles of 250, tile (i, j) at x = −2000 + 250 i, z = −2000 + 250 j, prefix `HyruleField_Child` /
`HyruleField_Adult` (I: from the banc). Each tile holds Havok 2025 tagfiles: compound shapes (props) and **two
coincident terrain hknpMeshShapes ~0.01 apart, whose records carry the words 8 and 7** (I: their layers,
GroundHighResRough in 0x364, GroundHighResSmooth not). Check: the youngest captured Env_Fog_00 particle (world
(7.31569, 147.95535, 22.64822)) lies **exactly** on child X8_Z8's word-8 terrain mesh (`phive.py ray work/dump/romfs
HyruleField HyruleField_Child 7.3157 147.95535 22.64822`). Not decoded: which layer each compound instance is on
(outer sections 0..5), so `phive.py` lists every mesh hit and leaves the 0x364 / 0x360 choice for those to the reader.

**For the zoo**: the ground ray and the DisableIndoors ray can be cast offline against these tiles (terrain word-8
mesh for 0x364; props' layers open). Until the compound layers are decoded, STOPGAP: the captured records for which
particles survive.

## 2b. The circle shape with divisions: count, angles and the random draws (C unless marked)

The shape module whose vtable starts at **0x848953b8** (I: EmitterShapeCircleEvenlyDivided, the only shape module
reading EmitterDivideNum / EmitterDivideNumRandom / EmitterEmissionType together) caches (+0x310 f_8128d940, +0x318
f_8128da00): +0x30 EmitterRadius (float3), +0x38 EmitterShapeArc, +0x40 EmitterShapeStartArc, +0x48
IsEmitterShapeStartArcRandomEnabled, +0x50 EmitterRandomArc, +0x58 EmitterEmissionType, +0x60 EmitterDivideNum, +0x68
EmitterDivideNumRandom, +0x70 EmitterShapeScale, +0x78 EmissionPositionRandom. Its hooks:

- **+0x3b8 per batch** (f_8128df00, before the particles; vfx.md 3a step 2):
  - type 0 and DivideNumRandom > 0: **one rand01** r; n = DivideNum − trunc(DivideNumRandom / 100 · (r − 1e-6) ·
    DivideNum), at least 1 (0x8128df48..0x8128df88); else n = DivideNum. Stored at +0x84.
  - step = Arc / (n − 1), or Arc / n when int(Arc) == 360 (divisor at least 1) → +0x88 (0x8128df8c..0x8128dfb4).
  - **one rand01** always: +0x8c = r · 360, the random start arc (0x8128dfc4..0x8128dfd4), drawn even when the flag
    is off.
  - type 0: the division counter +0x80 = 0.
- **+0x3b0 count** (f_8128e010): particles in the batch = (type != 0 ? 1 : n) · the batch's count (the
  EmissionTimeBased rate). So **type 1 emits `rate` particles at random divisions; type 0 emits n · rate, one per
  division in order.**
- **+0x3c0 per particle** (f_8128dc60):
  1. type 1: **rand01** r, division i = floor((r − 1e-6) · n) (0x8128dca0..0x8128dccc); type 0: i = +0x80.
  2. **rand11** q (the random-object vfunc +0x28, 0x8128dcdc..): angle (degrees) = RandomArc · q + start + step · i
     − Arc / 2, start = +0x8c when IsEmitterShapeStartArcRandomEnabled else EmitterShapeStartArc (`csel` at
     0x8128dcf4); then to radians (·0.017453292), wrapped to [−π, π], and sin / cos by the game's polynomials
     (tables g_84ca2be8 / g_84ca2bf0, as vfx.md 9's `game_sincos`).
  3. `f_81464360` (position): **rand11** u, then **rand01** v; with s = sqrt(1 − u²), φ = 2π·v:
     x = R.x · S.x · sin(angle) + P · s · cos φ, y = P · u, z = R.z · S.z · cos(angle) + P · s · sin φ, where
     R = EmitterRadius, S = `f_81270fd0(emitter)` · EmitterShapeScale, P = EmissionPositionRandom.
  4. `f_81464530`: the direction = normalize(sin, 0, cos) (no draws).
  5. type 0: +0x80 = (+0x80 + 1), back to 0 when it reaches DivideNum.
- **Draws per particle from this shape**: type 1: 4 (rand01, rand11, rand11, rand01); type 0: 3. Per batch: 1, plus
  1 for type 0 with DivideNumRandom > 0. The random object is the emitter's (`[a1+0x18]` in +0x3b8, `[a3+0x28]` in
  +0x3c0; I: both the emitter TinyMT e+0x68 of vfx.md 3a).

**The module order** (C, `ptcl.py -v` on romfs/Effect/static, emitter `Single_Smoke` of each of Env_Fog_00 / 01 /
02, identical): Randomness, BasicChannels, SimulationSettings, FadeOut, FadeIn, EmitterMatrixPerParticle,
Acceleration, ParticleFollowType, CustomParticleChannels, EmitterShapeCircleEvenlyDivided, EmitterTransform,
ParticleLifetime, EmissionTimeBased, InitialVelocitySetting, Vfx2Physics, InheritEmitterVelocity, RandomMomentum,
GlobalWind, EmissionSettings, UserDefinedChannel. Against Navi's emitters (whose order vfx.md 3a checked draw by draw
in the Sage capture) the new modules are the shape, GlobalWind and EmissionSettings:
- GlobalWind's vtable (0x8488fc68: res_init `f_81288400` "WindImpact" at +0x318) has the default +0x358
  (0x8124e1b0, `mov w0, #1; ret`): no particle-init hook, no draw (C).
- EmissionSettings' +0x358 makes no draw (2a). The shape's hooks are the vfx.md 3a steps 2 / 4 / 5 (not +0x358).
- The common modules (BasicChannels .. RandomMomentum, UserDefinedChannel) draw what vfx.md 3a's table says (C there,
  by the Sage capture): only Randomness (4) and ParticleLifetime (1, finite) per particle; InitialVelocitySetting's
  two rand11 only for a ~0 shape direction, never here (the direction (sin, 0, cos) is unit length).

**The draw order for Env_Fog_0N, per calc frame of the emitter** (C, vfx.md 3a + 2b + the order above):
1. EmissionTimeBased, every frame past its start gate: **one rand01 when EmissionRateRandom != 0** (`blr x8` at
   0x8128b8c4, after the `fcmp s0, #0.0` of +0x58 at 0x8128b8ac), whether or not this frame emits. So Env_Fog_00
   (RateRandom 30) draws once per calc frame; _01 / _02 (0) do not. **Env_Fog_00's stream therefore depends on the
   number of calc frames, not only on t**: a deterministic run needs the fixed step and the frame count.
2. If floor(acc) ≥ 1 (a batch): the batch rand01 (info+0x20); the shape's +0x3b8 (1 rand01, plus 1 first for type 0
   with DivideNumRandom > 0: Env_Fog_01 / 02 draw r_n then r_start); then per particle in slot order: the shape (Env_Fog_00
   type 1: rand01 division, rand11 arc, rand11 u, rand01 v; _01 / _02 type 0: rand11, rand11, rand01), Randomness'
   4 rand01 (ParticleRandomValueX..W), ParticleLifetime's rand01 (life = int(int((100 − r·30)·0.01·L)·scale));
   EmissionSettings (no draw; may kill the particle); (vfx.md 3a step 3's six rand11 per batch only if
   EmitterTransform/IsRandomWidthUpdateEnabled is set: false for all three, so none); after the batch, the next-interval rand01 (+0x5c =
   (Interval + round(r·RandomEmissionInterval))·scale).

**A rejected particle has already drawn its randoms**, so the stream does not depend on the collision; only which
particles survive does.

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
- **Batch counts are below DivideNum** (24 / 20 / 15 / 16 of 35 ± 30%) and the rings have **gaps**: explained by 2a
  and 2b (C for the rule): Env_Fog_01 / _02 are type 0 (n = 35 − trunc(0.3·r·35) ∈ 25..35 per batch, one per
  division), Env_Fog_00 is type 1 (≤ 5 per batch at random divisions); every particle whose ray misses, hits a slope
  (normal y < 0.05) or lies outside |x| < 5000 / |z| < 4000 is killed. The empty Env_Fog_00 batch is one whose
  particles were all rejected (I).
- **The emitter time is fractional** (births 237.267, 976.354; t = 1092.354): the calc step was not 1.0 on some frames
  (vfx.md 3: the calc job's float step). So t is not "frames since creation" exactly; it is the sum of the steps.
- These esets were created 52.0 time units later than the HyruleCastle fog esets (t = 1144.35, vfx.md 8) (C, values).
  **Who creates them** (C from the ELink file, Deep RE 9b): the ELink2 user **`Camera`** (CRC32 0x3cb0eb33, user
  offset 0xab9d8, 374 call tables): call keys `フォグ煙_遠` → `Env_Fog_02`, `フォグ煙_遠_00` → `Env_Fog_00`,
  `フォグ煙_遠_01` → `Env_Fog_01` (tables at 0xacb54 / 0xacb84 / 0xacbb4, asset ids 63 / 64 / 65), each with a
  condition (condition-table offsets 15832 / 15712 / 13904; not decoded) and parent index 13. So they are camera
  effects created when the camera's ELink condition becomes true (I: a scene / area condition; the 52-unit age
  difference is that moment). The condition format is open (vfx.md 8's ELink notes do not decode it).
- **Each eset creation also draws one u32 from the system TinyMT** (`vfx_eset_create` 0x8126f440: `blr x8` at
  0x8126f500, stored at eset +0x3b4, the seed RandomType 1 children inherit), besides each RandomType 0 module's
  draw at 0x8127e494. Both are system-TinyMT consumers whose order decides every later seed.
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
2. **The emission times**: t's steps and the eset's creation frame (log it: `vfx_eset_create` 0x8126f440 or the
   emitter create `vfx_emitter_init` 0x8125b9c0).
   - **The step** (C): the three callers of `vfx_calc_job` read it per group from the vfx manager's float array at
     **mgr+0x1420 + group·4** (16 groups; `ldr s8, [x8]`, word 0xbd400108, at **0x8007f238** (f_8007f100),
     **0x8007f930** (job_queue_drain) and **0x800803fc** (job_scheduler); 0 when the group's bit is clear, mgr+0x141c
     when mgr+0x1360 == 1), then pass it as s0. **The writer** (Deep RE 10) is `vfx_step_write` 0x82bee380
     (0x82beea78..0x82beeb04, vfx system `[g_84ca2bc8]`): group 1 = T+0x10 (the frame ratio), groups 0 and 2 = the
     running core's `frame_seconds_from_ratio` record +0 plus `[[g_84ca2cc0]+0x1c0]` (read and zeroed), group 3 = 0
     (1e-4 when `[x19+0x2fe]` bit 3), and group `[[vfx+0x1030]+0x28]−1` the same as group 0. The ratio is
     (30 or 60) / `[mod+0x2c8]` (`module_calc` 0x80706c98..), so with the runtime's input.fixed_step = 60 **the step
     is exactly 1.0** (given the time-scale slots at 1, as the captures' fluid cStepRate 0.5 shows): no step patch
     is needed. The fractional births come from runs without the fixed step.
   - A seed patch (item 1) also needs `vfx_eset_create`'s draw at 0x8126f500 (same form, `instead, x0`) when any
     emitter uses RandomType 1.
3. **The ground positions** (EmissionSettings EnableGroundEmission, DisableIndoors): the rules are 2a (a ray down
   and a ray up against the game's collision); the terrain part can be cast offline against the Phive tiles
   (`tools/dump/phive.py`), the props' layers are not decoded (STOPGAP: s9's records for which particles survive). Given the seed and the step, the random stream (2b)
   is exact; only the survivor test needs the collision.
4. **The wind** (GlobalWind, WindImpact 0.005): the captured velocities are ~0, so for these samples positions are
   birth positions (I: drift < 0.05 over the lifespans).

## 5. Open (next steps)

| Gap | Next |
|---|---|
| The compound instances' collision layers (outer sections 0..5 of a .bphsc) and the reader of the terrain records' word +0x24 | the Phive loader under `phys_phive_static_compound` (which section feeds the body's filter info +8) |
| DestroyOnGroundContact's init ray (0x805ec33c..) | only if a captured emitter uses it |
| The module order inside Env_Fog_0N's emitters (where Randomness / ParticleLifetime / EmissionSettings sit) | the emitter's module list (`ptcl.py`), checked against vfx.md 3a's flag bits |
| The `Camera` ELink conditions 15832 / 15712 / 13904 | the parent (call 13) is a type-3 container watching `画面上での水面の高さレート` (record at 0xb0af4); its children's records read as {float > 5.0}, {float < 0.0} and {== "SacredForestMeadow"}, which cannot all be switch cases (I: a blend-like container). Needs the ELink runtime's reader (Deep RE 10) |
| The ZoraRiver waterfall's 30 instances (which models, positions) | the per-draw c14 translations against the HF banc's `Land_HrlField_ZoraRiverFar_A_01` placements |
| Capture-only: Env_Fog particle y and the dropped divisions | the records themselves (blockdump s9) |

## 6. The draw-list key's eset terms (for vfx.md 10, slice 54; C unless marked)

- **eset+0xa0** is the fourth 16-byte column of the 64 bytes `vfx_eset_set_matrix` 0x8012ba70 copies from its
  argument: `stp x11, x8, [x0, #0xa0]` at 0x8012baa4 (from [x1+0x30] / [x1+0x38]). The setter takes +0x70 / +0x80 /
  +0x90 as the three axis columns (their lengths go to +0x2b0, 0x8012bab0..), so **+0xa0 = the eset's translation
  column (x, y, z, w)**, the same value as +0x2a0. The key uses lanes x, y, z (lane w times 0.0, 0x8027cf0c).
- **The view term**: the key multiplies it with c13 +0x60 / +0x64 / +0x68 and adds c13 +0x6c. With c13's V at +0x40
  stored column-major (vfx.md 10), +0x60..+0x6c is **V's column 2** (V[0][2], V[1][2], V[2][2], V[3][2]), not row 2,
  so the key is not the view depth of the translation unless V is stored transposed there (I: check this before
  rejecting the translation; a zoo using row 2 would get the order wrong while the game's term is still the
  translation). U which one the HF capture's order agrees with.
- **eset+0x28**: a float, set to 0.0 by `vfx_eset_create` (`str wzr, [x20, #0x28]` at 0x8126f4ac); no other writer
  read (U: a gsys-side sort bias; 0 in every sample unless something writes it). `[eset+0x50]` is the SortingOffset
  channel pointer (vfx.md 10).
- The same create also sets +0x30 = −1 and +0x38 = 0 (`stp x10, xzr, [x20, #0x30]` at 0x8126f560, x10 = −1), the
  masks the list builder tests (`eset+0x30 & a3`, `eset+0x38 & a2`); +0x38 is set later (not read).
