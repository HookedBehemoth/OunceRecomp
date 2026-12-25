# Settings

This page explains how the game's settings are given and kept, lists the ones you use most when you test and debug
the game, and describes the log format. The full list is the table in `libs/include/ounce/ounce_Settings.h`, and the game prints
it.

## How settings are given

Every setting is a typed key in one table (`libs/include/ounce/ounce_Settings.h`): a bool, an int, a float, an enum (one of named
choices) or a string, with its default and its range or choices. `libs/src/host/host_Settings.cpp` is their one reader and writer, which knows none of them;
the runtime, the renderer and the game patches ask it through `setting_bool`, `setting_int` and their siblings, and
nothing reads the environment for a setting.

- **User settings** are kept in the options file: `ounce_options.ini` beside the game, or the file that `--options
  <file>` names. A line is `<key>=<value>`, and an enum takes its choice's name or number. The game's Options screen
  shows some of them (OoT's Frame Rate row) and writes a change back into the file, with the file's other lines kept.
- **Dev settings** are given on the command line only, as `--set <key>=<value>`, and never kept. `--set` also sets a
  user setting for one run without writing it.

A value the setting does not take stops the start when it comes from `--set`, and is reported and left out when it
comes from the file. The log's first lines name every setting that is not at its default, and where it came from.

To list every setting, its value now, its default and what it does, run the game with `--list-settings`:

```sh
"work/oot/game/Ocarina of Time" --list-settings
```

`ounce run` and `ounce test` pass `--set <key>=<value>` through. A headless run, a test and a replay get an options
file of their own in the run folder, so they never change yours; a window run uses the game folder's.

## Common settings

| Setting | What it does |
|---|---|
| `frame_rate=<30, 60, 120, vsync>` | The frame-rate cap (user setting, the Options screen's Frame Rate row, live). `vsync`: the display's refresh rate, presented in step with it. Above 60 the game is told the display has a variable refresh |
| `render_scale=<50%..200%>` | The 3D's resolution against the output (user setting, the Render Resolution row). Below 100% the upscaler takes it up; above 100% and above the value at the start it applies at the next start, as the render-target pool is sized then |
| `upscaler=<game, bilinear, catmull-rom>` | What takes the 3D to the output (user setting, the Upscaler row, live). The game's network only up to 100%: the row offers it only then |
| `shadow_resolution=<50%, 100%, 200%, 400%>` | The sun's and moon's shadow resolution against the game's (user setting, the Shadow Resolution row). Live up to the value at the start; above it at the next start, as the render-target pool grows with it |
| `local_shadow_resolution=<50%, 100%, 200%, 400%>` | The shadow resolution of lamps and torches, at most 4096 a side (user setting, the Light Shadow Resolution row); as `shadow_resolution` |
| `anisotropic_filtering=<game, 2x, 4x, 8x, 16x>` | The least anisotropic filtering of mip-mapped textures (user setting, live) |
| `texture_lod_bias=<-1, -0.5, 0, +0.5, +1>` | Added to mip-mapped textures' level of detail; below 0 sharper (user setting, the Texture Sharpness row, live) |
| `bloom=<0, 1>`, `depth_of_field=<0, 1>` | The game's bloom and depth of field (user settings, live) |
| `field_of_view=<80%..140%>` | The main camera's view against the game's (user setting, live) |
| `output_res=<choice>` | A fixed output resolution (user setting, at the next start); without one the frame follows the window |
| `headless=1` | No window: the renderer draws offscreen |
| `window_size=<w>x<h>` | The window's size (by default 720 high at the monitor's shape), or the headless image's (by default 1920x1080). The game's frame follows the window's pixels |
| `audio=0` | Opens no sound device |
| `aspect=<ratio>` | A fixed picture shape instead of the window's; wider than 16:9 the HUD, menus and movies keep the middle 16:9 |
| `fs.overlay=<folder>` | Patched game files read before the RomFS (a chiseled boot) |
| `trace=1` | Logs every Horizon call |
| `bench=<frames>[,<ready frames>[,<GPU frames>[,noplay]]]` | A benchmark run (`ounce run --bench` sets it). `<GPU frames>`: the GPU timed by pass over the first measured frames (`passtime.csv`); `noplay`: ready without the player in play (`ounce profile` sets both) |
| `shots=<dir>`, `shot_every=<n>` | Saves a PNG of the presented frame every `n` presents, in the frame's shape with a long side of 1280 |
| `shots_from=start\|in_play\|scenario` | With shots: count their presents from the first present (`start`), from the first after the game's patches report Link in play (`in_play`, OoT), or from the first after the scenario's `anchor` command (`scenario`); none taken before it: a smoke test's `anchor = "in_play"` or `"scenario"` sets it |
| `flicker_from=<present>`, `flicker_presents=<n>` | With shots: a brightness map of each of the `n` (default 600) presents from that one, in the shots folder's `flicker.txt`, for the smoke test's flicker check |
| `pacing=on\|off\|settled` | Frames held to the display's rate (`on`), presented as fast as they come (`off`), or held only while the scene is not settled: Link not in play, a load, texture, shader, file or resource work (`settled`: a smoke test that ends on presents sets it) |
| `stop_at=<present>` | The game stops before the frame after that present, logs `stop_at: present <n> reached`, and waits for the run to end it (a smoke test's last present) |
| `stop_anchor=<n>`, `stop_scenario=<n>` | With `stop_at`: not before `n` presents after the shots' anchor (`shots_from`: the present after Link is first in play, or after the scenario's `anchor`), or after the scenario's end |

## Drive the game with scripted input

| Setting | What it does |
|---|---|
| `input.script=<presses>` | Presses timed from the game's first controller read |
| `input.live=<file>` | Reads lines of presses that a test appends, every 30 ms |
| `input.scenario=<file>` | A scenario: what the player does and what must hold, in presents; it alone drives the game ([Drive a scene with a scenario](testing.md#drive-a-scene-with-a-scenario)) |
| `game.hour=<H>[:MM]` | OoT: the time of day, set once the player is first in play (a new game without its intro is at night) |
| `input.exclusive=1` | The script alone drives the game until 5 s after its last press; without it your devices add to the script |
| `input.frame_clock=<off, presents, game>` | The script's time: the wall clock, 60 presents a second, or the game's clock |
| `input.record=<dir>`, `input.replay=<dir>/input.rec` | Records or replays a session ([Test in the game](testing.md#record-and-replay-a-session)) |
| `input.fixed_step=<fps>` | Game time steps 1/fps s a frame instead of following the clock (on while recording; a replay takes it from its recording) |

A press is `<seconds>:<button>[+<button>...][/<ms>]`, and presses are separated by commas, for example
`2:A,5.5:LUP/1500,9:ZL+R`. The buttons are `A B X Y L R ZL ZR PLUS MINUS LS RS LEFT UP RIGHT DOWN`, and the sticks
pushed to their edge are `LUP LDOWN LLEFT LRIGHT RUP RDOWN RLEFT RRIGHT`; `GYL GYR GYU GYD` turn a synthetic gyroscope. A press lasts 200 ms unless `/<ms>` says
otherwise. Names are case-sensitive.

Scripted input reaches the game even when its window is not in front; a log line saying so does not mean the presses
were lost. The game must still be in a state that reads the controller.

## Turn on debug aids

The `debug.*` settings turn on debug aids of the renderer, the host and the game patches. Each costs a load and a
branch while off. These are the ones you reach for first:

| Setting | What it does |
|---|---|
| `debug.validation=1` | The Khronos validation layer, with synchronization validation |
| `debug.fault=1` | A lost device writes down which GPU addresses were bound and unbound (`gpu_fault_ring.tsv`); `debug.faultat=<address>` is looked up as well |
| `debug.strict=<present>` | Any validation warning or error from that present on ends the run |
| `debug.logall=1`, `debug.log<part>=1` | Brings back the detailed per-block log lines (`logmesh`, `logpass`, `logdraw`, `loglists`, `logcompute`, `logpatch`, `lognvn`, `logvi`); `logpatch` also logs the frame spine's patches every 100th call (by default only the first) |
| `debug.dump=<present>[+<frames>]` | Saves every pass's targets of the frame after that present as PNGs |
| `debug.dlist=<present>[+<frames>]`, `@<k>[+<frames>]` | Every NVN command of those frames (`@k`: from k presents after the shots' anchor), with its state and its issuer, into `dlist/<present>.txt`; read with `ounce dlist show\|find\|diff` ([dlist.md](dlist.md)) |
| `debug.dlist_view=<present>[+<k>][x<n>]`, `debug.dlist_step=<pick>`, `debug.dlist_mute=<list>`, `debug.dlist_hl=<pick>`, `debug.dlist_target=<target>`, `debug.dlist_follow=1`, `debug.dlist_diff=1\|before`, `debug.dlist_show=<scaling>`, `debug.dlist_pixel=<x>,<y>` | The display-list viewer: that frame held and drawn again each present, stepped to a command (showing its target), with draws muted or one highlighted in magenta, under its panel; the panel's view shows a target pinned or the one the step writes, scaled, before the step's command or what it changed, and finds a pixel's last writer; x<n> closes it after n presents; F9 in a window ([dlist.md](dlist.md#the-viewer-renderervk_dlviewcpp)) |
| `hr.compare=<present>`, `hr.compare_every=<N>` | The frame comparison: the selected pass targets of the frame after that present (and every N presents after it), copied in their own format, hashed (XXH64) and logged (`libs/src/vk/vk_fence.h`) |
| `debug.frames=1`, `debug.gputime=1` | `frames.csv`: a row per present, with the GPU's busy and idle time |
| `debug.marks=1` | GPU breadcrumbs for a lost device: the unfinished draws are logged |
| `debug.crash=<kind>@<present>` | A crash on purpose at that present, to check the crash report and the verdict: `segv` (a write to an unmapped address), `abort` (abort() with nothing said), `fatal` (a FATAL: error), `threads` (four threads fault at once: one report) |
| `debug.resize=<w>x<h>@<present>[+...]` | Resizes the window (or the headless image) at that present, as a drag would |
| `debug.noassets=1` | Turns off the prepared-asset patches, for a before-and-after comparison |
| `debug.texdumpprog=<hex key>[@<present>],...` | With `debug.texdump`: the textures and images of each program's first dispatch at or after that present (default the texdump's), copied before the dispatch (for example a simulation's state at the frame's start) |
| `debug.rand=game\|actor` | OoT, test-only: the global `sead::Random`'s draws in an actor's update from the actor's own generator, seeded for each call from its id (its placement's Hash, or its name and rank), the game frame counted from the anchor (with a scenario's `freeze early`, from Link's first update in play) and `debug.seed` (`games/oot/patches/rand_streams.c`, a `PATCH_REDIRECT`; docs/dlist.md "From run to run"); and `nn::vfx`'s seeds of an emitter set and of its emitters' system randomness from the set's name and rank (`ounce::StableVfxSetSeed`) |
| `debug.freeze_exposure=<A>,<B>` | OoT, test-only: the eye adaptation's two averages while a scenario's `freeze` holds them, 1,1 without it. The log gives the game's own at the freeze ("freeze: the eye adaptation's average"): a scene that the held values leave far too bright or dark takes values near those |
| `debug.still_env=1` | OoT, test-only: the mist (the volume fog's noise) stands still and is still drawn: where it is follows the time since the load, which differs from run to run (`WorldEnv::SetVolumeFogNoise`; `games/oot/deviations.tsv`, still-env) |
| `debug.seed=<u32>` | OoT: a deterministic run for captures: the boot tick, the fluid's phase draws and the Vfx3 seeds from the value, each eset, emitter and fluid creation logged with its present (`games/oot/patches/determinism.c`) |
| `debug.twin=<label>[,<label>...][@<samples>]` | A twin build (`ounce build oot --twin`): at sampled calls of those replaced functions, the game's body and libs' port run from the same state and what they wrote is compared, `twin:` lines in the log ([Twin runs](twin.md)). A label ending in `*` is a prefix; `samples` per function, default 6 |
| `debug.poolnoreuse=1`, `debug.poolpoison=1` | A finalized host-cached or mapped pool's memory never reused, or poisoned and checked at reuse (`POISON` lines) |

The `log.*` settings each turn on one subsystem's log lines (`log.fps`, `log.fs`, `log.sleep` and the others).

## Read the log

Every line of `ounce_log.txt` (or a test run's `log.txt`) starts with `[hos <seconds> p<present> <thread>]`.
`log.time=0` leaves out the time and present. A line longer than 4 KB ends in `~`.

- The first line names the build as `<version> (source <hash>)`. The hash is a fingerprint of `runtime/`, `libs/src/vk/` and
  `games/`, so it tells apart two builds of one commit. The lines after it name the settings not at their default.
- `settings: <key> = <value>, kept in <file>` means the Options screen changed a user setting.
- `vk: <n> presents, <x> fps` gives the frame rate.
- `FATAL: the game threw a C++ exception of type <name> from <address>` means a throw stopped the game: the lifted code
  cannot unwind ([What the lifter emits](lifter-output.md#fibers-and-c-exceptions)).
- A line naming an unimplemented import or NVN proc means the game called something the host lacks
  ([Write a patch](patches.md#calls-that-stop-the-game)).
- `ring owner: ring N pushed by <A> and <B>` means a second thread wrote one of the game's per-core rings, which the
  game updates without a lock. It is an assertion that the host's threading keeps the game's assumption.
