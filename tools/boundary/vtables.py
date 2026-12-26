#!/usr/bin/env python3
"""The game's vtables that libs' classes mirror, as the game's image shows them: games/oot/vtable_facts.tsv's writer.

vtables.py [--repo <checkout>] [--write]

games/oot/vtables.txt labels the vtables a GUEST_CLASS names; the lift checks each GUEST_VIRTUAL's slot in them
(docs/boundary.md). This tool records what the image proves about each vtable in
games/oot/vtable_facts.tsv (generated, committed, rewritten by --write only when it changes):

- slots: the vtable's code pointers from its address on (words that each hold a function's entry, or an SDK symbol
  the lift stands in for, such as __cxa_pure_virtual), as the lift reads a vtable's extent;
- size: the bytes allocated for an object of that class, where the image proves it: an allocator called with a
  constant size (operator new, malloc, the heap allocators labels.txt names) whose result, at offset 0, receives the
  vtable as the object's last vtable, stored inline or by a constructor (a function that stores it at its x0's offset 0)
  called on the result. Every such site must agree; "-" where none is found;
- allocated: the functions where it is (labels, else f_<address>).

The check is ounce lint's (ounce/builder/src/lint/vtables.rs): the table against vtables.txt, the GUEST_CLASSes and their
asserted sizes, and the image's vtable starts and slots. This writer stays in Python because it reads the code with
tools/re's decoder (numpy and capstone); its test is test_vtables.py.
"""
import argparse
import array
import collections
import importlib.util
import mmap
import os
import pathlib
import subprocess
import sys

VTABLES = "games/oot/vtables.txt"
FACTS = "games/oot/vtable_facts.tsv"
HEADER = ("# The game's vtables of games/oot/vtables.txt as its image shows them, written by tools/boundary/vtables.py "
          "--write (docs/ports.md): do not edit\n")
COLUMNS = ["vtable", "address", "slots", "size", "allocated"]

# (how deep the calls on an object are followed: a constructor's base's base's ...; past it, a call is unknown)
DEPTH = 8
# (the allocators: name (label or SDK symbol) -> the register of the size)
ALLOCATORS = {
    "_Znwm": 0, "_Znam": 0, "_ZnwmRKSt9nothrow_t": 0, "_ZnamRKSt9nothrow_t": 0, "_ZnwmSt11align_val_t": 0,
    "_ZnamSt11align_val_t": 0, "_ZnwmSt11align_val_tRKSt9nothrow_t": 0, "_ZnamSt11align_val_tRKSt9nothrow_t": 0,
    "malloc": 0, "engine::heap_malloc": 0, "heap_operator_new_size": 0, "heap_operator_new_array_size": 0,
    "engine::heap_new": 0, "engine::heap_alloc": 0,
    "sead_heap_try_alloc": 1, "aligned_alloc": 1, "sead::AlignedAlloc": 1,
}


def main_checkout(repo):
    try:
        common = subprocess.run(["git", "-C", str(repo), "rev-parse", "--git-common-dir"], capture_output=True,
                                text=True, check=True).stdout.strip()
        return (pathlib.Path(repo) / common).resolve().parent
    except (OSError, subprocess.CalledProcessError):
        return pathlib.Path(repo)


def export_dir(repo, game="oot"):
    """the tools/re export of the game (OUNCE_WORK, else the main checkout's work/), or None"""
    work = os.environ.get("OUNCE_WORK")
    base = pathlib.Path(work) if work else main_checkout(repo) / "work"
    d = base / "re" / game / "export"
    return d if (d / "funcs.bin").exists() and (d / "image.bin").exists() else None


def function_entries(export):
    data = (pathlib.Path(export) / "funcs.bin").read_bytes()
    n = int.from_bytes(data[:8], "little")
    return set(array.array("Q", data[8:8 + 8 * n]))


# -- the lists in the checkout

def read_vtables(repo):
    """[(label, address)] of vtables.txt, in its order"""
    out = []
    for line in (pathlib.Path(repo) / VTABLES).read_text(encoding="utf-8").splitlines():
        line = line.split("#", 1)[0].strip()
        if line:
            a, label = line.split()[:2]
            out.append((label, int(a, 16)))
    return out


def read_facts(repo):
    path = pathlib.Path(repo) / FACTS
    if not path.exists():
        return None
    rows = []
    for line in path.read_text(encoding="utf-8").splitlines():
        if line and not line.startswith("#") and not line.startswith(COLUMNS[0] + "\t"):
            rows.append(line.split("\t"))
    return rows


