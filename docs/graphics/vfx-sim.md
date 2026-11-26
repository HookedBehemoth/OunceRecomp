# VFX simulation: the continuous emitters and the ELink

This page holds two recipes the zoo does not implement:

- the continuous scene fog emitters (`Env_Fog_00..02`, the morning fog, the Zora River waterfall), which emit on a
  schedule and need the collision ray;
- the ELink runtime, which decides which esets exist and where. The zoo hard-codes its result for the sampled scenes
  (`zoo/main.cpp`; [vfx.md](vfx.md) STOPGAP(vfx-camera-area)).

The emission code itself (EmissionTimeBased, the particle-init order, the TinyMT draw order, death, the live list) is
in [vfx.md](vfx.md) "Recipe: CPU emission". Captures: `work/oot/runs/sample_hyrulefield_child` (present 1500, drawlog
and blockdump).

Marks: C = read in the listing or the file at the cited place; I = inferred; U = unknown.

## The DrawPass 5 draws (HF rt 42; C by code keys)

Every one of rt 42's 164 draws has a VS / FS code pair that occurs in exactly one effect file's DrawPass 5 renderer
(`ptcl.py --keys` over `romfs/Effect`, matched against the drawlog lines `kind 3 rt 42`):

| Draws | Effect file / eset | Kind | Zoo |
|---|---|---|---|
| 107 | `Land_HrlField_ZoraRiverFar_A_01` / `Env_Hyrule_Fog_ZoraRiver_00`: TopSplash_fall_Onetime ×30, BottomSplash_fall_Onetime ×30, TopSplash_fall_Loop ×21, BottomSplash_fall_Loop ×21, Middle_Smoke ×5 | continuous | not drawn |
| 29 | `EftLoc_Hyrule_Fog_HyruleLakeArea_00`, six esets: Single_Smoke{L,C}_* | single-particle | drawn |
| 6 / 6 / 5 | `EftLoc_Hyrule_Fog_DeathMountain_00`, `_Kokiri_00`, `_ZoraArea_00` main esets | single-particle | DeathMountain and ZoraArea culled ([vfx.md](vfx.md) "What the zoo does not draw") |
| 7 | static `Env_Basic_Cloud_Final_00` (Tex00..02, Near_Tex00..02), `Env_CloudSetSky_00/FarCloud` | clouds, not read | not drawn |
| 2 + 1 | `EftLoc_DeathMountain_Cloud_Far_00` / `_CloudRed_Far_00` `Env_Cloud_DeathMountain_AdultFar_02`; `Env_DeathMountain_Cloud_MidRange_00/CloudFar_00_04` | not read | not drawn |
| 1 | `Obj_Sun_A_01` / `Obj_Sun` | not read | not drawn |

The ZoraRiver emitters (C, channels): `*_fall_Onetime` one-time (duration 100, interval 50, rate 15, lifespan 800
−30%, CubeVolume; Top RandomType 2 seed 1, Bottom RandomType 0); `*_fall_Loop` continuous (interval 15, rate 1,
lifespan 800 −30%, RandomType 0); `Middle_Smoke` continuous (interval 60, duration 250, LineEvenlyDivided 4, lifespan
300, RandomType 0). Why 21 of 30 Loop and 5 of 30 Middle_Smoke are drawn is not read (I: emitters with no live
particle are not drawn, or culled).

## Recipe: the continuous fog emitters

### The channel values (C, from the files)

`Env_Fog_00..02` are in `Effect/static`, DrawPass 22. `Env_HyruleLake_Fog_00` (emitters FarSmoke and NearSmoke) is in
`EftLoc_Hyrule_MorningFog_CameraEnvEffect_00`, DrawPass 3.

| Channel | `Env_Fog_00` | `Env_Fog_01` / `_02` | `Env_HyruleLake_Fog_00` |
|---|---|---|---|
| EmissionTimeBased Rate / RateRandom % | 5 / 30 | 1 / 0 | 8 / 0 |
| Interval / RandomEmissionInterval | 150 / 100 | 700 / 200 | 250 / 150 |
| Duration / StartFrame / IsOneTime | 1 / 0 / false | same | same |
| ParticleLifespan / LifespanRandom % / infinite | 400 / 30 / false | 1000 / 30 / false | 500 / 30 / false |
| Randomness RandomType / RandomSeed | 0 / 1 | 0 / 1 | 0 / 1 |
| Shape: CircleEvenlyDivided | radius 10, arc 360, start arc 0 (random start true), EmissionPositionRandom 6, EmitterEmissionType 1, DivideNum 35, DivideNumRandom 30 | radius 75 / 125, EmitterEmissionType 0, rest the same | radius 45, arc 220, start 180 (random false), PositionRandom 4, type 1, DivideNum 16, random 0 |
| EmissionSettings | EnableGroundEmission, DisableIndoors, DisableOnWater true; HeightOffset 0; rest false | same | EnableGroundEmission, OnlyOnWater, DisableIndoors true; HeightOffset 1.5 |
| Physics | AirResistance 0.97, Gravity 0, GlobalWind WindImpact 0.005 | same | same |
| FadeIn / FadeOut | 10 / 100 (alpha type 1), IsStoppingEmissionEnabled | same | 10 / 200 |
| ParticleFollowType | 1 | 1 | 1 |
| EmitterTransformPosition | 0 (rotation 0, scale 1, IsRandomWidthUpdateEnabled false) | same | (0, 0, −60) |
| Record stride / birth / life offsets | 0x100 / +0xec / +0xfc | same | same |

- `EftLoc_HyruleField_KokiriFog_00` (eset `Env_KokiriForest_Fog_Hyrl_00`, DrawPass 3, additive) has a CircleVolume
  shape and no EmissionSettings module. Its values are not tabulated.
