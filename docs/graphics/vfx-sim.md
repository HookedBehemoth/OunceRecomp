# VFX: ground emission and ELink

Emission, random numbers and drawing are in [the effects reference](../../libs/docs/vfx.md). This page keeps three things
that are not in libs:

- the fog emitters that emit on a schedule, with their ground ray;
- ELink, the game code that decides which effects exist and where;
- values seen in captures (`work/oot/runs/sample_hyrulefield_child`, present 1500).

Marks: C = read in the listing or the file; I = inferred; U = unknown.

## The DrawPass 5 draws (HF rt 42)

All 164 draws match exactly one file by shader code. 107 are `Env_Hyrule_Fog_ZoraRiver_00` (continuous): Top and
BottomSplash_fall_Onetime ×30 each, Loop ×21 each, Middle_Smoke ×5. 29 are HyruleLakeArea, 6 / 6 / 5 DeathMountain / Kokiri /
ZoraArea, 7 the clouds, 3 DeathMountain clouds, 1 `Obj_Sun`. ZoraRiver's `*_Onetime`: duration 100, interval 50, rate 15, lifespan
800 −30%, CubeVolume (Top RandomType 2 seed 1, Bottom 0). `*_Loop`: interval 15, rate 1. `Middle_Smoke`: interval 60, duration
250, LineEvenlyDivided 4, lifespan 300, RandomType 0. Why only 21 Loop and 5 Middle_Smoke are drawn: not read.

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
- The ELink2 user `Camera` creates `Env_Fog_00..02` through the `FieldEnvEffect` tree, calls 343..345 ("The Camera user" below).

### EmissionSettings: the particle-init hook (C unless marked)

EmissionSettings is a gsys module. Its vtable starts at 0x84b3ae30 (set by `f_80875dc0` at 0x80875e3c / 0x80875ed8).
In libs: `gsys_VfxEmissionSettings.cpp` (custom module 0). It ports the ground ray, the fixed height, the actor's
velocity, the contact ray with its per-frame kill, DisableIndoors' upward ray and the XLink event at a ground contact.
The up-ray and the XLink call the game's own code (the query, its context and the cast; the proc's use and the XLink
emission), as the hook does.

| Slot | Function | Role |
|---|---|---|
| +0x318 | `vfx_emission_settings_res_init` 0x82be7a40 | Caches the channel pointers, table below |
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

1. **EnableGroundEmission**:
   1. Take the shape's emission position to world space through the emitter matrix (`f_8003d220([x2+0x10])` at
      0x805eb710, `f_805eabe0` at 0x805eb72c).
   2. Reject unless |x| < 5000 (`g_83e60fec`) and |z| < 4000.
   3. Cast a ray from (x, y + 1, z) down to (x, y − 600, z) through the physics world
      `[[g_84c9df00]+0xc0]` (vfunc +0x30, then the query's +0x70 / +0x78). Query layer 4 (Character); target mask
      0x364, or 0x344 with IgnoreWater.
   4. Reject on no hit (result byte sp+0x50 != 1, 0x805eb910..0x805eb918).
   5. Reject when IgnoreKinematic / IgnoreDynamic is set and the hit body's +0x70 bit 6 / bit 7 is set
     .
   6. With DisableOnWater, reject when the hit material (sp+0x78) < 0x2c and is in the set 0x803f0000000
     .
   7. If any OnlyOn* is set, the hit material's class must be in the mask. Classes: 2 → grass
      0x10; 7 → lava 4 when the sub-material is 0x13, else stone 2; in 0x80270000000 → water 8; 0x1f → lava 4; 1 → soil
      1; else 0. Mask bits: soil 0, stone 1, lava 2, water 3, grass 4.
   8. Reject when the hit normal's y (sp+0x64) < 0.05 (`g_83e60ab0`, 0x805eb9d0..0x805eb9dc).
   9. Set y = hit y + HeightOffset, take the point back to the emitter's local space and write
      it as the particle position (`f_8003d280` at 0x805ebb78).
2. **EnableFixedHeight**: write the world position (`vfx_particle_world_pos` 0x805e4a40)
   back with y = FixedHeight (`vfx_particle_set_world_pos` 0x82be7d00).
3. **DisableIndoors** (0x805eb688 → 0x805ec08c..0x805ec290): cast a ray from (x, y + 1, z) up to (x, y + 50, z) from the
   current world position, query layer 3 (Player), mask 0x360, with `vfx_emission_ray_cast` 0x805efbc0. A hit kills the
   particle. `Env_Fog_0N` set it, so particles under a tree or overhang within 49 units
   are dropped. The query (at sp+0x30, 0x180 bytes) is the game's own class (vtables 0x84b3b348 base, 0x84b3b2c0,
   0x84b3b3d0 at +0x170), not the world ray query of step 1: +0x08 the context that `f_803bd550` (sp+0x770, s0 = 0.5)
   makes, +0x10 / +0x1c start / end, +0x28 0x24 bytes from 0x83f04f9c, +0x70 / +0x168 / +0x178 a frame heap made by
   `f_803bc780` in the next 0x5c0 bytes, +0x120 its filter (layer +0x128, mask +0x130), +0x110 flags |= 0x2c. After the
   cast: `f_803bd8d0` ends the context, the heap's vfunc +0x10 ends the heap. In kokiri about 3 in 10 casts hit.
