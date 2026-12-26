# Havok in the game

The game links Havok 2025.2 (hknp physics, hcl cloth, hkai) under Nintendo's Phive. Its monitor timers' strings name most of
the functions, labelled `phys_` in `games/oot/labels.txt`.

- **Physics runs as tasks.** `phys_hknp_generate_collide_tasks` and `phys_hknp_generate_solve_tasks` build a graph that the
  game's jobs run on the BaseProc executors. `hknpWorld::stepCollide` and `stepSolve` are never called in play. Two worlds
  step each frame.
- **Cloth.** `phys_cloth_step` runs once per cloth and frame: as a job for most actors, inline in the player's update for the
  player. Its cost grows with the frame rate. Settings: `Phive/Cloth/*.bphcl`; `GameParameter/GameClothParam/Player` sets
  only the player's iteration count.
- **Queries** are called by actors directly.
- **AI** runs on the NavMesh workers; collision avoidance solves every second frame.

No kernel holds more than 4% of Havok's time (the market): cloth is about a third, the narrowphase another, queries a fifth.