- In `sample_hyrulefield_child`, only `Env_Fog_00..02` are drawn. KokiriFog and MorningFog are not.
- Module order (C, `ptcl.py -v`, emitter `Single_Smoke` of each `Env_Fog_0N`): Randomness, BasicChannels,
  SimulationSettings, FadeOut, FadeIn, EmitterMatrixPerParticle, Acceleration, ParticleFollowType,
  CustomParticleChannels, EmitterShapeCircleEvenlyDivided, EmitterTransform, ParticleLifetime, EmissionTimeBased,
  InitialVelocitySetting, Vfx2Physics, InheritEmitterVelocity, RandomMomentum, GlobalWind, EmissionSettings,
  UserDefinedChannel.
- The ELink2 user `Camera` creates `Env_Fog_00..02` through the `FieldEnvEffect` tree, calls 343..345 ("The Camera user" below).

### EmissionSettings: the particle-init hook (C unless marked)

EmissionSettings is a gsys module. Its vtable starts at 0x84b3ae30 (set by `f_80875dc0` at 0x80875e3c / 0x80875ed8).

| Slot | Function | Role |
|---|---|---|
| +0x318 | `vfx_emission_settings_res_init` 0x82be7a40 | Caches the channel pointers (0x82be7a54..0x82be7cbc), table below |
| +0x358 | `vfx_emission_settings_particle_init` 0x805eb620 | Per new particle, in module order. Returning 0 kills the particle (birth −1, life 0). |
| +0x360 | `vfx_emission_settings_frame` 0x805eaf90 | Per frame. Returns at once unless DestroyOnGroundContact is set. |

| Module+ | Channel | Module+ | Channel |
|---|---|---|---|
| 0x30 | DisableIndoors | 0x88 | HeightOffset |
| 0x38 | EnableGroundEmission | 0x90 / 0x98 | EnableFixedHeight / FixedHeight |
| 0x40 | DisableOnWater | 0xa0 | InheritActorInitialVelocity |
| 0x48 / 0x50 / 0x58 / 0x60 / 0x68 | OnlyOnSoil / Stone / Lava / Water / Grass | 0xa8 / 0xb0 / 0xb8 | XZVelocityInheritRatio / YVelocityInheritRatio / InheritSpeedLimit |
| 0x70 / 0x78 / 0x80 | IgnoreWater / IgnoreKinematic / IgnoreDynamic | 0xc0 / 0xc8 / 0xd0 | AlignRotationToInitialVelocity / DestroyOnGroundContact / EmitXLinkOnGroundContact |

The particle-init hook makes no random draw (I: no call through the random object between 0x805eb700 and 0x805ebb78).
It runs these branches in order. Each gate is `ldr x8, [x19, #off]; ldrb; cmp #1`.

