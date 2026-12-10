#!/usr/bin/env python3
"""The boundary between libs and the game, counted (work/handover/review/boundary.md, Tables 1 and 4).

census.py [--repo <checkout>] [--write]

Prints each mechanism's count per subsystem: the lists that declare the boundary (counted where they are) and the uses
of the lifting concepts in libs/ and hrhost/ (per subsystem: libs/src/<sub>, libs/include/<sub>, nn/<sub> as <sub>).
tools/boundary/counts.tsv holds the counts as committed: the lint (libs/tools/lint.py, meson test --suite libs) fails
when one grows past its row. Porting makes them shrink; --write records the new counts (commit counts.tsv with the
change that moved them, so the diff shows the pile going down, or why it grew).
"""
import argparse
import collections
import pathlib
import re
import sys

COUNTS = "tools/boundary/counts.tsv"
SUFFIXES = {".h", ".hpp", ".c", ".cpp"}

# (mechanism, pattern) counted in libs/ and hrhost/, per subsystem, in code (comments and strings left out)
USES = [
    ("has_virtuals", r"\bHasVirtuals\s*\("),
    ("is_engine_object", r"\bIsEngineObject\s*\("),
    ("addresses_use", r"\baddresses\s*\.\s*p[A-Z]\w*"),
    ("hr_p_use", r"\bhr_p[A-Z]\w*"),
    ("engine_p_use", r"\bengine::p[A-Z]\w*"),
    ("weak", r"__attribute__\s*\(\(\s*weak\s*\)\)"),
]
# (mechanism, pattern) banned in libs/ and hrhost/: the untyped calls of the game's code that GUEST_VIRTUAL and
# GUEST_CODE replaced (docs/boundary.md, "Banned"). Each use is an error of the lint, whatever counts.tsv says; they
# have no row there. RunCode is GuestCall's own (hrhost/guest_call.h, which the generated bodies call), nobody else's
BANNED = [
    ("call_virtual", r"\bCallVirtual\s*<"),
    ("call_code", r"\bCallCode\s*<"),
    ("get_virtual", r"\bGetVirtual\s*\("),
    ("slot_constant", r"\bkVirtual_\w+\s*="),
    ("run_code", r"\bRunCode\s*\("),
]
BANNED_EXEMPT = {("run_code", "hrhost/guest_call.h")}
# (hrhost's wrappers: a cast of an untyped pointer to a libs type, which a function declared with libs' types needs not;
# a patch goes on the libs declaration itself, docs/boundary.md)
HRHOST_CAST = ("hrhost_cast", r"\b(?:static|reinterpret)_cast\s*<\s*(?:const\s+)?(?:agl|gsys|sead|engine|tera|game|nn)::[\w:]+\s*(?:const\s*)?[*&]+\s*>")
PATCHES = "games/oot/patches"
IMAGE_SYMBOLS = f"{PATCHES}/image_symbols.h"
# (the game functions libs and hrhost call by a GUEST_CALL declaration, and those they replace by a GUEST_REPLACE,
# GUEST_HOOK or GUEST_WRAP one: the inventory ounce tool boundary writes)
BOUNDARY = "games/oot/boundary.tsv"
CALL_LIST = "libs/include/engine/engine_CallList.h"
CALLS = "libs/include/engine/engine_Calls.h"
HR_HOST = "hrhost/hr_host.h"
HR_HOST_IMPORTS = "/* ---- what hrhost/ calls in the game's patches"


def strip(text):
    """Comments and the insides of strings blanked"""
    text = re.sub(r"/\*.*?\*/", lambda m: re.sub(r"[^\n]", " ", m.group(0)), text, flags=re.S)
    text = re.sub(r"//[^\n]*", "", text)
    return re.sub(r'"(?:[^"\\\n]|\\.)*"', '""', text)


