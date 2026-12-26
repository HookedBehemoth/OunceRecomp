# Design

OunceRecomp is a native x86-64 build of the Switch 2 *The Legend of Zelda: Ocarina of Time*: the game's AArch64 code is translated
ahead of time, the console's operating system and graphics API are implemented natively, and the GPU work runs on
Vulkan. No CPU or GPU is emulated.

```
exefs/{rtld,main,subsdk0,sdk} + romfs/       your dump, read where it lies (the config's <game>.dump)
      |  ounce/dump: extract the package, make compressed modules plain
      v
image: modules loaded at 0x80000000 and relocated, imports bound, replaced SDK functions hooked   (ounce/lift)
      |  discovery and the plan: the functions, the partitions
      v
lifter: AArch64 -> typed SSA IR -> LLVM IR, one module per partition                          (ounce/lift)
      |  ounce build: LLVM and clang in one process, then lld
      v
<exe>     the lifted game + runtime/ and its patches (games/<game>/patches)
          + the engine's code rebuilt as typed C++ (libs/, connected by hrhost/) with the renderer (libs/src/vk/)
```

- **The game is a parameter.** Every command takes one game description, `games/oot/game.toml`. Another dump stops the build. The
  lifter holds no game data ([The lifter](lifter.md#the-game-boundary)).
- **The SDK is replaced at the `nn::` boundary.** The rest of the SDK runs as lifted code. An import the host neither
  implements nor answers stops the game when called, naming it.
- **Memory.** The guest window is a 512 GB reservation: the image at `0x80000000`, the heap from 64 GB up, address regions from
  512 GB down. Nothing is mapped below 16 MB, so a null guest pointer faults. The GPU reads the window in place.
- **Threads.** Every guest thread runs on its own host thread, with no scheduler between them.
- **The operating system** is reached through `libs/include/host/` alone, one file per topic and system.
- **The renderer** is one: the direct back end ([architecture](direct/architecture.md), [rules](direct-backend-plan.md)).

## Rules

- **No game files, keys, or anything made from them leave your PC or enter the repository.** That covers the dump,
  `work/`, builds, caches, saves and decompiled game code. Screenshots and logs are fine. The project exists only
  because each player builds from their own copy.
- **Fix the game's behavior where it happens.** An awkward behavior is fixed with a patch, a shader or a data file, not
  with special cases in the back end, so the back end stays a plain implementation of the API.
- **Assert, do not tolerate.** A patch site checks the game's instruction words, and a missing piece stops the game with
  what was missing. A silent fallback hides a wrong game version or a missing implementation until it shows up as a
  wrong picture.
- **The CPU saturates first.** Extra helper threads have lowered the frame rate before: measure thread counts rather than
  raising them by default.
- **The back end's interface is plain functions** in `libs/include/vk/`. No table, callback or version stands between it and the
  host: they are one executable.
- **Generated files are regenerated, not edited,** the SPIR-V headers in `libs/src/vk/shaders/` (`*_spv.h`) among them.
- **`third_party/` stays as upstream ships it.** Its parts keep their own licenses and notices; add a folder rather than
  editing one, so upstream updates stay a copy.
- **Checks run without the game.** CI has no dump; a run in the game is done locally and reported.
- **Docs are short guides.** A page says what a part is for, how to do a task and what to expect; it does not narrate
  code, repeat what a tool prints, or keep history.
