# The Vfx3 draw path: hand-over notes

(From hr/port/vfx's README, retired 2026-12-02: libs/src/vfx and libs/src/gsys/gsys_Vfx*.cpp carry the code; the
libs variants vfx_bind / vfx_renderer_bind / vfx_emitter / vfx_draw_list check it.)

The Vfx3 (ptcl) draw path from the render layer's entries down to the draw calls, phase 1: which draws exist and how
many. Phase 2 (verified by line on 2026-11-27, 0 deviations; by the vfx_bind and vfx_renderer_bind unicorn
tests) ports the particle resource's bind, vfx_particle_renderer_draw 0x812902e0 (program,
blend / depth / polygon state, the system and resource textures, c13 / c14 and the particle buffer binds, vertex
state and buffers; particle_renderer.cpp and renderer_state / renderer_bind / view_block_upload / emitter_buffers /
gfx_bind / agl_bind / vertex_bind / gsys_blend.cpp) down to the NVN calls, which are hooks (`bind_hooks.h`, the base
of `hooks.h`) as are the objects whose code is not ported. The gsys renderer bind f_80105170 (+0x130) stays a hook. Entries: `vfx_draw_by_method` (fog passes),
`vfx_draw_scene_method` (scene passes), `pass_water_caller` (pass key 1: the colour pass's methods 0xc / 0xd / 0x14 / 0x15, selector 0); keys 2 / 3: `pass_water`, pass_water.cpp), `vfx_draw_view_kind_method` (view_kind_method.cpp: pass_water's depth draws, kind 3); both verified by line and by the vfx_pass_water unicorn test.