1. **EnableGroundEmission** (0x805eb664..0x805eb670 → 0x805eb700):
   1. Take the shape's emission position to world space through the emitter matrix (`f_8003d220([x2+0x10])` at
      0x805eb710, `f_805eabe0` at 0x805eb72c).
   2. Reject unless |x| < 5000 (`g_83e60fec`) and |z| < 4000 (0x805eb830..0x805eb854).
   3. Cast a ray from (x, y + 1, z) down to (x, y − 600, z) (0x805eb858..0x805eb880) through the physics world
      `[[g_84c9df00]+0xc0]` (vfunc +0x30, then the query's +0x70 / +0x78). Query layer 4 (Character); target mask
      0x364, or 0x344 with IgnoreWater (0x805eb820 / 0x805ec554).
   4. Reject on no hit (result byte sp+0x50 != 1, 0x805eb910..0x805eb918).
   5. Reject when IgnoreKinematic / IgnoreDynamic is set and the hit body's +0x70 bit 6 / bit 7 is set
      (0x805eb928..0x805eb954).
   6. With DisableOnWater, reject when the hit material (sp+0x78) < 0x2c and is in the set 0x803f0000000
      (0x805eb958..0x805eb974).
   7. If any OnlyOn* is set, the hit material's class must be in the mask (0x805eb978..0x805eb9c8). Classes: 2 → grass
      0x10; 7 → lava 4 when the sub-material is 0x13, else stone 2; in 0x80270000000 → water 8; 0x1f → lava 4; 1 → soil
      1; else 0. Mask bits: soil 0, stone 1, lava 2, water 3, grass 4.
   8. Reject when the hit normal's y (sp+0x64) < 0.05 (`g_83e60ab0`, 0x805eb9d0..0x805eb9dc).
   9. Set y = hit y + HeightOffset, take the point back to the emitter's local space (0x805eba18..0x805ebb50) and write
      it as the particle position (`f_8003d280` at 0x805ebb78).
2. **EnableFixedHeight** (0x805eb674 → 0x805ec6f0): write the world position (`vfx_particle_world_pos` 0x805e4a40)
   back with y = FixedHeight (`vfx_particle_set_world_pos` 0x82be7d00).
3. **DisableIndoors** (0x805eb688 → 0x805ec08c..0x805ec290): cast a ray from (x, y + 1, z) up to (x, y + 50, z) from the
   current world position, query layer 3 (Player), mask 0x360, with `vfx_emission_ray_cast` 0x805efbc0. A hit kills the
   particle (`tbz w22, #0` at 0x805ec288). `Env_Fog_0N` set it, so particles under a tree or overhang within 49 units
   are dropped.
4. **InheritActorInitialVelocity** (0x805eb69c): only with an owning actor (`[[x2+8]+0x380]`).
5. **DestroyOnGroundContact** (0x805eb6bc → 0x805ec33c): another ray, result cached at module +0xd8 (0x805ec504) for
   the per-frame hook. U beyond that.
6. Return 1 (0x805eb6d0).

A rejected particle keeps its slot as a dead record. This is why captured live lists have dead entries and batches
have fewer particles than the shape emits.

#### The collision filter (C)

The query's filter info (vtable `[g_84cd7580]+0x10`, at query+0x128): +8 query layer, +0x10 target-layer mask, +0x18 /
+0x28 sublayer masks, +0x20 layer-hit mask. `phys_filter_body_test` 0x80253750 (filter vtable 0x84c74480) accepts a
body only when all of these hold (0x80253b80..0x80253bf0):

- the global layer-matrix row of the query layer has the body's layer bit;
- mask & (1 << body layer) (0x80253ba0);
- the body's own query mask has the query layer;
- the sublayer masks agree.

Layers (names at 0x83f10210): 0 Object, 1 SmallObject, 2 GroundObject, 3 Player, 4 Character, 5 Water, 6 GroundHighRes,
7 GroundHighResSmooth, 8 GroundHighResRough, 9 GroundStaticTree, 10 HitOnlyGround, 11 CharacterSight, 12 CameraSight,
13 CameraBody, 14 NoHit, 15 CustomReceiver, 16 Fluid, 17 Smoke, 18 Gas, 19 LowTree, 20 IK, 21 CameraAlphaCtrlCheck.

| Mask | Layers |
|---|---|
| 0x364 | 2, 5, 6, 8, 9 |
| 0x344 | 2, 6, 8, 9 |
| 0x360 | 5, 6, 8, 9 |

#### The collision data

`phys_phive_static_compound` 0x80715ae0 loads
`Phive/StaticCompoundBody/<map>/<prefix>_X<i>_Z<j>.Nin_Ounce_NVN2.bphsc` (0x807169cc / 0x8071757c) for a 4 × 4 block
of tiles around the nearest tile corner (0x80715c58..0x80715d84). Read them with `tools/dump/phive.py`.

- HF: 16 × 16 tiles of 250; tile (i, j) at x = −2000 + 250·i, z = −2000 + 250·j. Prefix `HyruleField_Child` or
  `HyruleField_Adult` (I: from the banc).
- Each tile holds Havok 2025 tagfiles: compound shapes (props) and two coincident terrain hknpMeshShapes about 0.01
  apart, with the words 8 and 7 (I: their layers).
- File layout: the u32 at +0x10 + 4k is the end of section k (section 0 starts at 0x510); the u32 at +0x28c + 4k is its
  size. A mesh section's sectionOffset is s32.
- Section 4 holds 20-byte records {u32 index, u8 type, u8 layer, u8, u8, u16, u16, u32, u32}. A compound instance's
  shapeTag (instance +0x2c) indexes it (C bytes, I meaning). Type 0 has layers 6, 7, 8 and 2; type 1 has 13, 14 and 23
  (I: sensor layers, which no ground ray hits).
- `phive.py ray --mask 0x364 …` casts against terrain word 8 and the type-0 compounds of layers 2, 6 and 8.
- Check (C): the youngest captured `Env_Fog_00` particle (7.31569, 147.95535, 22.64822) lies exactly on child X8_Z8's
  word-8 terrain mesh.

### The circle shape with divisions (C unless marked)

The shape module with vtable 0x848953b8 (I: EmitterShapeCircleEvenlyDivided) caches its channels in +0x310
`f_8128d940` and +0x318 `f_8128da00`:

| Module+ | Channel | Module+ | Channel |
|---|---|---|---|
| 0x30 | EmitterRadius (float3) | 0x58 | EmitterEmissionType |
| 0x38 | EmitterShapeArc | 0x60 | EmitterDivideNum |
| 0x40 | EmitterShapeStartArc | 0x68 | EmitterDivideNumRandom |
| 0x48 | IsEmitterShapeStartArcRandomEnabled | 0x70 | EmitterShapeScale |
| 0x50 | EmitterRandomArc | 0x78 | EmissionPositionRandom |

**Per batch** (+0x3b8 `f_8128df00`, before the particles; [vfx.md](vfx.md) "A new batch" step 2):

1. If type 0 and DivideNumRandom > 0: draw rand01 r; n = DivideNum − trunc(DivideNumRandom / 100 · (r − 1e-6) ·
   DivideNum), at least 1 (0x8128df48..0x8128df88). Else n = DivideNum. Store n at +0x84.
2. step = Arc / (n − 1), or Arc / n when int(Arc) == 360; divisor at least 1. Store at +0x88 (0x8128df8c..0x8128dfb4).
3. Always draw rand01 r: +0x8c = r · 360, the random start arc (0x8128dfc4..0x8128dfd4).
4. If type 0: set the division counter +0x80 = 0.

**Count** (+0x3b0 `f_8128e010`): particles = (type != 0 ? 1 : n) · the EmissionTimeBased rate. Type 1 emits `rate`
particles at random divisions; type 0 emits n · rate, one per division in order.

**Per particle** (+0x3c0 `f_8128dc60`):

1. Division i: type 1 draws rand01 r, i = floor((r − 1e-6) · n) (0x8128dca0..0x8128dccc); type 0 takes i = +0x80.
2. Draw rand11 q. angle (degrees) = RandomArc · q + start + step · i − Arc / 2. start = +0x8c when
   IsEmitterShapeStartArcRandomEnabled, else EmitterShapeStartArc (`csel` at 0x8128dcf4). Convert with ·0.017453292,
   wrap to [−π, π] and take sin / cos with the game's polynomials (`game_sincos` in `zoo/render/vfx.cpp`).
3. Position (`f_81464360`): draw rand11 u, then rand01 v. With s = sqrt(1 − u²) and φ = 2π·v:
   x = R.x · S.x · sin(angle) + P · s · cos φ; y = P · u; z = R.z · S.z · cos(angle) + P · s · sin φ.
   R = EmitterRadius, S = `f_81270fd0(emitter)` · EmitterShapeScale, P = EmissionPositionRandom.
4. Direction (`f_81464530`) = normalize(sin, 0, cos). No draws.
5. Type 0: +0x80 += 1, back to 0 at DivideNum.

The random object is the emitter's TinyMT (`[a1+0x18]` in +0x3b8, `[a3+0x28]` in +0x3c0; I: emitter +0x68, [vfx.md](vfx.md) "Recipe: randomness").

GlobalWind (vtable 0x8488fc68, res_init `f_81288400`) has the default +0x358 (0x8124e1b0, returns 1): no particle-init
hook and no draw.

### One calc frame of an `Env_Fog_0N` emitter (C unless marked)

1. EmissionTimeBased, every frame past its start gate: draw one rand01 when EmissionRateRandom != 0 (`blr x8` at
   0x8128b8c4), whether or not this frame emits. `Env_Fog_00` (RateRandom 30) draws every calc frame; `_01` / `_02` do
   not. So `Env_Fog_00`'s stream depends on the number of calc frames, not only on t.
2. If floor(acc) ≥ 1, emit a batch:
   1. Draw the batch rand01 (info+0x20).
   2. Run the shape's per-batch hook (`_01` / `_02`: r_n, then r_start; `_00`: r_start).
   3. For each particle in slot order:
      1. The shape (`_00`, type 1: rand01 division, rand11 arc, rand11 u, rand01 v; `_01` / `_02`, type 0: rand11,
         rand11, rand01).
      2. Randomness: 4 rand01 (ParticleRandomValueX..W).
      3. ParticleLifetime: rand01; life = int(int((100 − r·30)·0.01·L)·scale).
      4. EmissionSettings (no draw; may kill the particle).
   4. Draw the next-interval rand01: +0x5c = (Interval + round(r·RandomEmissionInterval))·scale.
3. EmitterTransform's six rand11 per batch ([vfx.md](vfx.md) "A new batch" step 3) are skipped: IsRandomWidthUpdateEnabled is false.

A rejected particle has already drawn its randoms. The stream does not depend on the collision; only the survivors do.

### The captured particle sets (HF, present 1500; C from blockdump)

The three DrawPass 22 draws (rt 41) all have c14 world translation (−0.04, 152.00, 28.33), c14 +0x16c = 1091.354 and
`BasicChannels/Time` (+0x7c) = 1092.354.

| | `Env_Fog_00` | `Env_Fog_01` | `Env_Fog_02` |
|---|---|---|---|
| Program | ec00c0166e0a650f | 86c5b9b4d483897d | c3592e30bdcc1072 |
| Records (s9) | 64 (0x4000) | 192 (0xc000) | 192 |
| EmitterRandomValueX..W (+0x6c) | 0.173236 0.843895 0.166148 0.207740 | 0.776192 0.923396 0.511894 0.883098 | 0.633352 0.954732 0.515125 0.270126 |
| Batches (birth: count) | 0: 2, 237.267: 2, 458.267: 1, 613.267: 1, 976.354: 3 | 0: 24, 719.267: 20 | 0: 15, 829.354: 16 |
| Lifespans | 294..398 | 704..994 | 700..991 |
| Positions (+0x80) | radius 2..18, y −1.4..−4.2 | ring ~75 ± 6, y −0.4..−8.2, gaps | ring ~125 ± 6, y −9.6..+2.6, gaps |
| Velocity | < 5e-5 | same | same |

- The batch gaps match the schedule, except `Env_Fog_00` 613.267 → 976.354: one batch left no record (I: all its
  particles rejected).
- The counts below DivideNum and the gaps in the rings follow from EmissionSettings and the circle shape above.
- The fractional births come from a run without the fixed step (below).
- These esets were created 52.0 time units after the HyruleCastle fog esets (t = 1144.35). I: the
  delay is the first write of the camera's water rate ("The Camera user").
- ParticleFollowType 1: positions are emitter-relative; the emitter's world translation is c14 +0x30..+0x38.

### Inputs a code-only run needs, and the patch points (C unless marked)

1. **The seed.** RandomType 0: `vfx_random_property_init` 0x8127e430 draws the seed from the system TinyMT (`blr x8` at
   0x8127e494; stored at module +0x38 at 0x8127e4fc, then `vfx_random_seed` on +0x40). The system TinyMT is seeded
   0x12345678 once ([vfx.md](vfx.md) "Recipe: randomness"), so the seed depends on every Randomness module created since boot.
   - Patch: `PATCH_AT(0x8127e494, word(0xd63f0100), instead, x0, …)` returning a known seed in capture mode (for
     example a hash of the eset and emitter names). x19 = the Randomness module, x20 = the creation context (+0x18 =
     the parent, used by RandomType 1 at 0x8127e4f0). The zoo seeds the emitter TinyMT the same way.
   - `vfx_eset_create` 0x8126f440 also draws one u32 from the system TinyMT (`blr x8` at 0x8126f500, stored at eset
     +0x3b4, inherited by RandomType 1 children). Patch it the same way when an emitter uses RandomType 1.
2. **The step and the creation frame.** Log the creation at `vfx_eset_create` or `vfx_emitter_init` 0x8125b9c0.
   - The callers of `vfx_calc_job` read the step per group from mgr+0x1420 + group·4 (`ldr s8, [x8]` at 0x8007f238,
     0x8007f930, 0x800803fc). It is 0 when the group's bit is clear, and mgr+0x141c when mgr+0x1360 == 1.
   - The writer is `vfx_step_write` 0x82bee380 (0x82beea78..0x82beeb04): group 1 = T+0x10 (the frame ratio); groups 0
     and 2 = `frame_seconds_from_ratio` record +0 plus `[[g_84ca2cc0]+0x1c0]` (read and zeroed); group 3 = 0 (1e-4
     with `[x19+0x2fe]` bit 3).
   - With `input.fixed_step` = 60 the step is exactly 1.0 (time-scale slots at 1). No step patch is needed.
3. **The survivors.** Cast the EmissionSettings rays offline against the Phive tiles (`phive.py ray --mask 0x364`). Until
   convex compound children are cast: take the survivors from the captured s9 records.
4. **The wind.** GlobalWind WindImpact 0.005; the captured velocities are ~0, so positions are birth positions
   (I: drift < 0.05 over the lifespans).

## The ELink: which esets are created, with their transforms (C unless marked)

Source data: romfs `ELink2/elink2.Product.110.belnk.zs` (XLNK). Users are looked up by the CRC32 of the user name
(`tools/dump/elink.py`). In a user, the call tables (0x30 bytes each) are followed directly by the container records:
a container's param position is an offset from the end of its user's call tables. A call's eset name is the
asset param **RuntimeAssetName**, the param set's 2nd string; `elink.py`'s `param_strings[-1]` is wrong for this.

The file layout (C from the file, I where a field's meaning is read from its values only):

- Header: +0x48 u32 user count (1267), +0x50 u64 the condition table, +0x58 u64 the name table; +0x60 the users'
  CRC32 name hashes (sorted), then (8-aligned) their u64 offsets.
- User: +0x08 the call-table count, +0x0c the asset count. Call table entries (0x30): u64 key name, u16 asset id
  (0xffff: a container), u16 flag, s32, s32 parent, u32 guid, u32 key hash, u64 param position, u64 condition (−1
  none). An asset's parameter set is at pos + 0x4640 (I); values whose high byte is 1 are name refs.

### The runtime rules

- **Call types** (`elink_container_create` 0x80460e50): the type is `[call+0x20]` byte when call +0xa bit 0 is set,
  else 7 (an asset, i.e. one eset). The types are 0 Switch, 1 Random, 2 Random2, 3 Blend, 4 Sequence, 5 Grid,
  6 Jump and 7 Asset.
- **Blend** (`elink_blend_start` 0x80460be0) creates every child in [start, end]. It never reads a child's
  condition. A child that fails is dropped; the Blend lives if any child started.
  - Record (0x10 bytes): {u8 3, u8, .., s32 start, s32 end, 0}.
- **Switch** (`elink_switch_start` 0x804613c0 → `elink_switch_select` 0x804614c0) creates the **first** child in
  [start, end] whose condition holds, and only that one.
  - With no match, it still starts (empty) iff the resource's call-flag byte +2 bit 1 is set and event +8 bit 3 is
    clear.
  - Record (0x20 bytes): {u32 0, s32 start, s32 end, u32 0, u64 property name, s32 −1, s16 property index +0x1c,
    u8 global +0x1e, u8 is-string +0x1f}.
- **The child's condition** (call +0x28 → condition table, header +0x50): compare byte +5 is 0 ==, 1 prop > v,
  2 >=, 3 prop < v, 4 <=, 5 !=. The value is at +0xc (float or int, by the property type); a string condition
  compares the name at +0x10. A Switch reads its property **after** the parent event's override chain.
- **Property values**:
  - Global: the ELink system's array (registered by `f_80d40b90`: 天候, 雨の遷移率, 曇りの遷移率,
    環境エフェクトの種類, ...).
  - Local: per user instance, registered from the actor's row of romfs
    `RSDB/XLinkPropertyTable.Product.111.rstbl.byml` with initial value **0**.
  - Setters:
    - By name: `elink_set_float_prop_by_name` 0x83befec0.
    - By slot: 0x83bf0240.
    - By hash: `elink_set_float_prop_by_hash` 0x8019d000, with the hash = MurmurHash3_x86_32 (seed 0) of the
      UTF-8 name (`murmur3_32` 0x801939e0).
- **"Always"**: when an actor's ELink instance is built, `elink_instance_build` 0x83bf29b0 looks up the user's call
  named `Always` (`elink_find_call_by_name` 0x8114c760; also `elink_component_init` 0x83bed740) and plays it. So an
  `Always` call's esets live as long as the actor (I for "until the actor dies": the kill path is not traced).

### The Camera user (CRC32 0x3cb0eb33; 374 calls at 0xabd74, container records from 0xb0394)

**Who emits.** `camera_env_elink_update` 0x82678f80 emits two keys through `f_804609e0` ("searchAndEmit(%s)") /
`f_8045db00` / `f_80460630`:
- `FieldEnvEffect` (call 71), whenever its handle a0+0x20 is not alive.
- `CloudSet` (call 70), whenever handle a0+0x40 is not alive.

The same function also sets the camera's local properties (name loop): 2dVolumeの種類, 雲環境の種類, 移動速度,
夜から早朝, 隠し穴, 葉っぱ, キングドドンゴ, ガノン and the メガネ ones.

**The water rate.** 画面上での水面の高さレート (local) is written every frame through the MurmurHash3 hash
0x3218e48e (0x82bef37c..0x82bef388, in the function at 0x82bee380). `camera_water_surface_rate` 0x803baa30
returns **−1.0 when there is no water** on screen. So on dry land every "rate < 0" child is chosen.
- I: before its first write, the value is the registered 0.0, so FieldEnvEffect creates nothing until then. This is
  a candidate for the 52-unit creation delay noted in "The captured particle sets".

**FieldEnvEffect** = a Switch on 環境エフェクトの種類 (global, the area name). The branches for the sampled scenes:

| Area (== value) | Tree | Esets alive (dry land, clear weather) |
|---|---|---|
| `HyruleField` (125) | Blend → Switch rate → (< 0.0) Switch 雨の遷移率 → (< 0.2) Blend {343 Env_Fog_00, 344 Env_Fog_01, 345 Env_Fog_02, 346 [Switch 雨の遷移率 → (< 0.5) Blend {Env_Dust_Outside_Hyrle_00, [Switch 天候 → (== "Bluesky") Env_Dust_Outside_01]}], 347 Env_Grass_00} | Env_Fog_00/01/02, Env_Grass_00, Env_Dust_Outside_Hyrle_00, Env_Dust_Outside_01 (Bluesky only) |
| `KokiriForest` (120) | Blend {Switch rate → (< 0.0) Blend {Blend {Env_Dust_Outside_Hyrle_00, Env_Dust_Outside_01}, Env_Fog_Kokiri_00, Env_KokiriForest_Insect_OutdoorOnly}, Switch コキリの森の葉っぱタイプ (local) → (== "緑色") Env_LeafFall_Ply_00 / (== "茶色") Env_LeafFall_Ply_01} | the four, plus one LeafFall if the leaf property is set (U: its value) |
| `KakarikoVillage` (129) | Blend → Switch 雨の遷移率 → (< 0.5) Switch rate → (< 0.0) Blend {Env_Dust_Outside_Hyrle_00, [Switch 天候 → (== "Bluesky") Env_Dust_Outside_01]} | the dust |

**CloudSet** = a Switch on 雲環境の種類 (local, Camera idx 260):

| Value | Esets alive (clear weather: 雨の遷移率 <= 0.5, 曇りの遷移率 == 0) |
|---|---|
| `HyruleField` (114) | Env_CloudSetSky_00, Env_Basic_Cloud_Final_00 (+ Env_CloudSet_Rain_00 when 曇りの遷移率 != 0) |
| `Kokiri` (115) | Env_CloudSetSky_01 (no condition) |
| `FixedSunMid` (118) | Env_Cloud_TimeChange_01, Env_CloudSetSky_00, Env_Basic_Cloud_Mid_00 (needs 曇りの遷移率 != 1.0 and 雨の遷移率 <= 0.5) |
| `FixedSunHigh` (119) | the same three |
| `Heights` (113), `Gerudo` (117), `GanonCastle` (116) | DeathMountain / Gerudo / Gannon sets (in the file) |

**Which value each scene has:** the writers are not traced; the zoo's values are in [vfx.md](vfx.md)
STOPGAP(vfx-camera-area). Unexplained (U): the HF adult capture has no Env_Grass_00, though the tree has no age
condition.

**Other Camera roots**:
- `Dm_Title_0000_Fog_01` (call 13), a Blend of Env_Fog_02 / _00 / _01, is the title demo's and not on the HF path.
- `2DVolumeFog` (call 69) is a Switch on 環境エフェクトの種類 → Env_2DVolume_<area>_00 (HyruleField →
  Env_2DVolume_Hyrule_00). Its emitter is unknown (U): the key is in no exe string and in no romfs file outside
  ELink2.

### The eset's matrix (`elink_asset_matrix_update` 0x8013b4f0, 0x8013b6a0..0x8013b8f4)

**Asset params.** The param definitions are 76 × 0x18 bytes at file 0x3be0: {u64 name in the pool at 0x4300, u64
type (0 int, 1 float, 2 bool, 3 enum, 4 string), u64 default}. A param set is at param pos + 0x4640:
- a u64 mask (bit b = definition 4 + b),
- then one u32 per set bit: high byte 0 = an index into the direct-value table at 0x5ee34, 1 = a name-table string,
  2 = a curve / property reference.
- Defaults: Matrix 1, Scale 1.0, Position / Rotation 0.

**The matrix.** B is the user's base matrix (3x4).
- I: the actor's world matrix for an actor user; for Camera, the camera's world matrix. It comes from the user's
  matrix callback (+0x68 vfunc +8) or the cache at +0xe0.

The Matrix param ("getMtxSetType", `elink_asset_get_mtx_set_type` 0x8011f8d0) picks the base:

| Matrix | Base used |
|---|---|
| 0, 1 | B as is |
| 2 | B's rotation + translation, scale removed |
| 3, 5 | identity rotation, B's translation, B's scale |
| **4**, 6 | **identity rotation, B's translation, scale 1** |

- Types 5 / 6 also rotate the position offset by B. For types 2, 3 and 5, the scale is taken off B by normalising its
  columns.
- **L = Rz(RotationZ) · Ry(RotationY) · Rx(RotationX) · diag(Scale)**, angles in radians. Column 0 of L =
  Scale·(cy·cz, cy·sz, −sy).
- **M = B·L; translation = B3x3 · (PositionX, PositionY, PositionZ) + B_translation + G**.
- G = ELink2 System +0x12ec / +0x12f0 / +0x12f4. The System is the 0x1370-byte object in g_84ea40e0 (pointer slot
  0x84ca2bd0), created once by `elink_system_get_or_create` 0x80fd6b40. G is added only when `f_8012b940(a0+0xb8)`
  is true (the eset handle is live), C. Its ctor `elink_system_ctor` 0x80fd6c70 does not write these words, and no
  instruction in the exe stores to +0x12ec by immediate offset or forms that address with `add` (scan of
  0x80000000..0x85800000), C. U: the writer (a struct copy or a pointer computed elsewhere). Take 0.
- The result goes to `vfx_eset_set_matrix` (0x8013b8f4) every frame while the eset is alive.

The zoo implements Matrix 0 and 4 for the esets it creates (`zoo/main.cpp`), with the offsets from the file: the
fog, grass and dust esets at the camera matrix (`Env_Fog_Kokiri_00` PositionZ −5.0, Kokiri's `Env_Dust_Outside_Hyrle_00`
−3.5), `Env_CloudSetSky_00` (Matrix 4, PositionY −500) and `Env_Basic_Cloud_Final_00` (Matrix 4, PositionY −50).
The curve-driven params (ref type 2) are below.

### Curve params (reference type 2), C

A param value word with high byte 2 names a curve: the low 24 bits are its index. `f_80127020` evaluates it (reached
through the per-param getters, for example `f_80f74070` for RotationY, param 0x12, and `f_80a46b60`).

**The records.** In `elink2.Product.110.belnk`, the curve records are 0x18 bytes at file 0x5fda4 and the points are
(f32 x, f32 y) pairs at 0x613f4:

| Offset | Field |
|---|---|
| +0x00 | u16 first point |
| +0x02 | u16 point count |
| +0x04 | u16 mode; every curve below has 0, the only mode read here |
| +0x06 | u16: 1 = a global property, 0 = a local one |
| +0x08 | u64 property name, in the pool at 0x1f5840 |
| +0x14 | u16 local property index (0xffff for a global) |

**The evaluation (mode 0).** x = the property's value (a global from the ELink system's list, a local from the user's
property values, with the per-event overrides first). Walk the points in order:
1. x equal to a point's x: return its y. When the next point has the same x, return the next y.
2. x below a point's x: for the first point, return its y. Otherwise interpolate linearly from the previous point.
3. x past the last point: return the last y.