4. **InheritActorInitialVelocity**: only with an owning actor (`[[x2+8]+0x380]`).
5. **DestroyOnGroundContact**: another ray, result cached at module +0xd8 for
   the per-frame hook (+0xe4: the hit was water).

The per-frame hook kills a particle at or below the kept ground (lifespan 0). With EmitXLinkOnGroundContact it then
emits an XLink event (0x805eb090..0x805eb420): the names `GroundContact_<n>` and `WaterContact_<n>`, n = the set
owner's resource name (`[[[[user data]+0x38]+0x28]+0x58]+0x10`); the proc named `ReactionField` (murmur3 among the
procs by name, `[g_84ca29b8]` +0x50 list, a node's hash at -0x20, its link at -0x18), alive, taken with its use count by
`f_80399ca0` (x0 the link, x8 the result {proc, counted}); its XLink user `[[proc+0x270]+0x68]`; `f_8045fd50`(user,
&{text, size}, handles, mode: 0 effect, 1 sound, 2 both). On water: WaterContact both, then GroundContact for whichever
of the two did not start. The effect slot gets the ground at +0xc8, scale 1 at +0xd4, flags +0x1ac |= 0x24; the sound
slot the ground at +0xe8, +0xb8 / +0xbc |= 0x400 (slot tables `[g_84c9e260]` bases, `[g_84c9e268]` strides, the slot's
id at +0x20). The use count drops again at the end. Deku: `EftLoc_InsideTheDekuTree_WaterDrop_00` emits these.
6. Return 1.

A rejected particle keeps its slot as a dead record. This is why captured live lists have dead entries and batches
have fewer particles than the shape emits.

#### The collision filter (C)

The query's filter info (vtable `[g_84cd7580]+0x10`, at query+0x128): +8 query layer, +0x10 target-layer mask, +0x18 /
+0x28 sublayer masks, +0x20 layer-hit mask. `phys_filter_body_test` 0x80253750 (filter vtable 0x84c74480) accepts a
body only when all of these hold:

- the global layer-matrix row of the query layer has the body's layer bit;
- mask & (1 << body layer);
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

`phys_phive_static_compound` 0x80715ae0 loads `Phive/StaticCompoundBody/<map>/<prefix>_X<i>_Z<j>.Nin_Ounce_NVN2.bphsc`, a 4 × 4
block of tiles around the nearest corner. Read them with `tools/dump/phive.py`.

- HF: 16 × 16 tiles of 250 units; tile (i, j) starts at x = −2000 + 250·i, z = −2000 + 250·j.
- A tile holds compound shapes (props) and two terrain meshes about 0.01 apart (words 8 and 7, I: their layers).
- Section k ends at the u32 at +0x10 + 4k (section 0 starts at 0x510), its size is at +0x28c + 4k. Section 4 holds 20-byte
  records (u32 index, u8 type, u8 layer, ...); an instance's shapeTag (+0x2c) indexes it. Type 0 has layers 6, 7, 8, 2;
  type 1 has 13, 14, 23 (I: sensors, which no ground ray hits).