Which program a renderer draws: the camera block's +0xc0 is the variation selector (ri+0xac unless the renderer's
variation bits lack it, then 0), and selector N binds the ptcl variation named `_N` (the resource's byte table res+8,
filled by f_8087fec0 from the names' digits). pass_water_caller's key 1 passes 0 (`_0`, the colour pass); the depth
pass is its key 2 / 3, pass_water 0x80279400, which turns colour writes off and draws methods 0xc / 0xd through
vfx_draw_view_kind_method 0x8027b740 with kind 3, selector [mgr+0x1404] (the `_1` keys of the captures). The
half-res particle pass (pass_water_depth_copy) passes 1 for methods 1 / 0x16 / 7. emitter_draw.h has the sites.

## Hand-over from the engine

Kinds: **state** = game-logic state (per frame), **config** = set up once by the game / engine, **file** = from the
effect resources (ptcl), **pure** = an engine pure function's output (emits no draws).

| Item | Address / offset | Kind |
|---|---|---|
| The manager | [g_84ea2ea8] (by_method / the dispatch reach it through the GOT slot g_84ca2bc8 = 0x84ea2ea8; scene_method's gate and pass_water_caller read 0x84ea2ea8 directly: one object); +0x1030 system, +0x1370 eset group mask, +0x1378 flags, +0x1380 bind function, +0x13ec method enable, +0x1960..+0x19ff profile | config + state |
| The system's groups | sys +0x20 (eset arrays, stride 0x18), +0x28 group count, +0x38 ranges (stride 0xc), +0x68 / +0x70 the has-emitters mask table (stride 0x80, its +0x38 per-group masks) | state |
| The per-core draw lists | sys +0x50 (stride 0x18 -> {begin, end, cap}) | state (the port writes them) |
| The per-core slots | sys +0x900, +0x918 (written by the entries), +0x718 (stride 0x1d0), +0x748 (stride 0x18) and +0x708, +0x760 (stride 0x10: the particle sort's run buffer {ptr, bytes}), +0x8a8 / +0x8b0 / +0x8b8 | config |
| The system's pass and view-param input | sys +0x2238 (the draw pass w2), +0x22d0 | config |
| The list key callback | sys +0x930 (0 in the game: I) | config |
| The callback lists | sys +0x9a0, +0xc58, +0xc70, +0xc88, +0xca0, +0xcb8, +0xce8, +0xd00, +0xdd8, +0xdf0, +0xe08, +0xe20 ({objs, count word: the walkers ldrsw, the getters ldr w}, stride 0x18); the gsys object's vtable 0x84b3ffb8 | config |
| The per-DrawPass draw callbacks | sys +0x80 (0x40 x {fn, mask}), sys +0x480 (enable byte per DrawPass) | config |
| Emitter sets | +0x18 alive, +0x19 hidden, +0x1a stopped, +0x20 emitter count, +0x28 sort bias, +0x30 group mask, +0x38 method mask, +0x40 handle, +0x50 sort offset ptr, +0xa0 sort axis, +0xb5 owner gate, +0xf0 emitters, +0x32c alpha, +0x360, +0x378 owner (its [+0x48]+0x60 ready) | state |
| Emitters | +0x20 kind, +0x28 method mask, +0x50 / +0x58 renderers, +0x88 owner (its [+0x30]+0x88 ready), +0xd0 live particle count | state |
| Renderer instances | +0x0 vtable (types.h RendererVtable), +0x10 DrawPass, +0x24 variation bits, +0x28 flag bits, +0x30 modules, +0x50 + 0x18k module index lists (the fill site is not found), +0x190 resource, +0x1f0 mesh ready ptr, +0x1f8 primitive, +0x218 sort kind ptr | file (built from the ptcl at create) |
| Primitives | vtable (0x848989f8 = the static mesh), +0x8 sub count, +0xc index count, +0x10 index buffer | file |
| The draw view | +0x8 view set index, +0x18 camera records, +0x448 / +0x450 texture tables, +0x54de flags, +0x5f8 groups (+0x78 group words, +0xf8 count) | state |
| The view set | +0x8 count, +0x10 records (0x53d8): +0x2e0 / +0x5e0 + u*0xa18 target sets (+0x68), +0xd60, +0x3be0, +0x4080, +0x3a10..+0x3a1c + u*0x4a0 the viewport | state |
| The fog set (by_method) | +0x8 count, +0x10 records (0xb90; +0x18 target, its +0x68), +0x1a active | state |
| The pass context (scene_method a6) | +0x18 targets (+0x20 + 8k, +0x189 / +0x2a9), +0x28 gfx, +0x3b, +0x5c flags, +0x63 camera index, +0x9c pass key, +0xb8 | state |
| The view parameters | vfx_view_param_build 0x8027d040, vfx_view_param_finish 0x8027cde0 | pure |
| The draw list order | std_sort_vfx_draw_entries 0x812afcc0 | pure |
| The particle order | vfx_particle_sort_runs 0x81291800 | pure |
| The eset cull | vfx_gsys_eset_cull 0x82bf1020 (gsys +0xf8) | pure over state |
| The DrawPass 7 -> 6 switch | f_8003bf90 (gsys +0x108): reads [[g_84e41668]+0xf2d0..], "NSurface/AfterDofAutoSwitchDist" | pure over state + config |
| Resource readiness / type | res +0x320, +0x330 | file |
| The kind-method selectors | [mgr+0x1404] (kinds 1..3: pass_water's depth pass, f_802795c0, f_80279730), [mgr+0x1408] (kind 4: f_80279c60), u32 read by vfx_draw_view_kind_method 0x8027b918..0x8027b93c (offsets from g_83e79fe0); the manager ctor f_8087c1d0 writes 1 to both (str x 0x0000000144480000 at +0x1400, 0x8087c2cc; 0xffffffff00000001 at +0x1408, 0x8087c2d4) (C); no later writer found (the other +0x1404 / +0x1408 stores are on other objects) (I) | config (I) |
| The manager flags read as bytes | +0x137a bit 4 (= +0x1378 bit 20: pass_water draws the kind 1 / 2 pairs despite a water mask), +0x137b bit 0 (bit 24: f_802795c0 / f_80279730 return) | config + state |
| The agl primitive textures | [g_84ca2d50] = [0x84ea1ba8]: +0x40 White2D (its +0x68 slot, ldrsw: the core slot +0x900), +0xd0 Depth32_1 (+0x68 slot: the core texture +0x918; +0x40 / +0x42 u16 width / height (at least 1), +0x4a u16 (== 3: the height unclamped)) | config |
| The water drawer (pass_water a0) | +0x150 pre-draw function (0: none; hook), +0x128 scene: its +0x1b58 holder, the holder's +0x18 the view set the kind 1 / 2 fallbacks pass to scene_method | config |
| The view set record's water object | rec +0x5338 (pointer), its +0x510 / +0xaa8 u32 (their or's low 5 bits: the water mask) | state |
| kind_method's camera rows | [view+0x18] camera record 0: +0x00 (view rows 0x30), +0x1a8 (projection 0x40), +0x60 the camera (its +0x1c8 / +0x1cc / +0x1d4 / +0x1d0 / +0x1dc / +0x1e8 / +0x1ec -> CB+0x84..+0x9c) | state |
| The module index lists' count | r +0x58 + 0x18k: int32, the fan-outs ldrsw it and walk the sign-extended count | file |
| Sub-module slots | +0x340 / +0x348 / +0x350 / +0x360 / +0x368 / +0x370 / +0x378 of [r+0x30][i] | file + state (no draws in any callee tree to depth 3) |
| The particle resource (phase 2) | vtable 0x84895858 (+0x358 = vfx_particle_renderer_draw); +0x08 variation bytes (by ri+0xac, sxtw), +0x40 variation records (0x108: +0x00 shader {+1 flags, +4 NVN stage bits, +8 program}, +0x08 vertex state, +0x38 / +0x40 vertex buffer binds (0x28: +2 location, +4 buffer), +0x48, +0x68..+0x6e slot pairs, +0x70..+0x98 buffer slots {slot pair, +4 kind}, +0xa0 texture slots, +0xb8 / +0xc0 texture list (0x40: +0 sampler id, +8 texture id)), +0x58 particle buffer slots, +0x70 primitive, +0x80 blend state object, +0xa8 depth state object, +0xc4 polygon / multisample object, +0xf8 c13 alignment; NVN state objects in place (passed to the hooks by address) | file |
| The mesh's vertex buffers (phase 2) | mesh +0x20 records (0x20: +0 GPU address, +0x10 u32 size), +0x28 count (int32) | file |
| The c13 view block (phase 2) | the view param's +0x200 hash (util_hash64_block of its first 0x200 bytes; written by view_param_build / finish), copied 0x210 bytes into the core ring buffer sys+0x718 (ri+0xb0: +0x08 stride, +0x10 base, +0x18, +0x20 gfx buffer {+1 flags, +8 NVNbuffer}, +0x68 size, +0x88 flush size) at the cursor ri+0xb8, copy ri+0xc0; the 8 bytes past the 0x208 handed over are zero in the port; the engine copies them from draw_method_dispatch's frame sp+0x228..+0x230, which nothing in the dispatch writes (the view param at sp+0x20 is 0x208 bytes; the draw context starts at sp+0x230): stale stack, likely the tail padding of a 0x210-byte struct (I); whether a shader reads c13 +0x208: U (listed deviation) | pure + config |
| The render info's bind cache (phase 2) | ri +0x70..+0x9c (view hash, slots; texture A / B ids and slots) | state (the port writes it) |
| The c14 / particle buffers (phase 2) | [eset+0x378]+0xe8, eset+0x1d8, [em+0x88]+0xc8 (ring buffers: +0x08 stride, +0x10 base, +0x18, +0x68 size), em+0x1b8 / +0x288 / +0x2e0 (+0x08 stride, +0x10 base, +0x18, +0x30 size), em+0x4f0 (+0x20 base, +0x28, +0x30 stride; 0x1d0 bytes), em+0x20 kind; copy ri+0xa0 | state |
| The system textures (phase 2) | ri.head[0..4] = sys+0x900 / +0x918 core ids, +0x8a8, +0x8b0 / +0x8b8 sampler ids; sys +0x950 / +0x958 texture bind functions (0: draw_texture_handle) | config |
| The program-bind callbacks (phase 2) | sys +0xcd0 list (slots +0x120 / +0x128; gsys: both ret) | config |
| The gsys blend states (phase 2) | [g_84e41668] +0xef18 / +0xef40 / +0xef68 (blend state objects), g_83f0f7e8 the offset table | config |
| Sub-module +0x358 (phase 2) | [r+0x30][i] by list r+0x110 / +0x118 | file + state |
