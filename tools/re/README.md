# tools/re

`tools/re/re --game oot <command>` reads the game's executable as compact text. The commands are listed at the top of `recmd.py`; the
project skill `.claude/skills/re` says in what order to use them. The lifter's view (function bodies, symbols) comes from
`ounce-lift re-export` and is cached in `work/re/<game>/export`.

## Typed dec

`re dec` prints Ghidra's decompiled C with the field names, virtual calls and parameters of libs' own headers (`retypes.py`); libs is
the only source, nothing is typed into the Ghidra project by hand. The first `re dec` after a change of libs rebuilds the types
(about 40 s). `--raw` gives untyped byte offsets.

- `x->name/*+0x18*/`: libs' field, at byte 0x18 from the pointer `x`. `x->vt->Slot/*+0x50*/(...)`: a virtual call.
- `p[i]/*x0x98*/`: an index on a typed pointer counts elements of that size.
- `x->bytes/*+0xc*/ + 0x4c/*=+0x58*/`: an offset inside an array field, and its byte offset from `x`.
- `x[0x98].w`: bytes libs does not cover. To make a name show up, add the field to the struct in its libs header, or the
  `GUEST_VIRTUAL` to its class.

Read the `CHECK BEFORE TRUSTING` block first. Besides the decompiler's own warnings:

| Mark | Means |
|---|---|
| `TYPED` | The signature applied, and the libs function it comes from |
| `NOSIG` | A port whose type clang could not work out |
| `GROWN`, `GAP` | The object is larger than libs' struct; bytes no libs field covers |
| `INSIDE`, `INDEXED` | An access inside a reserved or array field; an array of libs' structs |
| `WIDTH` | A field read at another width or type than libs declares: libs or the access is wrong |
| `GUESS` | A libs type Ghidra cast onto computed arithmetic |
| `CONFLICT`, `ALIAS` | Two libs definitions of one name; one address with several libs names |

## A function on its own

`re emu` runs a function in Unicorn, with no game and no GPU, to learn what it does or to compare a port's bytes:

```sh
tools/re/re --game oot emu agl_vertex_pack buf:16 f32:1,-2,0.5 f32:0,1,0 f32:0.25,0.75
```

- Ints and memory go to `x0`.., floats to `s0`... `--stub <fn>[=<value>]` replaces a callee that only has to return.
- **The image's globals are as the lift left them:** no constructor has run. A function that reads one the game fills at
  run time gives another result here.
- **For many inputs, or a stand-in that writes memory,** use `emu.Emu` from a script (`emu.py`'s first lines). To compare a port over
  many calls, take `beside/number_line.py` as the model.
