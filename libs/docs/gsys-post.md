# gsys: post effects

`layer_post_effects` runs after the 3D layer: stars, sun occlusion, fog, a half-size copy, depth of field, bloom, tone
map, SMAA, then the UI and the present. The depth analysis runs last on the async queue, and the next frame reads its
result.

- **Two depth of field versions** exist. Every capture uses the first (`Type_Final`, `DofStage::DrawFinal`); the second
  (`DofOther`) was compared with the game by forcing it on.
- **Every agl post program** reads its parameters from `RegisterUBO` at c3. It is one register file, not one block per pass:
  each pass updates only its own members, in the command stream, and the rest keeps what earlier passes wrote.
- **SMAA with draws** is not made: no pack that is loaded has its programs (`games/oot/deviations.tsv`, no-smaa-graphics).
