# Texture fallback: stopgap sources, the default textures and open questions

The zoo resolves an unshipped texture name through `UnifyTex` and binds Gray2D for a name it still cannot find: see
`hr/assets.cpp` and `hr/model.cpp`. This page keeps the source behind STOPGAP(missing-texture), the
engine's default textures that stand in for absent system textures, and open questions.

Marks: C = read in the code or the data; I = inferred.

## How the game resolves UnifyTex (C, except the builder)

- **Loader:** `gfx_module_unifytex_load` `f_831dca20` (a GameGfxModule method) formats `System/Gfx/UnifyTex.%s.byml`
  with "Product" ("All" in one case it tests; not read further) into the module's resource handle `+0x198`.
- **Lookup:** `texres_request` `f_805c5ca0`, when the manager's flag `+0x2a9` is 1 and its table `+0x190` exists:
  murmur3-32 of the requested name, a bucket walk comparing the entry's name `+0x10`, and on a hit the file
  `Tex/<entry+0x18>.bntx`. The requested name stays the key: the texture is an alias sharing its target's heap slot
  (`texdata_make_alias`; docs/direct/texture-streaming.md, games/oot/patches/tex_dedup.c).
- **The table's builder** (UnifyTex byml → `mgr+0x190`) is not read (I, from the name, the counts and tex_dedup.c's
  run logs).

In the zoo census (`work/zoo/census2/sweep.tsv`) UnifyTex resolves 457 of the 458 missing names; the leftover is
`Mt_Body_Item_Navigation_DestinationPoint_Rgh`.

## STOPGAP(missing-texture): a name in neither Tex nor UnifyTex

The material-texture path at load time (C):

1. `gfx_system_init` installs two delegates at `+0x330` / `+0x370`: `g3d_res_bind_textures_delegate_a` / `_b`
   (`f_8037fbc0`, `f_8037fec0`).
2. Both call `g3d_res_bind_textures` `f_80380230`. For every model `[file+0x28]` (stride 0x78), every material
   `[model+0x38]` (stride 0xb0, count `[model+0x6c]`) and every texture name `[mat+0x20][i]` (count `[mat+0xa2]`), it
   calls `texres_request(mgr, req, 1)`. On success it writes the view `[td+0x88]` to `[mat+0x18][i]` and the
   descriptor slot `[td+0x90]` to `[mat+0x98][i]`.
3. With bit 0 set, `texres_request` calls the manager's delegate `texres_request_retry_dummy` `f_831ded30`: up to 5
   tries of `texres_request(.., 0)` with sleeps; after the last failure, when `req+0x28` is set, it makes the name an
   alias of `DummyTextureForEvent` and returns it (status 2), else null.
4. `req+0x28` = `[bindarg+0x48]`: the delegates set it to `this` when the caller's byte `+0x1d` is set, else null.

Who sets `+0x1d` for model files is not read, so the branch is open:

- **Flag set:** the texture reads `DummyTextureForEvent`, which `gfx_system_init` (0x831ddcc0) registers over
  primitive texture 18, Gray2D (`[[g_84ca2d50]+0x98]`, via `f_83537810`): 4×4 RGBA8 (128, 128, 128, 255).
- **Flag clear:** `g3d_res_bind_textures` stops at the first failed name, calls `f_806db9c0` with the count bound so
  far (C: it releases them and the one that failed; libs agl_TextureRollback.cpp) and returns 0. Every later texture of that file stays unbound. At draw time
  `shape_model_texture_bind` `f_80602520` binds nothing for a null texture or a descriptor id of −1 (C), so the
  sampler keeps whatever an earlier draw bound (I).

No other route (C): `texres_fallback_alias` `f_83ad22d0` aliases to the default name `mgr+0x210`, which `texres_init`
gets as `""` from `gfx_system_init` (`g_83cfdd43`), so it is off in retail. `"MaterialAlb"` / `"MaterialCmb"` are
runtime material textures, not a redirect.

To close it, find the setter of `[bindarg+0x1d]`; the delegate configuration is stored at `gfx_system_init`
0x831ddb38 (`[sp+0x20]+0x88..+0xa8`).

## The primitive (default) textures (C)

