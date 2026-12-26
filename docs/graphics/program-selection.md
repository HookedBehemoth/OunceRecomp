# Program selection

The game picks a shape's programs at load, once per shape and pass slot, from files alone: no scene, time or view state
takes part. libs reads the options (`gsys::SetupModelInstance`) but does not select. `tools/dump/program_select.py` does
the same from the files, and its head has the rules. This page has the chain in the game and what the tool leaves out.

- `model_resource_create` 0x804558a0 → `model_resource_build` 0x804566e0 → `shape_list_scratch_driver` 0x8044cb30 →
  `f_8044db80` → `model_material_shader_setup` 0x8044f420 per material and `shape_material_list_driver` per shape.
- A program is made only when it is chosen: `nn::g3d::ShaderSelector::UpdateProgram` looks it up by its key and
  `nn::g3d::ResShaderProgram::Update` makes it. The archive is libs' from its `Setup` on; the choice of the options is the game's.
- The shape's vertex input is set up before its programs are chosen (`gsys::ShapeVertexInput::Setup`, one per shading model), and
  `gsys::ShapeResource::SetupVertexLists` follows each choice: there a program's variant is made for the shape's formats.
- **Render state** (`model_render_state_from_render_info` 0x80451d60). The mode byte (+0x89 & 7): `opaque` 0, `mask` 1,
  `translucent` 2, `custom` 5; for the last two, `gsys_pass` = `seal` makes 3 and `xlu_water` 4. +0x8b is
  `gsys_priority_hint`: none 0, field_ground 1, field_wall 2, vr 3, player 4. +0x90 has a bit per info that is "1":
  dynamic_depth_shadow 0, its _only 1, static_depth_shadow 2, its _only 3, cube_map 4, its _only 5, bake 6,
  dynamic_projection 7, dynamic_reflection 8, override_shader 9 (names without `gsys_`).

Not in the tool:

- The `_override` set, tried first when +0x90 bit 9 is set, and a forced set (byte +0x2dd of the material's owner).
- Meshlet options: `gsys_index_stream_format`, `gsys_meshlet_process_type`, and the attribute masks
  `gsys_meshlet_vertex_attribute_bitmask_0/1/2`, the bytes of the shape resource's +0x6a0.

Open: which classes override the model's option callback (0x804434c4), which may add dynamic options per slot; what
swaps programs at run time (`f_82c05230`, `f_8359f310`).
