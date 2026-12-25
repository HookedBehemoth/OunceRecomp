# Meshlets: the game's native path

896 shapes in 779 model files hold their geometry as meshlets. The game draws them with the task and mesh programs of
`model_meshlet_taskmesh_override`, and so does the renderer: the task stage runs as a compute step, the mesh stage
natively (`libs/src/vk/vk_task.h` says why and how). The blob's format is documented in the deleted old renderer's
`hr/meshlet.h` (`git show 526ab61ce:hr/meshlet.h`), which decoded LOD 0 on the CPU.

Facts the stages show (C = read in the stage IR; I = inferred):

- The mesh stage reads one storage buffer, `gsys_meshlets` (the blob's start), plus `gsys_context` (c3),
  `gsys_shape` (c4) and `gsys_material` (c5, the texture SRT), as the `model` vertex stage does (C). It runs 32 threads
  and outputs the same varyings as the `model` vertex stage (C).
- The game copies the attribute mask from the shape resource +0x6a0 into the program key
  (`gsys_meshlet_vertex_attribute_bitmask_0/1/2`) (C; see [program selection](program-selection.md)).
- Stage IR sources: programs 414 (attribute mask 0x1061), 36 (0x1461) and 1089 (0x13c61), through
  `tools/shaders/meshtool`.
- Attribute bits 10, 11, 13 and 16 are named by correlation with the materials' attribute assigns (I).
