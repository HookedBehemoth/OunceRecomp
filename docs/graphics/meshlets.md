# Meshlets: the native path the zoo does not run

896 shapes in 779 model files hold their geometry as meshlets. The game draws them with the task and mesh programs of
`model_meshlet_taskmesh_override`. The zoo reads the mesh record (`zoo/render/bfres.cpp`) and decodes LOD 0 of the
blob to plain triangles on the CPU (`zoo/render/meshlet.{h,cpp}`); the format is documented there. This page keeps
what running the game's own stages would need.

Marks: C = read in the stage IR; I = inferred; U = unknown.

## What the stages do

- The mesh stage reads one storage buffer, `gsys_meshlets` (the blob's start), plus `gsys_context` (c3),
  `gsys_shape` (c4) and `gsys_material` (c5, the texture SRT), as the `model` vertex stage does (C).
- It runs 32 threads. Each thread decodes vertices lane and lane + 32 (clamped to count − 1) and triangles lane, +32,
  +64 and +96. It outputs the same varyings as the `model` vertex stage (C).
- It reads its meshlet index from the task payload (`IsbeRead(4 × IsbeRead(0) + 16)`) (I).
- The game copies the attribute mask from the shape resource +0x6a0 into the program key
  (`gsys_meshlet_vertex_attribute_bitmask_0/1/2`) (C).
- Stage IR sources: programs 414 (attribute mask 0x1061), 36 (0x1461) and 1089 (0x13c61), through
  `tools/shaders/meshtool`.

## Open questions

- The task stage: its meshlet culling (against `gsys_context` m22) and LOD choice (from the meshlet ends per LOD) are
  not read. The descriptor words it uses are not decoded: d2, d3 and the high halves of d4..d7.
- The colour stream's 32-bit path: a streamed channel is read as an IEEE float when mask-word bits 4-7 are not all set
  (I; the values seen are 0.5 and 1).
- Attribute bits 10, 11, 13 and 16 are named by correlation with the materials' attribute assigns (I).
- Mesh record +0x00 (a u64, the GPU data's end in the files seen) and +0x3c / +0x40 (0x40, 0x7c) are not used (U).
