# What shaders cost

Rewriting single stages does not pay. RADV removes most of the translation's bulk, and hand-written stages
that compile much smaller run as fast as the translator's. Memory latency and many small commands with barriers cost more
than shader arithmetic.

## Measure one frame in the game

`debug.pstats=<present>` (or `=bench`) puts a statistics query and two timestamps around every command
(`pstats.csv`); `ounce profile --shaders` names the costliest programs of each pass. `debug.gputime` logs the GPU's busy time a frame. Take timings
without a frame cap and with nothing else running.

## Time a precompile

`ounce build <game> --exclusive --shaders` prints the time; `ounce_precompile_log.txt` in the game folder has the counts. A
second run finds the caches current. For a cold one delete `ounce_renderer_shaders.stamp` and the `ounce_renderer_*.bin` files
with their `.idx`, and set `MESA_SHADER_CACHE_DISABLE=true`.