- Check (C): the youngest captured `Env_Fog_00` particle (7.31569, 147.95535, 22.64822) lies on tile X8_Z8's word-8 mesh.

### Interaction (custom module 1), C

Module vtable 0x84b3b778 (OnStart `f_82be8540`, ParticleCalc `vfx_water_fluid_push_callback` at engine slot +0x368).
In libs: `gsys_VfxInteraction.cpp`. OnStart takes the emitter's first renderer and finds its
`ParticleColor0/ParticleAlpha` and `GlobalColor0/Alpha` channels, `ParticleScaleBasic/ParticleScaleBaseValue` and
`ParticleScaleRandomness` (Float3, only x is read) and the `ParticleScaleAnimationValue` channel. It returns false
(the emitter ends) when there is no renderer, no particle alpha or no scale base. Its own values are the Water*, Wind*
and Confetti* values listed at +0x88..+0xd0. Each particle each frame (only while VfxGsysState +0x2f8 is 1):
- scale = (1 - randomness.x / 100 * random) * base.x * animation(particle).x. The random value is the emitter's
  +0x7b8 attribute (CPU slot +0x18).
- alpha = global alpha(particle) * particle alpha(particle) * set color.a * emitter fade (+0xd4) * fade scale (+0xd8).
- Water (EnableWaterSurfaceInteraction, scene +0xc58): a point push into queue 1 (as WaterPushes::PushSplash, within
  17 of the surface's centre). The velocity is the actor's (proc +0x388) * alpha * WaterSurfaceActorVelocityIntensity * 16;
  end.x = WaterSurfaceVelocityIntensity, end.z = WaterSurfaceVorticity * alpha, strength = alpha * scale.
- Wind (EnableWindInteraction, scene +0xb68 enabled): only within 4 of the focus's height (VfxGsysState +0x450, else
  +0x3a8). A FluidPush of kind 1 into force queue 1 (fluid +0x2440): {x, y, z, WindVorticity}, the velocity is
  WindVelocityIntensity on all three axes, +0x28 = 1, strength = scale, 1 frame. WindActorVelocityIntensity is
  found but never read.
- Confetti (EnableConfettiRepulsion): the module's +0xd8 = {world position, radius (ConfettiRepulsionRadius, else
  0.7)}, and its address is pushed onto VfxGsysState's points ring (+0xf2e8).

### Foliage (custom module 2), C

Module vtable 0x84b3a640, 0x178 bytes (OnStart `f_82be75e0`, CalcBegin `f_82be7750`, ParticleInit `f_805e83f0`).
In libs: `gsys_VfxFoliage.cpp`. Particle values: `Rotation` and `AngularVelocity` (Float4), `TextureIndex`,
`ShootLeafId`, `Young`, `Wither` (float) and `Scale` (Float2). Module values: `EnableFoliage`, `FoliageType`
(int) and `FoliageDecreaseRatio`. The engine's emitter finders number the types 1 / 2 / 5; libs' AttributeType
numbers them 0 / 1 / 3 (checked at run time).
- Without EnableFoliage, a new particle's Rotation and AngularVelocity are written as 0. These are the Float4 particle
  values that held their fill value before.
- The first CalcBegin takes the cut items of the frame before: the foliage system's +0xf0 cull context, its +0x338
  scene, and the scene's gather list +0x80, from buffer 1 - cutItemBuffer. That is at most 128 items, every
  1/(1-ratio)th, of kind FoliageType (1, 2, else 0).
- ParticleInit: a particle at or past the count taken dies. Otherwise:
  - TextureIndex = item +0x14
  - Scale = item +0x18/+0x1c
  - ShootLeafId = 0.5 for kinds 1/2, else item +0x10
  - Young/Wither = item +0x08/+0x0c
  - Rotation = the quaternion of the basis (C x B, C, B), with B = -normalize(+0x38) and C = normalize(B x
    normalize(+0x2c))
  - AngularVelocity = 0
  - the position = item +0x20 (kind 2: + half the height along +0x38), put back through the inverse of the particle's
    emitter matrix.

