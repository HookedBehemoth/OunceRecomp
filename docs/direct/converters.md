# The asset converters

`ounce build` prepares the game's textures: it writes every BNTX texture of the romfs into the store in the game folder's
`prepared/`. It keeps the store while the dump and the encoder settings are unchanged, and copies the main checkout's into a
worktree. A conversion replaces the whole store (about 4 minutes on 16 threads). What it writes is made from the game: it is
never committed. Terrain tiles and sky tables are not in it ([terrain tiles](terrain-texels.md)).

```
ounce tool textures <folder>/tex --game games/<game>     # a store by hand; --only <romfs prefix>, --quality high
ounce tool textures --compare <a> <b>                    # two stores: every index field and every frame's bytes
```

`prepared=<folder>` points the game at another store. `ounce/tex/src/store.rs` describes the format; `[assets]` in
`game.toml` names the zstd dictionaries and the folders to skip.

| Source | Prepared as |
|---|---|
| BC1 to BC7, uncompressed | kept, deswizzled |
| ASTC normal map (linear, two channels read) | BC5 |
| other ASTC | BC7, or BC7 sRGB |
| any ASTC below 35 dB PSNR | encoded again at slower settings |

- A texture that the game itself creates in an ASTC format is made as BC7, so copies from loaded textures fit texel for
  texel. A copy that mixes ASTC with another format, or lies off the 4x4 blocks (possible with 5-, 6- and 10-texel ASTC
  blocks), is an error.
- No texture is refused. One that the game loads and the store does not know is an error in the log, with the game's call.
