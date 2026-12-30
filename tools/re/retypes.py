"""re dec's types: libs' layouts and signatures as a Ghidra data type archive, made from the current tree and cached by
its hash (work/re/<game>/types/<key>.gdt).

libs is the one source: every header under libs/include is compiled by clang into DWARF (one translation unit, or
more when two headers define one name differently), with typedefs in namespace retypes that clang works out from libs'
own declarations:
  Sig_<address>_<n>    the function type of the libs function that ports or declares the game function at the address
                       (boundary.tsv's replace, guest_call and virtual_default rows, the slots of its virtual rows'
                       vtables, ports.tsv's rows), the object first for a member function. Both tables are made from
                       libs' declarations into the checkout's work/<game>/, never committed: `ounce tool tables`
                       brings them up to date and names them (tables())
  Vt_<class>           a GUEST_CLASS's vtable: each GUEST_VIRTUAL a code pointer of its type at its slot
  ImageAlias_<address>_<name>   an IMAGE_ALIAS of games/<game>/patches/image_symbols.h
Ghidra's DWARF importer turns that into the archive (ghidra/RetypesExport.java), each Vt_ the type of its class's
vtable pointer. re dec (recmd.py cmd_dec, ghidra/ReDec.java) applies them.

  python -I tools/re/retypes.py --game games/oot      build the archive of the current tree (re dec does it itself)
"""
import glob
import hashlib
import os
import re as regex
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
# (work/renderer/libs: the settings classes' headers, which the build that tables() runs makes)
INCLUDES = ["libs/include", "work/renderer/libs", "libs/include/vk", "runtime", "libs/include/host", "third_party/a64-kit/rt"]
FLAGS = ["-std=c++20", "-fno-exceptions", "-fno-rtti", "-O0", "-w", "-ferror-limit=0",
         # (every type the headers declare, used or not, each class whole)
         "-g", "-fno-eliminate-unused-debug-types", "-fstandalone-debug",
         # (a private member function's type is wanted too)
         "-fno-access-control"]
GHIDRA = "/opt/ghidra/support/analyzeHeadless"
PRELUDE = """namespace retypes {
// (a function's type as a plain function's: a member function's object first)
template <class R, class... A> auto Sig(R (*)(A...)) -> R (*)(A...);
template <class C, class R, class... A> auto Sig(R (C::*)(A...)) -> R (*)(C*, A...);
template <class C, class R, class... A> auto Sig(R (C::*)(A...) const) -> R (*)(const C*, A...);
template <class R, class... A> auto Sig(R (*)(A...) noexcept) -> R (*)(A...);
template <class C, class R, class... A> auto Sig(R (C::*)(A...) noexcept) -> R (*)(C*, A...);
template <class C, class R, class... A> auto Sig(R (C::*)(A...) const noexcept) -> R (*)(const C*, A...);
}"""
# (a probe line that fails for one of these reasons may compile in a later unit, with the headers moved there)
MISSING = regex.compile(r"no member named|undeclared identifier|no type named|unknown type name|incomplete type")


def headers():
    base = os.path.join(ROOT, "libs", "include")
    out = []
    for d, _, fs in os.walk(base):
        out += [os.path.relpath(os.path.join(d, f), base) for f in fs if f.endswith(".h")]
    return sorted(out)


def tsv(path):
    if not path or not os.path.exists(path):
        return []
    rows = [l.rstrip("\n").split("\t") for l in open(path) if not l.startswith("#")]
    return [dict(zip(rows[0], r)) for r in rows[1:]] if rows else []


_TABLES = {}


def tables(game):
    """{"boundary": path, "ports": path}: the tables made from libs' declarations, brought up to date by this checkout's
    ounce (`ounce tool tables <game>`: from the headers, no build needed); {} with a warning when it cannot"""
    if game not in _TABLES:
        ounce = os.path.join(ROOT, "ounce", "target", "release", "ounce")
        try:
            r = subprocess.run([ounce, "tool", "tables", os.path.basename(os.path.normpath(game))], cwd=ROOT,
                               capture_output=True, text=True)
            ok = r.returncode == 0
            err = r.stdout[-1500:] + r.stderr[-1500:]
        except OSError as e:
            ok, err = False, str(e)
        if not ok:
            print("retypes: ounce tool tables failed: the types lack libs' signatures:\n" + err, file=sys.stderr)
        _TABLES[game] = dict(l.split("\t", 1) for l in r.stdout.splitlines() if "\t" in l) if ok else {}
    return _TABLES[game]


def table(game, name):
    """a table's path (boundary, ports); None when ounce could not make it"""
    return tables(game).get(name)


