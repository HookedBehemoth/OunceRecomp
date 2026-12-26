# The shader census

What it taught: rewriting single stages does not pay. RADV removes most of the translation's bulk, and hand-written stages
that compile much smaller run as fast as the translator's. Memory latency and many small commands with barriers cost more
than shader arithmetic.

## Measure one frame in the game

`debug.pstats=<present>` (or `=bench`) puts a statistics query and two timestamps around every command;
`tools/shadercensus/scene.py` makes a table per program. `debug.gputime` logs the GPU's busy time a frame. Take timings
without a frame cap and with nothing else running.

## Run the offline census

It translates every stage of the romfs as the back end does and has RADV compile it. It draws nothing and needs no lock.

```
tools/shadercensus/build.sh                              # censustool, into work/shadercensus/
ounce tool shaders <romfs> --all --game games/<game> --out work/shadercensus/<game>.seed
work/venv/bin/python -I tools/shadercensus/census.py <seed> --out <dir> --compile
```

`tools/shadercensus/report.py` sums it up; `ounce profile --shaders` reads the newest census.

## Find the programs a scene needs

`tools/shadercensus/shadermap.py` predicts them from the models and archives: `map` (each material's programs), `stats`,
`scene` (the models of placement files), `check` (one frame's `debug.drawlog` against the prediction).

## Time a precompile

`ounce build <game> --exclusive --shaders` prints the time; `ounce_precompile_log.txt` in the game folder has the counts. A
second run finds the caches current. For a cold one delete `ounce_renderer_shaders.stamp` and the `ounce_renderer_*.bin` files
with their `.idx`, and set `MESA_SHADER_CACHE_DISABLE=true`.
