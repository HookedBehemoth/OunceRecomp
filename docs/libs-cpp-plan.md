# One C++ tree in libs: the plan

`renderer/`, `runtime/` and `games/oot/patches/` move into `libs/` as typed C++. No C of our own remains
(third-party code stays as it is). It runs beside [the Vulkan plan](libs-vulkan-plan.md).

Why: with typed calls the renderer needs libs' types and libs calls the renderer. The C interfaces between the four
folders (`hos.h`, `os.h`) lose the types between two pieces of our own code.

## Where things go

From the bottom up. **A part calls only parts above it in this table**, and the exceptions named here.

| Part | Holds | From | Called by |
|---|---|---|---|
| `host` | the PC: threads, files, clocks, memory mappings, settings, log, crash output; `host/media`: window, pads, sound (SDL) | `runtime/os`, `runtime/media`, `settings.c`, the log | everyone |
| `guest` | the translated program: its memory, threads and contexts, calls in and out, setjmp, supervisor calls, relocation, floating-point mode | `runtime/hos_*.c`, `code_ptrs.c`, `cxx_throw.c` | `nn`, `engine`, `game`, `ounce` |
| `vk` | the renderer: the only code that calls Vulkan | `renderer/` | `nn::gfx`; `ounce` for upscaling and captures |
| `nn::*` | the SDK: `os`, `fs`, `vi`, `hid`, `audio`, `codec`, `oe`, `account`, ... beside `gfx`, `g3d`, `vfx` | `runtime/nn_*.c` | the engine, and the game through `GUEST_REPLACE` |
| `sead`, `agl`, `gsys`, `tera`, `ui2d`, `engine` | the engine | the engine patches of `games/oot/patches` | `game` |
| `game` | what is Ocarina of Time's alone | the other patches | `ounce` |
| `ounce` | what neither console nor game has: boot, scenarios, bench, mods, probes, state snapshots, the twin and the coverage writer | `hos_main.c`, `scenario.c`, `bench.c`, `mods.c`, `statecmp.c` (done), the `diag_*` patches, `coverage.cpp` | |

- **`vk` takes `nn::gfx`'s plain types** (enums, state structs, the list's type) from headers that hold no code. It calls no
  function of `nn::gfx`. It gets its surface, settings, log and files from `host`.
- **A lower part that must tell a higher one something** (a present happened, the window was resized) has a function
  pointer that the higher part sets at boot. No weak symbols, no `extern` prototypes in a `.cpp`.
