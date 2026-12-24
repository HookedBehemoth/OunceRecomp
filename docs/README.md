# OunceRecomp documentation

This page lists the documentation pages, grouped by what you want to do. Start with the development guide if you are
new to the code.

## Get started

- [Development guide](development.md): install, configure, build and run, and where things go.
- [Windows](windows.md): building and running on Windows, and what differs there (the OS layer, the claims' regions).
- [Rules for agents](agents.md): `--exclusive`, one build or game run at a time, and landing a branch.
- [Design](design.md): how the parts fit, and the rules every change keeps.

## Test and debug

- [Test OunceRecomp](testing.md): the game-free checks, headless runs (`ounce run --headless`), the smoke test
  (`ounce test`), benchmarks, recordings and profiles.
- [Debug the game](debugging.md): `ounce debug`, a scene under gdb without a person at it: breakpoints, watchpoints,
  crashes; libs' tests under the sanitizers.
- [Continuous integration](ci.md): the GitHub workflows, their caches, the lift profile (`ounce tool lift-stats`)
  and how to set it up.
- [Settings](switches.md): how settings are given and kept, the common ones, debug aids, and the log format.
- [Display lists](dlist.md): `debug.dlist` captures a frame's NVN commands with who issued them; `ounce dlist` shows,
  finds and diffs them; the viewer (F9, `debug.dlist_view`) holds one, steps through it, mutes and highlights draws.
- [Reverse engineering](reverse-engineering.md): reading the game's code and files, and labeling functions.

## The lifter

- [The lifter](lifter.md): what it does and how its parts fit.
- [What the lifter emits](lifter-output.md): the code a guest instruction becomes.
- [Write a patch](patches.md): run host code at a guest instruction or replace a function.
- [The typed boundary](boundary.md): game functions called from libs and hrhost through annotated C++ declarations.
- [Twin runs](twin.md): the game's body of a replaced function against libs' port, from the same state at a sampled call.
- [The ports map, the vtable checks and coverage](ports.md): which game functions libs ports, the image's facts about
  the vtables and the class sizes libs mirrors, and which ports the tests run and the twin runs compare.
- [Build and iterate on the lifter](lifter-build.md): lift or build, caching, inspection and checks.
- [Pessimizations and constraints](lifter-costs.md): known costs and the rules that keep the output correct.
- [Open lifter work](lifter-open-work.md): the queue of output improvements.

## The renderer

- [Renderer docs](direct/README.md): the direct back end and what we know about the game's GPU work.
- [Direct back end plan](direct-backend-plan.md): the rules every renderer change keeps, and its open work.
- [Vulkan from libs, without the NVN layer](libs-vulkan-plan.md): a draft plan, its open decisions and stages.

- [libs reference](../libs/docs/README.md): the engine code we have rebuilt, one page per part.
- [Graphics docs](graphics/README.md): engine code not in libs yet, captures and open questions.

## Records and guides

- [Parked patches](parked-patches.md): removed features, with what you need to rebuild them.
- [The player builder](builder-plan.md): `ounce`'s player build: facts, decisions and measurements.
- [Using a save from an emulator](saves.md): moving saves between OunceRecomp and emulators.
