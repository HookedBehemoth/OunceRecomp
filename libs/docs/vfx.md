# Effects (nn::vfx and gsys)

Particle effects (Vfx3). An *emitter set* (eset) is one effect. It owns *emitters*. An emitter has *modules*, which give
particles their behaviour, and *renderers*, which draw them. `nn::vfx` is the library, gsys adds the engine's parts. ELink
(game code) creates esets, moves them and sets their values ([ELink](../../docs/graphics/vfx-sim.md)).
`tools/dump/ptcl.py` reads the files.

**Draw methods.** A renderer's `DrawPass` channel is its method. Where each is drawn:

| Method | `_0` variation | `_1` variation |
|---|---|---|
| 1 | translucent scene colour | none |
| 3 | fog pre-pass pair | none |
| 5 | fog pre-pass pair (sky clouds) | 128 × 128 env cube, unless `NSurface/DisableCubeMapDraw` |
| 7 | after depth of field; becomes 6 (before) past `AfterDofAutoSwitchDist` | none |
| 12, 13 | opaque and alpha-test scene colour, no depth write | depth pass, with its own depth write |
| 21 | as 22 | half-size particle pass |
| 22 | ReducePrePass (960 × 540) | none |
| 26, 28 | as 1, as 7 | half-size particle pass |

- **Blend state on fog targets.** gsys replaces the file's blend state for methods 3, 8, 22, 23, 31, and for 5 when it
  draws into the fog pair (`gsys::ApplyVfxBlendOverride`). A file's own state would leave alpha 1 and the sky too bright.
- **Cull.** Esets of methods 4, 5, 16 and 25 are drawn without any test.
- **The draw order** is the engine's `std::sort`, kept step for step (`vfx_DrawEntrySort.cpp`), so equal keys end in the
  engine's order.
- **Random numbers must match the game's** for an effect to look the same: one TinyMT value per draw, in the game's order. The
  system's generator is seeded once with 0x12345678. A Randomness module's `RandomType` picks its seed: 0 takes the next
  system value (depends on everything created before), 1 the eset's seed, 2 the file's `RandomSeed`.
- **Emission rate jitter** is drawn every frame, also when nothing is emitted, so a stream depends on the number of calc
  frames.
- **The compute rewrites the life** as int(float(life)): 0x0fffffff becomes 0x10000000.
- **A rejected particle** keeps its slot as a dead record. That is why live lists of captures have dead entries.
- **Channel names.** A channel is found by the FarmHash64 of "owner/module/channel". `ptcl.py <file> --names <ids.txt>`
  names them from the executable's identifier strings.
- **The view block's last 8 bytes** (c13 +0x208) are left over from the engine's stack.
- **No effect file has a model renderer** (type id 0x35db81ac5d6d8ecf). Only the four `Animal_Kokiri_Insect_A..D` files use
  BoneEmission; their particles are at the origin with scale 0 for the first frames in the game too.
- With `input.fixed_step` = 60 the step is exactly 1.0.
- Tests: fire, rain, boss scenes, menus with effects.