The function returns INFINITY when the table is missing; the getters then use the param's default.

**The HF sky and field curves.** 時間 is the global time of day in hours. 曇りの遷移率 is the cloud rate and
雨の遷移率 the rain rate, both globals. カメラの移動速度 is the local property 174. Values at 12:00 with both rates 0:

| Curve | Property | Points (x, y) | At 12:00, clear |
|---|---|---|---|
| 44 | 時間 | (0, −0.8727), (24, 5.4105) | 2.2689 (130°) |
| 56 | 時間 | (0, 6.353), (24, 12.6362) | 9.4946 |
| 45 | 時間 | (5, 5), (5.5, 0), (7, 0), (9, 5), (17.6, 5), (18.5, 0), (20.25, 0), (21, 5) | 5 |
| 46 | 時間 | (5, 1), (5.5, 0), (7, 0), (9, 1), (18, 1), (18.5, 0), (20, 0), (20.5, 1) | 1 |
| 47 | 時間 | (0, 1), (6, 0), (7, 0.1), (7.51, 0.3472), (8, 0.5), (10, 1), (15, 1), (24, 1) | 1 |
| 48 | 時間 | (0, 0), (2, 0.6), (6, 1), (7, 0.75), (8, 0.75), (9, 0.75), (10, 0.75), (15, 0.75), (16, 0.75), (17, 0.25), (18, 0.25), (19, 0.2), (20.2667, 0.5), (23, 0.5), (24, 1) | 0.75 |
| 49 | 時間 | (0, 10), (2, 10), (6, 10), (7, 20), (8, 20), (9, 20), (10, 15), (15, 15), (16, 10), (17, 10), (18, 20), (19, 20), (20, 10), (23, 10), (24, 10) | 15 |
| 50 | 曇りの遷移率 | (0, 1), (0.45, −1) | 1 |
| 55 | 雨の遷移率 | (0, 1), (1, 0) | 1 |
| 59 | 時間 | (0, 1), (3.5, 1), (3.85, 0), (4.1, 0), (4.25, 1), (19, 1), (19.5, 0), (20, 0), (20.5, 1), (24, 1) | 1 |
| 63 | 時間 | (0, 0.8), (5, 0.6), (6, 1), (7.967, 0.8), (10, 0.8), (18, 0.8), (20, 0.8) | 0.8 |
| 73 | カメラの移動速度 | (0, 1), (1, 0) | 1 at rest |

