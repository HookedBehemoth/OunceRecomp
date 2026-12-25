# Terrain tiles and CPU-written texels

This page covers the texels that do not come from the asset texture store: terrain tiles, the sky lookup tables, the
font glyph cache and the textures the game fills through NVN's texel calls. Read it when a texture shows black,
garbage or a placeholder, or before you add a patch that hands texels to the back end.

The rule behind all of them: the back end never reads texture storage in guest memory. Texels reach an image only
through an NVN call or through a game patch that hands the bytes over (`gpu_texels`).

## Terrain tiles

Terrain tiles are TARB files under `TerrainArc/` (about 51,000), read by the terrain manager, not by agl's texture
manager. Each file holds the tile's GPU texels in the console's block-linear layout.

1. `tera::StreamManager::LoadTile` (terrain_tile_load) unpacks the file and copies those texels into the tile's memory, as
   the game does.
2. `tera::ResourceData::Construct` makes the tile's texture over that memory. `ounce::HandOverTile` then makes level 0 of
   the memory linear, in the texture's layout, and uploads it into the texture's image. A tile taken back after its release
   gets a new texture over the memory it still has, with no load: its image takes the memory's bytes only when it holds
   nothing, because a normal map the GPU drew is in the image alone (its memory is zero, and zeros over it turn the ground
   black).
3. When the stream's heap is compacted, the memory moves with its texels, and `tera::OnTextureMoved` makes a new texture
   over the new place. Its image takes the texels again, unless the image already holds something else.

**Who owns a tile's bytes.** From the file read to the image there is one copy: the tile's GPU memory, a block of the
stream manager's heap (`StreamTexture::gpu`). It lives as long as the stream texture and goes back to the heap in
stream_texture_destroy. A new texture over the same tile needs no other source, so the host keeps nothing. A load that
fails leaves no data object, so nothing is handed over.

A tile without texels of this layout, or one the polish draws, is written through NVN instead (`tera::UploadTexels`,
the polish), and its memory holds none of it: what the GPU drew is lost to a new texture when such a tile moves.

The work runs on the terrain loader's thread (`tera::FileResourceMgr`), not the frame's; a tile takes well under a
millisecond. The `assets: terrain tiles` line (every 10 s) counts the tiles.

## The sky lookup tables

At boot and at each scene load, the game copies a block-linear blob of three RGBA16F textures out of
`Env/GameScene.Nin_Ounce_NVN2.genvb.zs`. libs' `gsys::CopySkyTables` (sky_lut_copy) hands each part to
`ounce::HandOverStorageTexels`, which makes it linear in the same way and uploads it instead of the `memcpy`. Without
it, the scene's ambient light is black. The first uploads log "texels: deswizzled".

## The font glyph cache

Each text box has its own small R8 glyph texture. The game plots its glyphs with plain CPU stores, which no NVN call
carries. libs plots them into its own memory instead and sends the texels that changed with an NVN copy
(`GlyphTexture`, `libs/include/ui2d/ui2d_GlyphTexture.h`; hooked in `games/oot/patches/ui_spine.c`; see
[ui2d](../../libs/docs/ui2d.md)). The labels start with `font_` and `ui_text_`. The 10 s `assets:` line counts the
glyph cells and the uploads.

## Texels through NVN calls

These need nothing special: the bytes arrive linear in the call, and the back end copies them into the image region.

- `WriteTexels` and `FlushTexels`: primitive and procedural textures, the JPEG initializer, the terrain polish step.
- Movie frames; see [the movie player](movie-player.md).
- `ReadTexels` goes the other way and reads back from the image.

## Texture storage used as plain memory

The SMAA pass uses the storage of a texture, `ndsr::smaa_edge_list`, as a buffer and never binds the handle. It is on
the open-work list in [the direct back end plan](../direct-backend-plan.md).

## Find a new CPU writer

If a texture shows wrong content and no NVN call explains it:

1. Run with `debug.texwatch`. Every texture's storage pages are write-protected, and each writer is logged once with
   its guest return address ("texwatch: ...").
2. Identify the function, add its label to `games/oot/labels.txt`, and write a patch that hands the bytes to the
   back end at that writer.
