# The player builder

This page is the plan for the player's build in `ounce` (`ounce/builder`, in the `ounce` cargo workspace with the lifter): one
Rust executable that turns a player's dump (a `.nup`, or an `exefs/` and `romfs/` folder) into a portable game folder,
with no Python and no compiler on the player's PC. Read it before you work on the builder; [builder notes](builder-notes.md) has the facts earlier builders learned.

## What ships

`OunceRecomp-x86_64.AppImage`, made by `ounce tool appdir` ([the release](#the-release)). The player double-clicks
it, picks the dump and the game folder, and builds; nothing else is installed. It runs on any x86-64 Linux with
glibc 2.35 or later (Ubuntu 22.04, Debian 12, Fedora 36 and newer) and a CPU with AVX2 (x86-64-v3, which everything is
built for).

The AppImage's layout is the one `ounce` looks for:

- `AppRun`, which is `usr/bin/ounce-gui` ([the window](#the-window)); with an `ounce` command as its first argument
  (`probe`, `build`, `dump` and so on) it runs `usr/bin/ounce` instead, so the AppImage is the command line too.
- `usr/bin/ounce`: the builder with LLVM, clang and lld linked statically; `usr/lib/clang/23/include`, clang's
  resource headers, where `ounce` looks beside itself.
- `usr/share/ounce/`: the sources a build reads (`games/`, `runtime/`, `renderer/api/`, `third_party/opus`,
  `third_party/a64-kit`, `third_party/zstd`, `ounce/lift/data`), found as the checkout is (`games/` and
  `runtime/sources.txt`), `VERSION` with the release name, and `prebuilt/`: `ounce_renderer.so`, which `ounce build`
  takes instead of building the renderer with Meson, `ffmpeg/`, the FFmpeg the game links ([FFmpeg](#ffmpeg)), and
  `sysroot/`, what every compile and link is made against ([the sysroot](#the-sysroot)), and `sdl/`, the game's SDL.
- Without `.git` in it, a build's own files (objects, the log) go to `~/.cache/ounce/work/<game>/`, not into the
  read-only image.

No game data is in it. Vulkan is the system's loader (`libvulkan.so.1`), loaded at run time. SDL is the release's
own: `prebuilt/sdl/libSDL3.so.0`, which `ounce build` puts beside the game, where the game loads it before the
system's ([SDL](#sdl)). The button prompts of other
controllers are not made by any build ([button prompts](#button-prompts)).

## The steps and their budget

The target is 15 minutes on a 16-thread PC. Measured on a Ryzen 7 5800X3D (16 threads, 32 GB):

| Step | What | Time |
|---|---|---|
| Read the dump | `.nup` or folder (`ounce/dump`); the exefs into memory first, then the romfs into the game folder on a thread while the lift runs | exefs under 1 s; romfs 30 s (folder) |
| Lift and compile | `ounce-lift` as a library (`ounce/lift/src/pipeline.rs`), each partition and generated module compiled as it is made (`ounce/builder/src/lift.rs`), byte for byte the objects of `opt \| clang` with the same flags | 164 s at 16 jobs |
| FFmpeg | the movies' decoders, built from source once per recipe and kept in the cache ([FFmpeg](#ffmpeg)) | 45 s once (with the download), then none |
| Host C | `runtime/*.c`, libopus and the runtime by clang in this process (`ounce/builder/src/host.rs`) | 4 s |
| Link | lld in this process (`ounce/builder/src/link.rs`), against the prebuilt host and the sysroot; then the labels | 1 s |
| Textures | `ounce/tex`: every BNTX texture deswizzled, ASTC re-encoded to BC7 and BC5, packed (`ounce tool textures`); the romfs copy's texture files written with their texels zeroed | 258 s (fast, the default); 1055 s with `--quality high` (16,000 CPU-s, 2.6 GB peak) |
| Shaders | the shader pack from the romfs (`ounce/shaders`), then the game's `--precompile`: the renderer translates and compiles every program into the folder's caches ([shaders](#shaders)) | pack 4 s; precompile about 165 s at 16 threads, cold (0.1 s when current) |

## The prepared assets

`ounce/tex` makes the store the direct back end maps (`prepared/tex`). [The converters](direct/converters.md) describes
it; `ounce/tex/src/store.rs` the format.

- `ounce tool textures <out>` writes a store; every build writes `<out>/prepared/tex` after the link (a
  developer's build only when its inputs changed, copied from another checkout's when one matches, the main checkout first).
- The game description's `[assets]` names what is the game's: the romfs file of its zstd dictionaries and the folders
  the texture step skips.
- The encoders are bc7enc_rdo's, built into the builder: bc7e (ISPC) for BC7, and for BC5 (the ASTC normal maps) an
  AVX2 search that gives rgbcx's blocks. The sources are `third_party/bc7enc_rdo`; ISPC, a tool, comes from
  the `PATH` or `ISPC`, and its version is part of the store's key (`OUNCE_BC7ENC` overrides the sources).
- zstd is `ounce/dump`'s (1.5.7, its symbols local). A frame's bytes depend on the zstd version, so a store made with
  another version differs in its packs but not in its content.
- Files are converted in parallel, largest first, each admitted by the memory gate; the textures, images and bands of
  block rows inside a file run on the same threads.
- The default settings (fast) are BC7 level 1, BC5 radius 1 and zstd 3, and a texture below 35 dB is encoded again
  at BC7 level 4 or radius 5; `--quality high` is BC7 level 4, radius 5 and zstd 19 (again at level 6 or radius 8),
  with packs smaller in four times the time.
- ASTC is always re-encoded: desktop GPUs do not sample it, so the builder does not look for a GPU that does. The records and frames depend on nothing but the settings and the romfs;
  where a frame lies in the packs follows the order files finish. `ounce tool textures --compare <a> <b>` checks
  two stores field by field and frame by frame.
- The index and every texture record are held until the end; files are written to the packs as they finish.

## The dump

`ounce/dump` reads a `.nup` package or a folder that holds `exefs/` and `romfs/`. The lift reads the exefs in memory;
the romfs is copied into the game folder. Nothing at run time reads the exefs: the game runs from `image.bin`, which
holds everything the lift took from it (the modules, and `main.npdm`'s program id, stack and priority).

- `ounce dump <file.nup|folder>` lists the titles; `--check [--game <dir>]` reads the exefs in memory and
  checks it against `game.toml`'s identity, as a build does first (`@@dump`, `@@identity` lines); `--verify` checks the package (its table of contents,
  every member's extent and SHA-256, the game's zstd header of each `.zs` file) without writing; `--extract <dir>`
  writes the newest title (`--title` picks another, `--only` one part).
- `ounce tool build <out> --dump <file.nup|folder>` reads the exefs into memory (its modules made whole and
  plain, as an extraction does), checks it against `game.toml`'s identity, and hands it to the lift; the romfs is
  copied into `<out>/romfs` on a thread while the host's C and the lift run.
- `--dump-dir <dir>` also writes the dump there whole (`exefs/`, `romfs/`), for the developer tools that read
  `work/dump`; the game folder's romfs is then copied from it.
- A folder's files are copied with `copy_file_range`: on a file system that shares extents (btrfs, XFS) the copy
  takes no space. When the folder is the output, nothing is copied.
- ZBIC modules (firmware 22 and later) are rewritten as plain NSOs. The decoder is `third_party/zbic`'s zstd, built
  twice (with and without ZBIC) with every symbol but the reader's own made local, so it never meets the `libzstd`
  that LLVM loads.
- An interrupted extraction resumes: a file already there with its size is kept. Paths that could leave the folder,
  links on the way and a temporary with other hard links are refused.

## The compile

- Cold partitions: clang 23's printed -O1 pipeline with `dse` after `memcpyopt` (`ounce/builder/data/pipeline_cold_O1.txt`),
  -O1 code generation, as `opt | clang`.
- Hot partitions: `default<O2>` with the SLP vectorizer, as clang -O2. The pipeline text clang prints cannot stand in
  for it: it loses VectorCombine's early-folds-only setting.
- `-rotation-max-header-size` is a global LLVM reads while LoopRotate runs: 0 for the hot partitions, 16 (the
  default) for the cold ones. The compile runs hot and cold partitions apart (a gate in `compile.rs`).
- The target machine has clang's options (PIC, function sections, addrsig); the module's name is `<stdin>`, so the
  object's file symbol is the one of IR piped to clang. `ounce tool compile-all <lift dir> <out> --check <obj
  dir>` compares every object (the partitions' and gen/'s) with the folder's.

## The lift in this process

- `ounce tool lift-compile <out> [--check <obj dir>]` runs the lift and hands every partition and generated
  module to the compile threads, so no IR is written to disk. With `--check`, every object is compared with
  the folder's.
- The lift hands the hot partitions over first and the builder holds the cold generated modules until they are out:
  hot and cold compiles never run at once (`compile.rs`'s gate), so the long hot compiles start first.
- A cold build peaks at 6.4 GB: the compiles (4.5 GB at 16 jobs) and the compressed IR waiting for them.

## The build

`ounce tool build <out> --direct <ounce_renderer.so> --ffmpeg <dir>` builds the game in one process: the host's C
(`runtime/*.c`, libopus and `rt64/a64_rt.c`, each with its flags and `-fstack-protector-strong`), the lift and its
compile, the link and the labels. `<out>` holds the game's executable (game.toml's `exe`, `Ocarina of Time`), `ounce_renderer.so` and `image.bin`, where the game
looks without an argument; `ounce run` takes the image from beside the executable. With `--dump`, `<out>` is a whole game folder (below).

- The version text (the release name and a fingerprint of the sources) is computed by the builder
  (`ounce tool version`); `--version` replaces it.
- `--gen <dir>` also writes the lift's files for the RE tools and diffout: `gen/*.ll`, `gen/functions.txt`,
  `lift_answers.ll` and `facts.tsv`.
- `--progress` prints the lines a front end reads ([the window](#the-window) lists them).
- Checks: the LLVM version the process runs; the patch declarations against the compiled host (`hos_patch`
  records); the back end's undefined symbols against the executable's exports.
- LLVM's `-mllvm` options are globals of the process, so the compiles run in phases: the host's C at LLVM's
  defaults, then the runtime at its two options, then the partitions at theirs.
- The lift hands every module over LZ4-compressed and ends within seconds; its state is freed before the compiles
  are done.
- Jobs: `-j`, else `OUNCE_JOBS`, else every CPU. A memory gate holds a compile back until the memory free (the
  smaller of MemAvailable and the room in a capped cgroup), less what compiles started in the last 3 s may still
  take, keeps its need and `OUNCE_MEM_RESERVE_GB` (1.5) free. A partition needs about eight times its IR (the
  largest, 42 MB of IR, peaks at 360 MB), a C file 300 MB. `OUNCE_MEM_GATE=0` turns it off.
- Objects are cached in the object cache (`~/.cache/ounce`). A module is found by its IR, recipe and the partitions' options; a C file by a manifest of the files
  its last compile read (clang's dependency list) and their contents; both keys name the LLVM version and the
  builder's recipes. Files no build used for `OUNCE_OBJCACHE_DAYS` (3) days are removed at the end of a build.
  A rebuild with nothing changed takes 8 to 10 s, most of it the lift.
- Every C compile and the link take `--sysroot` ([the sysroot](#the-sysroot)); `tool build --sysroot <dir>` names
  another one.

## Building the builder

- Development: `cargo build --release -p ounce` (the default `clang` feature) links the system's
  `libLLVM.so` and `libclang-cpp.so` of LLVM 23, and uses the system clang's resource headers.
- Shipping: `ounce tool static-llvm` builds a static LLVM, clang and lld of the pinned release for
  x86-64-v3 against the sysroot, and libc++ for the renderer; `ounce tool appdir` links them into `ounce`
  (`--features static-llvm,clang`, libstdc++ static). LTO is not set up: the archives would hold bitcode, and the Rust
  link would have to run LTO.
- clang's resource headers follow one rule for each kind of build. A release's `ounce` (static LLVM) always takes
  `<prefix>/lib/clang/23` beside `<prefix>/bin/ounce`. A development build always takes the system clang's folder,
  which `llvm-config --libdir` named when `ounce` was built. A build stops when its folder has no headers.

## The link

- The command line is the one clang's driver gives `ld.lld` for `clang --sysroot=<sysroot> -fuse-ld=lld`: a PIE
  against the sysroot's glibc with GCC 12's start and end files and `--gc-sections`. It links `ounce_renderer.so` as a
  needed library (`RUNPATH $ORIGIN`: found beside the executable), and exports exactly the functions the renderer calls
  in it, the rows of `renderer/api/host_exports.h`; the dynamic loader binds both directions before `main`. The renderer
  exports only its API (`mkwvk_*`, `gpu_*`: `renderer/meson/ounce_renderer.ver`). The renderer is built as the
  release's is, against the sysroot, libc++ (built once into the cache folder's `libcxx/`, `static_llvm::libcxx`) and
  the pinned Vulkan headers, so the link resolves every reference it makes, its calls into the executable and its
  versioned libc symbols, or fails (no `--allow-shlib-undefined`). `checks::renderer_symbols` says the same before the
  compiles, and the renderer's own build does with `-Dsysroot` (`renderer/meson/check_symbols.py`). Without git or
  CMake for libc++, the renderer falls back to the system's compiler libraries with a message, and the game links only
  if they need nothing newer than the sysroot's glibc.
- The link order (`hot_order.bin`) becomes lld's symbol-ordering file, `hot_order.txt` beside the executable.
- The labels rename `f_<address>` to `<label>.f_<address>` in the symbol table only.
- `ounce tool link <out> <objs.rsp> --order <hot_order.bin> --labels <labels.txt> -- <libs>` links a list of
  objects alone.

## FFmpeg

The game links a small FFmpeg statically for its movies (`runtime/nn_video.c`, [the movie player](direct/movie-player.md)),
so the executable needs no system FFmpeg. The games' movies are WebM files with video only:

| Game | Movies | Codec |
|---|---|---|
| OoT | 26 | AV1 Main, 1920x1080, 8-bit 4:2:0 |
| DKB | 101 | VP9 profile 0, 8-bit 4:2:0 |
| MKW | 57 | VP9 profile 0, 8-bit 4:2:0 |

The game's movie library reads the WebM file and hands the decoder one frame at a time, and the sound is a separate
stream, so FFmpeg needs no demuxer and no audio. It holds libavcodec with FFmpeg's VP9 decoder and dav1d for AV1
(FFmpeg's own AV1 decoder needs a hardware decoder), libswscale for the pictures read as RGBA, and libavutil: 10.7 MB
of archives, of which the link keeps 5.0 MB (swscale 1.9, avcodec 1.8, dav1d 1.1, avutil 0.2).

- `ounce tool ffmpeg [<dir>]` builds it: FFmpeg 9.0.2 and dav1d 1.5.4, pinned release tarballs fetched once and
  checked by SHA-256, unmodified, built by clang at the host C's target flags, static and PIC, with nothing
  detected from the system (`ounce/builder/src/ffmpeg.rs`). The result is `<dir>/<recipe>/` (headers, archives,
  licenses and `ffmpeg.txt`, the sources and configure lines); the default `<dir>` is the cache folder's `ffmpeg/`,
  shared by every checkout.
- `ounce build` takes `prebuilt/ffmpeg/` when the sources have one (a release: the recipe's folder, copied), else the
  cache's, which the first build makes.
- FFmpeg is LGPL 2.1 or later, dav1d BSD. Linking it statically meets the LGPL here because the player's PC links
  the game from its objects: another build of the libraries can be linked in the same way. A release ships the
  licenses and `ffmpeg.txt` with the folder.

## The sysroot

Every compile and link of a build is made against one sysroot, on a developer's PC as on a player's, so the game
needs glibc 2.35 and nothing newer whatever the building PC has: the game's executable needs `libc.so.6` and
`libm.so.6` alone, at `GLIBC_2.35` at the newest.

- `ounce tool sysroot [<dir>]` makes it from Ubuntu 22.04's packages of its release pocket, which the archive keeps:
  glibc 2.35 (`libc6`, `libc6-dev`), Linux 5.15's headers (`linux-libc-dev`), and GCC 12's start files, libgcc and
  libstdc++ (`libgcc-12-dev`, `libgcc-s1`, `libstdc++-12-dev`, `libstdc++6`). Each is pinned by its SHA-256 from the
  release's signed package index (`ounce/builder/src/sysroot.rs`), unpacked unmodified, with the documentation and the
  runtimes no build links left out and the absolute links made relative: 40 MB, in 2 s.
- The result is `<dir>/<recipe>/` with `sysroot.txt`, the packages and their hashes; the default `<dir>` is the cache
  folder's `sysroot/`. `ounce build` takes `prebuilt/sysroot` when the sources have one (a release, 18 MB without
  its C++ library), else the cache's, which the first build makes.
- The C objects' cache keys name the sysroot's recipe, and FFmpeg's recipe does too.
- The packages' glibc has security bugs fixed in later updates. They do not matter: the game is linked against it,
  and runs with the player's own glibc.
- `ounce tool portable <file>...` lists what a program needs: its libraries and glibc versions. It fails on a library
  other than glibc's and libgcc's, a glibc newer than 2.35, or a C++ library linked dynamically.

## The release

`ounce tool appdir <dir> [--llvm <static LLVM dir>]` makes the release in one step, after `ounce tool static-llvm`:

1. the sysroot, FFmpeg and SDL, from the cache;
2. the renderer with Meson against the sysroot, libc++ (the sysroot's libstdc++ is GCC 12's, which has no
   `<format>`) and the Vulkan headers 1.4.363, pinned by hash, all linked statically into `ounce_renderer.so`;
3. `ounce` (`--features static-llvm,clang`) and `ounce-gui`, with clang and lld as the linker against the sysroot,
   stripped, in `work/release/target`;
4. `tool portable` on the three;
5. the AppDir in `<dir>` (the layout above, a desktop file and an icon);
6. the AppImage: the AppDir as a zstd squashfs (`mksquashfs`) behind AppImage's type-2 runtime (release 20251108,
   pinned by hash), `OunceRecomp-x86_64.AppImage` beside `<dir>` (`--appimage <file>` names another).

It needs meson, ninja, cargo, clang, lld, curl, tar and mksquashfs.

## SDL

`ounce tool sdl [<dir>]` builds the SDL3 a release ships: SDL 3.4.20 (the version of the Windows build's), the
release tarball pinned by SHA-256, built unmodified by clang against the sysroot. SDL loads its back ends at run time
(X11, Wayland, PipeWire, PulseAudio, ALSA, udev, D-Bus), so it needs their headers to build, taken from the
building PC's `/usr/include` after the sysroot's, and none of their libraries: `libSDL3.so.0` needs `libc.so.6` and
`libm.so.6` alone. A function the sysroot's glibc lacks fails its link (`--no-undefined`). The result, 4.2 MB, is
`<dir>/<recipe>/` beside its zlib license; the default `<dir>` is the cache folder's `sdl/`. A developer's build
takes the system's SDL as before.

## Button prompts

Parked. The button prompts of other controllers are not made by any build. `tools/prompts/prompt_assets.py`, run by
hand into a game folder's `prompts/` ([builder notes](builder-notes.md)), makes them for OoT; DKB has none. Without
that folder the game shows its own icons, the Switch's, and nothing is missing. A port into `ounce` was looked at
and deferred because it is not small.

What a port needs (the parts the game shows):

1. The font. The game's icon font (`External.*.bfotf`: an OpenType CFF font behind an XOR key, zstd with the game's
   dictionary) gets one glyph per pad input, a Kenney glyph scaled into the game glyph's box, and a new format 4
   cmap with one segment for each Switch button, which `prompts.c` points at the bound pad input at run time. That
   needs a small CFF rewriter (charstrings, charset and strings appended), a Type 2 charstring reader and writer with
   fontTools' rounding and exact curve bounds, and the head, hhea, maxp and hmtx values fontTools recalculates: about
   400 lines. No crate is needed: write-fonts does not write CFF, and skrifa is heavy for a few glyphs.
2. The layouts. `Common.blarc` decompressed, `ring.bin` (the Talk ring's panes for each place) and
   `<face>/hint.bin` (the ocarina hint's x positions and each icon's extra width): byte parsing only.
3. The size table. `rsizetable.zs`, the game's resource size table with the font's entry raised to fit the largest
   face's font.

The zstd reading is `ounce-tex`'s dictionaries. The Kenney fonts (`third_party/kenney_input`, CC0) may ship in the
AppImage.

The textures (the ocarina's notes, the Talk ring's letters, the controller page) have no effect under the direct back
end, so the runtime no longer serves them. The tool still writes `Common.bntx` and `<face>/textures.bin`, but
nothing reads them. The back end takes a texture's texels from the texture store, matched by the BNTX's name,
descriptor and place in the file. A patched copy of the file keeps all three, so it gets the store's Switch icons.
Showing them would need a design of their own: each face's images for each Switch button on each pad input encoded
into the store as extra records (BC7 and BC4, by the store's encoders), and the renderer choosing the record by the
controls when the texture loads. No ASTC encoder, no patched file.

## The generated code

`ounce-lift` writes the runtime's tables, the image's description, the import stops and the NVN routes as IR
(`gen/*.ll`); the builder compiles them as it compiles `lift_answers`. Each object equals clang's object of the C these files replace in its loaded sections, symbols and
relocations (`ounce tool objeq <a.o> <b.o>`). The guest model's runtime (`rt64/a64_rt.c`) reads no dump: it is
built with the host.

## LLVM linked statically

`--features static-llvm` links LLVM and lld from a static build tree (`LLVM_STATIC_DIR`: Release, X86 only, clang
and lld projects, no tools); `--features clang` adds clang's libraries and `ounce tool compile-c`, a C file
compiled in this process. Its objects equal the system clang's for every host C file when
`-fstack-protector-strong` is given (the distribution's clang turns it on by default). Sizes of the stripped builder
(the lifter included):

| Builder | Raw | zstd -19 | xz -9 | squashfs (zstd 19) |
|---|---|---|---|---|
| LLVM and lld | 54.5 MB | 16.2 MB | 14.7 MB | 19.9 MB |
| LLVM, lld and clang | 98.1 MB | 27.2 MB | 24.4 MB | 33.7 MB |

The static build compiles the same objects (all 154, byte for byte) 28 % slower than the distribution's libLLVM
(CachyOS, built for x86-64-v3): 215 s against 168 s for the lift and compile. A shipped static LLVM wants the same
build: x86-64-v3, LTO and profile-guided optimisation.

The host's C needs 153 of clang's resource headers (3.3 MB, 0.2 MB compressed); the whole folder is 16.4 MB
(0.8 MB compressed).

## The game folder

`ounce tool build <out> --direct <ounce_renderer.so> --dump <file.nup|folder>` makes a folder that holds the
whole game:

| Path | What |
|---|---|
| the game's executable (game.toml's `exe`, `Ocarina of Time`), `ounce_renderer.so`, `image.bin` | the game, its renderer and its image |
| `romfs/` | the dump's romfs; its texture files hold their headers, their texels are zeroed |
| `prepared/tex/` | the texture store; `prepared/hollowed.txt` lists the romfs files whose texels it holds |
| `shaders.pack` | the shader pack: the programs the game can draw with, each stage's bytes once ([shaders](#shaders)) |
| `ounce_renderer_*.bin` (and `.idx`), `ounce_renderer_shaders.stamp` | the shader caches, filled by the build's precompile and written by the game beside the executable |
| `user/` | the saves |

- The host takes everything from beside the executable when it starts with no arguments: the image, `romfs/`,
  `prepared/` and `user/`. A folder without `user/` keeps its saves in `~/.local/share/ounce`. `ounce run`
  passes the image, the romfs and the saves folder on the command line.
- The build's own files (objects, the map, the link order) go to `--obj`, not into the folder.
- `--quality high` uses the slower texture settings; `--no-textures` leaves the store and the romfs's texels as
  they are.

### The romfs copy

The game reads a texture file's headers and hands its texels to `nvnTextureInitialize`; the host gives the back
end the texture's prepared record instead, and the back end never reads the texels in guest memory
([texture streaming](direct/texture-streaming.md)). So the texture step writes each romfs file that holds BNTX
textures again with its texels zeroed: the file is decompressed, each BNTX's texel data (from its BRTD section to its
relocation table) is zeroed, and the file is compressed again with its own dictionary and checksum flag at zstd 9.
The game's texture files are all zstd, so the zeroed texels take next to no space in the frame; sparse holes would
not help.

For this game, 21,658 files (9.6 GB, 18.1 GB of texels decompressed) become 10 MB, in the texture step's own time:
the romfs copy is 15.9 GB instead of 25.0 GB, and the folder about 30 GB with its 13.8 GB store.

- `TerrainArc/` stays whole: the terrain manager reads its tiles at run time and the host's terrain patch makes
  their texels linear from the loaded file ([terrain tiles](direct/terrain-texels.md)).
- A BNTX inside a compressed member of an archive is left whole.
- A rebuild writes the files `prepared/hollowed.txt` lists whole again before the texture step reads the romfs.
  `ounce tool textures` refuses a game folder's romfs: make a store from the dump.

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

Stopping a build kills the process, and a build run again over the same folder finishes it:

- the game's executable (game.toml's `exe`, `Ocarina of Time`), `ounce_renderer.so` and `image.bin` are installed by a rename; objects and cached files are written
  beside and renamed.
- The romfs copy keeps a file only when its size is the dump's, and writes through a `.part` file. A texture file
  whose texels were zeroed is smaller than the dump's, so it is written whole again.
- The texture store's packs and index are written again from the start; a `.hollow.tmp` file left in the romfs is
  not read.

## Shaders

The last step of a game folder's build makes its shaders ahead of the game, so the first boot finds them warm.

1. **The pack** (`ounce/shaders`, `ounce tool shaders`): every model's materials are resolved to the bfsha programs
   their static options select (gsys's own options from the material's render infos, any choice where gsys sets them
   at a draw; the pass and the skinning are chosen per draw, so every one of them), and every program of the other
   shader archives is added (agl's, its networks, the movie upscaler's, the particle sets' and layouts'). The pack,
   `shaders.pack` beside the executable, holds each stage's control section and code once, in the seed format the
   shader tools read. It depends on the romfs alone: OoT 37,552 programs, 483 MB, in 5 s; it is made again when the
   files it reads change (`shaders.pack.key`).

   A kind of archive or a romfs file that the game's patches make unreachable is left out (`game.toml`'s
   `[assets].shaders_left_out`: an archive's magic, or a path, `<file>:<member>` for a member of a SARC). An entry that
   covers no program stops the build. OoT leaves out NDVE, the movies' enhancement network:
   `games/oot/patches/movie.c` passes no NDVE resource, and the network is built only from that resource. It also leaves
   out two of agl's three NDSR networks, `agl_ndsr.pck` and `agl_ndsr_vr.pck`: the game's stage only ever runs
   `agl_ndsr_vr_light.pck`, and `games/oot/patches/ndsr.c` builds only that one. The pack lists the codes it leaves
   out, and a game that sets one all the same logs an error and raises a strict event. DKB has no NDVE. `shaders.pack.origins`, beside the pack, names each
   code's archive and file, so a code key from a log can be traced to its source.
2. **The precompile**: the build runs the game with `--precompile`. Nothing of the game runs: the renderer makes its
   device, then on every core makes each program of the pack as its first draw into float targets or its first
   dispatch would make it, through the same code (vk_shader.cpp `shader_precompile`, vk_compute.cpp
   `compute_precompile`): translated unless the caches hold it, its shader objects compiled, their driver binaries
   kept in `ounce_renderer_shader_objects.bin`. Compute programs go first, because the networks' take RADV minutes
   each. When it is done the renderer writes `ounce_renderer_shaders.stamp`: the caches' stamp and the pack's size.

The precompile depends on the GPU and its driver, so it runs on the PC that builds the game, which is the one that plays
it. The caches' stamp is the program cache's (the translator's code, the device's subgroup answers, the depth mode)
and the driver binaries' header (VK_EXT_shader_object's `shaderBinaryUUID` and `shaderBinaryVersion`, which a driver
update changes). At every start the renderer compares it with the stamp file: when they differ (a driver update, a
new renderer, a build without the precompile), the driver binaries of another driver are dropped as before, and the
pack's programs are made again on the shader workers' background half while the game plays; the stamp file is
written when they are done. A precompile of a folder whose stamp is current returns at once.

The program and compute caches hold what a start needs to use a driver binary: each variant's interface, constants
and the key of its binary, no SPIR-V. A variant whose binary is missing or refused is translated again from its code.
Each cache keeps an index beside it (`<file>.idx`: every record's key, offset and size), so a start reads under 2 MB
instead of the head of every record.

Measured for OoT (Ryzen 7 5800X3D, RX 6950 XT, RADV): 37,552 programs made with none failed in about 165 s cold.
Translation alone takes about 20 s; the rest is RADV. The networks' compute programs are the slowest (matrix
multiplies in software): leaving NDVE out removed one of 4 minutes, and leaving out the two NDSR networks the game
never runs removed `agl_ndsr_vr.pck`'s four of 2.5 to 3 minutes (274 s to 164 s cold). The slowest left,
`agl_ndsr_vr_light.pck`'s, take under 15 s. The caches are then
89 MB of programs, 4 MB of compute programs and 385 MB of driver binaries (the program cache was 4.2 GB with SPIR-V). A
Kokiri boot from such a folder translates no compute program (762 variants of 733 codes from the cache) and 27
graphics variants (other colour target types).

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

## Order of work

1. The compile, lld and the generated code as IR in this process (done).
2. `ounce-lift` as a library, the partitions handed to the compile in memory (done).
3. The builder as the development build too (done: `ounce build`).
4. The release: the sysroot, the host and `ounce_renderer.so` prebuilt, the AppImage (done: `ounce tool appdir`).
5. The dump reader in Rust (done: `ounce/dump`).
6. The texture converter in Rust (done: `ounce/tex`).
7. The game folder and the host's defaults for it (done).
8. Shaders ahead of time (graphics done; compute at its first dispatch).
9. FFmpeg linked into the game, built from source (done); the release copies it to `prebuilt/ffmpeg/`.