**The esets on the HF path.** Camera user calls. The direct values are indices into the value table at 0x5ee34.

| Call | Eset | Params |
|---|---|---|
| 334, CloudSet → ハイラル平原 → 晴れor曇りor雨 → SunnySwitch_Rain → 晴れ | `Env_CloudSetSky_00` | Matrix 4, PositionY −500, RotationY c44, Alpha c55, ShaderParam0 c45, 1 c46, 3 c47, 4 c48, 5 c49, 6 c50, 7 c59 |
| 335, the same 晴れ | `Env_Basic_Cloud_Final_00` | Matrix 4, PositionY −50, RotationY c56, Alpha c55, ShaderParam0..7 as call 334 |
| 343 / 344, FieldEnvEffect → 環境エフェクト_ハイラル平原 → 水面以上か以下か → 天候 → セカンダリー素材 | `Env_Fog_00` / `Env_Fog_01` | Matrix 0 |
| 345, the same | `Env_Fog_02` | Matrix 0, Alpha c63 |
| 347, the same | `Env_Grass_00` | Matrix 0 |
| 368, the same → Dust_Hyrule → 塵 | `Env_Dust_Outside_Hyrle_00` | Matrix 0, EmissionRate 0.5 |
| 372, the same → 塵 → CloudyOrNot | `Env_Dust_Outside_01` | Matrix 0, Alpha 0.425, EmissionRate c73 |

