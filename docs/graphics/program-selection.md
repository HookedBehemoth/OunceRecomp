# Program selection: (material, pass) -> program index

How the game picks one program of a shading model (`Model.bfsha`: `model` 23,346 programs, `model_meshlet_taskmesh_override`
1,683) for each shape and pass, so a native renderer can pick the same one from the files alone.

**C** = read in the listing (`tools/re/re --game games/oot fn <addr>`), **I** = inferred. Labels are in
`games/oot/labels.txt`.

## 1. Summary

- Everything is decided **at model load**, once per shape. Nothing is evaluated per frame. **C**
  - The program depends only on: the material's bfres options; five `gsys_*` static options that gsys derives from the
    material's render infos; the shape's skin weight count; and the pass slot (0..22).
  - No scene, environment, time or view state enters the key. A zoo needs to pin only which passes it draws. **C** for the
    code paths below; two optional hooks are listed under gaps.
- The key table of a shading model is **sorted**: static key words first, then dynamic. **C** (`g3d_shading_model_find_program_range`,
  and bfsha.py: `sorted True` for both models).
  - The static key selects a contiguous range (equal_range).
  - The dynamic key is binary-searched inside that range.
- Offline check (section 6): with the rules below, **23,352 of 23,393** `Model` shapes of the romfs hit an exact static
  key, with no wildcards. Every one of them finds a program for all 21 drawable pass slots.

## 2. Call chain (C)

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

- `g3d_shader_program_setup_cb` is called through `[shading model+0x98 (archive)]+0x28` by `g3d_shader_program_update`.
  It runs only when the program's flags `+0x34` bit 0 is set (the archive setup sets it on every program). **C**
- Therefore an `nvnProgram` exists only for programs that some (shape, slot) selected.
- `g3d_material_shader_setup` 0x81279cd0 is called only by `vfx_resource_load`, so it is not the Model path. Its label now
  carries a `# ?`.

## 3. The static key (per material and set)

### 3.1 Shading models used (`model_material_shading_models_find`, C)

- The material's ShaderAssign names an archive and a model (e.g. `Model` / `model`).
- A flag mask x4 adds sibling models of the same archive, each found by name in the archive's model dictionary.
- Sets are tried in this order (k = 0..4). The sets array holds only the models that exist.

| k | name | flag that adds it |
|---|---|---|
| 0 | `<model>_override` | bit 1 = material render state `+0x90` bit 9 (render info not identified) |
| 1 | `<model>_meshlet_mesh_override` | bit 2: `gsys_meshlet_override` = `mesh` |
| 2 | `<model>_meshlet_taskmesh_override` | bit 3: = `taskmesh` |
| 3 | `<model>_meshlet_mesh_override` | bit 4: = `computemesh` (I: the value of `computemesh` was not read) |
| 4 | `<model>` | always |

