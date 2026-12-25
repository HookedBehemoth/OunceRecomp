# One C++ tree in libs: the plan

`renderer/`, `runtime/`, `hrhost/` and `games/oot/patches/` move into `libs/` as typed C++. No C of our own remains
(third-party code stays as it is). **Not started.** It runs beside [the Vulkan plan](libs-vulkan-plan.md).

Why: with typed calls the renderer needs libs' types and libs calls the renderer. The C interfaces between the four
folders (`gpu_cmd_api.h`, `hr_host.h`, `hos.h`, `rx_nvn.h`) lose the types between two pieces of our own code.

## Where things go

From the bottom up. **A part calls only parts above it in this table**, and the exceptions named here.

| Part | Holds | From | Called by |
|---|---|---|---|
| `host` | the PC: threads, files, clocks, memory mappings, settings, log, crash output; `host/media`: window, pads, sound (SDL) | `runtime/os`, `runtime/media`, `settings.c`, the log | everyone |
| `guest` | the translated program: its memory, threads and contexts, calls in and out, setjmp, supervisor calls, relocation, floating-point mode | `runtime/hos_*.c`, `code_ptrs.c`, `cxx_throw.c`, `hrhost/guest_call.h`, `twin*` | `nn`, `engine`, `game`, `ounce` |
| `vk` | the renderer: the only code that calls Vulkan | `renderer/` | `nn::gfx`; `ounce` for upscaling and captures |
| `nn::*` | the SDK: `os`, `fs`, `vi`, `hid`, `audio`, `codec`, `oe`, `account`, ... beside `gfx`, `g3d`, `vfx` | `runtime/nn_*.c` | the engine, and the game through `GUEST_REPLACE` |
| `sead`, `agl`, `gsys`, `tera`, `ui2d`, `engine` | the engine | the engine patches of `games/oot/patches`, `hrhost/` | `game` |
| `game` | what is Ocarina of Time's alone | the other patches | `ounce` |
| `ounce` | what neither console nor game has: boot, scenarios, bench, mods, probes, state snapshots | `hos_main.c`, `scenario.c`, `bench.c`, `mods.c`, the `diag_*` patches | |

- **`vk` takes `nn::gfx`'s plain types** (enums, state structs, the list's type) from headers that hold no code. It calls no
  function of `nn::gfx`. It gets its surface, settings, log and files from `host`.
- **A lower part that must tell a higher one something** (a present happened, the window was resized) has a function
  pointer that the higher part sets at boot. No weak symbols, no `extern` prototypes in a `.cpp`.
- **`host` and `vk` know nothing of the guest:** no guest context and no game address. So they build and test alone.
- **`host` is an archive of its own, on Windows too.** The rest of libs is not built there (`meson.build`, `libs/meson.build`:
  the futexes of `libs/src/os` are Linux's), and the renderer, which is, needs `host`.
- **The futex words are `host`'s.** `host` has the futex and the locks made of it. `nn::os` keeps the SDK's layouts and calls
  the same futex: one implementation of the wait, not of the objects. Otherwise the bottom would call the SDK.
- **`host/media` calls no renderer.** The window's thread starts the renderer, tells it a new size and hands it the events of
  the overlay's panel. It does so through a table of functions that boot fills before the window opens
  (`host::media::WindowClient`). Without the table's functions the window still opens, so a test needs no renderer.
- **The settings are two parts.** The store is `host`'s: it parses, keeps and writes back values by typed key, and knows no key
  itself. The table of keys (`libs/include/ounce/ounce_Settings.h`, which names Ocarina of Time's) is `ounce`'s, and boot
  registers it with the store (`ounce_SettingKeys.h` has the typed keys). A typed key holds an index, so a read is one load and no search by name.
- **C reaches `host` by one header,** `libs/include/host/os.h`, which shrinks as its callers become C++ and goes with step 7.
- **A new archive is a row of `link_archives`** (`ounce/builder/src/commands.rs`): the build links that list and a release
  ships it.
- The renderer keeps its own compiler flags (the shader translator throws exceptions; the rest of libs has none).

## Rules

1. **Move, then convert.** A file's move is a commit without another change, so that git follows it.
2. **C++, not C that compiles as C++.** Classes for what has a state, `enum class`, references and typed pointers instead of
   `void *` and `uint64_t`, `nn::` types and signatures for the SDK's functions, locks held by scope. No class hierarchy
   where there is one implementation.
3. **One implementation.** libs has classes that `runtime` has as well: `nn::os`' mutexes, events and semaphores exist in
   both. Compare them, keep one, and prove that it serves the game's objects.
4. **Each C declaration has a typed form** ([boundary.md](boundary.md#the-sdks-functions-and-the-supervisor-calls)): `PATCH_FUNC` is
   `GUEST_REPLACE(label)`, `HLE(symbol)` is `GUEST_REPLACE_SDK()`, `PATCH_ANSWER` is `GUEST_ANSWER_SDK(value, "why")`, `SVC` is
   `GUEST_SVC(number)`. A `PATCH_FUNC_SYM` gets a label. An `HLE` that reads the guest's context (`x30` for a log line, `x29` for
   the frame chain) waits for `guest`'s way to it (step 4).
5. **`PATCH_AT` (a patch inside a function of the game) ends where libs owns the function.** Port the function, then the
   patch is a line of its code. One that stays has a reason, as a `GUEST_CALL` has.
6. **Not converted, because it goes:** `nvn_native.c`, `texwatch.c`, `tex_cpu.c`, `texdata.c`, `pools.c` (stages 3 to 6 of the
   Vulkan plan) and `nvdrv.c`, if nothing reaches the console's driver any more. What is left of them at the end is converted.
7. Assembly stays assembly (`hos_setjmp.c`'s, context switches), in a file of its own.

## Order

| Step | What | Needs |
|---|---|---|
| 1 | The build and the lifter's patch scan read `.cpp`; `patch.h` works in C++ (done) | |
| 2 | `host`: `runtime/os`, settings, log, `media` (done) | 1 |
| 3 | `vk`: `renderer/` moved as it was, to `libs/src/vk` and `libs/include/vk` (done); then its interface is typed with the stages | stage 3 landed |
| 4 | `guest`: memory, threads, calls; `hrhost/`'s boundary | 2 |
| 5 | `nn::*`: one part a commit | 4 |
| 6 | the patches, into `agl`, `gsys`, `ui2d`, `game`, `ounce` | 1; their functions ported |
| 7 | boot, scenarios, bench; `runtime/`, `renderer/`, `hrhost/` and `games/oot/patches/` are gone, `ounce lint` refuses a `.c` outside `third_party/` | all |

`ounce/tests/fixtures/*.c` test the C files: each follows its file, as a test of libs. `ounce/dump`'s and the builder's C shims
become C++ in step 7.

Each step lands by itself with the game playable, on Linux; the Windows files compile (`ounce` has no Windows run here).
