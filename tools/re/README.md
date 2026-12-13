# tools/re

## re

`tools/re/re --game <game> <command>` reads one game's executable as compact text, each output but `fn` within a
fixed budget. `--game` (`oot`, `dkb` or `games/<game>`) is required; without it `re` stops and names the
games. The project skill `.claude/skills/re` says how to use it.

| command | what it prints |
|---|---|
| `fn <addr\|label>` | the function's whole annotated listing: blocks, callees with their arguments, strings, globals, NVN procs; an error above 6000 instructions, never a cut |
| `tree <fn> [--depth N]` | the callee tree: labelled, SDK, or proc |
| `callers`, `callees <fn>` | one line per caller (BL, tail B, pointers) or callee |
| `xref <string\|addr>` | code that takes the address (ADRP+ADD/LDR), and pointers to it |
| `field <offset> [--all]` | functions that load, store or add that offset |
| `fieldname <offset> <name>` | a name `fn` shows at that offset |
| `asm <addr> [n]` | raw instructions with their words, for patch sites |
| `dec <fn>... [--raw]` | Ghidra's decompiled C, compacted (oot: `work/ghidra`'s analyzed project, read only; `ghidra/ReDec.java`), typed from libs ([below](#typed-dec)): the lifter's function extents (a branch out of the body is a tail call), each line's instruction address, and a `CHECK BEFORE TRUSTING` block of everything that could make it wrong. `--raw`: no libs types, every access a byte offset |
| `export` | refresh the lifter's view |

The lifter's view (function bodies, jump tables, PLT, symbols) comes from `ounce-lift re-export` and is cached in
`work/re/<game>/export`, with the call and ADRP indexes beside it.

`fn`'s header gives the function's argument count: the registers x0-x7 it reads before it writes them. At each `bl`,
`blr` and tail `b`, the listing shows the arguments the callee takes, with the values it tracked in address order
(args.py): the parameters of the NVN proc's typedef in `renderer/api/nvn_api.h` or of the SDK symbol's demangled
signature, else the registers set since the previous call.

Calls through the game's proc tables show the proc's name: `; nvn...` on the `blr` in `fn`, `nvn... [proc]` in `tree`
and `callees`, and `pfn_<proc>` for the slot. The slots come from the game's own loaders (a call with a proc name
string as its argument whose result is stored to a fixed address, as in nvnDeviceGetProcAddress loops), cached in
`work/re/<game>/procs.tsv`.

The exefs is `--exefs`, else the game's dump in the user's config (`ounce config set <game>.dump <folder>`).

## Typed dec

`re dec` names fields, virtual calls and parameters from libs' own layouts; libs is the only source, nothing is typed
into the Ghidra project by hand. `retypes.py` compiles every header under `libs/include` with clang into DWARF
(`-fno-eliminate-unused-debug-types`, a few translation units when two headers define one name differently), with
typedefs clang works out from libs' declarations: each ported or declared game function's type (`boundary.tsv`'s
signature and registers; `ports.tsv`'s libs function: the tables `ounce tool tables` makes in the checkout's
`work/<game>/`), each `GUEST_CLASS`'s vtable (its `GUEST_VIRTUAL` slots, and
`GUEST_VIRTUAL_IS` slots named by the game function they hold) and each `IMAGE_ALIAS`'s type. Ghidra's DWARF importer
writes them to a data type archive (`ghidra/RetypesExport.java`), cached in `work/re/<game>/types/<key>.gdt` by the
hash of the headers, the tables and these scripts: the first `re dec` after a libs change rebuilds it (~40 s, under a
lock), later ones only open it (~2 s on top of the untyped run). `<key>.txt` lists what could not be typed. libs'
C++ `virtual` functions give no vtable: their order is libs' own, not the game's.

ReDec applies the function's libs signature, the signatures of its callees and the image aliases; a pointer to one of
libs' structs keeps its type, any other is a byte-addressed long as in `--raw`. Reading it:

- `x->name/*+0x18*/`: libs' field, at byte 0x18 from the pointer `x` (`(x->a).b/*+o*/`: `o` counts `a`'s offset
  in; a constant array index is counted in too: `m[1][2]/*+0x48*/`). `x->vt->Slot/*+0x50*/(...)` is a virtual call.
- `p[i]/*x0x98*/`, `p + n/*x0x98*/`: an index or added count on a typed pointer counts elements of that size.
  `x->bytes/*+0xc*/ + 0x4c/*=+0x58*/`: an offset inside an array field, its byte offset from `x`.
- `x[0x98].w`: bytes libs' layout does not cover, as in `--raw`.

The `CHECK BEFORE TRUSTING` block adds: `TYPED` (the signature applied and the libs function it comes from), `NOSIG`
(a port whose type clang could not work out), `GROWN` (the code reaches past libs' struct: a larger object or a derived
class; the variable gets a copy grown to cover it), `INDEXED` (an array of libs' structs), `GAP` (bytes no libs field
covers: add the field to the libs header), `INSIDE` (an access inside a reserved or array field), `WIDTH` (a field read
at another width or type than libs declares: libs or the access is wrong), `GUESS` (a libs type Ghidra cast onto
computed arithmetic), `CONFLICT` (two libs definitions of one name), `ALIAS` (one address, several libs names). A
type shows up once libs has it: add the field to the struct in its libs header, or the `GUEST_VIRTUAL` to its class.

`lost_patches.py` finds the patches inside functions that libs replaced, which do not run any more. `list` names them;
`count` and `compare <run on> <run off>` count each patch's runs with `hr.spine` on and off.
