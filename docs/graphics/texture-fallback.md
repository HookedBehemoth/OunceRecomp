# Texture fallback: unshipped names, missing files, default textures

What the game binds when a material names a texture that has no file under `romfs/Tex`, and which built-in textures
stand in for absent system textures. **C** = read in the code or the data; **I** = inferred.

## 1. Unshipped names resolve through UnifyTex (C)

`romfs/System/Gfx/UnifyTex.Product.100.byml` is a flat map from a texture name to the name of a shipped texture:
5,186 names to 333 targets. No key is itself a file in `Tex/`, every target is, and no target is again a key (one
hop).

- **Loader:** `gfx_module_unifytex_load` (`f_831dca20`, a GameGfxModule method) formats `System/Gfx/UnifyTex.%s.byml`
  with "Product" ("All" in one case it tests; not read further) and loads it into the module's resource handle at
  `+0x198`.
- **Lookup:** `texres_request` (`f_805c5ca0`). When the manager's flag `+0x2a9` is 1 and its table `+0x190` exists:
  1. it hashes the requested name (murmur3, 32 bit);
  2. it walks the bucket and compares the entry's name (`+0x10`) with the request;
  3. on a hit, the file it loads is `Tex/<entry+0x18>.bntx`, the target.

  The requested name stays the key: the texture is an alias that shares its target's heap slot (`texdata_make_alias`,
  docs/direct/texture-streaming.md, games/oot/patches/tex_dedup.c).
- **The table's builder** (UnifyTex byml → `mgr+0x190`) was not read. The link is **I**, from the name, the counts
  and tex_dedup.c's run logs (aliases loaded with no data).

**Talon (I: no capture shows him).** `Mt_EyeShadow_Npc_Hylia_MU_Talon_Alb` maps to
`Mt_EyeShadow_Npc_Hylia_MM_001_Alb`, which is in `Tex/`. Neither existing capture (Sage Room, Kokiri) loads an
EyeShadow texture.

**Zoo census (work/zoo/census2/sweep.tsv):**

- 999 models list at least one missing texture (958 of them have the class "missing texture"): 458 distinct names.
- UnifyTex resolves 457 of them. That leaves 998 of the 999 models complete.
- The one leftover is `Mt_Body_Item_Navigation_DestinationPoint_Rgh`, in `Item_Navigation_DestinationPoint`. That
  model's `_Alb`, `_Emc` and `_Nrm` ship.

## 2. A name in neither Tex nor UnifyTex

The material-texture path, at load time:

1. The gfx system installs two delegates (`gfx_system_init`, at `+0x330` and `+0x370`):
   `g3d_res_bind_textures_delegate_a/_b` (`f_8037fbc0`, `f_8037fec0`).
2. Both delegates call `g3d_res_bind_textures` (`f_80380230`). For every model `[file+0x28]` (stride 0x78), every
   material `[model+0x38]` (stride 0xb0, count `[model+0x6c]`) and every texture name `[mat+0x20][i]` (count
   `[mat+0xa2]`), it calls `texres_request(mgr, req, 1)`.
3. On success it writes the texture's view `[td+0x88]` into `[mat+0x18][i]` and its descriptor slot `[td+0x90]` into
   `[mat+0x98][i]`. **C**
4. `texres_request` with bit 0 set calls the manager's delegate, `texres_request_retry_dummy` (`f_831ded30`). It:
   - calls `texres_request(.., 0)`, up to 5 times, sleeping between tries;
   - after the last failure, checks `req+0x28`. When that is set, it makes the requested name an alias
     (`texdata_make_alias`) of **`DummyTextureForEvent`** and returns that alias, status 2. Otherwise it returns null.
     **C**
5. `req+0x28` = `[bindarg+0x48]`. The delegates set it to `this` when the caller's byte `+0x1d` is set, else null.
   **C**