`agl_primitive_texture` `f_809e9300` (from `dta_create`) makes 32 textures. The manager is `[g_84ca2d50]`, texture i at
`[mgr+8+8i]`; the names are a pointer table at 0x84c224c8; the size `[mgr+0x20a]` is 4 (4×4, or 4×4×6 for cubes).
Format: agl 0x1e (NVN RGBA8 0x25) by default, 0x20 (RGBA8 SNORM 0x26) for NormalMap, 0x14 (R32F 0x0a) for the depth
ones. One 32-bit value fills every texel; for RGBA8 `util_bswap32` turns 0xRRGGBBAA into the bytes R, G, B, A.
Descriptor id = 256 + i, image number 4 + i (created at boot in index order).

| i | Name | Fill (R,G,B,A) | Dim |
|---|---|---|---|
| 0-6 | Black1D, Black1DArray, Black2D, Black2DArray, Black3D, BlackCube, BlackCubeArray | 0,0,0,255 | as named |
| 7-9 | White2D, WhiteCube, WhiteCubeArray | 255,255,255,255 | as named |
| 10 | Zero2D | 0,0,0,0 | 2D |
| 11-14 | Zero1D, Zero1DArray, Zero2DArray, Zero3D | 0,0,0,0 | as named |
| 15-17 | Red2D, Green2D, Blue2D | 255,0,0 / 0,255,0 / 0,0,255; A 255 | 2D |
| 18 | Gray2D | 128,128,128,255 | 2D |
| 19-21 | DarkRed2D, DarkGreen2D, DarkBlue2D | 139,0,0 / 0,100,0 / 0,0,139; A 255 | 2D |
| 22 | MidGray2D | 46,46,46,255 | 2D |
| 23 | NormalMap | SNORM bytes 00,00,FF,FF = (0, 0, −1/127, −1/127): a flat normal for a two-channel decode | 2D |
| 24 / 25 | Depth32_0 / Depth32_1 | R32F 0.0 / 1.0 | 2D |
| 26 / 27 | DepthShadow / DepthShadow_0 | R32F 1.0 / 0.0 | 2D |
| 28 / 29 | DepthShadowArray / _0 | R32F 1.0 / 0.0 | 2D array |
| 30 / 31 | DepthShadowCube / _0 | R32F 1.0 / 0.0 (the code tests i == 31) | cube |

Users: about 85 sites, all in the gfx passes. Most common: Black2D (`+0x18`), White2D (`+0x40`), Black3D (`+0x28`);
less often Zero2D (`+0x58`), Gray2D (`+0x98`), Depth32_1 (`+0xd0`), DepthShadowArray(_0) (`+0xe8` / `+0xf0`).
`shape_list_build_material` (the load-time material list, never called in play) binds White2D in every material
sampler.

**The captures' system-texture dummies** (I, strong: id and dimension agree; fills C):

| Capture address | Id, image | Texture | Slots ([blocks-environment.md](blocks-environment.md)) |
|---|---|---|---|
| 0x63571800 (A) | 263, #11 | White2D | projection1; projection0 / gbuffer_albedo in 7 draws |
| 0x63571a00 (B) | 266, #14 | Zero2D | normal_modify (Sage Room) |
| 0x41cb1a00 (C) | 258, #6 | Black2D | gbuffer_shadow, sssss (Kokiri) |
| 0x41cb1c00 (D) | 259, #7 | Black2DArray | user2 (Sage Room) |
| 0x125f71e00 (E) | 870, #603 | WaterVolumeDataDummy | gbuffer_albedo (Sage Room) |

E is `texdata_water_volume_dummy` `f_80c5f1e0`'s 4×4 RGBA32F (agl 0x2f), filled with 0x47435000 = 50000.0 in .x / .y
and 0 in .z / .w (C); 50000 reads as "no water surface near" (I).

## Open questions

- Who sets the bind argument's byte `+0x1d` for model files (above).
- What `f_806db9c0` does after a failed bind, and what the resource system then does with the model.
- Who builds the UnifyTex hash table at `mgr+0x190`.
- The slot → dummy choice per system slot (`sysbind_system`, `pass_scene_pipeline`): the table above is what the
  captures bind; the code that picks each entry is not traced slot by slot.
