# The lifter

The lifter runs at build time. It decodes every function of the game, builds a typed SSA IR from it, writes that as
textual LLVM IR, and LLVM compiles it. Nothing is translated while the game runs, and there is no interpreter or
fallback.

- [What the lifter emits](lifter-output.md): registers, memory order, calls, code pointers, FP.
- [Write a patch](patches.md): host code at a guest instruction, or in place of a guest function.
- [Build and iterate on the lifter](lifter-build.md): what a build does again, the inspection tools.
- [Constraints](lifter-costs.md): the rules that keep the output correct. [Open lifter work](lifter-open-work.md).

## How the parts fit

| Part | Where (`ounce/lift/src`) | What it does |
|---|---|---|
| Image | `nso.rs`, `eden.rs`, `image.rs` | Loads and relocates the modules, binds imports, hooks the replaced SDK functions |
| Discovery | `discover.rs`, `plan.rs` | Function bodies, jump tables, PLT stubs, setjmp callers; the partitions |
| Semantics | `sem`, `ounce/lift/decode` | The decoder tables and each instruction form's meaning as IR |
| Summaries | `summary.rs`, `bounds.rs` | Whole-program register facts and each callee's call-boundary record |
| Patches | `patch.rs` | Reads the host's patch declarations and lowers them into the IR |
| Emitter | `ir.rs`, `emit.rs`, `gen.rs` | A partition's LLVM module, and the runtime's tables |
| Driver | `pipeline.rs`, `part.rs`, `reuse.rs` | The lift in parallel, and what a lift takes from the last one |

LLVM IR, rather than C, is the output format because it has exact intrinsics for saturating conversions, IEEE min and
max, fused multiply-add and overflow flags, and because SSA block parameters map one to one onto `phi`.

## The game boundary

No game address, label or symbol appears in `ounce/lift`. What one game adds comes from its description
(`games/<game>/game.toml`), the patch declarations, and the platform's facts in `ounce/lift/data/horizon.toml`, shared by any title on
this SDK.

### Game description files

`hot_funcs.bin` (signature `HOTF`: functions that get partitions of their own, built at the hot level) and `hot_order.bin`
(`HOTO`, optional: the link order) are fixed inputs, committed. Each is the 4-byte signature, a u32 count, then that many u32
guest addresses, little-endian, in the list's order.

## Whole-program summaries

They let lifted code keep registers in SSA values across calls instead of reloading them from the guest context: which
registers each function reads, may write, must write and preserves, and whether it returns. A function gets a *full
summary* only when that is proven on its own code and its callees' summaries. Otherwise it is *demoted*: callers assume it
reads and writes every register. Demotion is by detection, not by list. The effects of the patch declarations are part of
the facts. The build prints how many call sites keep registers and why the others do not.