6. **Who sets `+0x1d` for model files is not read.** So which branch a model load takes is open. Both outcomes:
   - **flag set:** the texture reads `DummyTextureForEvent`;
   - **flag clear:** `g3d_res_bind_textures` stops at the first failed name, calls `f_806db9c0` with the count bound so
     far (a rollback, **I**: not read), and returns 0. Every later texture of that file stays unbound. At draw time
     `shape_model_texture_bind` (`f_80602520`) binds nothing for a null texture or a descriptor id of -1 (**C**), so
     the sampler keeps whatever an earlier draw bound (**I**).

**DummyTextureForEvent is Gray2D (C).** `gfx_system_init` (`0x831ddcc0`) registers it over the storage and
description of primitive texture 18, Gray2D (`[[g_84ca2d50]+0x98]`, below), via `f_83537810`. Its texels are 4x4
RGBA8 `(128,128,128,255)`, i.e. (0.502, 0.502, 0.502, 1.0).

**No other route (C):**

- `texres_fallback_alias` (`f_83ad22d0`) aliases a failed file to a default name. That name (`mgr+0x210`) is set by
  `texres_init` from its init argument. `gfx_system_init` passes `""` for all three names (`g_83cfdd43`). So the
  route is off in retail, and the develop heap it gates ("TextureResourceMgr::InitializeForDevelop") is not made.
- `"MaterialAlb"` / `"MaterialCmb"` are special names that `texres_request` and the callbacks test first: runtime
  material textures, not a redirect of file names.

**For the zoo:**

- Resolve through UnifyTex first.
- For a name in neither Tex nor UnifyTex, Gray2D `(0.5, 0.5, 0.5, 1)` is the game's own dummy (**I**: only if the
  load's dummy flag is set). The only such name is a roughness map, and 0.5 is a neutral roughness.

## 3. The primitive (default) textures (C)

`agl_primitive_texture` (`f_809e9300`, from `dta_create`) makes 32 textures:

- The manager is `[g_84ca2d50]`; texture `i` is at `[mgr+8+8i]`.
- The names are a pointer table at `0x84c224c8`.
- The size (`[mgr+0x20a]`, u16) is 4 in both captures: 4x4, or 4x4x6 for the cubes.
- Format: agl 0x1e (NVN RGBA8 0x25) by default, 0x20 (RGBA8SN 0x26) for NormalMap, 0x14 (R32F 0x0a) for the depth
  ones.
- The fill: one 32-bit value written to every texel. For RGBA8, `util_bswap32` (`rev`) turns the constant
  0xRRGGBBAA into the bytes R, G, B, A. For R32F, the float itself.

| i | Name | Fill (R,G,B,A) | Dim |
|---|---|---|---|
| 0 | Black1D | 0,0,0,255 | 1D |
| 1 | Black1DArray | 0,0,0,255 | 1D array |
| 2 | Black2D | 0,0,0,255 | 2D |
| 3 | Black2DArray | 0,0,0,255 | 2D array |
| 4 | Black3D | 0,0,0,255 | 3D |
| 5 | BlackCube | 0,0,0,255 | cube |
| 6 | BlackCubeArray | 0,0,0,255 | cube array |
| 7 | White2D | 255,255,255,255 | 2D |
| 8 | WhiteCube | 255,255,255,255 | cube |
| 9 | WhiteCubeArray | 255,255,255,255 | cube array |
| 10 | Zero2D | 0,0,0,0 | 2D |
| 11 | Zero1D | 0,0,0,0 | 1D |
| 12 | Zero1DArray | 0,0,0,0 | 1D array |
| 13 | Zero2DArray | 0,0,0,0 | 2D array |
| 14 | Zero3D | 0,0,0,0 | 3D |
| 15 | Red2D | 255,0,0,255 | 2D |
| 16 | Green2D | 0,255,0,255 | 2D |
| 17 | Blue2D | 0,0,255,255 | 2D |
| 18 | Gray2D | 128,128,128,255 | 2D |
| 19 | DarkRed2D | 139,0,0,255 | 2D |
| 20 | DarkGreen2D | 0,100,0,255 | 2D |
| 21 | DarkBlue2D | 0,0,139,255 | 2D |
| 22 | MidGray2D | 46,46,46,255 | 2D |
| 23 | NormalMap | RGBA8 **SNORM** bytes 00,00,FF,FF = (0, 0, -1/127, -1/127): xy = 0, a flat normal for a two-channel decode | 2D |
| 24 | Depth32_0 | R32F 0.0 | 2D |
| 25 | Depth32_1 | R32F 1.0 | 2D |
| 26 | DepthShadow | R32F 1.0 | 2D |
| 27 | DepthShadow_0 | R32F 0.0 | 2D |
| 28 | DepthShadowArray | R32F 1.0 | 2D array |
| 29 | DepthShadowArray_0 | R32F 0.0 | 2D array |
| 30 | DepthShadowCube | R32F 1.0 | cube |
| 31 | DepthShadowCube_0 | R32F 0.0 (the code tests i == 31) | cube |