ShaderParam2 is not set on either cloud eset: its default is 0. Rotation is in radians.

**Where the values land (C, from the HF capture).**
- **The time.** sample_hyrulefield_child is at 12:00.
  - The `FarCloud` c14 matrix is a pure Y rotation of 130.00°, which is c44 at 12.000. This is I: it takes the
    emitter's own rotation as 0.
  - The u16 values below (c48 = 0.75, c49 = 15) need 10 ≤ t ≤ 15, C.
- **RotationY and PositionY** go into the eset matrix ("The eset's matrix" above), then through the emitter's own
  transform into c14 +0x00.
  - The three `Env_Basic_Cloud_Final_00` `Tex` emitters show yaws of 114°, −16° and −131°. The `Near_Tex` emitters
    show −71°, 44° and 144°. Taking off c56's 184.0° leaves whole degrees (290, 160, 45, 105, 220, 320), so those
    are the emitters' own rotations (I).
- **Red / Green / Blue / Alpha** go to eset +0x320..+0x32c (`f_805ea910`), then to c14 +0x170..+0x17c, written by
  `vfx_particle_stream_write` 0x81260600. The eset cull tests +0x32c.
  - The capture's c14 +0x17c values: 1.0 on the clouds (c55); 0.8 on one rt 41 eset (`Env_Fog_02`, c63); 0.425 on
    one rt 65 eset (`Env_Dust_Outside_01`).