def inputs(game):
    return [os.path.join(game, "patches", "image_symbols.h"), table(game, "boundary"), table(game, "ports"),
            os.path.abspath(__file__), os.path.join(HERE, "ghidra", "RetypesExport.java")]


def key(game):
    """the archive's cache key: the headers, the tables it reads, this tool and its Ghidra script"""
    h = hashlib.sha256()
    base = os.path.join(ROOT, "libs", "include")
    for f in headers():
        h.update(f.encode() + b"\0")
        h.update(open(os.path.join(base, f), "rb").read())
    inventory = table(game, "boundary")
    settings = sorted(glob.glob(os.path.join(ROOT, "libs", "settings", "*")))
    for f in inputs(game) + settings:
        if f and os.path.exists(f):
            data = open(f, "rb").read()
            if f == inventory:
                # (without its declared column, file:line: where a declaration is says nothing of its type)
                data = b"\n".join(l.rsplit(b"\t", 1)[0] for l in data.splitlines())
            h.update(data)
    return h.hexdigest()[:16]


def ident(s):
    return regex.sub(r"\W", "_", s.replace("::", "_"))


def split_sig(sig):
    """boundary.tsv's signature ("float(const game::ActorSlot &) const"): (result, [parameters], qualifiers), or None"""
    s, quals = sig.strip(), []
    while True:
        m = regex.search(r"\s*\b(const|volatile|noexcept)$|\s*(&&?)$", s)
        if not m or s.endswith(")"):
            break
        quals.insert(0, m.group(1) or m.group(2))
        s = s[:m.start()]
    if not s.endswith(")"):
        return None
    depth = 0
    for i in range(len(s) - 1, -1, -1):
        depth += {")": 1, "(": -1}.get(s[i], 0)
        if depth == 0:
            break
    ret, inner, params, cur, d = s[:i].strip(), s[i + 1:-1], [], "", 0
    for ch in inner:
        d += {"(": 1, "<": 1, "[": 1, ")": -1, ">": -1, "]": -1}.get(ch, 0)
        if ch == "," and d == 0:
            params.append(cur.strip())
            cur = ""
        else:
            cur += ch
    if cur.strip() and cur.strip() != "void":
        params.append(cur.strip())
    return ret, params, quals


def boundary_sig(row):
    """the plain function type of a boundary row, from its declared signature and registers: a member function (one
    register more than its parameters) takes its object first. None when it cannot be told"""
    sp = split_sig(row.get("signature", ""))
    if not sp or "(" in sp[0]:
        return None
    ret, params, quals = sp
    regs = [r for r in row.get("registers", "-").split(",") if r and r != "-" and r != "x8"]
    if any("..." in p for p in params):
        return None
    if len(regs) == len(params) + 1 and "::" in row["symbol"]:
        cls = row["symbol"].rsplit("::", 1)[0]
        params = [("const " if "const" in quals else "") + cls + " *"] + params
    elif len(regs) != len(params):
        return None
    return "%s (*)(%s)" % (ret, ", ".join(params))


def alias_names(game):
    """an image alias's label in Ghidra (agl_s_pScratchHeap) -> libs' name (agl::s_pScratchHeap)"""
    p = os.path.join(game, "patches", "image_symbols.h")
    if not os.path.exists(p):
        return {}
    return {ident(m.group(1)): m.group(1) for m in regex.finditer(r"^IMAGE_ALIAS\(0x[0-9a-fA-F]+,\s*([\w:]+)\)", open(p).read(), regex.M)}


