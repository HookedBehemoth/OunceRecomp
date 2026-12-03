"""Patches of the game that do not run, or run less often, when libs' code replaces game functions (hr.spine).

    work/venv's python tools/re/lost_patches.py list
        the patches in replaced functions and in the functions these call (about 3 minutes)
          inside   in a replaced function: does not run
          only     in a function that only replaced functions call: does not run
          shared   in a function that a replaced function calls and others call too: may run less often
          +G       the same, and libs calls the function as the game's (GUEST_FN): usually harmless
          deep     reached from a replaced function over more than one call
        HAND: s_called_by_hand in frame_spine.c names a call that does its work
    ... lost_patches.py count
        puts a counter into each patch (in games/oot/patches: undo with git checkout) and prints them in the log at the
        presents 900 and 1200. Build and run with hr.spine on and off
    ... lost_patches.py compare <run on> <run off> [more pairs]
        the patches that ran less than 85% as often with hr.spine on, from the run folders' log.txt

Run from the root of the checkout. `list` misses calls through pointers; `count` sees only what the runs reach: use both."""
import collections
import glob
import json
import os
import re
import sys

PATCHES = "games/oot/patches/"
IDS = "work/lost_patches_ids.json"
PATCH = re.compile(r"^PATCH_(FUNC|AT_SITE|AT|NOP|WORD|SKIP)\((0x[0-9a-f]+),([^;{]*)", re.M)
GAME_CALLS = ("frame_spine.c", "frame_spine_draw.c", "rt_slots.c", "mesh_system.c", "cull_lists.c")
OWN_FILES = ("frame_spine.c", "frame_spine_draw.c", "eng_jobs.c")   # (their PATCH_FUNCs are the replacements)


def read_patches():
    found = []
    for path in sorted(glob.glob(PATCHES + "*.c")):
        text = open(path).read()
        for m in PATCH.finditer(text):
            kind, body = m[1], ""
            parts = [x.strip() for x in re.split(r",(?![^(]*\))", m[3])]
            at = {"FUNC": 4, "AT": 3, "AT_SITE": 3}.get(kind)
            name = parts[at] if at is not None and len(parts) > at else "-"
            mode = parts[1] if kind.startswith("AT") and len(parts) > 1 else ""
            if kind == "FUNC":
                body = text[m.end():text.find("\n}", m.end())]
            found.append((os.path.basename(path), text.count("\n", 0, m.start()) + 1, kind, int(m[2], 16), name, mode, body))
    return found


def table(text, name):
    start = text.index(name)
    return text[start:text.index("};", start)]


