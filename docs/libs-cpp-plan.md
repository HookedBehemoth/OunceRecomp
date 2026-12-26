# One C++ tree in libs: the plan

`renderer/`, `runtime/`, `hrhost/` and `games/oot/patches/` move into `libs/` as typed C++. No C of our own remains
(third-party code stays as it is). It runs beside [the Vulkan plan](libs-vulkan-plan.md).

Why: with typed calls the renderer needs libs' types and libs calls the renderer. The C interfaces between the four
folders (`gpu_cmd_api.h`, `hr_host.h`, `hos.h`, `rx_nvn.h`) lose the types between two pieces of our own code.

## Where things go

From the bottom up. **A part calls only parts above it in this table**, and the exceptions named here.

| Part | Holds | From | Called by |
|---|---|---|---|
| `host` | the PC: threads, files, clocks, memory mappings, settings, log, crash output; `host/media`: window, pads, sound (SDL) | `runtime/os`, `runtime/media`, `settings.c`, the log | everyone |
| `guest` | the translated program: its memory, threads and contexts, calls in and out, setjmp, supervisor calls, relocation, floating-point mode | `runtime/hos_*.c`, `code_ptrs.c`, `cxx_throw.c`, `hrhost/guest_call.h` | `nn`, `engine`, `game`, `ounce` |
| `vk` | the renderer: the only code that calls Vulkan | `renderer/` | `nn::gfx`; `ounce` for upscaling and captures |
| `nn::*` | the SDK: `os`, `fs`, `vi`, `hid`, `audio`, `codec`, `oe`, `account`, ... beside `gfx`, `g3d`, `vfx` | `runtime/nn_*.c` | the engine, and the game through `GUEST_REPLACE` |
| `sead`, `agl`, `gsys`, `tera`, `ui2d`, `engine` | the engine | the engine patches of `games/oot/patches`, `hrhost/` | `game` |
| `game` | what is Ocarina of Time's alone | the other patches | `ounce` |
| `ounce` | what neither console nor game has: boot, scenarios, bench, mods, probes, state snapshots, the twin and the coverage writer | `hos_main.c`, `scenario.c`, `bench.c`, `mods.c`, `statecmp.c` (done), the `diag_*` patches, `hrhost/twin*`, `coverage.cpp` | |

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
4. **Each C declaration has a typed form** ([boundary.md](boundary.md#the-sdks-functions-and-the-supervisor-calls)): `PATCH_FUNC` is
   `GUEST_REPLACE(label)`, `HLE(symbol)` is `GUEST_REPLACE_SDK()`, `PATCH_ANSWER` is `GUEST_ANSWER_SDK(value, "why")`, `SVC` is
   `GUEST_SVC(number)`. A `PATCH_FUNC_SYM` gets a label, or is a
   `GUEST_REPLACE_SDK(symbol)` when it reads what the declaration has not. An `HLE` that reads the caller's address takes a last
   parameter `guest::ReturnAddress` (`x30`), one that walks the frames `guest::CallFrames` (`x30` and `x29`).
5. **`PATCH_AT` (a patch inside a function of the game) ends where libs owns the function.** Port the function, then the
   patch is a line of its code. One that stays has a reason, as a `GUEST_CALL` has.
6. **Not converted, because it goes:** `nvn_native.c`, `texwatch.c`, `tex_cpu.c`, `texdata.c` (stages 3 to 6 of the
   Vulkan plan). What is left of them at the end is converted.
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
| The actors' step | 35 | 13 (337; 187) | 6 | 16 | 14,527 | Nothing for most of it. `actor_post_calc` and `actor_model_state_update` are the actor's own step (3,051 and 6,482 instructions) and call virtual functions of game classes: those stay `GUEST_VIRTUAL` |
| The links between procs | 3 | 1 (21; 2) | 0 | 2 | 504 | Nothing |
| A shape's and a material's blocks | 5 | 3 (133; 394) | 1 | 1 | 377 | Nothing |
| The placements' models | 9 | 4 (24; 134) | 5 | 0 | 2,348 | The queue and the effect links need the memory and the resources |
| The frame's passes | 75 | 14 (29; 32) | 10 | 51 | 7,398 | Nothing for those that draw. The emission's ray cast rests on the physics' queries |
| The pipeline's making | 44 | 1 (1; 9) | 30 | 13 | 6,197 | The memory: nearly all of them allocate |
| The frame loop and the system | 21 | 6 (6; 6) | 12 | 3 | 1,813 | `frame_app_messages` and the task manager start the game's own tasks |
| The memory | 19 | 1 (0; 3) | 15 | 3 | 3,025 | Its state is the game's: both sides allocate from the same heaps, so a port replaces the heap classes (`GUEST_REPLACE`), not only the calls |
| The resources | 30 | 5 (1; 12) | 16 | 9 | 7,904 | The memory. The loading threads' jobs run the game's own readers |
| The foliage's making | 15 | 0 (0; 0) | 11 | 4 | 1,768 | The memory and the resources |
| The terrain's streaming | 13 | 0 (0; 0) | 5 | 8 | 1,650 | The memory. The three polish passes draw: nothing |
| Byml and parameters | 6 | 0 (0; 0) | 5 | 1 | 654 | Nothing: `agl_Parameter.h` reads byml already |
| Shader compiling | 2 | 0 (0; 0) | 0 | 2 | 62 | Nothing (the compiler library's entry points and a string) |
| The C++ library | 7 | 1 (5; 47) | 4 | 2 | 241 | The statics' guards and the atomics' waits are shared with the game's code |
| The SDK | 11 | 0 (0; 0) | 9 | 2 | 44 | They are the SDK's entry points, not the game's functions |
| The options' menu | 2 | 0 (0; 0) | 0 | 2 | 180 | The game's layout objects |
| **All** | **297** | **49** | **129** | **119** | | |

Those of a frame, the most frequent first:

- The actors' step: `actor_model_state_update`, `actor_post_calc`, `actor_model_unit_shown_locked`, `model_unit_list_append`, `actor_component200_calc`, `actor_model_fade_update_delegated`, `actor_component420_calc`, `actor_part_b_apply`, `actor_part_list_step_a`, `actor_part_list_step_b`, `actor_part_list_step_c`, `actor_part_list_step_d`, `actor_part_list_step_e`.
- The links between procs: `event_acquire_link`.
- A shape's and a material's blocks: `shape_model_skeleton_palette_write`, `shape_world_write_units`, `ubo_material_copy_write`.
- The placements' models: `vfx_elink_preactor_add`, `actor_preactor_bakes_update`, `actor_preactor_info_loaded`, `actor_preactor_type_model`.
- The frame's passes: `view_targets_free`, `sead_persp_proj_inline_a`, `profiler_begin`, `sky_bake_on_demand_gate`, `fluid_area_calc`, `layer_display_lists_end`, `pass_end_view_images`, `prepare_requests`, `probe_calc_stream_gate`, `vfx_view_has_method`, `view_targets_free_at_effects`, `layer_capture_begin`, `bake_light_lists`, `lens_flare_parameters`.
- The pipeline's making: `cull_group_node_add`.
- The frame loop and the system: `frame_app_messages`, `frame_proc_calc`, `frame_proc_reset`, `frame_task_mgr_pre`, `frame_variable_refresh`, `sead_method_tree_call`.
- The memory: `sead_frame_heap_create_b`.
- The resources: `resource_handle_extension_get`, `zstd_get_frame_header`, `resource_mgr_update`, `sead_file_device_try_close`, `zstd_decompress_multi_frame`.
- The C++ library: `std_cxx_atomic_notify_all`.

The run's log counts them (`frame spine: call back`, `libs/src/guest/guest_CallCounts.cpp`).

## Order

| Step | What | Needs |
|---|---|---|
| 1 | The build and the lifter's patch scan read `.cpp`; `patch.h` works in C++ (done) | |
| 2 | `host`: `runtime/os`, settings, log, `media` (done) | 1 |
| 3 | `vk`: `renderer/` moved as it was, to `libs/src/vk` and `libs/include/vk` (done); then its interface is typed with the stages | stage 3 landed |
| 4 | `guest`: memory, threads, calls; `hrhost/`'s boundary (done, but `hr_host.h`, which goes with the patches of step 6) | 2 |
| 5 | `nn::*`: one part a commit | 4 |
| 6 | the patches, into `agl`, `gsys`, `ui2d`, `game`, `ounce` | 1; their functions ported |
| 7 | boot, scenarios, bench, mods, statecmp (done, before step 6: the patches reach them by the C functions of `hos.h`); `runtime/`, `renderer/`, `hrhost/` and `games/oot/patches/` are gone, `ounce lint` refuses a `.c` outside `third_party/` | all |

`ounce/tests/fixtures/*.c` test the C files: each follows its file, as a test of libs. `ounce/dump`'s and the builder's C shims
become C++ in step 7.

Each step lands by itself with the game playable, on Linux; the Windows files compile (`ounce` has no Windows run here).