def probes(game, u64):
    """the typedef lines: [(line, what it is for)]. u64(address) reads the image (a vtable's slots)"""
    out, seen = [], {}
    b = tsv(table(game, "boundary"))

    def sig(addr, sym, why, typ=None):
        n = seen.setdefault(addr, [])
        if sym in n:
            return
        n.append(sym)
        out.append(("using Sig_%08x_%d = %s;" % (addr, len(n) - 1, typ or "decltype(retypes::Sig(&%s))" % sym),
                    why + " " + sym))

    vts = {}
    for r in b:
        kind, sym = r.get("kind"), r.get("symbol", "")
        addr = int(r.get("address", "0"), 16)
        if kind in ("replace", "guest_call", "virtual_default") and addr:
            sig(addr, sym, kind + " " + r["label"], boundary_sig(r))
        elif kind == "virtual_is":
            # (vt_uniform_block+0x28=ubo_alignment_get: the slot holds that game function in the class's own vtable;
            # the slot is named by it, a code pointer of no known type)
            m = regex.match(r".*\+(0x[0-9a-f]+)=(.+)$", r["label"])
            if m:
                vts.setdefault(sym.rsplit("::", 1)[0], {}).setdefault(int(m.group(1), 16), (ident(m.group(2)), None))
        elif kind == "virtual":
            cls, meth = sym.rsplit("::", 1)
            slot = int(r["label"].rsplit("+", 1)[1], 16)
            vts.setdefault(cls, {})[slot] = (meth, sym)
            if addr:
                try:
                    f = u64(addr + slot)
                except Exception:
                    f = 0
                if f:
                    sig(f, sym, "virtual " + r["label"], boundary_sig(r))
    for r in tsv(table(game, "ports")):
        if r.get("symbol") and r.get("address"):
            sig(int(r["address"], 16), r["symbol"], "port " + r["how"])
    for cls, slots in sorted(vts.items()):
        fields, at = [], 0
        for slot in sorted(slots):
            if slot % 8 or slot < at:
                continue
            if slot > at:
                fields.append("char reserved%x[0x%x];" % (at, slot - at))
            name, sym = slots[slot]
            fields.append(("decltype(retypes::Sig(&%s)) %s;" % (sym, name)) if sym else "void (*%s)();" % name)
            at = slot + 8
        out.append(("struct Vt_%s { %s };" % (ident(cls), " ".join(fields)), "vtable " + cls))
    p = os.path.join(game, "patches", "image_symbols.h")
    if os.path.exists(p):
        for m in regex.finditer(r"^IMAGE_ALIAS\((0x[0-9a-fA-F]+),\s*([\w:]+)\)", open(p).read(), regex.M):
            out.append(("using ImageAlias_%08x_%s = decltype(%s);" % (int(m.group(1), 16), ident(m.group(2)), m.group(2)),
                        "alias " + m.group(2)))
    return out


def sig_names(lines):
    """Sig_<address>_<n> -> what it is for, from the probes"""
    return {m.group(1): why for p, why in lines for m in [regex.match(r"using (Sig_\w+) =", p)] if m}


def compile_units(tmp, game, u64):
    """every header and probe compiled into DWARF in as few units as compile: a header whose definitions clash with an
    earlier one's moves to the next unit, a probe that names what its unit lacks too; any other failing probe, and a
    header that fails alone, is dropped. Returns the objects and the notes ([text])"""
    groups = [headers()]
    pgroups = [probes(game, u64)]
    open(os.path.join(tmp, "sigs.tsv"), "w").write("".join("%s\t%s\n" % kv for kv in sorted(sig_names(pgroups[0]).items())))
    incs = sum([["-I", os.path.join(ROOT, i)] for i in INCLUDES], [])
    notes = []
    pre = PRELUDE.count("\n") + 1
    for _ in range(16):
        objs, again = [], False
        for gi, grp in enumerate(groups):
            src = os.path.join(tmp, "types%d.cpp" % gi)
            lines = ['#include "%s"' % h for h in grp] + [PRELUDE, "namespace retypes {"] + [p for p, _ in pgroups[gi]] + ["}"]
            open(src, "w").write("\n".join(lines) + "\n")
            obj = src[:-4] + ".o"
            r = subprocess.run(["clang++"] + FLAGS + incs + ["-c", src, "-o", obj], capture_output=True, text=True)
            if r.returncode == 0:
                objs.append(obj)
                continue
            bad, cur = {}, None
            for l in r.stderr.splitlines():
                m = regex.match(r"In file included from .*types%d\.cpp:(\d+):" % gi, l)
                if m:
                    cur = int(m.group(1)) if cur is None else cur
                    continue
                m = regex.match(r".*types%d\.cpp:(\d+):\d+: (?:fatal )?error: (.*)" % gi, l)
                if m:
                    bad.setdefault(int(m.group(1)), m.group(2))
                    cur = None
                    continue
                m = regex.match(r"\S+:\d+:\d+: (?:fatal )?error: (.*)", l)
                if m:
                    if cur is not None:
                        bad.setdefault(cur, m.group(1))
                    cur = None
                elif not l.startswith(" ") and "In file included" not in l:
                    cur = None
            if not bad:
                sys.exit("retypes: unit %d fails and names no line:\n%s" % (gi, r.stderr[-3000:]))
            again = True
            nh, p0 = len(grp), len(grp) + pre + 2
            move_h, move_p, drop_p = [], [], []
            for n, err in sorted(bad.items()):
                if 1 <= n <= nh:
                    move_h.append(grp[n - 1])
                    notes.append("MOVED %s to unit %d: %s" % (grp[n - 1], gi + 1, err))
                elif p0 <= n < p0 + len(pgroups[gi]):
                    p = pgroups[gi][n - p0]
                    (move_p if MISSING.search(err) and gi + 1 < 8 else drop_p).append((p, err))
            if len(grp) == 1 and move_h:
                notes.append("DROPPED %s: it fails alone" % grp[0])
                move_h = []
                groups[gi] = []
            groups[gi] = [h for h in groups[gi] if h not in move_h]
            gone = set(p[0] for p, _ in move_p + drop_p)
            pgroups[gi] = [p for p in pgroups[gi] if p[0] not in gone]
            if not move_h and gi + 1 == len(groups):
                drop_p += move_p   # (no later unit has other headers)
                move_p = []
            for p, err in drop_p:
                notes.append("NOTYPE %s (%s): %s" % (p[1], regex.sub(r"^using (\w+) =.*|^struct (\w+).*", lambda m: m.group(1) or m.group(2), p[0]), err))
            if move_h or move_p:
                if gi + 1 == len(groups):
                    groups.append([])
                    pgroups.append([])
                groups[gi + 1] = sorted(set(groups[gi + 1]) | set(move_h))
                pgroups[gi + 1] += [p for p, _ in move_p]
            break
        if not again:
            return objs, notes
    sys.exit("retypes: the units did not settle")