def render(rows):
    return HEADER + "\t".join(COLUMNS) + "\n" + "".join("\t".join(r) + "\n" for r in rows)


# -- the image's words

class Image:
    """the tools/re export: image.bin from its base, the function entries, the SDK symbols in the code"""

    def __init__(self, export):
        export = pathlib.Path(export)
        meta = [line.split("\t") for line in (export / "meta.tsv").read_text(encoding="utf-8").splitlines()]
        self.base = int(meta[0][1], 16)
        self.end = int(meta[1][1], 16)
        self.code = [(int(m[4], 16), int(m[5], 16)) for m in meta[2:] if m[0] == "module"]
        self.path = export / "image.bin"
        self.entries = function_entries(export)
        self.symbols = set()
        for line in (export / "names.tsv").read_text(encoding="utf-8").splitlines():
            a = int(line.split("\t", 1)[0], 16)
            if any(lo <= a < hi for lo, hi in self.code):
                self.symbols.add(a)
        with open(self.path, "rb") as f:
            self.mem = mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ)

    def word(self, a):
        o = a - self.base
        return int.from_bytes(self.mem[o:o + 8], "little") if 0 <= o <= len(self.mem) - 8 else None

    def is_code_pointer(self, w):
        return w is not None and (w in self.entries or w in self.symbols)

    def slots(self, a):
        n = 0
        while self.is_code_pointer(self.word(a + 8 * n)):
            n += 1
        return n

    def start_error(self, a):
        """why a is no vtable start, or None"""
        if not self.is_code_pointer(self.word(a)):
            return "holds no code pointer"
        if self.is_code_pointer(self.word(a - 8)):
            return "is inside a vtable: the word before it is a code pointer too"
        return None


# -- sizes (--write: tools/re's decoder)

def load_re(repo):
    """tools/re's modules (numpy, capstone)"""
    path = str(pathlib.Path(repo) / "tools" / "re")
    if path not in sys.path:
        sys.path.insert(0, path)
    import recmd   # noqa: E402
    return recmd


