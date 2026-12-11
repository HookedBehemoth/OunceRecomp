# Engine libraries

`libs/` holds the game's renderer code as typed C++, shaped like the engine's own libraries. It is linked
into the game's executable, with the translated frame (`hrhost/`).

| Directory | Namespace | What |
|---|---|---|
| `include/nn/util`, `src/util` | `nn::util` | Vectors, matrices, arithmetic, bit helpers. |
| `include/nn/gfx`, `src/gfx` | `nn::gfx` | Command buffer, state and buffer types. |
| `include/nn/g3d`, `src/g3d` | `nn::g3d` | Shape, material and skeleton objects; shader parameters. |
| `include/nn/vfx`, `src/vfx` | `nn::vfx` | The effects system, renderer and buffers. |
| `include/sead`, `src/sead` | `sead` | Projection, frustum, bounding boxes. |
| `include/agl`, `src/agl` | `agl` | Draw context, cube maps, parameters. |
| `include/gsys`, `src/gsys` | `gsys` | Model units, draw lists, environment, effects callbacks. |
| `include/tera`, `src/tera` | `tera` | Terrain nodes, heights, grid meshes. |
| `include/game`, `src/game` | `game` | The game's own code the renderer depends on: which placements are drawn. |

How each part works is in the [reference pages](docs/README.md).

## Rules

- Engine objects are typed structs; check their layouts with `static_assert` on size and offsets.
- Name types, members and functions by meaning.
- Engine functions that are not ported are plain declared functions or virtual functions on the typed objects. In
  the game a declared function is the game's own when it is a `GUEST_CALL` declaration (its body generated:
  [the typed boundary](../docs/boundary.md)), or is defined by `hrhost/` or the executable itself; a
  virtual function of a class that is not ported is a `GUEST_VIRTUAL` member of the class's `GUEST_CLASS`, a call
  through a code pointer a `GUEST_CODE` declaration (the untyped calls are banned, the same page). In tests they bind
  to fakes.
- Not allowed, and checked by `ounce lint`: hook or delegate structs (`*Hooks`, `*Delegate`), AArch64
  arithmetic shims (`a64::`, `fcvtzs`, `frecpe` and similar), and raw guest addresses (`0x8xxxxxxx`).
- System and standard library headers and containers are allowed in `.cpp` files. A header under `include/` reads
  none of the heavy standard headers (`<algorithm>`, `<atomic>`, `<bitset>`, `<cmath>`, `<iterator>`, `<memory>`,
  `<string>`, `<string_view>`, `<vector>`, `<unordered_map>`, `<mutex>` and the other containers): each is
  thousands of lines that every file including the header reads. In their place: `nn/util/util_MinMax.h`
  (`nn::util::Min`, `Max`, `Clamp`), `nn/util/util_Math.h` (`nn::util::math::fma`, `sqrt` and the rest of `<cmath>`
  the libraries use) and `nn/os/os_Atomic.h` (`nn::os::Atomic`, `AtomicRef`, `MemoryOrder`): the compiler's
  built-ins, as the standard library's own, so the same code. `ounce lint` checks it (the rule
  `no-heavy-std-in-headers`, with the headers that still read one: `ounce/builder/src/lint/mod.rs`).
  The library builds with `-fno-exceptions` and `-fno-rtti`.
- Tests check behaviour, with tolerances for floating-point results; they don't compare bytes against the engine.

## Build and test

The libraries build with the renderer (Linux):

```sh
meson setup build/zoo --native-file renderer/meson/clang.ini
meson test -C build/zoo --suite libs
```

`meson test` builds the library and the test programs it needs, then runs one test program per library. The lint is
`ounce lint` (`ounce verify` runs it).
