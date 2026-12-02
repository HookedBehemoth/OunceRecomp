# hr/port/model: the setup hooks an adapter implements

These are the undefined `hr::port::model` symbols of the model setup translation units. The list is made with
`nm -u` on build/zoo's libhr_port_tu objects for: shape_item_create / _init, instance_set_create,
instance_setup_entry / _options / _path_flags / _user_data / _tail, view_param_set, lod_table_write,
unit_info_create, cascade_mask, shape_pass_bits, variant_flag and material_param_by_name. Each hook is declared, with
its call site, in the header named in its section.

Marks:
- C: the engine code was read, and the contract below is what it does.
- I: inferred from the call site or the names.
- U: the callee was not read.

"The default" is the ModelUnit class's function (vtable 0x84c28cc8). A hook for a virtual call must give that
class's result for a ModelUnit and the object's own class result otherwise.

## The heap (setup_hooks.h, instance_set_create.h, unit_info_create.h)

| Hook | Engine | Returns | Mark |
|---|---|---|---|
| `heap_root()` | [g_84c9dff0] | the heap root; null before the heap system exists (the setup then uses `heap_aligned_alloc`) | C (call site) |
| `heap_thread_allocator(root)` | os_get_tls_value([[g_84cb4890]+0x48]) | [tls+0x88] when the TLS value is non-null, else [root+8] | C |
| `allocator_alloc(a, size, align)` | [[a]+0x30] | `size` bytes aligned to `align`, or null | I |
| `heap_aligned_alloc(align, size)` | 0x8005eca0 | `size` bytes aligned to `align`, or null | I |
| `heap_alloc(size, a, align)` | f_8005ebe0 | allocated from `a` (null: the default heap) | I |
| `frame_heap_init / _alloc / _finish` | f_835ae5c0 / [[heap+0x10]+0] / f_80827470 | the scoped frame heap around instance_set_create; `_alloc` returns the memory or null | I |
| `unit_info_alloc(a)` | the 0x98-byte Q allocation | a UnitInfoLod the integration owns | I |
| `unit_info_materials_alloc(a, n)` | n·0xc bytes, align 8 | the records, or null when there is no allocator or the allocation fails | C (call site) |
| `unit_info_word_8()` | [g_84c9dad0] | the word stored at Q+8 | U (meaning) |

## The unit's virtual calls

These are declared in setup_hooks.h, instance_setup_entry.h, instance_setup_tail.h, instance_setup_options.h,
cascade_mask.h, shape_pass_bits.h and material_param_by_name.h.