def subsystem(rel):
    parts = rel.split("/")
    if parts[0] != "libs":
        return parts[0]
    sub = parts[2] if len(parts) > 3 else "-"
    if sub == "nn" and len(parts) > 4:
        sub = parts[3]
    return sub


def sources(repo):
    """libs' and hrhost's sources: (path relative to the repo, the code without comments and strings)"""
    repo = pathlib.Path(repo)
    for d in ("libs/include", "libs/src", "hrhost"):
        for p in sorted((repo / d).rglob("*")):
            if p.suffix in SUFFIXES and p.is_file():
                yield p.relative_to(repo).as_posix(), strip(p.read_text(encoding="utf-8", errors="replace"))


def banned(repo):
    """Each use of a banned mechanism: (mechanism, file, line)"""
    out = []
    for rel, code in sources(repo):
        for name, pattern in BANNED:
            if (name, rel) in BANNED_EXEMPT:
                continue
            out += [(name, rel, code.count("\n", 0, m.start()) + 1) for m in re.finditer(pattern, code)]
    return out


def count(repo):
    repo = pathlib.Path(repo)
    out = collections.Counter()
    for rel, code in sources(repo):
        for name, pattern in USES + ([HRHOST_CAST] if rel.startswith("hrhost/") else []):
            n = len(re.findall(pattern, code))
            if n:
                out[name, subsystem(rel)] += n

    read = lambda rel: strip((repo / rel).read_text(encoding="utf-8")) if (repo / rel).exists() else ""
    image = read(IMAGE_SYMBOLS)
    for kind in ("IMAGE_FN", "IMAGE_DATA", "IMAGE_ALIAS"):
        out[kind.lower(), "image_symbols"] = len(re.findall(rf"^\s*{kind}\(", image, re.M))
    by_address = collections.Counter(re.findall(r"^\s*(?:IMAGE_FN|IMAGE_DATA|IMAGE_ALIAS)\((0x[0-9a-fA-F]+)", image, re.M))
    out["extra_name", "image_symbols"] = sum(n - 1 for n in by_address.values())
    # (a guest call, a patch (replace, hook), a virtual function, per subsystem of the header that declares it: its
    # declared column, file:line)
    # (a virtual function (virtual), a class test (virtual_is) and a call through a code pointer (code) once per
    # declaration, whatever vtables or targets it names; a code call of no known target: code_unchecked; a virtual
    # function of a class of no known vtable, GUEST_CLASS(): virtual_unchecked)
    inventory = repo / BOUNDARY
    if inventory.exists():
        seen = set()
        for line in inventory.read_text(encoding="utf-8").splitlines():
            cols = line.split("\t")
            if len(cols) != 9:
                continue
            kind = cols[0]
            if cols[0] == "code" and cols[1] == "-":
                kind = "code_unchecked"
            elif cols[0] == "virtual" and cols[1].startswith("-+"):
                kind = "virtual_unchecked"
            if kind in ("virtual", "virtual_is", "code", "code_unchecked", "virtual_unchecked"):
                if (kind, cols[6], cols[8]) in seen:
                    continue
                seen.add((kind, cols[6], cols[8]))
            if kind in ("guest_call", "replace", "hook", "wrap", "virtual", "virtual_is", "code", "code_unchecked", "virtual_unchecked"):
                out[kind, subsystem(cols[8].rsplit(":", 1)[0])] += 1

    call_list = read(CALL_LIST)
    for kind in ("ENGINE_CALL", "ENGINE_SLOT", "ENGINE_DATA", "ENGINE_PLACE", "ENGINE_ADDRESS"):
        out[kind.lower(), "engine_CallList"] = len(re.findall(rf"^\s*{kind}\(", call_list, re.M))
    m = re.search(r"struct Addresses \{(.*?)\n\};", read(CALLS), re.S)
    out["address_field", "engine_Calls"] = len(re.findall(r"\bvoid\s*\*\s*p\w+\s*=", m.group(1))) if m else 0

    # (hr_host.h: hrhost's entries the game's patches call, then what hrhost calls in the game's patches)
    hr_host = (repo / HR_HOST).read_text(encoding="utf-8") if (repo / HR_HOST).exists() else ""
    cut = hr_host.find(HR_HOST_IMPORTS)
    declared, imports = strip(hr_host[:cut] if cut >= 0 else hr_host), strip(hr_host[cut:]) if cut >= 0 else ""
    out["hr_host_entry", "hr_host"] = len(set(re.findall(r"\b(hr_host_\w+)\s*\(", declared)))
    out["hr_host_import", "hr_host"] = len(set(re.findall(r"^\s*[A-Za-z_][\w \t*]*?\b(\w+)\s*\([^;]*\)\s*;", imports, re.M)))

    for p in sorted((repo / PATCHES).glob("*.c")):
        code = strip(p.read_text(encoding="utf-8", errors="replace"))
        for kind in ("PATCH_FUNC", "PATCH_AT", "PATCH_AT_SITE", "GUEST_FN"):
            n = len(re.findall(rf"^\s*{kind}\(", code, re.M))
            if n:
                out[kind.lower(), "patches"] += n
        n = len(re.findall(r"\bcount_call\s*\(", code))
        if n:
            out["count_call", "patches"] += n
    return {k: v for k, v in out.items() if v}