### Event link (custom module 3), C

Module vtable 0x84b3bf68, 0x70 bytes (made by `f_80876170`; OnStart `f_82be87e0`, PostCalc `f_82be8800` at engine slot
+0x340). In libs: `gsys_VfxEventLink.cpp`. Its +0x30..+0x6f is the blur draw module's actor bone (link, animation,
model, track, slot, frame, skeleton and bone, animation id), found by the same code. In libs it is `VfxActorBone`,
shared with `VfxBlurDrawModule`.
- Each PostCalc does what the blur's OnCalc does: take over the set owner's actor, find its bone (the animation's name,
  else "Spine_1", else "Root") and the track. It also writes the bone's matrix (skeleton vt+0x78, 3x4 rows) to the set
  as its columns (`vfx_eset_set_matrix`).
- While the link is alive, an emitter whose time (+0xe8) is not 0 and that has no live particles (+0xd0) stops
  (`f_812616b0` = Emitter::Stop). Emitter kinds other than 1..3 abort in the engine.
- Not seen running in the Deku or kokiri samples.
- The model is always the model owner's vtable +0x100 (unit +8), also for the slot count and each slot of the track
  search; Ghidra's listing shows those two calls as "+0x800" (the 0x100 index unscaled). Calling slot 0x800 instead
  reached a byml reader and crashed at the first sword swing.

### BoneEmission (custom module 5), C

Only the four `Animal_Kokiri_Insect_A..D` files use it (the module's vtable g_84b39e50, 0x22b8 bytes; libs
`gsys_VfxBoneEmission.cpp`). Its values: `BoneCount`, `BoneIndex0..7`, `IsFollowingPositionAfterSpawnEnabled`,
`IsClampingOnModelCountByBoneIndexCountEnabled`, the emitter's `EmissionTimeBased/IsOneTimeEnabled` and the Float4
particle value `BasicChannels/DefaultParticleAttribute`.

- The models: the set's owner's actor (user data +0 -> link +8), `[[proc+0x270]+0x1d0]`: a count at +0x20, 0x28-byte
  entries at +0x28 (+0 the model, +8 bit 0 "emits", +0x20 a scale). A model's skeleton is `***(model+0x28)`.
- Calc begin (f_80520a20): once, for up to 64 models with a skeleton, the skeleton's bone count (vfunc +0x30) and
  eight slots {model, clamp(BoneIndexN, 0, bones-1) << 16}; every later frame each model's scale (entry scale times
  the skeleton's vfunc +0x190). The emission limit (+0x2c, ModifyEmitCount at +0x3b0): 1 without the actor,
  0 without bones, else the model count, times BoneCount with IsClamping...
