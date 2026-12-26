# Graphics docs

The engine's graphics code is C++ in `libs/`; what the code cannot show is in the [libs reference](../../libs/docs/README.md).
These pages hold the rest: decisions, and the game's code that is not in libs.

Rules: the game's shaders stay, and are recompiled from the console's to SPIR-V. Commands are recorded once, in the
game's order. Anything not implemented stops the game (`hos_fatal`); nothing is skipped in silence.

| Page | What |
|---|---|
| [Responsibility](responsibility.md) | what our renderer owns, what the game hands over |
| [The translated frame](hr-in-process.md) | how `hrhost/` and libs are linked into the game |
| [GPU memory](memory.md) | how the game's pools are backed, and why nothing is watched |
| [Command lists](list-lifetimes.md) | who holds one and for how long |
| [Placements](pre-actor.md) | game code: which placements are drawn, which become actors |
| [Program selection](program-selection.md) | game code: how a shape gets its programs |
| [ELink](vfx-sim.md) | game code: which effects exist, where, with which values |
| [Open work](open-work.md) | open questions |
| [The seam](seam/README.md) | where game logic meets the engine |