| Hook | Slot (default) | Returns | Mark |
|---|---|---|---|
| `model_unit_type_cast(o)`, `pass_unit_model_cast(u)`, `instance_setup_skip_unit(u)` | +0 (model_unit_type_cast 0x805132f0) | the cast: `o` when its class derives from ModelUnit, else null. `instance_setup_skip_unit` is the cast to the type g_84ca3478, true when non-null (the setup then returns at once) | C (default); the other classes I |
| `model_shape_item_count(u)`, `call_unit_shape_count(fn, u)` | +0x1e8 (0x80517330) | h[unit+0xf4] | C (gsys::SetupUnit's defaults, libs/include/gsys/gsys_ModelUnit.h) |
| `model_shape_item_get(u, k)`, `call_unit_shape_get(fn, u, k)` | +0x1f0 (0x80517340) | [[unit+0x158] + 8·sxtw(k)]: no bounds check, and may be null | C (gsys::SetupUnit's defaults, libs/include/gsys/gsys_ModelUnit.h) |
| `model_shape_item_get_b(u, k)` | +0x1f8 (model_shape_item_get_b 0x835ba2e0) | the same as +0x1f0 | C (gsys::SetupUnit's defaults, libs/include/gsys/gsys_ModelUnit.h) |
| `model_view_count(u)`, `pass_unit_view_count(u)` | +0x228 (f_80516f00) | b[unit+0xf0] | C |
| `model_heap_key(u)` | +0x28 (f_835b5800) | [[[unit+0xd8]+0x60]+0x3d0]: the model's name pointer (ModelFileInfo::name) | C |
| `model_lod_limit_set(u, v)` | +0x250 (f_8051d520) | void: b[unit+0x17] = v | C |
| `model_unit_instancing_create(u, block, ctx)` | +0x20 (model_unit_instanced_items_create 0x8051a4e0, ported) | void: the instance set at unit+0x48. The nine other classes call instance_set_create alone | C |
| `model_unit_shape_item_create(u, k, a)` | +0x318 (0x8051dac0, ported) | the new shape item | C |
| `model_view_run_buffer(u, a)` | +0x208 (f_8051b6d0, 84 insns) | the per-view run buffer | U |
| `model_view_param_changed(u, slot, value, view)` | +0x2e0 | void (the class's reaction to the change) | U |
| `pass_unit_material_count(u)`, `call_unit_material_count(u)`, `model_material_count(u)`, `unit_material_count(mu)` | +0xc8 | the material count | I |
| `pass_unit_variant_value(u, m, 0, v)` | +0x238 | bit 0: variant flag 0 of material m in view v | U |
| `call_unit_material_flag(fn, u, m, n)` | +0x230 when it is not 0x835b9f70 (whose body is inlined in the port) | bit 0: state bit n of material m | U (non-default classes) |
| `call_unit_material_view_flag(u, m, flag, v)` | (cascade_mask.h) | bit 0: the view entry's flag | I |
| `call_unit_view_param(fn, u, m, v)` | +0x190 when not 0x80d12740 | the per-view float | U |
| `model_bounds_get(u, box, 0)` | +0x2f0 | void: box = min xyz, max xyz | I |
| `model_material_param_index(u, m, &name)`, `unit_material_param_index(mu, m, name)` | +0xe0 | the parameter's index, or -1 | I |
| `model_material_param_bool_set / _float_set`, `call_unit_material_param_set` | +0x108 / +0x128 | void | I |

## The shape item's virtual calls and helpers (setup_hooks.h, shape_item_init.h)

| Hook | Engine | Returns | Mark |
|---|---|---|---|
| `shape_item_destroy(i)` | [[i]+8] | void | I |
| `shape_item_vinit(i, u, k, a)` | [[i]+0x10] (shape_item_init 0x80511fd0, ported) | void | C |
| `shape_item_visible(i)` | [[i]+0x20] (ModelUnit items: f_83604190) | M = [[[i+8]+0x100] + 0x70·h[i+0x18]] (the FSHP). The result is 0 when bit h[M+0x52] of the words at [unit+0xe8] is clear; otherwise it is bit h[M+0x54] of the words at [unit+0xe0] | C |
| `shape_item_vsubmesh_count(i, lod)` | [[i]+0x30] (0x801e9390, ported) | the LOD's submesh count | C |
| `shape_item_bindings_init(i, ctx)` | [[i]+0x48] (draw_binding_entries_init 0x80521a70, 235 insns) | void: the program bindings | U |
| `shape_item_view_lists_alloc(i, a)` | f_8051d980 (80 insns) | void: SI+0x78, one 0x18-byte list per view | U (contents) |
| `occlusion_query_construct(q)` | f_83607c20 (11 insns) | void: constructs the 0x38-byte query at SI+0x80 | U |
| `occlusion_query_init(q, a, i, views)` | f_83607ce0 (66 insns) | void | U |
| `shape_item_address(i)` | the item's guest address | the 64-bit value the engine hashes (crc32x) into SI+0x20 | C (call site) |

## The instance set (instance_set_create.h)

| Hook | Engine | Returns | Mark |
|---|---|---|---|
| `instance_construct(o)` | f_835b1fb0 | void | U |
| `instance_array_init(first, n, params, ctx)` | 0x80827830 | void | U |
| `instance_set_model_notify(u)` | f_83628800 | void (called after each instance is added) | U |
| `instance_set_manager()` | [[g_84ca9cc0]+0x50] | the manager, which may be null | C (call site) |
| `instance_set_manager_register(mgr, u, set, ctx)` | [[mgr]+0x78] | void | U |

## The model setup's engine functions

| Hook | Engine | Returns | Mark |
|---|---|---|---|
| `model_unit_actor_info_flags(u)` | 0x80511b90 (109 insns) | void: the ActorInfo row's bits into Q+0x88 | U |
| `material_option_bool(res, &name)` | 0x80512b40 (276 insns) | bit 0: the material option's value | U |
| `material_option_string(res, &name)` | f_80516980 (153 insns) | the option's text, or null | U |
| `instance_setup_view_param_sync(cfg, u)` | inline: 0x80514990..0x805149b0 and 0x80514ba8..0x80514c8c, out of line 0x80515c18..0x80515c3c, 0x80515ee4..0x80515eec, 0x80516384..0x805163b0, 0x805166f0..0x805166f4 (0x805149b4..0x80514ba4 between them is the material loop) | void: model_view_param_set(model, 6, model_heap_key([env+0xc80]), 0) inline, the same loads, stores and calls as f_80c55150 | C (read; not ported) |
| `model_material_fade_set(u, m, flag, value)` | f_805203f0 (75 insns; calls f_80520520) | void | U |
| `call_shape_sphere_get(fn, s, out)` | the shape's +0x40 when not the default | void: 4 floats | U |