- **`host` and `vk` know nothing of the guest:** no guest context and no game address. So they build and test alone.
- **`host` is an archive of its own, on Windows too.** The rest of libs is not built there (`meson.build`, `libs/meson.build`:
  the futexes of `libs/src/os` are Linux's), and the renderer, which is, needs `host`.
- **`guest` is an archive of its own too, on `host` alone.** It takes headers without code from above it: the typed setting keys
  (`ounce_SettingKeys.h`) and the boundary's annotations (`engine_Boundary.h`). So a test runs it on a small image without the
  game (`libs/tests/test_guest.cpp`).
- **What the SDK offers over the guest is `nn::os`',** not `guest`'s: `CreateThread`, the heap, the fibers, the ticks. `guest` has
  the objects, `nn::os` the SDK's signatures and results.
- **The twin and the coverage writer are `ounce`'s,** not `guest`'s: they take `nn::gfx`'s hooks and NVN's procs.
- **What the lifted code calls by name** (`hos_sj_call`, `a64_fpcr_sync`, `hos_null_call`, ...) keeps its C symbol. The archive's
  strong `a64_cntpct_host` and `a64_on_trap` replace weak ones of `a64_rt.c`, which a link takes only from a member it needs
  anyway: each stands beside a function the lifted code calls.
- **C reaches `guest` by `libs/include/guest/hos_guest.h`,** which goes as `os.h` does.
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
4. **Each C declaration has a typed form** ([boundary.md](boundary.md#the-sdks-functions-and-the-supervisor-calls)): `HLE(symbol)` is `GUEST_REPLACE_SDK()`, `PATCH_ANSWER` is `GUEST_ANSWER_SDK(value, "why")`, `SVC` is
   `GUEST_SVC(number)`. An `HLE` that reads the caller's address takes a last
   parameter `guest::ReturnAddress` (`x30`), one that walks the frames `guest::CallFrames` (`x30` and `x29`).
5. **`PATCH_AT` (a patch inside a function of the game) ends where libs owns the function.** Port the function, then the
   patch is a line of its code. One that stays has a reason, as a `GUEST_CALL` has.
6. **Not converted, because it goes:** what a stage of the Vulkan plan removes. What is left of it at the end is converted.
7. Assembly stays assembly (`guest_Jump.*.S`, context switches), in a file of its own.

## The calls into the game that are left

The game's functions that libs still calls (`GUEST_CALL`), of 2026-12-26. Each goes unless a reason holds: it never runs
(shown in the image), it only reads an object libs has, or it rests on something libs cannot hold yet. Size is no reason.
All of them, with their addresses: the `guest_call` rows of `work/oot/boundary.tsv`.

- **In a frame:** at least every second frame of 200 in the middle of one run of `kokiri` or `hyrule_field`; in brackets
  the calls a frame of the area in each. **Not seen there** says no more than that: whether such a function ever runs is
  looked up when its area's turn comes.
- **Instructions:** the functions' own, without what they call.
- **What stands in the way** is judged from what each calls directly, not from a reading of its code.

| Area | Calls | In a frame (how often: kokiri; hyrule_field) | Seldom or loading | Not seen there | Instructions | What stands in the way |
|---|---|---|---|---|---|---|
| The actors' step | 12 | 7 | 1 | 4 | 5,019 | `game::CalcActorPost` (3,051 instructions) is the actor's own step: nothing. The part lists, the components, the bodies' velocities and the shadow's ray casts reach the physics and the sound, which libs does not hold |
| The placements' models | 6 | 1 | 5 | 0 | 1,833 | The queue and the effect links need the resources |
| The frame's passes | 58 | 0 (0; 0) | 10 | 48 | 5,870 | Nothing for those that draw. The emission's ray cast rests on the physics' queries |
| The pipeline's making | 44 | 1 (1; 9) | 30 | 13 | 6,197 | Nothing: they allocate, which libs can (below) |
| The frame loop and the system | 21 | 6 (6; 6) | 12 | 3 | 1,813 | `agl::HandleAppMessages` and the task manager start the game's own tasks |
| The memory | 17 | 1 (0; 3) | 15 | 1 | 2,972 | Nothing, but it comes after the groups that load ([below](#the-heaps)) |
| The resources | 30 | 5 (1; 12) | 16 | 9 | 7,904 | The loading threads' jobs run the game's own readers. `engine::res::Handle::GetResource` is called by other areas' ports too |
| The foliage's making | 15 | 0 (0; 0) | 11 | 4 | 1,768 | The resources |
| The terrain's streaming | 13 | 0 (0; 0) | 5 | 8 | 1,650 | Nothing was read yet; the three polish passes draw |
| Byml and parameters | 6 | 0 (0; 0) | 5 | 1 | 654 | Nothing: `agl_Parameter.h` reads byml already |
| Shader compiling | 2 | 0 (0; 0) | 0 | 2 | 62 | Nothing (the compiler library's entry points and a string) |
| The C++ library | 7 | 1 (5; 47) | 4 | 2 | 241 | The statics' guards and the atomics' waits are shared with the game's code |
| The SDK | 11 | 0 (0; 0) | 9 | 2 | 44 | They are the SDK's entry points, not the game's functions |
| The options' menu | 1 | 0 (0; 0) | 0 | 1 | 28 | The game's layout objects |
| **All** | **243** | **22** | **123** | **98** | | |

Those of a frame, the most frequent first:

- The placements' models: `game::PreActorSlotObserver::Add`, `game::PreActorBakes::Update`.
- The pipeline's making: `gsys::ModelGroup::AddNode`.
- The frame loop and the system: `agl::HandleAppMessages`, `agl::DisplayFrame::ProcCalc`, `agl::DisplayFrame::ProcReset`, `sead::TaskMgr::BeforeFrame`, `agl::DisplayFrame::RequestRefreshRate`, `engine::sead_method_tree_call`.
- The memory: `engine::res::MakeFrameHeap`.
- The resources: `engine::res::GetPackExtension`, `sead::GetZstdFrameHeader`, `engine::res::ResourceMgr::Update`, `sead::FileDevice::TryClose`, `sead::DecompressZstdFrames`.
- The C++ library: `engine::AtomicNotifyAll`.

The run's log counts them (`frame spine: call back`, `libs/src/guest/guest_CallCounts.cpp`).

### Whole functions that are written but not connected

The game runs its own; libs' waits for the functions it calls. In the order they are finished, the smallest gap first. Each
also has C++ virtual calls on objects of the game to convert (`ounce lint` counts them).

| Function | Address | Instructions | Missing | Of these |
|---|---|---|---|---|
| `gsys::WorldEnv::Update` | `803ce120` | 4,120 | 9 | the value sources (`CreateEnvValueSource`, `UpdateEnvValueSources`), `DemoPaletteSource::Load`, the default parameters |
| `gsys::RenderPipelineManager::BuildDrawQueues` | `800738e0` | 1,169 | 11 | `EnvObject`'s update and views, the frame job's listeners |
| `gsys::ApplySceneRenderingMode` | `80ea2840` | 237 | 11 | `RmParamSet`, `RmShadowBoxList`, the stage's parameters |
| `gsys::RenderPipeline::RunViewPhases` | `800766e0` | 281 | 16 | the view's update (`UpdateViewFlags`, `UpdateViewSlot`), `SunShadowModule::UpdateViewShadow`, the view items |
| `gsys::SunShadowModule::Init` | `809ccbc0` | 534 | 18 | the parts it makes (`ShadowMask`, `ScreenSpaceOcclusion`, the cascades), with the game's vtables |
| `gsys::WorldEnv::Apply` | `803da7d0` | 5,272 | 19 | the sky's model parts, the scene's exposure and ambient, `DofSettings` |
| `gsys::BakeStream::Update` | `8083fba0` | 1,771 | 24 | the bake files' queue, `ProbeStreamState`, `ProbeManager::LoadScene` |
| `gsys::UpdateSceneEnv` | `80494700` | 5,131 | 28 | `LocalShadowManager::Update`, the water, the fluid and the volume fog, the cube views |
| `gsys::RunSceneFrameJob` | `831f25a0` | 386 | 32 | the actors' attachments, the cube units, the physics' shapes |
| `gsys::RenderPipelineManager::RunCalcJobs` | `800998a0` | 1,969 | 72 | the models' cull and calculation (`ModelUnit`), the animations, the pipeline's effects |

### The heaps

libs allocates on the game's heaps by `sead::Heap`'s virtual functions, so a function that allocates can be ported now. The
heap classes come after the groups that load.

- **The code becomes libs', the memory and the layout stay.** The game has `isInside` inlined in its frees and its searches for
  a block's heap, which read the heap's start, size and direction, and links heaps and disposers into each other's lists by
  itself. So each method is replaced in place, and another allocator behind the same interface is not possible.
- **Order:** the base class (the lists, the disposers, the current heap, the search for a block's heap); the frame heap; the exp
  heap; `new` and `delete`; the create functions, the manager's start and the heap over `nn::mem::StandardAllocator`; then
  the rarer classes, if a run makes them.
- **Proof:** the emulator with random sequences of allocate, free, shrink and destroy, the memory compared after each. The
  twin cannot: other threads use the same heaps meanwhile.

## Order

| Step | What | Needs |
|---|---|---|
| 1 | The build and the lifter's patch scan read `.cpp`; `patch.h` works in C++ (done) | |
| 2 | `host`: `runtime/os`, settings, log, `media` (done) | 1 |
| 3 | `vk`: `renderer/` moved as it was, to `libs/src/vk` and `libs/include/vk` (done); then its interface is typed with the stages | stage 3 landed |
| 4 | `guest`: memory, threads, calls; the boundary (done) | 2 |
| 5 | `nn::*`: one part a commit | 4 |
| 6 | the patches, into `agl`, `gsys`, `ui2d`, `game`, `ounce` | 1; their functions ported |
| 7 | boot, scenarios, bench, mods, statecmp (done, before step 6: the patches reach them by the C functions of `hos.h`); `runtime/`, `renderer/` and `games/oot/patches/` are gone, `ounce lint` refuses a `.c` outside `third_party/` | all |

`ounce/tests/fixtures/*.c` test the C files: each follows its file, as a test of libs. `ounce/dump`'s and the builder's C shims
become C++ in step 7.

Each step lands by itself with the game playable, on Linux; the Windows files compile (`ounce` has no Windows run here).
