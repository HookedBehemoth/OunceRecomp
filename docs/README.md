# OunceRecomp documentation

- [Development guide](development.md): install, build, run, where things go. [Windows](windows.md).
- [Design](design.md): how the parts fit, and the rules every change keeps.
- [Rules for agents](agents.md): the first page an agent reads; how a change is ported, verified and landed.

Test and debug:

- [Test OunceRecomp](testing.md): headless runs, scenarios, the smoke test and its goldens, benchmarks, recordings.
- [Debug the game](debugging.md): `ounce debug`, watchpoints, the sanitizers.
- [Display lists](dlist.md): what the GPU was asked to draw; find a wrong draw, compare frames, `ounce check`, the viewer.
- [Twin runs](twin.md): the game's body of a replaced function against libs' port.
- [The ports map and coverage](ports.md): which functions are ported, and which ports the tests run.
- [Settings](switches.md) and the log.
- [Continuous integration](ci.md).

The game's code:

- [Reverse engineering](reverse-engineering.md) and labels; [tools/re](../tools/re/README.md), [tools/dump](../tools/dump/README.md).
- [The typed boundary](boundary.md): calls and patches between libs and the game.
- [Write a patch](patches.md); [parked patches](parked-patches.md).
- [The lifter](lifter.md): [output](lifter-output.md), [build and inspect](lifter-build.md), [constraints](lifter-costs.md),
  [open work](lifter-open-work.md).

The renderer:

- [Renderer docs](direct/README.md), the [direct back end plan](direct-backend-plan.md), and the plans for
  [Vulkan from libs](libs-vulkan-plan.md) and [libs' C++](libs-cpp-plan.md).
- [libs](../libs/README.md) and its [reference pages](../libs/docs/README.md): the engine code we have rebuilt.
- [Graphics docs](graphics/README.md): engine code not in libs yet, and open questions.

For players: [the player builder](builder-plan.md), [using a save from an emulator](saves.md).