- Particle init (f_80a54870) and, with IsFollowing..., pre-calc (f_8003c440): particle index i goes to model
  i % count and slot min((i / count) % BoneCount, 7). The bone's world matrix comes from the model's vfunc 1
  (f_80120a70, the inlined model_bone_world_matrix_get by the slot's handle) or the skeleton's +0x78 by index. Its
  position goes into emitter space through the inverse of L·S: the emitter's scaled rotation L over the set's
  matrix columns, the set's position through L plus the emitter's translation (not the S·L of the emitter's own
  matrix). DefaultParticleAttribute's y becomes the model's scale for an emitting model, 0 for the others (which
  emit only for a one-time emitter: otherwise the particle dies). Without the actor: the origin, scale 1.
- In Kokiri Forest (all four insect files: one-time, IsFollowing... and IsClamping... on) the first ~5 calc begins
  after the actors spawn see every skeleton's world matrix still at identity (the origin) and every entry's bit 0
  clear, so the one-time emission puts all particles at the origin with scale 0; from then on the bones carry real
  world positions near the actor (entries drawn: bit 0 set, scale 1; the others keep their entry scale 0) and
  pre-calc moves the particles onto them. That is the game's own state at the engine's calc point (the calc is
  entered through the engine's vfx_calc_job), not a port difference.

### The model renderer (custom renderer 4), C

No effect file has it: a census of every `romfs/Effect` blob finds no renderer of type id 0x35db81ac5d6d8ecf (the
Custom3 renderer's id only on modules; the grass breaking files `Obj_Plant_Grass_A_01` and the like use particle
renderers). libs `gsys_VfxModelRenderer.cpp`; resource vtable g_84b3c458 (Init f_8087fec0, the base), renderer
g_84b3c820 (0x1c0 bytes: +0x1a0 model index, +0x1a8 the main scene). Draw is empty; OnCalc, OnCreate and OnFinalize
are the base's.

- OnStart (f_82be9970): fails without an emitter or a main scene (`*s_pRmRoot->ppMainScene`). The model is fixed:
  archive `Obj_Plant_A`, model `Obj_Plant_Grass_A_02_Brk_D_Fxmdl`; with the set's name plus `.eset` (0x7f characters
  at most) it goes to res_effect_model_request (0x83b50540, on `[s_pVfxGsysDefaults]+0x140`): the entry of that
  (archive, model), else one of its 64 free entries with the load started; null when none is free. +0x14 of the
  entry is the model's index in the scene's pool. (f_83b508d0 looks the entry up once before; its result is dropped.)
- Particle init (f_82be9b50): the set's actor's link tested (only the holder's lock is left), then a model of the
  pool `[scene+0x1b40]` by index (model_effect_model_create 0x836d4de0, no name) into the particle's user data; none:
  the particle dies. The model gets +0x9e bit 1, an identity 3x4 at +0x48 and scale 1 at +0x78.
- Particle calc (f_82be9d40), with `[g_84c9e870]+0x2f8 == 1` (the flag the light renderer also tests): +0x9e bit 0;
  the particle's position through the set's matrix, then through the emitter's own transform (EmitterTransform scale,
  rotation in degrees as Rz·Ry·Rx with the vector sin/cos, translation), as BoneEmission's L·S. The model gets that
  position with no rotation and scale 1 (the engine normalises the unit axes). The matrix is queued at
  `[g_84c9e870]+0xdb98` (f_82beda40: 64 entries of 0x48 from +8, count +0x1208); when the queue is full the model is
  written directly with +0x9e bit 1.
- Particle kill (f_82bea1b0): the link tested again, then the model back to the pool (model_effect_model_release
  0x836d50b0).

### The radial blur draw, C

`RctHit_Damage_Lethal_00_RadialBlur`, forced 2 units in front of the camera in `kokiri_outdoor` (presents 895, 995,
...), blurs the picture: the foliage at the edges smears along the rays, the centre stays sharp, and the edge energy
of the shot falls by a quarter to a third (left 4.6 to 3.5, right 4.1 to 2.7, top 10.0 to 7.0; centre 13.9 to 14.1).
Before, the mesh (32 vertices, 96 indices) was recorded and never drawn: methods 6, 29 and 31 draw with the layer
step's holder, which the engine made, and the `nn::gfx::CommandBuffer` laid over it (`VfxGfxContext`) has no host
backend in its spare word. Every call on it returned at `if (!m_pBackend)`: no draw, no binding, nothing in the
drawlog, not even a skip. `VfxManager::DrawMethodDispatch` now gives such a holder the default backend before it draws.

### The circle shape with divisions

In libs: `EmitterDivideCircle` in `vfx_EmitterShapeDivided.cpp` (vtable 0x848953b8, I: EmitterShapeCircleEvenlyDivided).
Type 1 emits `rate` particles at random divisions; type 0 emits n · rate, one per division in order. The random start arc
is drawn every batch, whether it is used or not.

### One calc frame of an `Env_Fog_0N` emitter

With RateRandom 30, `Env_Fog_00` draws one random number every calc frame; `_01` and `_02` do not. So its stream depends on
the number of frames. A rejected particle has already drawn its randoms. GlobalWind has no particle init hook.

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
- These esets were created 52.0 time units after the HyruleCastle fog esets (t = 1144.35). I: the
  delay is the first write of the camera's water rate ("The Camera user").
- ParticleFollowType 1: positions are emitter-relative; the emitter's world translation is c14 +0x30..+0x38.

### Inputs a code-only run needs, and the patch points (C unless marked)

1. **The seeds.** A RandomType 0 module's seed is drawn from the system TinyMT at 0x8127e494 (`vfx_random_property_init`
   0x8127e430), and `vfx_eset_create` 0x8126f440 draws the eset's seed (+0x3b4, inherited by RandomType 1) at 0x8126f500.
   The system TinyMT is seeded 0x12345678 once, so both depend on every creation since boot. `debug.seed` replaces them
   with hashes of the names (`games/oot/patches/determinism.c`).