def read_counts(repo):
    path = pathlib.Path(repo) / COUNTS
    rows = {}
    if path.exists():
        for line in path.read_text(encoding="utf-8").splitlines()[1:]:
            if line and not line.startswith("#"):
                m, s, n = line.split("\t")
                rows[m, s] = int(n)
    return rows


def write_counts(repo, counts):
    text = "mechanism\tsubsystem\tcount\n" + "".join(f"{m}\t{s}\t{n}\n" for (m, s), n in sorted(counts.items()))
    path = pathlib.Path(repo) / COUNTS
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text, encoding="utf-8")


def check(repo):
    """The lint's errors: each use of a banned mechanism, each count above its row in counts.tsv"""
    errors = [f"[banned] {name} in {rel}:{line}: use GUEST_VIRTUAL / GUEST_CODE (docs/boundary.md)" for name, rel, line in banned(repo)]
    if not (pathlib.Path(repo) / COUNTS).exists():
        return errors + [f"{COUNTS}: missing (tools/boundary/census.py --write)"]
    have, now = read_counts(repo), count(repo)
    return errors + [f"{COUNTS}: [boundary-grew] {m} in {s}: {n}, the file says {have.get((m, s), 0)}: port it away, or record "
              f"why it grows (tools/boundary/census.py --write, committed with the change)"
              for (m, s), n in sorted(now.items()) if n > have.get((m, s), 0)]


def main():
    p = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    p.add_argument("--repo", type=pathlib.Path, default=pathlib.Path(__file__).resolve().parents[2])
    p.add_argument("--write", action="store_true", help=f"record the counts in {COUNTS}")
    a = p.parse_args()
    now, have = count(a.repo), read_counts(a.repo)
    width = max(len(m) for m, _ in now) + 2
    for (m, s), n in sorted(now.items()):
        was = have.get((m, s))
        print(f"{m:<{width}}{s:<16}{n:>6}" + ("" if was in (None, n) else f"   (file: {was})"))
    totals = collections.Counter()
    for (m, _), n in now.items():
        totals[m] += n
    print("totals: " + ", ".join(f"{m} {n}" for m, n in sorted(totals.items())))
    for name, rel, line in banned(a.repo):
        print(f"[banned] {name} in {rel}:{line}")
    if a.write:
        write_counts(a.repo, now)
        print(f"written: {COUNTS}")
    gone = sorted(k for k in have if k not in now or now[k] < have[k])
    if gone and not a.write:
        print(f"{len(gone)} counts went down: --write records them")
    return 0


if __name__ == "__main__":
    sys.exit(main())