- **ShaderParam0..7** go to the cloud draws' FS uniform block u16 (0x40 bytes), +0x00..+0x1c. In the capture it holds
  (5, 1, 0, 1, 0.75, 15, 1, 1), then (0, 0, 0, 1, 0, 0, 0, 0). Every `Env_CloudSetSky_00` and `Env_Basic_Cloud_Final_00`
  draw has the same block, in rt 42 and in rt 4.
  - I: u16 is `NnVfx3CustomShaderConstantBuffer2`.
  - U: the CPU writer of u16, and of its +0x20..+0x3c words. The ShaderParam getters are not among the 17 dynamic
    params (`f_8012dae0`'s table at 0x83f856d8: Delay, Scale, Position, Rotation, Red..Alpha, the emission params,
    DirectionalVel, LifeScale).

**The programs** (`static.Nin_Ounce_NVN2.vsetb`, `ptcl.py --keys`; all are DrawPass 5: `_0` in rt 42, `_1` in rt 4
at 128×128; every key matches a capture draw):

| Eset / emitter | `_0` VS / FS | `_1` VS / FS | Compute |
|---|---|---|---|
| `Env_CloudSetSky_00/FarCloud` | `129a3ba2` / `59dfa087` (v159) | `845ab0d5` / `ee88e219` (v160) | `755a777a` |
| `Env_Basic_Cloud_Final_00/Tex00..02` | `3eab6019` / `6ede931b` | `1c382a41` / `c723259e` | `6ae88aac` |
| `Env_Basic_Cloud_Final_00/Near_Tex00, Near_Tex02` | `bd2ced24` / `33b5f408` | `9d337a94` / `8c83375b` | `6ae88aac` |
| `Env_Basic_Cloud_Final_00/Near_Tex01` | `df0e2f3b` / `33b5f408` | `505ba28a` / `8c83375b` | `6ae88aac` |