2. **The step.** The callers of `vfx_calc_job` read the step per group from mgr+0x1420 + group·4 (`ldr s8, [x8]` at
   0x8007f238, 0x8007f930, 0x800803fc). It is 0 when the group's bit is clear, and mgr+0x141c when mgr+0x1360 == 1. The
   writer is `vfx_step_write` 0x82bee380: group 1 = T+0x10 (the frame ratio); groups 0 and 2 =
   `frame_seconds_from_ratio` record +0 plus `[[g_84ca2cc0]+0x1c0]` (read and zeroed); group 3 = 0 (1e-4 with `[x19+0x2fe]`
   bit 3). With `input.fixed_step` = 60 the step is exactly 1.0.
3. **The survivors** of the ground rays can be checked offline against the Phive tiles (`phive.py ray --mask 0x364`);
   convex compound children are not cast yet.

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

**Which value each scene has** (`STOPGAP(vfx-camera-area)`): the writers (`f_80e3a970`, `f_80e90180`, `f_81002c60`,
`f_80e8dee0`) are not traced. From the captures' draws (I):

| Scene | 環境エフェクトの種類 | 雲環境の種類 |
|---|---|---|
| Hyrule Field | `HyruleField` | `HyruleField` |
| Kokiri Forest | `KokiriForest` | `Kokiri` |
| Kakariko Village | `KakarikoVillage` | `FixedSunMid` or `FixedSunHigh` |

The captures have clear weather (rates 0), 天候 "Bluesky" and dry land (water rate −1). Unexplained (U): the HF adult
capture has no Env_Grass_00, though the tree has no age condition.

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
- The result goes to `vfx_eset_set_matrix` every frame while the eset is alive.

Offsets in the file: `Env_Fog_Kokiri_00` PositionZ −5.0, Kokiri's `Env_Dust_Outside_Hyrle_00` −3.5. The curve-driven params
(ref type 2) are below.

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

**Where the values land (C, the HF capture).**

- sample_hyrulefield_child is at 12:00. The `FarCloud` matrix is a Y rotation of 130.00° (c44 at 12.000); c48 = 0.75 and
  c49 = 15 need 10 ≤ t ≤ 15.
- The `Tex` emitters of `Env_Basic_Cloud_Final_00` have yaws 114°, −16°, −131° and `Near_Tex` −71°, 44°, 144°. Without c56's
  184° they are whole degrees: the emitters' own rotations (I).
- Red, Green, Blue, Alpha go to eset +0x320..+0x32c, then c14 +0x170 (`vfx_particle_stream_write` 0x81260600). Captured +0x17c:
  1.0 clouds, 0.8 `Env_Fog_02`, 0.425 `Env_Dust_Outside_01`.
- ShaderParam0..7 go to the cloud FS block u16 (0x40 bytes) at +0x00..+0x1c: (5, 1, 0, 1, 0.75, 15, 1, 1), then
  (0, 0, 0, 1, 0, 0, 0, 0). u16 is custom block 2, gsys's per-eset block (`gsys::BindVfxRenderer`, `MakeSetBlock`).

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
  eset per placed instance (where the capture's 30 come from is open).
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
- DestroyOnGroundContact's ray (0x805ec33c..), only if a captured emitter uses it.
- ELink leftovers ("The ELink"): the 2DVolumeFog and Obj_Sun key emitters, the area and 雲環境の種類 value writers, HF
  adult's missing `Env_Grass_00`.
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
