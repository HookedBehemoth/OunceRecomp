# The seam: where game logic meets the engine

What libs does not show about the game's side of the renderer. The game functions that libs still calls are in
[the plan of libs](../../libs-cpp-plan.md#the-calls-into-the-game-that-are-left); what a labelled function does is in its
note in `games/oot/labels.txt`.

| Page | Topic |
|---|---|
| [Models](models.md) | How game logic makes, poses, shows and hides models |
| [Environment and lights](environment-and-lights.md) | The env sets, the clock and the weather |
| [Foliage and terrain](foliage-and-terrain.md) | The inputs game logic gives the two modules |
| [What game logic reads back](answers.md) | GPU results and model queries |
| [The frame spine](frame-spine.md) | What of the frame's job graph is libs' and what is the game's |
| [NVN ownership](nvn-ownership.md) | The count of game functions that call NVN |

## Conventions

- **C** read in the code; **C-run** measured in a run; **I** inferred; **U** unknown.
- `f_<addr>` has no label. `[x]` is the qword at x; h, w and b are 2, 4 and 1 bytes.
- mu is a ModelUnit, g a model group, L a scene, SK the skeleton object `[mu+0xf8]`.

## Which library a function belongs to

The image has no type names. Cold code is in link order above 0x81240000; below it, 0x80020000..0x81240000 is a hot region
where every library is mixed (C, from the strings and the vtables).

| Range | Library |
|---|---|
| 0x81240000..0x814f8000 | Vfx3 |
| 0x81500000..0x81670000 | NintendoWare ui, text shaping |
| 0x81680000..0x82100000, 0x83800000..0x83a80000 | Havok, phive |
| 0x82200000..0x83480000 | game (its gfx module at 0x83180000..0x83200000) |
| 0x834bb000..0x836d0000 | agl and gsys |
| 0x83ac0000..0x83c66200 | the engine:: module framework (actor base, components, ModuleSystem) |

The vtables are in link order with no mixing: Vfx3 from 0x84880000, ui from 0x84890000, Havok to 0x84940000, game
0x84940000..0x84c10000, agl and gsys about 0x84c16000..0x84c40000, the engine:: module 0x84c70000..0x84ca0000. A hot
function can be classed only when the vtables of one library alone name it.
