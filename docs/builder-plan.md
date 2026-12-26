# The player builder

`ounce` turns a player's dump (a `.nup`, or an `exefs/` and `romfs/` folder) into a portable game folder, on a PC without Python
or a compiler: `ounce build <game> --out <dir> --dump <file.nup|folder>`. How each step works is in the head comment of its source
file in `ounce/builder/src`; this page has what several files share.

## Facts to keep

- **The dump is never written to.** An incomplete dump has damaged `.zs` textures, and the game then leaves out walls and
  floors. The reader replaces each in the copy with a whole file of the same kind and says so: tell the player.
- **Memory, not cores, limits the compile.** The gate (`gate.rs`) starts a compiler only when its estimate fits.
- **Free space.** A build needs about 60 GB on the disk of the game folder. Measure that disk.
- **Hot and cold compiles never run at once:** LLVM's `-mllvm` options are globals of the process, so the builder compiles in
  phases. Hot partitions use `default<O2>`; the pipeline text that clang prints loses VectorCombine's early-folds-only setting.
- **ZBIC modules:** the zstd of `third_party/zbic` is built with its symbols local, so it never meets the `libzstd` that LLVM loads.
- **`host.rs` gives `-fstack-protector-strong` itself,** because the distribution's clang turns it on by default and objects must
  equal clang's (`ounce tool objeq` compares two).
- **Texture stores:** a frame's bytes depend on the zstd version. ASTC is always re-encoded, because desktop GPUs do not sample
  it. Never run `ounce tool textures` on a game folder's romfs, whose texels are zeroed: make a store from the dump.
- **`TerrainArc/` stays whole** in the game folder, because the game reads its tiles at run time.
- **Paths are UTF-8.** Symbolic links inside the dump's folders are refused.
- **Every reference of the link must resolve** (no `--allow-shlib-undefined`).

## FFmpeg

The game links a small static FFmpeg for its movies ([the movie player](direct/movie-player.md)); the recipe is in `ffmpeg.rs`. FFmpeg is LGPL
2.1 or later, dav1d BSD. Static linking meets the LGPL here, because the player's PC links the game from its objects and
can link another build of the libraries. A release ships the licenses and `ffmpeg.txt`.

## The sysroot

Every compile and link uses one pinned sysroot (`sysroot.rs`, glibc 2.35), so the game needs `libc.so.6` and `libm.so.6` alone.
`ounce tool portable <file>...` checks a program.

## The release

```sh
ounce tool static-llvm            # once
ounce tool appdir <dir>           # OunceRecomp-x86_64.AppImage; appdir.rs lists its contents
```

It runs on x86-64 Linux with glibc 2.35 or later and AVX2. No game data is in it. With an `ounce` command as its first
argument, the AppImage is the command line.

## The window

`ounce-gui` (`cargo build --profile gui -p ounce-gui`) runs every step as an `ounce` child process, so a step that crashes never
takes the window down, and reads its `@@` lines (`ounce/gui/src/child.rs`). A PC whose GPU the back end does not start on is offered
no Build.

## Shaders

A build's last step writes `shaders.pack`, every program the game can draw with (`ounce/shaders`), and runs the game with `--precompile`,
which fills the renderer's caches for this GPU and driver. When the translator, device or driver changes, the game makes
the programs again in the background.

`game.toml`'s `[assets].shaders_left_out` leaves out archives that the patches make unreachable: for OoT NDVE and two of three NDSR
networks. A game that still sets a left-out code logs an error and raises a strict event.

## The device check

`ounce probe` prints what the back end needs of the GPU and whether it is there. An item should fail only when the back end
does not start without it, and warn when it starts without it.

## Button prompts

Parked: no build makes the button prompts of other controllers, and without them the game shows the Switch's icons.
`tools/prompts/prompt_assets.py --romfs <romfs> --out <game>/prompts` makes them for OoT by hand (packages:
`tools/prompts/prompt_requirements.txt`). A port into `ounce` needs a small CFF rewriter for the font. The textures the tool also
writes are not used: the back end takes texels from the store, so each face's images would have to become store records.