def prove_sizes(g, image, vtables):
    """{label: (sizes, [allocating function names])} of the vtables [(label, address)] whose objects the image allocates
    with a constant size (the module docstring); g: tools/re's view of the game (recmd.Game), image: its Image"""
    import disasm  # noqa: E402  (tools/re, load_re)
    from capstone import arm64 as A  # noqa: E402

    names = {}
    for a, n in g.labels.items():
        names[n] = a
    for a, s in g.mangled.items():
        names.setdefault(s, a)
    alloc_at = {}
    for n, k in ALLOCATORS.items():
        if n in names:
            alloc_at[names[n]] = k
    for stub, t in g.plt.items():
        if t in alloc_at:
            alloc_at[stub] = alloc_at[t]

    def is_vtable(v):
        return image.start_error(v) is None

    cache = {}

    def join(a, b):
        """the register values two paths agree on"""
        out = {}
        for k, v in a.items():
            w = b.get(k)
            if v == w:
                out[k] = v
            elif v and w and v[0] == "new" and w[0] == "new" and v[1] == w[1]:
                out[k] = ("new", v[1], v[2] | w[2])     # (the same size from either site)
        return out

    def analyze(entry):
        """(events, calls): stores [(pc, base value, offset, value)] and calls [(pc, target, x0 value)], each with the
        register values every path into it agrees on. A value: ("c", n) a constant, ("new", size, sites) an
        allocation's result, ("arg", k) the function's own argument, None unknown"""
        if entry in cache:
            return cache[entry]
        cache[entry] = ([], [])
        pcs = g.body(entry)
        if not pcs or len(pcs) > 20000:
            return cache[entry]
        ins = disasm.decode(g, pcs)
        blocks, _ = disasm.build_blocks(g, entry, pcs, ins)
        state_in = {entry: {k: ("arg", k) for k in range(8)}}
        for _ in range(50):
            changed = False
            for b in blocks:
                if b.start not in state_in:
                    continue
                regs = dict(state_in[b.start])
                for pc in b.pcs:
                    step(ins[pc], regs, None, None)
                for s in b.succs:
                    new = dict(regs) if s not in state_in else join(state_in[s], regs)
                    if new != state_in.get(s):
                        state_in[s] = new
                        changed = True
            if not changed:
                break
        else:
            return cache[entry]         # (no fixed point: nothing proven)
        events, calls = [], []
        for b in blocks:
            if b.start in state_in:
                regs = dict(state_in[b.start])
                for pc in b.pcs:
                    step(ins[pc], regs, events, calls)
        cache[entry] = (events, calls)
        return cache[entry]

    def step(x, regs, events, calls):
        i = x.i
        if i is None:
            return
        mn, ops = x.mn, i.operands
        if x.kind == "bl":
            t = g.resolve(x.target)
            if calls is not None:
                calls.append((x.pc, t, regs.get(0)))
            size = None
            if t in alloc_at:
                v = regs.get(alloc_at[t])
                if v and v[0] == "c" and 0 < v[1] < 1 << 32:
                    size = v[1]
            for k in list(regs):
                if k < 19 or k == 30 or 32 <= k < 64:
                    del regs[k]
            if size is not None:
                regs[0] = ("new", size, frozenset([x.pc]))
            return
        if x.kind == "blr":
            for k in list(regs):
                if k < 19 or k == 30 or 32 <= k < 64:
                    del regs[k]
            return
        if x.kind in ("b", "cond", "br", "ret"):
            return
        if events is not None and (mn in ("str", "stur") or mn == "stp") and not i.writeback:
            mem = [o for o in ops if o.type == A.ARM64_OP_MEM]
            srcs = [o for o in ops if o.type == A.ARM64_OP_REG]
            if mem and not mem[0].mem.index:
                base = disasm.regkey(i.reg_name(mem[0].mem.base))
                for n, o in enumerate(srcs[:2] if mn == "stp" else srcs[:1]):
                    rname = i.reg_name(o.reg)
                    if rname.startswith("x"):
                        events.append((x.pc, regs.get(base), mem[0].mem.disp + 8 * n, regs.get(disasm.regkey(rname))))
        defs = [k for k in x.defs if k != 64]
        if not defs:
            return
        val = None
        d0 = ops[0] if ops and ops[0].type == A.ARM64_OP_REG else None
        dname = i.reg_name(d0.reg) if d0 is not None else ""
        dk = disasm.regkey(dname) if dname else None
        wide = dname.startswith("x")
        mask = (1 << 64) - 1 if wide else (1 << 32) - 1
        try:
            if mn in ("mov", "movz") and len(ops) == 2 and ops[1].type == A.ARM64_OP_IMM:
                val = ("c", (ops[1].imm << (ops[1].shift.value if ops[1].shift.type else 0)) & mask)
            elif mn == "mov" and len(ops) == 2 and ops[1].type == A.ARM64_OP_REG and "." not in i.op_str:
                sk = disasm.regkey(i.reg_name(ops[1].reg))
                src = ("c", 0) if sk is None else regs.get(sk)
                if src and (wide or src[0] == "c") and (sk is None or (sk < 32) == (dk is not None and dk < 32)):
                    val = src if wide else ("c", src[1] & mask)
            elif mn == "movn" and ops[1].type == A.ARM64_OP_IMM:
                val = ("c", ~(ops[1].imm << ops[1].shift.value) & mask)
            elif mn == "movk" and ops[1].type == A.ARM64_OP_IMM:
                old = regs.get(dk)
                if old and old[0] == "c":
                    sh = ops[1].shift.value if ops[1].shift.type else 0
                    val = ("c", (old[1] & ~(0xFFFF << sh) | (ops[1].imm << sh)) & mask)
            elif mn in ("adrp", "adr"):
                val = ("c", ops[1].imm)
            elif mn in ("ldr", "ldur") and wide and len(ops) == 2 and ops[1].type == A.ARM64_OP_MEM and not ops[1].mem.index:
                # (a relocated pointer of the image read at a constant address: a GOT slot, a vtable's address)
                src = regs.get(disasm.regkey(i.reg_name(ops[1].mem.base)))
                if src and src[0] == "c":
                    w = image.word(src[1] + ops[1].mem.disp)
                    if w is not None and image.base <= w < image.end:
                        val = ("c", w)
            elif mn in ("add", "sub") and len(ops) == 3 and ops[1].type == A.ARM64_OP_REG and ops[2].type == A.ARM64_OP_IMM:
                src = regs.get(disasm.regkey(i.reg_name(ops[1].reg)))
                imm = ops[2].imm << (ops[2].shift.value if ops[2].shift.type else 0)
                if src and src[0] == "c":
                    val = ("c", (src[1] + (imm if mn == "add" else -imm)) & mask)
        except (IndexError, AttributeError):
            val = None
        for k in defs:
            regs.pop(k, None)
        if val is not None and dk is not None and dk in defs:
            regs[dk] = val

    def vtable_of(v):
        return v[1] if v and v[0] == "c" and is_vtable(v[1]) else None

    def last_store(stores, calls, depth):
        """the vtable an object holds at offset 0 after the stores there [(pc, value)] and the calls on it [(pc,
        target)], in address order: an address, None (no store) or "unknown" (the last is no vtable, or a call that
        may store one the analysis cannot read)"""
        seq = [(pc, vtable_of(v) or "unknown") for pc, v in stores]
        seq += [(pc, last_vtable(t, depth + 1) if depth < DEPTH else "unknown") for pc, t in calls]
        last = None
        for _, vt in sorted(seq, key=lambda e: e[0]):
            if vt is not None:
                last = vt
        return last

    memo = {}

    def last_vtable(entry, depth=0):
        """the vtable a function leaves at its x0's offset 0, by its own stores and its calls with its x0 (last_store)"""
        if (entry, depth) not in memo:
            memo[entry, depth] = "unknown"      # (a call back into itself: unknown)
            events, calls = analyze(entry)
            memo[entry, depth] = last_store([(pc, v) for pc, base, off, v in events if base == ("arg", 0) and off == 0],
                                            [(pc, t) for pc, t, x0 in calls if x0 == ("arg", 0)], depth)
        return memo[entry, depth]

    def allocations(h):
        """[(vtable, size)] of the objects function h allocates and gives their last vtable, inline or by a call"""
        events, calls = analyze(h)
        objects = collections.defaultdict(lambda: ([], []))     # (sites, size) -> (stores, calls)
        for pc, base, off, v in events:
            if base and base[0] == "new" and off == 0:
                objects[base[1], base[2]][0].append((pc, v))
        for pc, t, x0 in calls:
            if x0 and x0[0] == "new":
                objects[x0[1], x0[2]][1].append((pc, t))
        out = []
        for (size, _), (stores, on) in objects.items():
            vt = last_store(stores, on, 0)
            if vt not in (None, "unknown"):
                out.append((vt, size))
        return out

    out = {}
    for label, v in vtables:
        sizes, where = set(), set()
        funcs = set()
        for pc, _ in g.adrp_refs(v):
            f = g.func_of(pc)
            if f is not None:
                funcs.add(f)
        candidates = set(funcs)
        for f in funcs:
            if last_vtable(f) == v:
                # (a constructor: its callers allocate)
                bl, _ = g.callers(f)
                for pc in bl:
                    h = g.func_of(pc)
                    if h is not None:
                        candidates.add(h)
        for h in sorted(candidates):
            for vt, size in allocations(h):
                if vt == v:
                    sizes.add(size)
                    where.add(g.name(h))
        if sizes:
            out[label] = (sorted(sizes), sorted(where))
    return out