The `Env_Basic_Cloud_Final_00` emitters draw blend 0 (normal), LEQUAL, no depth write, cull back.

### Actor users

- **Land_HrlField_ZoraRiverFar_A_01** (user 0x1857a0, 1 call): `Always` → **Env_Hyrule_Fog_ZoraRiver_00**, Matrix 0,
  Position (90, 67, −10), RotationY −1.3962634 (−80°). So: model world matrix · Ry(−80°) at local (90, 67, −10), one
  eset per placed instance (the zoo creates these; where the capture's 30 come from is open).
- **EftLoc_HyruleField_KokiriFog_00** (user 0x957b8): `Always` = Blend → **Env_KokiriForest_Fog_Hyrl_00** +
  **EftLoc_HyruleField_KokiriInsect_00**, both Matrix 0 with no offsets (the actor's matrix).
- **EftLoc_KokiriForest_Fog_01, EftLoc_DekunoKiSama_HoleFx_00**: their users exist (0x7c788, 0x1a6e0c) but hold
  **0 calls**. **EftLoc_HyruleField_KokiriFog_01**: its ELinkParam names user `EftLoc_HyruleField_KokiriFog_01`,
  which is **not in the file**. Their packs hold only ELink / XLink(ActorBasic) / LOD components and
  ActorLogicSimpleActor, so these three create **no eset** (I for "nothing else creates one").
- **Obj_Sun_A_01** (user 0x11cb94, 7 calls, **no `Always`**):

  | Key | Eset | Notes |
  |---|---|---|
  | `Sun` | Obj_Sun | Red / Green / Blue curves |
  | `WaterCorona` | Obj_Sun_Corona | Switch 時間 (global) > 6.0 → Switch 時間 < 19.8; Scale and RGBA curves, ModelDispLinkOnOnetime |
  | `HideCloud` | Obj_Sun_HideCloud_00 | |
  | `Sunrise_Loop` | Obj_Sun_LakeHrl_Arrow_Fire_00 | |
  | `Dm_LakeHrl_0030_Sun` | Dm_LakeHrl_0030_SunFlash_00 | demo |

  None of these keys is an exe string, so the code that emits them is open (U: a hash, or a data-driven key).

## Open questions

- The game's reader of the .bphsc section-4 layer byte and of the stand-alone records' word +0x24 (the Phive body
  builder).
- Convex and other compound children (shape types 0, 2, 3, 5, 9) in `phive.py ray`; many GroundObject props are convex.
- DestroyOnGroundContact's ray (0x805ec33c..), only if a captured emitter uses it.
- ELink leftovers ("The ELink"): the 2DVolumeFog and Obj_Sun key emitters, the area and 雲環境の種類 value writers, the
  curve (ref 2) params, HF adult's missing `Env_Grass_00`.
- The ZoraRiver waterfall's 30 instances: HF child has no `Land_HrlField_ZoraRiverFar_A_01` placement (only `_A_02_UnBake`
  and `_A_03`).
- The eset base matrix B: the user's matrix callback (`[l20+0x68]` vfunc +8 in `elink_asset_matrix_update`) and its
  cache at +0xe0, for Camera and actor users.
- The writer of G (ELink2 System +0x12ec..+0x12f4).
- The ELink container-type enum, and how a type-3 container reads its children's condition records (the reader of
  the call table +0x28 / container +0x00).
- EmissionSettings' per-frame hook `f_805eaf90`: not read.
- The emitter of the Obj_Sun keys (Sun, WaterCorona, HideCloud, Sunrise_Loop): try the callers of `f_804609e0` /
  `f_8045db00` / `f_80460630`.
