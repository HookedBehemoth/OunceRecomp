# Program selection: the game's call chain, the parts not modelled and open questions

The zoo picks a shape's program per pass slot from the files alone: see `zoo/render/select.{h,cpp}` and
`tools/dump/program_select.py` (`select`, `check`, `drawn`). This page keeps the game's call chain, the parts of the
selection neither models, the validation, and open questions.

Marks: C = read in the listing (`tools/re/re --game games/oot fn <addr>`); I = inferred.

Everything is decided at model load, once per shape; no scene, environment, time or view state enters the key (C).

## The call chain (C)

```
model_resource_setup 0x804558a0
 └ shape_list_draw_driver 0x804566e0 └ shape_list_scratch_driver 0x8044cb30 └ f_8044db80
    ├ model_material_shader_setup 0x8044f420            per material (gsys, 0x268 bytes)
    │  ├ model_render_state_from_render_info 0x80451d60  render infos -> render state at material+0xd0
    │  ├ model_material_shading_models_find 0x80450d50   which shading models (sets)
    │  ├ model_shader_set_init 0x8044ed60                per set: assign-type mask, ShadingModelObj, ShaderSelector
    │  │   ├ g3d_shading_model_obj_init 0x8044eb10       (g3d_shading_model_write_default_static_key 0x814f21e0)
    │  │   └ g3d_shader_selector_init 0x8044f300         (..._write_default_dynamic_key 0x814f23c0)
    │  ├ model_material_static_key_build 0x80451460      per set: static key + range
    │  │   ├ g3d_shading_model_obj_reset_static_key 0x804513a0
    │  │   ├ g3d_shading_model_obj_write_static_key 0x80451930 -> g3d_option_write_static_key 0x814f2060
    │  │   ├ model_static_option_set_by_name 0x804519e0  (the gsys_* overrides)
    │  │   └ g3d_shading_model_find_program_range 0x80451140
    │  └ (pass-slot table at material+0x218, block 0x80450144..0x804503ec)
    └ shape_material_list_driver 0x80443000             per shape: 23 pass slots
       ├ g3d_shader_selector_reset_dynamic_key 0x80444ae0
       ├ g3d_shader_selector_write_dynamic_key 0x80444a50 -> g3d_option_write_dynamic_key 0x814f20b0
       └ g3d_shader_selector_update_variation 0x80442f00
           ├ g3d_shading_model_find_program_in_range 0x814f25e0
           └ g3d_shader_program_update 0x814f1f50 -> [archive+0x28] = g3d_shader_program_setup_cb 0x814f26c0
                                                       (gfx_shader_initialize x3 variation slots, f_814f15c0 locations)
```

Table addresses: the gsys render-state mode map 0x83f78260, the alpha-test function names 0x83e7a420, the display-face
map 0x83e7a900, the meshlet-override bits 0x83f4acd8 `{4, 8, 16}`, the slot names `gsys_assign_<name>` 0x84c2f220, the
slot fallback 0x83f4ac78.

- Key helpers outside the chain: `g3d_option_read_static_key` 0x814f2090 (`(key[+0x24] & mask) >> shift`) and
  `g3d_shading_model_write_invalid_dynamic_key` 0x814f25c0 (fills a dynamic key with 0xff, forcing the next update).
- `g3d_shader_program_setup_cb` runs only when the program's flags `+0x34` bit 0 is set (the archive setup sets it on
  every program), so an `nvnProgram` exists only for programs some (shape, slot) selected (C).
- `g3d_material_shader_setup` 0x81279cd0 is called only by `vfx_resource_load`; it is not the Model path.

## Parts the zoo does not model

- **The `_override` set (k 0).** `model_material_shading_models_find` tries `<model>_override` first when material
  render state `+0x90` bit 9 is set; which render info sets that bit is U. The zoo and `program_select.py` start at the
  meshlet sets.