def facts(repo, export):
    """the table's rows: the image's slots and proven sizes of vtables.txt's vtables"""
    vt = read_vtables(repo)
    image = Image(export)
    g = load_re(repo).Game(str(pathlib.Path(repo) / "games" / "oot"))
    sizes = prove_sizes(g, image, vt)
    rows = []
    for label, a in vt:
        s, w = sizes.get(label, ([], []))
        rows.append([label, f"{a:08x}", str(image.slots(a)), "|".join(f"{x:#x}" for x in s) or "-", ",".join(w) or "-"])
    return rows


def main():
    p = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    p.add_argument("--repo", type=pathlib.Path, default=pathlib.Path(__file__).resolve().parents[2])
    p.add_argument("--write", action="store_true", help=f"rewrite {FACTS} from the image (when it changes)")
    a = p.parse_args()
    export = export_dir(a.repo)
    if a.write:
        if export is None:
            sys.exit(f"vtables.py: --write needs the game's image (tools/re/re --game oot export)")
        if importlib.util.find_spec("capstone") is None:
            # (the decoder is in tools/re's venv, the main checkout's work/venv, as tools/re/re finds it)
            venv = main_checkout(a.repo) / "work" / "venv" / "bin" / "python"
            if not venv.exists():
                sys.exit(f"vtables.py: --write needs capstone and numpy: {venv} (tools/re/README.md)")
            return subprocess.run([str(venv), "-I", __file__] + sys.argv[1:]).returncode
        rows = facts(a.repo, export)
        text = render(rows)
        path = a.repo / FACTS
        if not path.exists() or path.read_text(encoding="utf-8") != text:
            path.write_text(text, encoding="utf-8")
            print(f"written: {FACTS}")
    rows = read_facts(a.repo) or []
    print(f"{len(rows)} vtables, {sum(r[3] != '-' for r in rows)} with a proven size (ounce lint checks them)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
