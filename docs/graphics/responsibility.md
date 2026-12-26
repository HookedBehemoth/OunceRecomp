# Responsibility: what our renderer owns and what the game hands over

The user's decisions. The seam itself is in [the seam pages](seam/README.md).

| Class | Meaning | Who implements it |
|---|---|---|
| **Files** | Read from the game's files (romfs). | libs loads it. |
| **Ours** | Computed by the renderer, including history that the renderer keeps across frames. | libs computes it. |
| **Game** | Game-logic state. | The live game supplies it. |

- **Ours:** culling, LOD choice, list building and sorting, every uniform block, the pass order, all passes and draws,
  render targets, GPU resources and their loading, and the readbacks (exposure, depth analysis, cull counts, light
  visibility, SH, gather).
- **Game:** which models exist (create, show, hide, destroy), their world matrices, bone poses, visibility bits,
  material parameter sets and per-actor parameters; time, weather and wind requests; the player; lights switched by
  logic; filters such as the game-over filter; cut requests.
- **Handed back to game logic:** the grass-cut event only, plus two interface points that we answer (depth picks,
  occlusion query nodes).
- **The UI:** the game loads, animates and fills the layouts; libs draws them ([ui2d](../../libs/docs/ui2d.md)).

Decided where it was not obvious:

| Part | Owner |
|---|---|
| Pre-actor placements and their display judge ([placements](pre-actor.md)) | Game: it is the actor framework's placement list. The per-view cull of its instances is ours, and its code is ported in `libs/src/game` all the same |
| Precomputed culling | Game, as part of that judge: it hides placements before they become models |
| Effects | Emitter sets' lifetime, transforms and parameters: Game. The simulation: ours |
| Environment palettes | The blended palette values are Game. Every environment word derived from them, and the adapted exposure, are ours |