- The bit for `gsys_meshlet_override` comes from table 0x83f4acd8 `{4, 8, 16}`, indexed by render state `+0x8e` - 1.
- A registry byte `[x0+0x2dd]` (x0 is the material's owner, `[arg1+8]` of 0x8044f420), when not -1, forces one k instead.
  **C** for the read; what sets it is **not traced**.

### 3.2 Building the key (`model_material_static_key_build` 0x80451460, C)

1. **Defaults.** `g3d_shading_model_obj_reset_static_key` writes every static option's default choice (option `+0x1a`).
   - `g3d_shading_model_write_default_static_key` would copy the default program's key instead, but `+0xe0` is -1 for
     both Model models.
2. **The material's options.** Loop `i` over the bfres ShaderInfo's options (`+0x48` = total count):
   - The option's dictionary index is `indices[i]`, from `+0x38`, a u16 array; i itself when that array is null.
   - Its name is the ShaderAssign option dictionary (`+0x40`) key at that index.
   - Its value is a string: when `i < +0x46` (the bool count), `"1"` or `"0"` from bit i of the u32 words at `+0x28`; else
     the string `+0x30[i - bools]`.
   - The name is looked up in the shading model's **static** option dictionary (`+0x10`). There is a fast path that
     tries the same position first.
   - The value is looked up in that option's choice dictionary (`+0x08`). When both are found, the choice index is written.
   - **An unknown name or value is silently ignored**: that option keeps its default.
   - An optional override object (x3) may rewrite the value string first (its vtable slot 0). Its source is not resolved.
   - The second half of the index array (`indices[total + dictKey]` -> value slot, 0xffff = unset) is the inverse map.
     bfres.py reads that half; the game reads the first. Both give the same mapping.
3. **The five gsys overrides**, always written after the material's options (so they win), from the render state
   that `model_render_state_from_render_info` parsed:

| option | source (render info, string) | choice |
|---|---|---|
| `gsys_renderstate` | `gsys_render_state_mode` -> state `+0x89 & 7`: opaque 0, mask 1, translucent 2, custom 5; absent or unknown -> 0 | table 0x83f78260: 1->1, 2->2, 5->3, else 0. **opaque 0, mask 1, translucent 2, custom 3** |
| `gsys_alpha_test_func` | `gsys_alpha_test_func` -> state `+0x76` = 1..8 for never, less, equal, lequal, greater, nequal, gequal, always (table 0x83e7a420); absent -> 5 (the f_802a2bf0 default) | `v-1` when `2 <= v <= 8`, else 0. **never 0 .. always 7; absent -> 4 (greater)** |
| `gsys_alpha_test_enable` | `gsys_alpha_test_enable` == `"true"` -> state `+0x12` = 1 | **0/1; absent -> 0** |
| `gsys_pass` | `gsys_pass` (string render info): `seal` 1, `xlu_water` 2, `reduced_buffer` 3 | **that value; absent or anything else -> 0** |
| `gsys_display_face_type` | `gsys_render_state_display_face` -> state `+0x8a & 3`: none 0, front 1, back 2, both 3; absent -> 1 (initial `0x1ff` at `+0x89`) | table 0x83e7a900 `{3,1,2,0}`. **both 0, front 1, back 2, none 3; absent -> front 1** |

   - `seal` and `xlu_water` also change the mode byte at `+0x88`, and `seal` sets display-face bit 2. Neither touches the
     bits read above. **C**
   - The string `"nequal"` is the game's. `tools/shadercensus/shadermap.py` RULES now follow this table: `nequal`,
     `gsys_pass`, and the absent-value defaults. Before, they spelled it `"notequal"` and left those free.
4. `gsys_enable_color_buffer` and `gsys_gbuffer_after_fx` are **not** overridden. They come from the material's options or
   the defaults.
   - `model_material_shader_setup` only *reads* such options (table 0x84c27090: `enable_color_buffer`,
     `gsys_force_zprepass`, `gsys_deferred_shading_*`, `gsys_gbuffer_xlu*`, `gsys_gbuffer_after_fx`, ...) into material
     flags `+0x208`. **C**
5. **The range.** `g3d_shading_model_find_program_range(model, &range, static_key)` runs equal_range over the key table.
   - Element i is at `+0x90 + 4*i*(S+D)` (S, D = `+0xea`, `+0xeb` words), compared word by word on the first S words.
   - Range pointers point at the elements' dynamic words (`+4*S`).
   - Returns false when empty. In that case no program is ever found for the material: it does not draw.

**Uniform options.** An option with `+0x1e` bit 0 set goes to a separate key that feeds the option UBO, not to the program
key (`g3d_shading_model_obj_write_static_key`). **C**
- For all 243 static options of both Model models `+0x1e` = 2, so every static option is a key option.
- bfsha.py calls this byte "uniform-block offset". It is a flags byte; the u16 at `+0x1c` is the UBO offset.

## 4. Pass slots and the dynamic key

### 4.1 The 23 slots (C)

The renderer's pass slot `p` (0..22) indexes the names `gsys_assign_<name>` (table 0x84c2f220).
- `model_shader_set_init` sets bit p of set `+0xc0` when that name is a choice of the set's dynamic option
  `gsys_assign_type`.
- The material's slot table (`+0x218 + 3p`: assign type, set index, first slot that shares it) is filled per slot:
  - take the first set (lowest index) whose mask has the type;
  - if none, follow fallback table 0x83f4ac78 until 23;
  - if the chain ends, use type 0 (material) in set 0.

| slot | name | fallback | `model` resolves to |
|---|---|---|---|
| 0 | material | - | material |
| 1 | zonly | material | zonly |
| 2 | zprepass | zonly | zonly |
| 3 | gbuffer | zonly | zonly |
| 4 | depth_silhouette | zonly | zonly |
| 5 | dilate | material | material |
| 6 | reflection | cubemap | cubemap |
| 7 | cubemap | material | cubemap |
| 8 | depthshadow | zonly | depthshadow |
| 9 | xlu_zprepass | material | xlu_zprepass |
| 10 | visualize | material | visualize: **no program** |
| 11 | user0 | material | user0 |
| 12-14 | user1-3 | material | material |
| 15, 16, 18 | dynamic0, 1, 3 | material | themselves |
| 17 | dynamic2 | material | dynamic2: **no program** |
| 19-22 | dynamic4-7 | material | material |

- `model`'s `gsys_assign_type` has 11 choices, but its key table holds only 9 of them. Every (static key, weight) has
  exactly those 9 programs: 23,346 = 2,594 x 9. **C** (data)

### 4.2 The dynamic key (`shape_material_list_driver` 0x80443000, per shape, C)

For each slot p (pass descriptors at `shape resource + 0x10 + 0x40p`; a descriptor with `+0x32 != -1` may be dropped by
f_83608e50):

1. **The name/value list:**
   - first, whatever the model's option callback adds: `[[model+8]+0x98]` vtable `+0x10`. The default is the no-op
     0x82c05860; see gaps;
   - `gsys_weight` = decimal string of the shape's skin weight count (FSHP `+0x5a`, via digit table 0x84d64670);
   - `gsys_assign_type` = `gsys_assign_<resolved type>`;
   - only for set k = 0: a `gsys_index_stream_format` digit (from `[[shape+0x18]+0x28]`; `v+1` when v < 3, else 0);
   - only for k = 1: `gsys_meshlet_process_type` = `gsys_meshlet_process_type_passthrough`; only for k = 3:
     `..._use_prepass`;
   - only for k = 1..3: `gsys_meshlet_vertex_attribute_bitmask_0/1/2` = the bytes of `shape resource + 0x6a0`.
2. `g3d_shader_selector_reset_dynamic_key`, then for each pair: name in the dynamic option dictionary (`+0x20`), value in
   its choice dictionary, `g3d_shader_selector_write_dynamic_key`.
   - Word = option `+0x24` - `+0x1f`; unknown names or values are ignored. For example, `model` has only `"0"` for
     `gsys_index_stream_format`.
3. `g3d_shader_selector_update_variation`, under the shading model's mutex:
   - if the key changed, `g3d_shading_model_find_program_in_range` (lower_bound and an exact compare of D words) finds
     the program index, or -1;
   - the program is `+0x88 + 0x40*index`, and `g3d_shader_program_update` sets it up;
   - with -1, the selector program is null.
4. **Null means fall back to the next set.** The loop moves to the set at index + 1 (0x80443810, 0x80443dd8) until the
   sets run out; then the slot draws nothing.
5. The chosen ResShaderProgram goes to the pass descriptor `+8` (`stp x24, x25, [desc, #8]`). Next to it, at desc `+0x10`,
   goes the per-program wrapper `[[shading model+0xc8]+0x20][index]`; its `+0x20` holds the `NVNprogram*`.
   - Slots that resolve to the same (type, set) share one entry: the byte table at shape resource `+0x5d0`, filled at
     0x80444424.

### 4.3 The draw side (C, `draw_binding_entries_init` 0x80521a70, `draw_material_bind` 0x8008fc00)

- The binding copies `+0x5d0..+0x5e6` (23 bytes, entry per slot, -1 = none) to binding `+0x3b`.
- It builds each entry from the descriptor: `e[0]` = ResShaderProgram, `e[8]` = wrapper.
- It sets `+0x2c..+0x3a` to the identity 0..14.
- `draw_material_bind` takes `p = ctx+0x62`, or `binding+0x2c[ctx+0x39]`. So the layer pass byte is the slot for 0..14.
  Slots 15..22 are reachable only through the `ctx+0x62` override. **I** from the identity map.
- **The "4 shape-list variants".** k = `[[binding+8]+0x14] & 3` selects only the recorded command list `e+0x10+16k`.
  - The program `e[8]` is per entry, the same for all k. Variants are not program variants.
  - engine-materials.md infers that two of the four are UBO parity copies.

**So a shape gets at most 23 slots, which collapse to at most 9 distinct `model` programs** (material, zonly, cubemap,
depthshadow, xlu_zprepass, user0, dynamic0, dynamic1, dynamic3). All of them share the static key and `gsys_weight`.

## 5. Pseudocode (on bfsha.py / bfres.py objects)

```python
SLOTS = ['material','zonly','zprepass','gbuffer','depth_silhouette','dilate','reflection','cubemap','depthshadow',
         'xlu_zprepass','visualize','user0','user1','user2','user3'] + ['dynamic%d' % i for i in range(8)]
FALLBACK = [23,0,1,1,1,0,7,0,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0]
MODE = {'opaque':0,'mask':1,'translucent':2,'custom':3}
FACE = {'both':0,'front':1,'back':2,'none':3}
FUNC = {n:i for i,n in enumerate(['never','less','equal','lequal','greater','nequal','gequal','always'])}
PASS = {'seal':1,'xlu_water':2,'reduced_buffer':3}

def put(key, word, opt, c): key[word] = (key[word] & ~opt.mask) | ((c << opt.shift) & 0xffffffff)

def static_key(sm, mat):                       # sm: bfsha.ShadingModel, mat: bfres material dict
    st = {o.name: o for o in sm.static_options}
    key = [0] * sm.static_key_len
    for o in sm.static_options: put(key, o.word, o, o.default)
    for name, val in mat['options'].items():
        o = st.get(name)
        if o and val is not None and val in o.choices: put(key, o.word, o, o.choices.index(val))
    ri = lambda n: (mat['render_infos'].get(n) or [''])[0]
    for name, c in (('gsys_renderstate', MODE.get(ri('gsys_render_state_mode'), 0)),
                    ('gsys_alpha_test_func', FUNC.get(ri('gsys_alpha_test_func'), 4)),
                    ('gsys_alpha_test_enable', int(ri('gsys_alpha_test_enable') == 'true')),
                    ('gsys_pass', PASS.get(ri('gsys_pass'), 0)),
                    ('gsys_display_face_type', FACE.get(ri('gsys_render_state_display_face'), 1))):
        if name in st: put(key, st[name].word, st[name], c)
    return key

def program(sets, shape, mat, slot):           # sets: [(k, sm)] in k order, the base model last
    keys = [static_key(sm, mat) for _, sm in sets]
    t = slot                                   # resolve the slot's assign type and first set
    while True:
        s = next((i for i, (_, sm) in enumerate(sets) if 'gsys_assign_' + SLOTS[t] in dyn_choices(sm)), None)
        if s is not None or t == 23: break
        t = FALLBACK[t]
    if s is None: t, s = 0, 0
    for i in range(s, len(sets)):              # the set fallback of 4.2 step 4
        k, sm = sets[i]
        want = {'gsys_weight': str(shape['skin_count']), 'gsys_assign_type': 'gsys_assign_' + SLOTS[t]}
        # (+ k-specific meshlet options of 4.2 step 1)
        dk = [0] * sm.dynamic_key_len
        for o in sm.dynamic_options:
            c = o.choices.index(want[o.name]) if want.get(o.name) in o.choices else o.default
            put(dk, o.word - o.key_offset, o, c)
        idx = find(sm.keys, keys[i] + dk)      # equal_range on static words, then exact dynamic match
        if idx >= 0: return sm, idx
    return None
```

`tools/dump/program_select.py` implements this on bfsha.py and bfres.py:
- `select <bfres> [--material] [--slot] [--weight]` gives the set and program index per slot;
- `check` reruns the all-models coverage;
- `drawn <log> --models <list>` checks a draw log.

It leaves the `gsys_meshlet_*` dynamic options of the override sets free, because their source (shape resource
`+0x6a0`) is runtime data. It does not model the `_override` set (k 0).

## 6. Validation

**Done offline, files only.** Every `Model/*.bfres.zs` of the romfs (animation files excluded) was checked:
23,393 shapes whose material is `Model/model`.
- Static key built as in 3.2, with nothing left free: **23,352 found an exact range; 41 found none**.
- Every hit resolved all slots except 10 and 17 to a program.
  - For 3 shapes the skin count is not a `gsys_weight` choice. The game ignores such a value, so it keeps the default
    weight `-1`, and that has programs.
- The misses are 1-3 options off. Typical ones are an option the material leaves at its default where the archive has no
  such combination, e.g. `o_enable_bake_texture`, `o_far_material`, `o_replace_albedo_select`.
  - They would get no program in the game either, unless a gap below changes their options.
- The earlier `match_programs.py` "exact (defaults) = 0" result came from leaving out the gsys overrides and the dynamic
  words.

**Against what the game drew: done** (`program_select.py drawn`).
- Inputs:
  - the Kokiri draw log `work/oot/runs/manifest/log.txt` (`debug.drawlog=1500`, 1,993 draws);
  - pass_manifest.py's code-key index `work/graphics/manifest/reflect/index.json`;
  - the models: `shadermap.py scene` over `Banc/KokiriForest/KokiriForest_Child_*.bcett.byml.zs` (367 models), plus
    `Player_Child`, `Player_Child_Op` and `Npc_Navi`, which the placement files do not name.
- That gives 1,071 Model shapes and 2,772 predicted programs.
- The log holds 95 distinct drawn programs whose stages are Model-archive binaries: 87 `model`, 8
  `model_meshlet_taskmesh_override`.
- **All 95 are in the predicted set.**
  - Without Player and Navi, 28 missed. The nearest materials differed in many options, i.e. other models.
  - With Player but not Navi, 3 missed: Navi's `Mt_Body` and `Mt_Wings`, found by their exact static keys.
- **One to one: 52 of the 95.**
  - The drawn binaries are shared by exactly one predicted program.
  - For the other 43, 2 to 184 predicted programs share the same binaries, so code keys cannot tell them apart.
  - The draw log names no material, so draw -> material -> index cannot be compared directly.
- The other drawn programs: 40 belong to other archives (Foliage, TerrainGround, MergeShader), and 61 to no archive
  (agl and gsys sharcb, effects).

**For an exact per-program check (data that does not exist yet).**
- A load-time log of `(shading model, program index)` per `g3d_shader_program_update` 0x814f1f50 call. x0 is the
  program, `[x0+0x28]` its shading model, and `(x0 - [[x0+0x28]+0x88]) >> 6` the index.
- Or the pass descriptors' `+8` per shape resource after `shape_material_list_driver`, with the shape and material name.
- Either can be compared one to one with section 5's output for the models of the run.

## 7. Gaps

1. **The model option callback.** `[[model+8]+0x98]` vtable `+0x10` can add dynamic options per slot (0x804434c4). The
   default is a no-op; which classes override it, and with what, is not known.
   - Its result list is copied at 0x8044357c and precedes `gsys_weight` / `gsys_assign_type`. A later pair for the same
     option overrides it.
2. **The static-option override object** (x3 of `model_material_static_key_build`, vtable slot 0, called per option at
   0x804518fc). Its source in `model_material_shader_setup` was not resolved.
3. **Runtime re-selection.** f_82c05230 (from f_80d44680, f_82c04fb0) calls `shape_material_list_driver` again, and
   f_8359f310 (from f_83608d10) calls f_8044db80. These are probably material or model swaps at run time; not read.
4. The `_override` set's flag (render state `+0x90` bit 9) and the `+0x2dd` forced set are not tied to a render info or a
   setting.
5. Meshlet details: the BFRES meshlet geometry encoding and task/mesh stage pipeline are now decoded in
   `zoo/render/meshlet.{h,cpp}` and `tools/dump/meshlet.py` (open items: [meshlets.md](meshlets.md)); still open here are whether a non-encoded shape of a
   `gsys_meshlet_override` material skips the override sets (it falls back to `model` when no program matches), how
   `gsys` populates shape resource `+0x6a0` from the meshlet header's attribute mask, and `computemesh`'s value.
6. Which layer pass (`ctx+0x39`) draws which slot in each frame stage, and who sets `ctx+0x62`. Section 4.3 gives only the
   identity map 0..14.
7. Foliage, TerrainGround and SceneMaterial use the same g3d code. Their gsys path (shape_material_list_driver or another)
   was not checked.
