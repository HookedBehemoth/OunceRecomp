# Terrain tiles and CPU-written texels

Texels that are not in the texture store. The back end never reads texture storage in guest memory: they reach an image only
through a call that carries them or a writer that hands them over.

## Terrain tiles

About 51,000 files under `TerrainArc/`, each with block-linear texels, read by the terrain manager on its own loader thread.
libs unpacks a file into the tile's memory, makes it linear there and uploads it (`ounce::HandOverTile`).

- **A tile's bytes exist once:** in its GPU memory, a block of the stream manager's heap.
- **A tile that is taken back gets no load.** Its new texture takes the memory's bytes only into an image that holds nothing:
  a normal map that the GPU drew is in the image alone, and the zeros in its memory would turn the ground black.
- **A tile holds the images that the GPU wrote** (`vk::HoldTile`), and a compaction moves the tile (`vk::MoveStorage`): the
  texture made at the new place finds the same image.
- A move happens only when less than a tenth of the stream's memory is free, which one area seldom reaches. The scenario
  command `terrain_free` forces it ([testing](../testing.md)).
- **Reading back:** the polish of a tile without a file reads its parent's height map for the CPU (`agl::ReadTexels`), which
  the ground's heights come from. No run has reached it.

## The sky lookup tables

Three RGBA16F textures in one block-linear part of the scene's `.genvb` file, handed over by `gsys::CopySkyTables`. Without
them the scene's ambient light is black.

## The font glyph cache

Each text box has its own small R8 texture. The game plots glyphs with plain CPU stores that no call carries, so libs plots
them into memory of its own and sends what changed ([ui2d](../../libs/docs/ui2d.md)). The Options screen's button rows set
their text every frame.

## Find a new CPU writer

If a texture shows wrong content and no call explains it, run with `debug.texwatch`: storage pages are write-protected, and
each writer is logged once with its guest return address. Then hand the bytes over at that writer
(`ounce::HandOverWrittenStorage`).
