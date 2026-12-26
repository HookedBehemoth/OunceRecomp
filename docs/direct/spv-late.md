# The register-pressure pass

The pass reorders each translated mesh stage so that fewer values are live at once. How it works is at the head of
`libs/src/vk/vk_spv_late.h`. Without it some mesh stages spill, and a spilling mesh stage lost the device on this GPU
([task and mesh shaders](task-mesh.md)).

## Check a change: the gate

The pass's count is not ACO's register allocation. Run the gate before you change the pass's defaults, after a change of the
translator and after a driver update:

```
python3 -I tools/shaders/late_gate.py seed --censustool <censustool> --spvlate <spvlate> --seed <seed> --out <dir> --kinds mesh
```

It compiles every mesh stage with and without the pass, and fails when a stage starts to spill, spills more, or needs
noticeably more registers. `tools/shaders/build.sh` builds `spvlate`, `tools/shadercensus/build.sh` builds `censustool`, and
[the census](shader-costs.md#run-the-offline-census) makes the seed. The pass's unit test is `renderer::spv_late` in
`cargo test`.

## Limits and switches

- It reorders; it does not recompute. The stages that still spill hold their values across blocks, often in loops: that
  needs another translation, not another order.
- The budget is 160 values, not 250, because the count does not see what the driver itself turns into registers.
- Moving values into branches (`--sink-peak`) is off: it made some stages spill more.
- `debug.nolate` turns the pass off. It can reset the GPU, so it needs `debug.nolate_unsafe` too.
