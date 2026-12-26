# Development guide

From a dump of the game to a running build, and where everything goes. On Windows, read [Windows](windows.md) too.

No game files are in this repository. The build reads your dump where it lies, and everything made from it stays on
your PC.

## Install

- clang and lld from LLVM 23 (the lifter refuses another major version), Rust, and ISPC;
- Meson, Ninja, `glslangValidator` and the Vulkan headers, for the renderer;
- curl, tar, NASM, Make and pkg-config, for the FFmpeg the first build makes from source;
- CMake and the headers of SDL's back ends (X11, Wayland, PipeWire, PulseAudio, ALSA, udev, D-Bus), for the SDL3 the first
  build makes.

The renderer needs a GPU with Vulkan 1.3, shader objects, descriptor indexing, extended dynamic state 3 and Resizable BAR
(enable it, with Above 4G Decoding, in the firmware): `ounce probe` checks yours. A build needs about 60 GB of disk, and a
running game about 10 GB of memory.

```sh
python3 -m venv work/venv && work/venv/bin/pip install -r requirements.txt     # the Python tools
cargo build --release -p ounce --manifest-path ounce/Cargo.toml
export PATH=$PWD/ounce/target/release:$PATH
```

## Build and run

```sh
ounce config set oot.dump <folder with exefs/ and romfs/>     # or: ounce dump <file.nup> --extract <folder> --set
ounce build oot
ounce run oot                                                 # a window, sound and your own saves
```

A rebuild does only what changed. The first build converts the game's textures, which takes several minutes.
`ounce build oot --shaders` also fills the shader caches, as a player's game folder has them; without it the game translates each
program at its first draw.

To test a change, see [Test OunceRecomp](testing.md); to work on the lifter, [Build and iterate on the lifter](lifter-build.md). Agents
start with [their rules](agents.md).

## Where things go

| Path | What it holds |
|---|---|
| `work/<game>/game/` | The game folder: the executable, `image.bin`, the shader caches, and `prepared/`, the texture store |
| `work/<game>/lift/` | The lift's files for the reverse-engineering tools |
| `work/<game>/runs/<name>/` | One run: the log, the timeline and the screenshots |
| `work/renderer/` | The renderer's Meson build |
| `~/.cache/ounce/` | The object cache, shared by every checkout |
| `~/.local/share/ounce/` | Your saves, and per game the smoke tests' golden data and the input recordings |

A worktree's first build copies the texture store from a checkout whose store is current: keep the main checkout's build
current.

## Where the code is

| Path | What it holds |
|---|---|
| `ounce/` | `ounce` itself (`ounce/builder`), the lifter (`ounce/lift`), the window (`ounce/gui`) and the game-free checks (`ounce/tests`) |
| `runtime/` | What is left of the runtime in C: the NVN procs, the patch declarations and the hook points a game's patches fill |
| `libs/` | The engine, the SDK and the host layer as typed C++ ([libs](../libs/README.md)); `libs/src/vk/` is the direct back end |
| `hrhost/` | What connects `libs/` to the game |
| `games/<game>/` | A game: its description, its patches, its labels and its smoke tests |
| `tools/` | Readers for the game's files (`tools/dump`), reverse-engineering tools (`tools/re`), the shader tools |
| `third_party/` | Upstream code with its own licenses |
