# tera: the terrain

The ground of large maps. The map is a square that is cut into four again and again (a tree of *nodes*). Near the
camera, small nodes are drawn; far away, big ones. Each drawn node is a *record* (a tile). Between two tiles of
different size, a narrow strip (a *seam*) closes the gap.

What the game hands over is in [foliage and terrain at the seam](../../docs/graphics/seam/foliage-and-terrain.md).
Guesses and captured values of hr's own terrain are in [terrain](../../docs/graphics/terrain.md).

Marks are explained in the [index](README.md#marks-and-addresses).

## Types and entry points

- [tera_SceneFile.h](../include/tera/tera_SceneFile.h), [tera_SceneSetup.h](../include/tera/tera_SceneSetup.h): reads a
  `.tscb` file; sets the position, folder and file names of a scene.
- [tera_Node.h](../include/tera/tera_Node.h): `Scene`, `Node`, `Record`, `Seam`, texture slots, what is loaded.
- [tera_System.h](../include/tera/tera_System.h), [tera_TileUpload.h](../include/tera/tera_TileUpload.h): loading tiles
  from files and putting their texels into memory.
- [tera_GroundSelect.h](../include/tera/tera_GroundSelect.h): `GroundSelect` picks the tiles and the seams of a view.
- [tera_Height.h](../include/tera/tera_Height.h): heights, the visible-tile mask, view set-up.
- [tera_GroundDraw.h](../include/tera/tera_GroundDraw.h): drawing.
- [tera_GridMesh.h](../include/tera/tera_GridMesh.h): the grid meshes;
  [tera_NormalMap.h](../include/tera/tera_NormalMap.h): normal maps.

## What runs

At load: `ReadSceneFile` makes the node tree, `GameSceneSetup` names the files, `SceneViewSetup` sets the distances.

Each frame and view:
1. `Scene::UpdateView` takes the new center. `Residency::Update` asks for the tiles that are now needed and drops the
   others.
2. `DrawView::Select` picks a level limit from the eye's height, then `GroundSelect` walks the tree.
3. At draw time a job calls `Drawable::DrawShape` (the hook: `draw_deformable_model`). `MaskCacheLookup` and
   `ViewMaskBuild` find the tiles this camera sees; then it draws the tiles and seams of one shape. Several jobs do
   this at once: the first one to draw a tile writes its block.

## Facts the code does not show

**Which material a tile gets.** A tile has a distance class: 0 near, 1 middle, 2 far (`ClassifyRecordDistance`). The
bfres shape's name says which classes it draws: NormalNear 1, NormalMiddle 2, NormalFar 4, ZOnly 1. `DegeneracyX` / `Y`
shapes draw the seams. Class 0, 1, 2 are the shader option `o_terrain_shader_lod` 0, 1, 2 (I). The program comes from
the pass, not from the tile; seams have one program for each pass.

**Distances.** Near 32 and 40, or 60 and 70 for maps of 499 units or less; then 300 and 350. The size of the map is the
root size times the scale. The level ranges start at 2 · size. The Ground stage's are scaled by 0.75 · 0.75, or (mode 1)
by 1.5 or 2.5 · 0.75. Which machine mode gives mode 1 is not known; OoT captures fit 0.75 in total.

**Slots.** A texture kind is `rotl8(high byte of the type word, 3)`. Kind 7 means none. A slot is the place of the kind
in the file's list. All 25 `.tscb` files of the game list the same kinds in the same order (C, read from the files):

| Slot | Type | Kind | Texture | Bind |
|---|---|---|---|---|
| 0 | 0x0000 | 0x00 | height (hght) | k 0 |
| 1 | 0x0100 | 0x08 | normal, made from height | k 2 |
| 2 | 0x2000 | 0x01 | material (mate) | k 3 |
| 3 | 0x5100 | 0x8a | bake_ao | k 6 |
| 4 | 0x5200 | 0x92 | bake_gi | k 7 |
| 5 | 0x5300 | 0x9a | custom | k 8 |

Kinds 0x8a, 0x92 and 0x9a are constants at 0x84d61f80..82.

**Heights.** The CPU copy of a height tile is 260 × 260 floats (2 border texels). No min / max data is in the files; the
engine computes it at load (`HeightBoundsBuild`: 128² down to 1², as u16 max, min). The caller of the function that
widens a tile's range by its children (f_83a72a40) is not found.

**Normal maps.** Made on the GPU at tile load by `NormalMapResource::Draw` (the hook: `tera_normalmap_resource_draw`; `gen_normalmap`, `tera_common.sharcb` variation 0). The height scale is
8.0 (`tera_scene_game_setup` 0x82ee2d80 writes it), the input 260 texels wide, so k = 1/1040. The lower mips are
bilinear, one tap each.

**The cube map** draws the main view's tiles, tested again per face. Far plane: `[G+0xf00]`, 1000 in Hyrule Field; its
writer is not read. All passes use tera view 0 (C, mirror_draw_26).

**Shadow.** Terrain casts none (see [shadows](gsys-shadows.md)).

**Texels the game reads.** The height and material queries (`tera_ground_height`, `tera_ground_material`) read the
tiles' texels on the CPU, after an invalidate. Tests: Hyrule Field, Death Mountain, walking across tiles.

## Still engine code

- The stage set and the module (vtables 0x84bfbd90, 0x84bfba18), the meshes' GPU streams (`terrain_streams_create`), the
  normal map's passes, the heaps and threads of the loader.
- `Scene::Init`'s view blocks are still made by the game's `ubo_object_init` and `ubo_object_pool_alloc`.
- `terrain_tera_polish` 0x80d7e090 and the other polish functions (they look like tools, I).

## Addresses

- Load: `tera_scene_load_tscb` 0x80a34fa0, `tera_scene_init` 0x80a38800, `tera_scene_game_setup` 0x82ee2d80.
- View: `tera_scene_view_setup` 0x80a39c40, `tera_view_update` 0x80a3bbd0, `tera_view_select` 0x80a3c460 (about).
- Select: `tera_ground_select` 0x807f75e0, `tera_ground_node_test` 0x807fb000. Draw: `draw_deformable_model` 0x80435bc0,
  `tera_view_mask_build` 0x8043d720. Residency: 0x80a3b500. Tile load: `terrain_tile_load` 0x80c17040.

## Open questions

- Who sets a scene's mode (byte [g_84e5e258]+0x2e9) and the LOD scale's inputs (G+0x50..0x58).
- The writer of the render-view to tera-view map, and of `tscb` header +0x08, area +0x40 and +0x64 (I: the child count).
