# Scene renderer

## Guest/host split

Guest code retains scene state, transforms, animation, pass configuration, visibility inputs and CPU-visible culling results. The host owns all GPU resource acquisition, draw generation, pass barriers and submissions.

## Draw record boundary

Scene work is recorded as the ABI's draw records ([Architecture](architecture.md#the-draw-record)), grouped into passes.
A record binds the game's own shader program with host resources:

- pass identity and target handles
- program and render state handles
- uniform and storage data (camera, instance transforms, skin data, material constants) as the game binds them
- vertex/index host buffers
- sampler/texture host handles
- ordinary, indirect and mesh draw parameters

A record does not contain NVN ops, guest command-list handles or deferred NVN state. The host does not reinterpret
material or mesh data into its own shaders.

## OoT placement

Scene draws are recorded around `draw_shape`, `draw_material_bind`, `draw_instance_loop`, `mesh_drawer_*` and their pass callers. The pass scheduler is replaced at `pass_scene_pipeline`/layer-list boundaries after draw recording is complete.

Pass groups migrate independently:

1. shadows
2. depth
3. opaque and XLU
4. sky, fog, water and vegetation
5. lighting and post
6. AA/upscale/final composition

Compute and CPU-readback stages migrate with the pass that owns their result. A pass is not considered migrated if it still leaves one NVN list or writeback protocol behind.