def list_patches():
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    import numpy as np
    import recmd
    game = recmd.Game("games/oot")
    patches = read_patches()
    spine = open(PATCHES + "frame_spine.c").read()
    replaced = {p[3] for p in patches if p[2] == "FUNC" and re.search(r"spine\(\)|spine_render_job|spine_any\(\)", p[6])}
    replaced |= {int(a, 16) for a in re.findall(r'\{(0x[0-9a-f]+), \d+, "', table(spine, "s_replaced[] = {"))}
    by_hand = {int(a, 16) for a in re.findall(r'\{(0x[0-9a-f]+), "', table(spine, "s_called_by_hand[] = {"))}
    kept = set()   # libs calls these as the game's
    for f in GAME_CALLS:
        kept |= {int(a, 16) for a in re.findall(r"GUEST_FN\((0x[0-9a-f]+)", open(PATCHES + f).read())}

    callers, callees = collections.defaultdict(set), collections.defaultdict(set)
    bl_s, bl_t, b_s, b_t = game.calls()
    for site, target in list(zip(bl_s.tolist(), bl_t.tolist())) + list(zip(b_s.tolist(), b_t.tolist())):
        f = game.func_of(site)
        if f is not None:
            callers[game.resolve(target)].add(f)
            callees[f].add(game.resolve(target))
    words = game.mem[:len(game.mem) // 8 * 8].view("<u8")
    pointed_to = set(np.unique(words[np.isin(words, np.array(game.entries))]).tolist())

    dead, taken, changed = set(replaced), {}, True
    while changed:
        changed = False
        for f in {c for d in dead for c in callees[d]} - dead:
            if f in kept or not callers[f] <= dead:
                continue
            if f not in taken:
                taken[f] = f in pointed_to or bool(game.adrp_refs(f))
            if not taken[f]:
                dead.add(f)
                changed = True
    reached, todo = set(dead), list(dead)
    while todo:
        for c in callees[todo.pop()]:
            if c not in reached and c not in kept:
                reached.add(c)
                todo.append(c)

    rows = []
    for p in patches:
        f = game.func_of(p[3])
        if f is None or (p[2] == "FUNC" and p[3] in replaced and p[0] in OWN_FILES):
            continue
        if f in replaced:
            how = "inside"
        elif f in dead:
            how = "only"
        elif callers[f] & dead:
            how = "shared+G" if f in kept else "shared"
        elif f in reached:
            how = "deep"
        else:
            continue
        rows.append((how, p, game.name(f)))
    print(f"{len(patches)} patches, {len(replaced)} replaced functions, {len(dead)} functions that do not run")
    for how, p, name in sorted(rows, key=lambda r: (r[0], r[1][0], r[1][1])):
        print(f"{how:9} {p[0]}:{p[1]} {p[2]} {p[5]} {p[3]:#x} {p[4]} in {name}{' HAND' if p[3] in by_hand else ''}")


def add_counters():
    ids = []
    for path in sorted(glob.glob(PATCHES + "*.c")):
        text, out, pos = open(path).read(), [], 0
        for m in re.finditer(r"^PATCH_(FUNC|AT|FUNC_SYM)\(", text, re.M):
            i, depth = m.end(), 1
            while depth:
                depth += (text[i] == "(") - (text[i] == ")")
                i += 1
            while text[i].isspace():
                i += 1
            if text[i] != "{":
                continue
            out.append(text[pos:i + 1] + " { extern long long tst_c[]; __atomic_fetch_add(&tst_c[%d], 1, __ATOMIC_RELAXED); } " % len(ids))
            pos = i + 1
            ids.append((os.path.basename(path), text.count("\n", 0, m.start()) + 1, text[m.start():i].split("\n")[0][:110]))
        if out:
            open(path, "w").write("".join(out) + text[pos:])
    values = ", ".join("tst_c[i + %d]" % k for k in range(8))
    path = PATCHES + "patch_log.c"
    text = open(path).read()
    text = text.replace("void patches_frame(void) {", """long long tst_c[%d];
void patches_frame(void) {
    { static int k; k++; if (k == 900 || k == 1200) for (int i = 0; i < %d; i += 8) hos_log("TSTC %%d at %%d: %s", i, k, %s); }
""" % (len(ids) + 16, len(ids), " ".join(["%lld"] * 8), values), 1)
    open(path, "w").write(text)
    json.dump(ids, open(IDS, "w"))
    print(len(ids), "counters")


def read_counts(run):
    counts = {}
    for line in open(os.path.join(run, "log.txt"), errors="replace"):
        m = re.search(r"TSTC (\d+) at (\d+):((?: -?\d+)+)", line)
        if m and m[2] == "900":
            for k, v in enumerate(m[3].split()):
                counts[int(m[1]) + k] = int(v)
    return counts


def compare(runs):
    pairs = [(read_counts(on), read_counts(off)) for on, off in zip(runs[::2], runs[1::2])]
    for i, (name, line, text) in enumerate(json.load(open(IDS))):
        counts = [(on.get(i, 0), off.get(i, 0)) for on, off in pairs]
        if sum(c[0] for c in counts) < 0.85 * sum(c[1] for c in counts):
            print(f"{name}:{line} {text[:80]}  on/off " + " ".join("%d/%d" % c for c in counts))


if __name__ == "__main__":
    command = sys.argv[1] if len(sys.argv) > 1 else ""
    if command == "list":
        list_patches()
    elif command == "count":
        add_counters()
    elif command == "compare" and len(sys.argv) >= 4 and len(sys.argv) % 2 == 0:
        compare(sys.argv[2:])
    else:
        sys.exit(__doc__)
