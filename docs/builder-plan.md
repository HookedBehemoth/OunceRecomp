# The player builder

`ounce` (`ounce/builder`) turns a player's dump (a `.nup`, or an `exefs/` and `romfs/` folder) into a portable game folder.
The player's PC needs no Python and no compiler. How each step works is in the head comment of its source file; this page
has the parts that several files share, the decisions, and the measurements.

| Part | Where |
|---|---|
| Reading the dump | `ounce/dump` |
| Lift and compile in one process | `ounce/lift/src/pipeline.rs`, `ounce/builder/src/lift.rs`, `compile.rs` |
| The host's C, the link, the object cache, the memory gate | `host.rs`, `link.rs`, `cache.rs`, `gate.rs` in `ounce/builder/src` |
| Textures | `ounce/tex`; [the converters](direct/converters.md) |
| Shaders | `ounce/shaders`, `ounce/builder/src/shaders.rs` |
| FFmpeg, SDL, sysroot, static LLVM, release | `ffmpeg.rs`, `sdl.rs`, `sysroot.rs`, `static_llvm.rs`, `appdir.rs` |
| The window | `ounce/gui` |

## The steps and their time

The target is 15 minutes on a 16-thread PC. Measured on a Ryzen 7 5800X3D (16 threads, 32 GB):

| Step | Time |
|---|---|
| Read the dump | exefs under 1 s; romfs 30 s, on a thread during the lift |
| Lift and compile | 164 s, peak 6.4 GB |
| FFmpeg | 45 s, once |
| Host C, link, labels | 5 s |
| Textures | 258 s (fast, the default); 1055 s with `--quality high` |
| Shaders | pack 4 s; precompile about 165 s cold, 0.1 s when current |

A rebuild with nothing changed takes 8 to 10 s, most of it the lift.

## Facts to keep

- **The dump is never written to.** An incomplete dump (about 23.3 GB instead of 23.8 GB) has damaged `.zs` textures, and
  the game then leaves out walls and floors. The reader replaces each in the copy with a whole file of the same kind and
  says so: tell the player. The exefs must match `game.toml`'s identity. Nothing at run time reads the exefs.
- **ZBIC modules** (firmware 22 and later) become plain NSOs. The zstd of `third_party/zbic` is built twice, with its symbols
  local, so it never meets the `libzstd` that LLVM loads.
- **Memory, not cores, limits the compile.** The gate (`gate.rs`) starts a compiler only when its estimate fits. 8 GB of RAM
  without swap closed the game before the title.
- **Free space.** A build needs about 60 GB on the disk of the game folder. Measure that disk.
- **Hot and cold compiles never run at once:** LLVM's `-mllvm` options are globals of the process, so the builder compiles in
  phases. Hot partitions use `default<O2>`; the pipeline text that clang prints loses VectorCombine's early-folds-only setting.
- **Objects equal clang's.** `ounce tool compile-all ... --check` and `lift-compile --check` compare every partition's object with
  `opt | clang`'s; `ounce tool objeq` compares two. `host.rs` gives `-fstack-protector-strong` itself, because the
  distribution's clang turns it on by default.
- **Texture stores:** a frame's bytes depend on the zstd version. ASTC is always re-encoded, because desktop GPUs do not sample
  it. `ounce tool textures --compare <a> <b>` checks two stores.
- **A stopped build** is finished by running it again over the same folder: files are written beside and renamed, and the
  store's packs are written again. A second build in one folder must stop the first one first.
- **Errors:** name a failed compile by its first `error:` line, not by the end of the log.
- **Paths are UTF-8.** Files copied from a read-only install are made writable. Symbolic links inside the dump's folders are
  refused (`os::fs_links`).

## The game folder

`ounce build <game> --out <dir> --dump <file.nup|folder>` makes it (`ounce tool build` underneath; its usage is in `ounce help`):

