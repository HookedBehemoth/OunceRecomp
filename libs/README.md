# Engine libraries

`libs/` is the game's engine code as typed C++, shaped like the engine's own libraries: each function that libs has
replaces the game's function whole, and does what the game's does. It is linked into the game's executable with the
translated game (`libs/boundary`). This page is the map and the style. What the code cannot show is in [libs/docs](docs/README.md).

## The map

Headers are `include/<part>/<part>_<Topic>.h` (the SDK's parts under `include/nn/`), sources `src/<part>/<part>_<Topic>.cpp`.

| Directory | Namespace | What | Reference |
|---|---|---|---|
| `nn/util`, `util` | `nn::util` | vectors, matrices, arithmetic, bits; `util_MinMax.h`, `util_Math.h` | |
| `nn/os`, `os` | `nn::os` | threads, locks, events, queues, multi-waits, ticks, the memory the game asks for: in the place of the SDK's for the game and for libs alike; `os_Atomic.h` | |
| `nn/mem`, `mem` | `nn::mem` | the standard allocator | |
| `nn/codec`, `codec` | `nn::codec` | the hardware decoders' interfaces: Opus over libopus, video over FFmpeg and dav1d | |
| `nn/gs`, `gs`; `nn/syncpt`, `syncpt` | `nn::gs`, `nn::syncpt` | the graphics system's and the GPU's syncs: reached, but the video decoders' fences | |
| `nn/diag`, `diag` | `nn::diag` | the SDK's log and its aborts | |
| `nn/gfx`, `gfx` | `nn::gfx` | command buffer, state, buffers, shaders: the layer over NVN | [gfx.md](docs/gfx.md) |
| `nn/g3d`, `g3d` | `nn::g3d` | shapes, materials, skeletons, animation | [gfx.md](docs/gfx.md) |
| `nn/vfx`, `vfx` | `nn::vfx` | the effects system: sets, emitters, particles, compute, renderers | [vfx.md](docs/vfx.md) |
| `sead` | `sead` | heaps, strings, projection, frustum, curves | |
| `agl` | `agl` | draw context, uniform blocks, render targets, textures, GPU jobs, layers | [agl.md](docs/agl.md) |
| `gsys` | `gsys` | the renderer: frame pipeline, models, culling, environment, lights, shadows, post, water, foliage, effects glue | `docs/gsys-*.md` |
| `tera` | `tera` | the terrain: nodes, heights, materials, streaming, drawing | [tera.md](docs/tera.md) |
| `ui2d` | `ui2d` | 2D layouts, panes, glyphs | [ui2d.md](docs/ui2d.md) |
| `engine` | `engine` | the boundary's macros, deviations, jobs, resources and their units | |
| `game` | `game` | the game's own code the renderer depends on: placements, culling lists, the movie renderer | |
| `fs` | `fs` | file priorities | |
| `host` | `host` | the PC: threads, locks, clocks, memory, faults, files, modules; an archive of its own (`libhost.a`) that knows nothing of the game or the runtime. `os.h` is its C interface | |
| `guest` | `guest` | the game's program as the lifter translated it: its memory, threads, fibers and contexts, the calls into it, the supervisor calls; an archive of its own (`libguest.a`) that calls only `host`. `hos_guest.h` is its C interface | |
| `ounce` | `ounce` | our side: logging, diagnostics, the NVN handle and texel layer the renderer reads | |

Where a function goes: in the class whose object it works on (its first argument), in the file of that class or of
the topic it belongs to. A new topic is a new file pair; a class too large for one file is split by topic
(`gsys_RenderPipeline.cpp`, `gsys_RenderPipelineFrame.cpp`, ...).

## Style

- **Typed objects.** An engine object is a struct or class with the game's layout: named members where the meaning is
  known, `unk<offset>` (hex) where it is not. Check the layout with `static_assert(sizeof(T) == ...)`, and an offset
  that a port relies on with `static_assert(NN_OFFSETOF(T, member) == ...)`.
- **Names say meaning.** Types, functions and member functions are `PascalCase`; a pointer parameter starts with `p`
  (`pViews`), a count ends in `Count`. Members follow the class you are in. Constants for a block's members or
  a table's indices are named (`namespace FrameMember { constexpr s32 Polish = 0; }`), never bare numbers in the code.
- **A set of flags is an enum.** An `enum class` of the field's width with `NN_UTIL_ENUM_FLAGS`
  (`nn/util/util_EnumFlags.h`), and the field has that type; no `Flag_...` constants beside an integer field. Each flag's
  meaning is in its name, or in a line of comment where the name is not enough.
- **Comments say what the game does and why,** in a sentence, where the code cannot show it: `// (the engine's fixed
  screen: 1280 x 720)`. Name game functions as `labels.txt` does, never by address. No history ("was", "now", "fixed").
- **Types:** `u8`...`u64`, `s8`...`s64`, `f32`, `f64`, `usize`. `bool` where the game tests a bit for true.
- **Headers stay light.** A header under `include/` reads none of the heavy standard headers (`<algorithm>`, `<atomic>`,
  `<bitset>`, `<cmath>`, `<iterator>`, `<memory>`, `<string>`, `<string_view>`, `<vector>`, `<unordered_map>`,
  `<mutex>` and the other containers). In their place: `nn/util/util_MinMax.h` (`nn::util::Min`, `Max`, `Clamp`),
  `nn/util/util_Math.h` (`nn::util::math::fma`, `sqrt`, ...), `nn/os/os_Atomic.h` (`nn::os::Atomic`, `AtomicRef`,
  `MemoryOrder`). `.cpp` files may use the standard library. Built with `-fno-exceptions` and `-fno-rtti`.
- **Not allowed** (`ounce lint` checks): raw guest addresses (`0x8xxxxxxx`), AArch64 arithmetic shims (`a64::`,
  `fcvtzs`, `frecpe`, ...), hook or delegate structs (`*Hooks`, `*Delegate`), and the untyped calls (`CallVirtual`, `CallCode`, `GetVirtual`, `RunCode`).

## Accuracy

A port does what the game's function does, observed from outside: the same memory written, the same calls in the same
order with the same arguments, the same result. In particular:

- **Floating point in the game's order.** Same operations, same order, same precision: `fma` where the game fuses
  (`nn::util::math::fma`), `f32` where the game stays in single precision, no algebra that changes rounding. The build
  compiles with `-ffp-contract=off`, so nothing fuses that the code does not.
- **Unwritten stays unwritten.** A byte the game leaves alone (padding, a field it skips) is left alone, even when
  zeroing it looks tidier; a byte the game writes is written, even when nothing seems to read it.
- **The same memory orders** for atomics, the same locks around the same work.
- **Game data by the game's rules:** a table's index clamped where the game clamps it, a count read where the game reads
  it, a pointer the game stores into its own image (a string, a vtable) stored as the same image address (an image
  alias), not a host copy.
- **When libs must differ** (the host has no such hardware feature, a console-only service), mark it: a
  `// DEVIATION(<id>)` comment where it differs and `OUNCE_DEVIATION(<id>);` on the path, with a row in
  `games/oot/deviations.tsv` (what differs and why). `ounce lint` keeps tags and rows in step.

## Calling the game

What libs does not port yet stays the game's, reached through typed declarations; the build writes their bodies and the
lift checks them ([boundary.md](../docs/boundary.md) has every rule):

```cpp
#include "engine/engine_Boundary.h"

// libs' function in place of the game's: every call of the game's function runs it
GUEST_REPLACE() void WriteFrameBlocks(const CascadeSystem* pCascades, const gsys::ModelView* pViews, u32 viewCount);

// a game function libs calls (do not define it)
GUEST_CALL() void DrawFrameFilter(void* pFilter, agl::DrawHolder& holder, u32 viewSlot, void* pTarget);

// a game class's virtual functions: the vtable label, then each slot's byte offset
struct GUEST_CLASS(vt_model_unit) ModelUnit : ModelUnitBase {
    GUEST_VIRTUAL(0x78) void CalcBoneWorldMatrix(nn::util::MatrixRowMajor4x3f* pOut, s32 bone) const;
};

// a call through a code pointer the game keeps (a callback)
GUEST_CODE(vfx_draw_key_a) f32 CallDrawKey(engine::GuestCode code, nn::vfx::EmitterSet* pSet, const DrawKeyArgs* pArgs);
```

- The game's function is the line of `games/oot/labels.txt` with the declaration's own name: `8068e390 tera::GraphicsConfig::WriteFrameBlocks`, an
  overload's with its parameters. The annotation goes on libs' own declaration, with the game function's shape: the object first for a member, the same parameters in the same registers.
- `GUEST_HOOK` (runs before the game's function) and `GUEST_WRAP` (runs in its place and may call it) exist for a
  function libs only partly owns; prefer a whole `GUEST_REPLACE`.
- A libs function that calls another libs function calls it in C++, never through the game.

## The game's settings

The game's settings are a tree of objects: a value that is not set in an object is its parent object's. A class of them
is described in `settings/<Class>.settings`, and that is all of it:

```
/// The fog of one water type
class game::gfx::WaterFogParam {
    WaterFogType  enum   // its slot in the light slots and the fog records
    Color         Color  // rgb and the exponent a (the scale 10^(8a - 7))
    FarDensity    f32
}
```

- A line is a name, a type and maybe a comment: every value of the class, in the game's order. The names are the game's:
  its loader finds the values of a file by them.
- The types: `f32`, `s32`, `u32`, `u64`, `bool`, `enum` (a number), `string`, `Float2`, `Float3`, `Color` (rgba),
  `Int2`, `Int3`, `Curve`, `Degree` (an `f32` in degrees that the game turns into radians; read as a number it is in
  radians), `Angle` (one kept in both, in radians by `GetRadians()`; the image shows it as an `enum` of 8 bytes), `Degree3`
  (three of them), or another class (an object of it). `<type>[]` is a list of
  any of them, `<type>[name]` values by name, `<class>[enum]`
  an object for each value of an enum, `enum[0x82]` a number for each value of an enum. `Unknown[]`: a list of
  objects whose class nobody has looked up.
- `class game::sound::DirectivityWithBackLobeParam : DirectivityParam` extends a class, which is in the file of its name.
- `class game::wm::ResDemoPalette indexed as gsys::DemoPalette`: the game also reads the class's values by an index, their
  place in the class without those marked `unindexed`. The header then has the indices (`DemoPaletteIndex`) and
  `DemoPalette`: `settings.FogDensity()` a value and one switch a type (`GetFlag`, `GetValue`, `GetColor`...), both from
  the baked settings or the object of its base `DemoPaletteSource`, which is written by hand. `IsFogNear bool in IsFog`:
  read by its index it is only set when `IsFog` is.
- `SubStep s32 = 6`: what the game's constructor sets, written where an object of libs' own needs it (0 without it).
- Read a value with `#include "settings/WaterFogParam.h"` and `fog.FarDensity()`. The build makes the header
  (`ounce tool settings`), in `<build folder>/libs/settings/`.
- Where a value is in the game's memory follows from the names, the types and the order (`place` in
  `ounce/builder/src/settings.rs`), so a value left out moves others. `ounce lint` compares all of it with the game's
  image where there is one; without the image nothing notices, so run it before you commit a change here.
- **Add a class:** `tools/re/re --game oot settings show game::gfx::PolygonOffset` prints it (`settings list <text>` finds
  its name). Put it in its file and in `settings/meson.build`, and the line or two below it in `image_symbols.h`. The
  image does not say what a list has: that is known from the code that reads it.

## Build and test

The libraries build with the game (`ounce build`). Their unit tests:

```sh
meson setup build/zoo --native-file libs/src/vk/meson/clang.ini
meson test -C build/zoo --suite libs
```

`ounce worktree` has done the setup. Without SDL3 headers in `/usr` it needs `-Dsdl_headers=<folder>`: the folder that
`ounce tool sdl` prints.

`meson test` builds the library and one test program per library (`libs/tests`), where declared game functions bind to
fakes. Tests check behaviour, with tolerances for floating-point results; a check against the game's own code is a
twin run (`docs/twin.md`). The lint is `ounce lint`; `ounce verify` runs both.