**Users** (offset into the manager → i): about 85 sites, all in the gfx passes. The most common:

- Black2D (`+0x18`): many passes, sysbind_system, pass_scene_pipeline;
- White2D (`+0x40`): dynres, sysbind_system, pass_scene_pipeline, the material list;
- Black3D (`+0x28`): pass_scene_pipeline;
- the rest, less often: Zero2D (`+0x58`), Gray2D (`+0x98`), Depth32_1 (`+0xd0`), DepthShadowArray(_0) (`+0xe8/+0xf0`).

`shape_list_build_material` (the load-time material list, never called in play) binds White2D (`+0x40`) in every
material sampler, the `0x10300107` handle of work/assets/native/engine-materials.md.

## 4. The five system-texture dummies of the captures

The textures are created at boot in index order, and a texture's descriptor id is 256 + i and its image number 4 + i.
Each match below agrees in dimension (2D against 2D array) (**I**, strong). The fills are from the code (**C**).

| Capture address | Id, image | Texture | Texels | Slots (blocks-environment.md) |
|---|---|---|---|---|
| 0x63571800 (A) | 263, #11 | White2D | (1,1,1,1) | projection1; projection0 / gbuffer_albedo in 7 draws |
| 0x63571a00 (B) | 266, #14 | Zero2D | (0,0,0,0) | normal_modify (Sage Room) |
| 0x41cb1a00 (C) | 258, #6 | Black2D | (0,0,0,1) | gbuffer_shadow, sssss (Kokiri) |
| 0x41cb1c00 (D) | 259, #7 | Black2DArray | (0,0,0,1) | user2 (Sage Room) |
| 0x125f71e00 (E) | 870, #603 | WaterVolumeDataDummy | RGBA32F (50000, 50000, 0, 0) | gbuffer_albedo (Sage Room) |

E is made by `texdata_water_volume_dummy` (`f_80c5f1e0`). It is a 4x4 RGBA32F (agl 0x2f), named
"WaterVolumeDataDummy", and filled on the CPU with 0x47435000 = 50000.0 in .x and .y and 0 in .z and .w. That
format, size and fill match the capture's E (**C** for the code; the match **I**, strong).

So the slot the reflection calls `gbuffer_albedo` carries water-volume data in these programs (Kokiri: a 480x270
RGBA32F target). 50000 reads as "no water surface near" (**I**).

The slot → dummy choice per slot is made in the passes (`sysbind_system`, `pass_scene_pipeline`). The table above is
what the captures bind; which code picks which entry is not traced slot by slot.

## Open

- Who sets the bind argument's byte `+0x1d` (DummyTextureForEvent on a missing texture) for model files. The delegate
  configuration is stored at `gfx_system_init` `0x831ddb38` (`[sp+0x20]+0x88..+0xa8`).
- What `f_806db9c0` does after a failed bind, and what the resource system then does with the model.
- Who builds the UnifyTex hash table at `texres mgr+0x190` from the loaded byml.
