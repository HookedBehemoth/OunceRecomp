# Program selection: the call chain, what is not modelled, open questions

A shape's program can be picked from files alone: `tools/dump/program_select.py` (`select`,
`check`, `drawn`). The game decides at load, once per shape; no scene, time or view state takes part (C). libs has the
reading of the options (`gsys::SetupModelInstance`) but not the selection.

Marks: C = read in the listing; I = inferred.

## The call chain (C)

- `model_resource_setup` 0x804558a0 → `shape_list_draw_driver` 0x804566e0 → `shape_list_scratch_driver` 0x8044cb30 →
  `f_8044db80` → `model_material_shader_setup` 0x8044f420 per material and `shape_material_list_driver` per shape.
- Per material: `model_render_state_from_render_info` 0x80451d60, `model_material_shading_models_find` 0x80450d50,
  `model_shader_set_init` 0x8044ed60 (`g3d_shading_model_obj_init` 0x8044eb10, `g3d_shader_selector_init` 0x8044f300).
- Keys: static `..._reset_static_key` 0x804513a0, `_write_static_key` 0x80451930, `g3d_option_write_static_key`
  0x814f2060, `g3d_option_read_static_key` 0x814f2090; defaults 0x814f21e0 (static), 0x814f23c0 (dynamic);
  `g3d_shading_model_write_invalid_dynamic_key` 0x814f25c0 (0xff: forces the next update).
- Per shape and slot: `g3d_shader_selector_reset_dynamic_key` 0x80444ae0, `_write_dynamic_key` 0x80444a50,
  `_update_variation` 0x80442f00 → `g3d_shader_program_update` 0x814f1f50 → the callback `[archive+0x28]` =
  `g3d_shader_program_setup_cb` 0x814f26c0. It runs only with the program's flag +0x34 bit 0, so an `nvnProgram` exists
  only for chosen programs.
- The meshlet-override bits: table 0x83f4acd8 `{4, 8, 16}`, by render state +0x8e − 1.

**Render state from render infos** (`model_render_state_from_render_info`, not in libs). The mode byte (+0x89 & 7):
`opaque` 0, `mask` 1, `translucent` 2, `custom` 5; for the last two, `gsys_pass` = `seal` makes 3 and `xlu_water` 4.
+0x8b is `gsys_priority_hint`: none 0, field_ground 1, field_wall 2, vr 3, player 4, three more 5..7. +0x90 has a bit
per info that is "1": dynamic_depth_shadow 0, its _only 1, static_depth_shadow 2, its _only 3, cube_map 4, its _only 5,
bake 6, dynamic_projection 7, dynamic_reflection 8, override_shader 9 (names without `gsys_`).

## Parts `program_select.py` does not model

- **The `_override` set (k 0)**, tried first when render state +0x90 bit 9 is set (`gsys_override_shader`).
- **A forced set:** byte `[x0+0x2dd]` of the material's owner, when not −1 (C; the setter is not traced).
- **`computemesh`:** bit 4 adds `<model>_meshlet_mesh_override` as k 3 (I). The old renderer treated it as `mesh`.
- **Meshlet options:** k 0 adds `gsys_index_stream_format` (`[[shape+0x18]+0x28]`: v + 1 when v < 3, else 0); k 1
  `gsys_meshlet_process_type` = `_passthrough`, k 3 `_use_prepass`; k 1..3 the attribute bit masks
  `gsys_meshlet_vertex_attribute_bitmask_0/1/2` = the bytes of shape resource +0x6a0 (C). The old renderer left them free.
- **The draw side** (`draw_binding_entries_init` 0x80521a70, `draw_material_bind` 0x8008fc00, C): 23 slot → entry bytes
  (+0x5d0) go to binding +0x3b, and +0x2c..+0x3a are 0..14. The slot is ctx+0x62, or `binding+0x2c[ctx+0x39]`, so slots
  15..22 come only through the override (I). The four shape-list variants pick a recorded list, not a program.

## Validation

- `check`: of 23,393 `Model/model` shapes, 23,352 hit an exact static key and resolve every slot except 10 and 17; 41
  find none (1-3 options off, e.g. `o_enable_bake_texture`). The game gives those no program either.
- `drawn` against the Kokiri draw log (1,071 shapes): all 95 drawn Model programs are in the predicted set, 52 of them
  one to one by code key.
- An exact check needs a load-time log of `(shading model, program index)` per `g3d_shader_program_update` call.

## Open questions

1. The model option callback (`[[model+8]+0x98]` vtable +0x10, 0x804434c4; default no-op 0x82c05860) may add dynamic
   options per slot. Which classes override it is U. A later pair for the same option wins.
2. The static-option override object (x3 of `model_material_static_key_build`, called at 0x804518fc): its source.
3. Re-selection at run time: `f_82c05230` (from `f_80d44680`, `f_82c04fb0`) and `f_8359f310` (from `f_83608d10`). I:
   swaps.
4. Meshlets ([meshlets.md](meshlets.md)): whether a plain shape of a `gsys_meshlet_override` material skips the override
   sets; how gsys fills +0x6a0; `computemesh`.
5. Which layer pass (ctx+0x39) draws which slot in each stage, and who sets ctx+0x62.
6. Foliage, TerrainGround and SceneMaterial use the same g3d code; their gsys path is not checked.