| Path | What |
|---|---|
| the executable (game.toml's `exe`), `image.bin` | the game, with the renderer, `libs/` and `hrhost/` linked in, and its image |
| `romfs/` | the dump's romfs; texture files keep their headers, their texels are zeroed |
| `prepared/tex/`, `prepared/hollowed.txt` | the texture store, and the romfs files whose texels it holds |
| `shaders.pack`, `ounce_renderer_*.bin` and `.idx`, `ounce_renderer_shaders.stamp` | [shaders](#shaders) |
| `user/` | the saves; without this folder they are in `~/.local/share/ounce` |

- With no arguments the game takes everything from beside the executable. The build's own files go to `--obj`.
- **Zeroed texels.** The game reads a texture file's headers, and the back end takes the texels from the store. So the copy
  is zeroed and compressed again: for OoT 21,658 files (9.6 GB) become 10 MB, and the folder is about 30 GB. `TerrainArc/`
  stays whole, because the game reads its tiles at run time ([terrain tiles](direct/terrain-texels.md)). Never run
  `ounce tool textures` on a game folder's romfs: make a store from the dump.

## The build's LLVM

- Development: `cargo build --release -p ounce` links the system's LLVM 23 and uses its clang's resource headers.
- Release: `ounce tool static-llvm`, then `--features static-llvm,clang`. It uses `lib/clang/23` beside `bin/ounce`.
- The stripped builder with LLVM, lld and clang is 98 MB (34 MB in the AppImage's squashfs). The static LLVM compiles 28 %
  slower than the distribution's (215 s against 168 s). Link-time and profile-guided optimisation of it are not set up.

## The link

On Linux, `ounce build` links the renderer, `libs/` and `hrhost/` into the executable as static libraries
(`--static-lib`, `commands.rs` `renderer`). Linked as shared libraries instead (`--direct`, `--module`: Windows' DLL,
and the release's prebuilt files, `appdir.rs`), the renderer and the executable bind to each other before `main`: the
executable exports exactly the rows of `renderer/api/host_exports.h` (and, for the module, `link.rs`
`module_exports`), the renderer only its API (`renderer/meson/ounce_renderer.ver`). Every reference must resolve
(no `--allow-shlib-undefined`). `checks.rs` says the same before the compiles. The labels rename `f_<address>` to
`<label>.f_<address>` in the symbol table only.

## FFmpeg

The game links a small FFmpeg for its movies (`runtime/nn_video.c`, [the movie player](direct/movie-player.md)), so it needs no
system FFmpeg. The recipe, its pins and its result are in `ffmpeg.rs`. The movies are WebM with video only:

| Game | Movies | Codec |
|---|---|---|
| OoT | 26 | AV1 Main, 1920x1080, 8-bit 4:2:0 (dav1d) |
| DKB | 101 | VP9 profile 0, 8-bit 4:2:0 |
| MKW | 57 | VP9 profile 0, 8-bit 4:2:0 |

FFmpeg is LGPL 2.1 or later, dav1d BSD. Static linking meets the LGPL here, because the player's PC links the game from its
objects and can link another build of the libraries. A release ships the licenses and `ffmpeg.txt`.

## The sysroot

Every compile and link uses one sysroot (`sysroot.rs`: Ubuntu 22.04's glibc 2.35, pinned), on a developer's PC as on a
player's. So the game needs `libc.so.6` and `libm.so.6` alone, at `GLIBC_2.35`. `ounce tool portable <file>...` checks a program:
it fails on any other library, a newer glibc, or a C++ library linked dynamically. The C objects' cache keys and FFmpeg's
recipe name the sysroot.

## The release

`ounce tool appdir <dir>` makes `OunceRecomp-x86_64.AppImage` (`appdir.rs` lists its contents and steps). It runs on x86-64
Linux with glibc 2.35 or later and AVX2 (x86-64-v3). It needs meson, ninja, cargo, clang, lld, curl, tar and mksquashfs to make.

- No game data is in it. Vulkan is the system's loader. SDL is the release's own (`sdl.rs`), put beside the game.
- With an `ounce` command as its first argument, the AppImage is the command line.
- Without `.git`, a build's own files go to `~/.cache/ounce/work/<game>/`.

## Button prompts

Parked. No build makes the button prompts of other controllers. `tools/prompts/prompt_assets.py --romfs <romfs> --out
<game>/prompts` makes them for OoT by hand (packages: `tools/prompts/prompt_requirements.txt`); DKB has none. Without that
folder the game shows the Switch's icons. A port into `ounce` was put off because it is not small:

1. **The font** (`External.*.bfotf`: OpenType CFF behind an XOR key, zstd with the game's dictionary) gets one glyph per pad
   input, a Kenney glyph scaled into the game glyph's box, and a new format 4 cmap with one segment per Switch button, which
   `prompts.c` points at the bound input. It needs a small CFF rewriter (about 400 lines) with fontTools' rounding.
   write-fonts does not write CFF.
2. **The layouts:** `Common.blarc` decompressed, `ring.bin` and `<face>/hint.bin`. Byte parsing only.
3. **The size table** `rsizetable.zs`, with the font's entry raised to the largest face's.

The Kenney fonts (`third_party/kenney_input`, CC0) may ship. The textures that the tool also writes (`Common.bntx`,
`<face>/textures.bin`) are not used: the back end takes texels from the store, by the BNTX's name, descriptor and place, so a
patched file gets the store's icons. To show them, each face's images must become extra store records, and the renderer must
choose the record by the controls.

## The window

`ounce-gui` picks the dump and the game folder, runs `probe` at its start and `dump --check` on the dump, then `build
--dump --progress`, each as a child process, so a step that crashes never takes the window down. It runs `ounce` from
beside itself or `ounce/target/release`.

- The game is the dump's: `dump --check` checks the exefs against every game under the sources' `games/` and names
  the one it is (`@@game`).
- The probe's verdict decides whether Build is offered.
- A PC whose GPU the back end does not start on (no Vulkan loader, no GPU of Vulkan 1.3: a container) is offered no
  Build. A build there from the command line makes the shader pack without the precompile (`@@shaders skipped
  <why>`), and the game makes its programs while it plays.
- Play runs `ounce run <game> --build <folder>`: a window run of the folder, with its romfs, its `user/` saves and
  its `ounce_options.ini`. Open folder is offered when `xdg-open` is on the `PATH`.
It is built on its own, `cargo build --profile gui -p ounce-gui`, without LTO (34 s cold, 7.0 MB); the
workspace's default members leave it out. eframe has only glow, X11 and its default fonts (Wayland desktops run it
through XWayland; the `wayland` feature adds 7 s and 1.4 MB). The file dialogs are rfd's desktop portal over a
`dlopen`ed libdbus, with zenity as the fallback; the path fields take a typed path too.

The lines it reads, one per line on standard output:

| Line | When |
|---|---|
| `@@dump <what>`, `@@game <name>`, `@@identity <pass\|fail> <build id or why>` | `dump --check` |
| `@@probe <key> <state> <value>`, `@@probe verdict <pass\|fail> <keys>` | `probe` |
| `@@stages <key>...` | `build --progress`: the steps this build runs, of `dump host lift link romfs textures shaders` |
| `@@stage <key> <what>` | a step begins; `@@stage done <folder>` ends a build |
| `@@plan <modules> <modules>`, `@@file <name> <seconds> <new\|cached>`, `@@eta <seconds>` | the lift's compiles, the estimate from the last build's seconds (`seconds.txt` in the cache) |
| `@@tex <files done> <files> <bytes done> <bytes> <path>` | the texture step, at most four a second |
| `@@shaders pack <files done> <files>`, `@@shaders <done> <programs> <translated> <kept> <failed>` | the shader step: the pack, then the game's precompile, four a second |
| `@@shaders skipped <why>` | no precompile: the back end does not start on this PC |
| `@@error <message>` | the build failed (the message on one line; the log has the rest) |

## Shaders

The last step of a build makes the shaders, so the first start finds them ready.

1. **The pack** (`ounce/shaders`): `shaders.pack`, every program the game can draw with. It depends on the romfs alone (OoT:
   38,743 programs, 512 MB, 8 s) and is made again when its inputs change (`shaders.pack.key`). `shaders.pack.origins` names each
   code's archive and file. `game.toml`'s `[assets].shaders_left_out` leaves out archives that the patches make unreachable.
   An entry that covers no program stops the build. OoT leaves out NDVE (the movies' network; `hrhost/game_movie.h` passes no resource)
   and two of three NDSR networks (`ndsr.c` builds only `agl_ndsr_vr_light.pck`). A game that still sets a left-out code logs an
   error and raises a strict event.
2. **The precompile:** the game run with `--precompile`. It makes each program as its first draw into float targets or its
   first dispatch would (`shader_precompile`, `compute_precompile`). Compute goes first, because the networks take RADV minutes.

It depends on the GPU and driver, so it runs on the PC that plays. At each start the renderer compares
`ounce_renderer_shaders.stamp` with the translator, the device and the driver (`shaderBinaryUUID`). When they differ, it makes the
pack's programs again in the background while the game plays. The caches hold interfaces and keys, no SPIR-V.

OoT (RX 6950 XT, RADV): about 165 s cold, of which translation is 20 s. Leaving out the networks took it from 274 s. The caches
are 89 MB of programs, 4 MB of compute programs and 385 MB of driver binaries. A Kokiri start then translates 27 graphics
variants (other colour target types) and no compute program.

## The device check

`ounce probe` checks the GPU the back end would pick (the first discrete GPU with Vulkan 1.3, else the first GPU
with 1.3), with libvulkan loaded at run time and no Vulkan crate. It prints one line per item, `@@probe <key>
<pass|fail|warn|info> <value>`, and last `@@probe verdict <pass|fail> <failed keys>`; it exits 1 when an item fails.

An item should fail only when the back end does not start without it, and warn when the back end starts without it.

| Key | Fails | Warns | The back end without it |
|---|---|---|---|
| `loader`, `api` | under Vulkan 1.3 | | does not start |
| `swapchain` | missing | | does not start |
| `core_features` | no dynamic rendering, synchronization2, timeline semaphores or buffer device addresses | | does not start |
| `graphics_queue` | no family with graphics and compute | | does not start |
| `shader_object`, `robustness2`, `extended_dynamic_state3` and their `_feature(s)` | missing | | does not start |
| `descriptor_indexing` | no runtime descriptor arrays, non-uniform image indexing, update after bind for images, or 64-bit integers | | does not start |
| `descriptor_limits` | update-after-bind limits below the pools' set: 65,536 sampled and 65,536 storage images per view type (7 types), 8,192 samplers | | does not start |
| `push_constants` | under 144 bytes | | does not start |
| `rebar` | no `DEVICE_LOCAL \| HOST_VISIBLE \| HOST_COHERENT` memory in a heap of 1 GB or more (Resizable BAR off; a UMA GPU passes) | | stops at its first memory pool, naming the GPU and the firmware setting |
| `maintenance7` | | missing | starts; the game's command jobs are not executed |
| `sparse_residency` | | no sparse buffers | starts; shader reads outside the game's GPU pools are not zero |
| `sdl` | | no SDL of the release's, and neither SDL3 nor SDL2 loads (a developer's PC) | the game runs without a window, sound or controllers |
| `vram` | | under 10 GB; under 8 GB the textures may not fit | starts |

`gpu`, `device` and `driver` lines name the GPU and its driver; `gpu` warns when the GPU is not discrete.
