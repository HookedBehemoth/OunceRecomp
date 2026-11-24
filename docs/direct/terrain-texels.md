# Terrain tiles and CPU-written texels

This page covers the texels that do not come from the asset texture store: terrain tiles, the sky lookup tables, the
font glyph cache and the textures the game fills through NVN's texel calls. Read it when a texture shows black,
garbage or a placeholder, or before you add a patch that hands texels to the back end.

The rule behind all of them: the back end never reads texture storage in guest memory. Texels reach an image only
through an NVN call the host forwards or through a game patch that hands the bytes over (`gpu_texels`).

## Terrain tiles

Terrain tiles are TARB files under `TerrainArc/` (about 51,000), read by the terrain manager, not by agl's texture
manager. Each file holds the tile's GPU texels in the console's block-linear layout. The game copies that blob with
one `memcpy` into the tile texture's storage.

1. The game loads and decompresses the file itself, as shipped.
2. A patch in `games/oot/patches/assets.c` replaces that `memcpy`: it makes level 0 of the blob linear, using the layout
   of the texture the blob is copied into, and uploads it into the tile's image.
3. A blob that is not the size of its texture's storage draws the placeholder and is counted.

The work runs on the terrain loader's thread (`tera::FileResourceMgr`), not the frame's; a tile takes well under a
millisecond. The game's own linear branch cannot carry the data: it refuses every compressed format, and three of the
five tile kinds have no CPU copy to upload.

## The sky lookup tables

At boot and at each scene load, the game copies a block-linear blob of three RGBA16F textures out of
`Env/GameScene.Nin_Ounce_NVN2.genvb.zs`. `games/oot/patches/sky_lut.c` makes each part linear in the same way and uploads it
instead of the `memcpy`. Without it, the scene's ambient light is black. Log line: "direct patch sky lut" (6 uploads
at boot, 6 at each scene load).

## The font glyph cache

Each text box has its own small pitch-linear R8 glyph texture. When the box is laid out again,
`ui_text_box_glyphs_update` resets the texture's shelf packer and plots every glyph again (`ui_text_glyphs_rebuild`):
it clears each cell and plots the glyph into it with plain CPU stores. No NVN call carries those bytes, and on the
console a rebuild costs no GPU work.

The patches in `games/oot/patches/assets.c` work like this:

- The shelf packer and the plot note each cell. When the update returns, all the cells of a texture go up as one
  region upload.
- `ui_text_box_set_string` lays the box out again even when the text is the one the box already holds. The Options
  screen's button rows (amiibo, ZELDA NOTES) set their text every frame, so their boxes were rebuilt and uploaded
  every frame. A set of the same text (the same pointer and length, and the same bytes as at the box's last set) now
  returns the way the setter does when a relayout is already pending, and raises nothing.

The labels start with `font_` and `ui_text_`. The 10 s `assets:` line counts the glyph cells, the uploads, the
updates that plotted, and the texts set again unchanged.

## Texels through NVN calls

These need nothing special: the bytes arrive linear in the call, and the back end copies them into the image region.

- `WriteTexels` and `FlushTexels`: primitive and procedural textures, the JPEG initializer, the terrain polish step.
- Movie frames; see [the movie player](movie-player.md).
- `ReadTexels` goes the other way and reads back from the image.

## Texture storage used as plain memory

The SMAA pass allocates `ndsr::smaa_edge_list` as a texture only for its memory: it takes the texture's storage
address with `nvnTextureGetTextureAddress` and uses it as a buffer, and never binds the handle. No patch handles this
yet; it is on the open-work list in [the direct back end plan](../direct-backend-plan.md).

## Find a new CPU writer

If a texture shows wrong content and no NVN call explains it:

1. Run with `debug.texwatch`. Every texture's storage pages are write-protected, and each writer is logged once with
   its guest return address ("texwatch: ...").
2. Identify the function, add its label to `games/oot/labels.txt`, and write a patch that hands the bytes to the
   back end at that writer.
