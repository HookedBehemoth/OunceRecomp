# gsys: lights, probes and environment cubes

Local lights are sorted into clusters on the GPU. Indirect light comes from baked probes, baked textures and small cube
pictures of the surroundings. The sun and the palette are in [gsys-environment.md](gsys-environment.md), shadows in
[gsys-shadows.md](gsys-shadows.md). The unported parts and captures are in
[lights](../../docs/graphics/lights.md), [light-probes](../../docs/graphics/light-probes.md) and
[ambient-probe](../../docs/graphics/ambient-probe.md).

Marks are explained in the [index](README.md#marks-and-addresses).

## Types and entry points

- Environment objects ([gsys_EnvObject.h](../include/gsys/gsys_EnvObject.h)): `EnvObject` is a light or projector.
  `EnvObjectSet` holds them by type and updates them on several threads.
- `UpdateProceduralLights`: the scene's directional lights into the environment block (`RmItem::lights`).
- `agl::ViewFrustumCluster` ([agl_ViewFrustumCluster.h](../include/agl/agl_ViewFrustumCluster.h)): one view's clusters.
  `DispatchViewFrustumCluster` runs the two compute passes.
- `LightProbePoints` ([gsys_LightProbePoints.h](../include/gsys/gsys_LightProbePoints.h)): one point per model, where
  the GPU mixes the probes. `LightProbeStorage` ([gsys_LightProbeStorage.h](../include/gsys/gsys_LightProbeStorage.h)):
  the probes' GPU memory.
- `BakeRecordManager` ([gsys_BakeRecords.h](../include/gsys/gsys_BakeRecords.h)): where a baked material's record lies.
  A slot's `BakeRecordRange` requests its element's textures by name and makes their handles with the manager's
  sampler (`RequestTextures`), then writes the records (`WriteRecords`).
  [gsys_BakeMaterials.h](../include/gsys/gsys_BakeMaterials.h): whether a bake fits a model's materials.
- `agl::env::CubeManager`, `CubeUnit`, `CubeEntry`, `CubeProbeCopy` ([agl_CubeMap.h](../include/agl/agl_CubeMap.h)) and
  [gsys_EnvCubeCapture.h](../include/gsys/gsys_EnvCubeCapture.h): drawing the surroundings into a cube.

## What runs in a frame

1. Game code changes lights. `EnvObjectSet` updates the active ones and gathers their elements and bounds.
2. The gather (`env_light_gather` 0x80366e00, engine code) fills the object data, the index lists and the counters.
   `view_frustum_cluster_frame_begin` 0x80365cf0 (engine code) sets the frustum.
3. `DispatchViewFrustumCluster` clears the counter block, then assigns lights to clusters. It uses the depth of the
   occlusion buffer when there is one.
4. Models write their points (`model_probe_point_update` 0x8050d9f0 into the point slots). `LightProbePoints::Dispatch`
   sends the new points and at most 2000 older ones to the GPU.
5. `CubeManager::SetupFrame` picks the faces of this frame. The capture draws them, then filters the cube's mips.
   `pass_env_cubemap` 0x8025fee0 (`CubeProbeCopy::Draw`) blends the cube into the probe cube.
6. The lighting shaders read the clusters, the probe result, the bake records and the probe cube.

The order 1 to 5 is I. Step 3 runs on the job's command buffer (C).

## Facts the code does not show

**Which light is which.** The directional lights of `agl/EnvObjMgrParam/Main` are used by position in the list, not by
name: 0 `dir_main`, 1 `dir_chara`, 2 `dir_chara_sub`, 3 `dir_chara_field_obj`, 4 `cloud_proj`, 5 `dir_chara_item`,
6 `dir_chara_item_sub`, 7 `dir_static_shadow`, 8 `dir_add_spec`. `EnvLights` takes them as +0x00, +0x08, +0x10, +0x18,
+0x30, +0x20, +0x28, +0x38, +0x40 (C for the slots, I for the names; the captured values agree). So the order does not
depend on the scene.

**Intensities come from the palette.** For lights 1 to 3 and 8 the palette value replaces the file's intensity. Lights
1 to 3 are also scaled by a curve of the measured shadow (1 in all captures, I).

**A baked or unbaked model.** A shape with no bake holds 0x02000000 in both bake words (c4 +0x84 and +0x88). A model
shader then gets no ambient light at all from the probes or the diffuse cube; the Sage Room rocks' blue haze is fog.

**A bake word** is 0x80000000 | (the model's first record + the record base). The base is 1 + R·slot + R·S·i for data
element i (element 0 is AO and shadow, 1 is irradiance). Kokiri: R = 0x1600, S = 16, two elements. The config's writer
is U.

**Which file wins.** Files have a level of detail. An entry takes the first file, lowest level first, that has the
model's Guid. A fine file that arrives later takes the entry over. So the slot number does not matter.

**Two probe tables.** The compute passes and the draws read two tables that differ in one
pointer: two copies of the same block (the Deku Tree capture). Which frame gets which copy is U.

**The cube's eye** is the camera's look-at point: in front of the camera by the shadow's focus distance, at the eye's
height (I). Near and far are 0.1 and 10000 for drawing, but 0.1 and 45 (100 in a dungeon mode) for culling.

**Speed of the cube.** A capture needs several frames of faces, then one frame of filtering. The copy blends two faces
per frame with weight 0.2 (after a first full copy), so a face is refreshed every third frame and reaches its value in
about 20 blends. The mips are copied, not filtered, at this step. A capture starts by a request; who makes it is U.

**Cluster results are not repeatable.** The light lists are built with a GPU counter, so their order differs from frame
to frame. A draw that reads the list start through a stale header can pick another light: seen in captures, where the
header was read before the engine copied it.

**Bake lights** are a third kind of light: the file `Bake/Light/<map>.bklight.zs` is drawn as small spheres into the
cube faces, and into the scene where its flag is set (`BakeLightDraw::Draw`, 0x8098bff0).

## Still engine code

| Function | Job |
|---|---|
| `env_light_gather` 0x80366e00, `env_light_gather_one` 0x80366a20 | lights into the GPU data |
| `view_frustum_cluster_frame_begin` 0x80365cf0 | the frustum of a frame |
| the classes' record functions (`EnvObject` virtuals) | one light's data |
| `light_visibility_pass` 0x80658660 | light occlusion (unread); the read-back is `LocalShadowManager::ReadLightVisibility` |
| `bake_scene_stream_update` 0x8083fba0, `bake_entry_bind` 0x80431560, `bake_entry_words_build` 0x83b0e200 | bake files and words |
| `probe_stream_*`, `probe_meta_parse` | probe streaming |
| `pass_env_cubemap` 0x8025fee0 | the probe cube copy |
| `probe_calc_block_init` 0x806acbd0, `probe_calc_stream_gate`, `bake_records_register`, `f_835a4e60` (capture) | the probe block's making and its stream, the bake records (0x580020 bytes); `gsys_ProbeStream` and `gsys_Bake*` but `ProbeManager::Update` are not connected |
| the light rig classes, `light_component_set_on` 0x82dfa2c0 | game-side lights |

## Addresses

- Clusters: header 0x800759b0, dispatch 0x80295f30, block 0x80075d40.
- Probes: `cull_gpu_dispatch` 0x80364080, records 0x80c4e250, 0x80c4e570, check 0x80431090.
- Cubes: capture 0x80288d10, face 0x80288e50, camera 0x8025e740, frame 0x8035d6a0, position 0x8034d860.
- Light set 0x8049c200, procedural lights 0x80493480.
