# Scene renderer

## Guest/host split

Guest code retains scene state, transforms, animation, pass configuration, visibility inputs and CPU-visible culling results. The host owns all GPU resource acquisition, draw generation, pass barriers and submissions.

## Semantic batch boundary

A scene batch contains:

- camera/view/projection
- pass identity and target handles
- mesh and material identities
- instance transforms and skin data
- vertex/index host buffers
- sampler/texture host handles
- constants and storage buffers
- ordinary, indirect and mesh draw parameters

A batch does not contain NVN ops, guest command-list handles or deferred NVN state.

## OoT placement

Scene work is captured around `draw_shape`, `draw_material_bind`, `draw_instance_loop`, `mesh_drawer_*` and their pass callers. The pass scheduler is replaced at `pass_scene_pipeline`/layer-list boundaries after semantic batch extraction is complete.

Pass groups migrate independently:

1. shadows
2. depth
3. opaque and XLU
4. sky, fog, water and vegetation
5. lighting and post
6. AA/upscale/final composition

Compute and CPU-readback stages migrate with the pass that owns their result. A pass is not considered migrated if it still leaves one NVN list or writeback protocol behind.
