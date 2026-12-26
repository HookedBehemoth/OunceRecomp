# Program selection

The game picks a shape's programs at load, once per shape and pass slot, from files alone: no scene, time or view state
takes part. libs selects (`gsys::ShapeResource::SetupPrograms`) among the sets that the game makes of a material.
`tools/dump/program_select.py` does the same from the files, and its head has the rules. This page has the chain in the
game and what the tool leaves out.

- `model_resource_create` 0x804558a0 → `model_resource_build` 0x804566e0 → `shape_list_scratch_driver` 0x8044cb30 →
  `f_8044db80` → `model_material_shader_setup` 0x8044f420 per material and
  `gsys::ShapeResource::SetupPrograms` 0x80443000 per shape.
- A program is made only when it is chosen: `nn::g3d::ShaderSelector::UpdateProgram` looks it up by its key and
  `nn::g3d::ResShaderProgram::Update` makes it. The archive is libs' from its `Setup` on.
- `SetupPrograms` sets up the shape's vertex inputs (`gsys::ShapeVertexInput::Setup`, one per shading model), chooses each slot's
  program, then has the renderer make each program's variant for the shape's formats.
- Where a program binds gsys's blocks and textures is found by name (`gsys::DrawProgram::SetupLocations`). `f_8017dd60`, the
  game's, does that for every program of an archive when the archive is loaded.
- **Render state** (`model_render_state_from_render_info` 0x80451d60). The mode byte (+0x89 & 7): `opaque` 0, `mask` 1,
  `translucent` 2, `custom` 5; for the last two, `gsys_pass` = `seal` makes 3 and `xlu_water` 4. +0x8b is
  `gsys_priority_hint`: none 0, field_ground 1, field_wall 2, vr 3, player 4. +0x90 has a bit per info that is "1":
  dynamic_depth_shadow 0, its _only 1, static_depth_shadow 2, its _only 3, cube_map 4, its _only 5, bake 6,
  dynamic_projection 7, dynamic_reflection 8, override_shader 9 (names without `gsys_`).

Not in the tool:

- The `_override` set, tried first when +0x90 bit 9 is set, and a forced set (byte +0x2dd of the material's owner).
- Meshlet options: `gsys_index_stream_format`, `gsys_meshlet_process_type`, and the attribute masks
  `gsys_meshlet_vertex_attribute_bitmask_0/1/2`, the bytes of the shape resource's +0x6a0.

Open: whether a class overrides the model's option callback (`ModelResourceObserver::OnSlotOptions`), which may add dynamic
options per slot (the two vtables that hold its default leave it empty); what swaps programs
at run time (`f_82c05230`, `f_8359f310`).
