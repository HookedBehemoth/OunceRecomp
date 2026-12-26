# tera: the terrain

The map is a square that is cut into four again and again (a tree of *nodes*). Near the camera small nodes are drawn, far
away big ones. Each drawn node is a *record* (a tile). Between two tiles of different size a narrow strip (a *seam*) closes
the gap. What the game hands over is in [foliage and terrain at the
seam](../../docs/graphics/seam/foliage-and-terrain.md).

- **Which material a tile gets.** A tile has a distance class: 0 near, 1 middle, 2 far. The bfres shape's name says which
  classes it draws (bits): NormalNear 1, NormalMiddle 2, NormalFar 4, ZOnly 1. `DegeneracyX` / `Y` shapes draw the seams.
  The program comes from the pass, not from the tile.
- **Several jobs draw the terrain at once:** the first one to draw a tile writes its block.
- **Texture slots.** All 25 `.tscb` files list the same kinds in the same order. A kind is `rotl8(high byte of the type word,
  3)`; 7 means none.

| Slot | Type | Kind | Texture |
|---|---|---|---|
| 0 | 0x0000 | 0x00 | height (hght) |
| 1 | 0x0100 | 0x08 | normal, made from height |
| 2 | 0x2000 | 0x01 | material (mate) |
| 3 | 0x5100 | 0x8a | bake_ao |
| 4 | 0x5200 | 0x92 | bake_gi |
| 5 | 0x5300 | 0x9a | custom |

- **Bake files:** `<area>.adult.bake_*.extm` and `<area>.child.bake_*.extm`; the Deku Tree also has plain, `.reverse.` and
  `.dream.` files. The `.child.` files of `InsideTheDekuTree_03` are all zero.
- **Heights.** The CPU copy of a height tile is 260 × 260 floats (2 border texels). No min / max data is in the files; the
  engine computes it at load (`HeightBoundsBuild`).
- **Normal maps** are made on the GPU at tile load. The height scale is 8.0, the input 260 texels wide, so k = 1/1040.
- **The cube map** draws the main view's tiles, tested again per face, with a far plane of its own (1000 in Hyrule Field).
- **Game logic reads the tiles' texels on the CPU** (`tera_ground_height`, `tera_ground_material`). Tests: Hyrule Field,
  Death Mountain, walking across tiles.
- `tools/dump/tera.py`, `terrain_mesh.py` and `terrain_select.py` read the formats.