- **The forced set.** A registry byte `[x0+0x2dd]` (x0 = the material's owner, `[arg1+8]` of 0x8044f420), when not −1,
  forces one set (C for the read; the setter is not traced).
- **`computemesh`.** Bit 4 adds `<model>_meshlet_mesh_override` as k 3 (I: the value `computemesh` maps there; not
  read). The zoo treats `computemesh` as `mesh`.
- **The meshlet dynamic options.** For k 0 the game adds `gsys_index_stream_format` (from `[[shape+0x18]+0x28]`: v + 1
  when v < 3, else 0). For k 1 `gsys_meshlet_process_type` = `_passthrough`, for k 3 `_use_prepass`. For k 1..3
  `gsys_meshlet_vertex_attribute_bitmask_0/1/2` = the bytes of shape resource `+0x6a0` (C). The zoo leaves the
  `gsys_meshlet_*` options free, because `+0x6a0` is runtime data.
- **The draw side** (`draw_binding_entries_init` 0x80521a70, `draw_material_bind` 0x8008fc00, C): the binding copies
  the shape resource's 23 slot → entry bytes (`+0x5d0`) to binding `+0x3b` and sets `+0x2c..+0x3a` to the identity
  0..14. `draw_material_bind` takes slot `p = ctx+0x62`, or `binding+0x2c[ctx+0x39]`, so the layer pass byte is the
  slot for 0..14; slots 15..22 are reachable only through the `ctx+0x62` override (I from the identity map). The four
  shape-list variants (`[[binding+8]+0x14] & 3`) select only the recorded command list, not the program.

## Validation

**Files only** (`program_select.py check`): of 23,393 `Model/model` shapes in the romfs, 23,352 hit an exact static
key range and resolve every slot except 10 and 17; 41 find none (1-3 options off, for example `o_enable_bake_texture`,
`o_far_material`, `o_replace_albedo_select`). They get no program in the game either, unless an open question below
changes their options.

**Against the Kokiri draw log** (`program_select.py drawn`, `work/oot/runs/manifest/log.txt`, 1,071 Model shapes from
`shadermap.py scene` plus `Player_Child`, `Player_Child_Op` and `Npc_Navi`): all 95 drawn Model-archive programs are
in the predicted set; 52 are one to one by code key, and for the other 43, 2-184 predicted programs share the binaries.

**For an exact per-program check** (data that does not exist yet): a load-time log of `(shading model, program index)`
per `g3d_shader_program_update` call (x0 the program, `[x0+0x28]` its shading model, `(x0 − [[x0+0x28]+0x88]) >> 6`
the index), or the pass descriptors' `+8` per shape resource after `shape_material_list_driver`, with the shape and
material name.

## Open questions

1. **The model option callback.** `[[model+8]+0x98]` vtable `+0x10` can add dynamic options per slot (0x804434c4).
   The default is the no-op 0x82c05860; which classes override it, and with what, is U. Its list precedes
   `gsys_weight` / `gsys_assign_type`, and a later pair for the same option wins.
2. **The static-option override object** (x3 of `model_material_static_key_build`, vtable slot 0, called per option at
   0x804518fc): its source in `model_material_shader_setup` is not resolved.
3. **Runtime re-selection.** `f_82c05230` (from `f_80d44680`, `f_82c04fb0`) calls `shape_material_list_driver` again,
   and `f_8359f310` (from `f_83608d10`) calls `f_8044db80`. I: material or model swaps; not read.
4. The `_override` set's flag and the `+0x2dd` forced set: see above.
5. Meshlets ([meshlets.md](meshlets.md)): whether a non-encoded shape of a `gsys_meshlet_override` material skips the
   override sets (it falls back to `model` when no program matches); how gsys fills shape resource `+0x6a0` from the
   meshlet header's attribute mask; `computemesh`'s value.
6. Which layer pass (`ctx+0x39`) draws which slot in each frame stage, and who sets `ctx+0x62`.
7. Foliage, TerrainGround and SceneMaterial use the same g3d code; their gsys path is not checked.