def archive(game, u64, log=print):
    """the archive of the current tree: built when its key has none (under a lock, ~40 s). Returns (path, its notes,
    {Sig_<address>_<n>: what it is for})"""
    import kit   # (on the path of re, which calls this)
    work = os.environ.get("OUNCE_WORK") or os.path.join(main_root(), "work")
    d = os.path.join(work, "re", os.path.basename(os.path.normpath(game)), "types")
    os.makedirs(d, exist_ok=True)
    k = key(game)
    gdt = os.path.join(d, k + ".gdt")
    with open(os.path.join(d, "build.lock"), "w") as lk:
        kit.hold(lk)
        if not os.path.exists(gdt):
            log("// re dec: libs' types changed: building their archive (%s, ~40 s)" % os.path.relpath(gdt, work))
            build(game, u64, gdt)
            olds = sorted((os.path.getmtime(os.path.join(d, f)), f) for f in os.listdir(d) if f.endswith(".gdt"))
            for _, f in olds[:-8]:
                for x in (f, f[:-4] + ".txt", f[:-4] + ".sigs"):
                    if os.path.exists(os.path.join(d, x)):
                        os.remove(os.path.join(d, x))
    rep, sg = gdt[:-4] + ".txt", gdt[:-4] + ".sigs"
    sigs = dict(l.rstrip("\n").split("\t", 1) for l in open(sg)) if os.path.exists(sg) else {}
    return gdt, (open(rep).read().splitlines() if os.path.exists(rep) else []), sigs


def build(game, u64, gdt):
    with tempfile.TemporaryDirectory(prefix="retypes") as tmp:
        objs, notes = compile_units(tmp, game, u64)
        so = os.path.join(tmp, "types.so")
        subprocess.run(["clang++", "-shared", "-nostdlib", "-fuse-ld=lld", "-o", so] + objs, check=True)
        proj = os.path.join(tmp, "proj")
        os.mkdir(proj)
        rep = os.path.join(tmp, "report.txt")
        open(rep, "w").write("".join(n + "\n" for n in notes))
        r = subprocess.run([GHIDRA, proj, "retypes", "-import", so, "-noanalysis", "-scriptPath",
                            os.path.join(HERE, "ghidra"), "-postScript", "RetypesExport.java", gdt[:-4] + ".part.gdt", rep,
                            "-deleteProject"], capture_output=True, text=True, env=dict(os.environ, GHIDRA_MAXMEM="4G"))
        if not os.path.exists(gdt[:-4] + ".part.gdt"):
            sys.exit("retypes: Ghidra wrote no archive:\n" + "\n".join(
                l for l in (r.stdout + r.stderr).splitlines() if regex.search(r"ERROR|Exception|RetypesExport", l))[-4000:])
        open(gdt[:-4] + ".txt", "w").write(open(rep).read())
        open(gdt[:-4] + ".sigs", "w").write(open(os.path.join(tmp, "sigs.tsv")).read())
        os.replace(gdt[:-4] + ".part.gdt", gdt)


def main_root():
    g = os.path.join(ROOT, ".git")
    if os.path.isfile(g):
        line = open(g).read().strip()
        if line.startswith("gitdir:"):
            return os.path.dirname(os.path.dirname(os.path.dirname(line.split(":", 1)[1].strip())))
    return ROOT


if __name__ == "__main__":
    sys.path.insert(0, HERE)
    import recmd
    game = os.path.join(ROOT, sys.argv[sys.argv.index("--game") + 1]) if "--game" in sys.argv else os.path.join(ROOT, "games", "oot")
    g = recmd.Game(game, None)
    path, notes, _ = archive(game, g.u64)
    print(path)
    print("\n".join(notes))
