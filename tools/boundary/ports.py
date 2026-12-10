#!/usr/bin/env python3
"""The ports map: each game function libs ports, and where (work/handover/review/accuracy.md, P3).

ports.py [--repo <checkout>] [--write]

games/oot/ports.tsv is generated, like games/oot/boundary.tsv: committed, and rewritten by --write only when it
changes. A row is one game function and one libs function that ports it, found one of these ways:
- replace, hook: a GUEST_REPLACE or GUEST_HOOK declaration (the inventory's rows, games/oot/boundary.tsv): every call
  of the game's function runs libs' (a port by construction);
- default: a GUEST_VIRTUAL_DEFAULT(slot, label, port) declaration: the member port is libs' port of label;
- citation: a comment beside a libs or hrhost declaration or definition of a function that names the game's function
  as f_<address> or by its label (games/oot/labels.txt): a trailing comment that begins with it
  ("void Init();   // f_8087fec0", "// texheap_owner_tag", "// engine: empty (f_80c97390)"), or the comment block just
  above that begins with it or ends its first line with it in parentheses ("/// f_81299720: the frame's vertices",
  "/// The holder's job ends (frame_list_end_submit)").

The check (the libs lint, libs/tools/lint.py) fails when ports.tsv is not what --write would write, when a label cited
in those places is not in games/oot/labels.txt, and, when the game's image is at hand (the tools/re export,
work/re/oot/export of the main checkout), when an f_<address> anywhere in libs or hrhost names no function entry of the
game (data is g_<address>).
"""
import argparse
import array
import collections
import os
import pathlib
import re
import subprocess
import sys

PORTS = "games/oot/ports.tsv"
BOUNDARY = "games/oot/boundary.tsv"
LABELS = "games/oot/labels.txt"
DIRS = ("libs/include", "libs/src", "hrhost")
SUFFIXES = {".h", ".hpp", ".c", ".cpp"}
HEADER = ("# The game functions libs ports, written by tools/boundary/ports.py --write from libs' and hrhost's sources and "
          "games/oot/boundary.tsv (docs/ports.md): do not edit\n")
COLUMNS = ["address", "label", "how", "symbol", "file"]

ADDR = r"f_[0-9a-fA-F]{8}"
LABEL = r"[a-z][a-z0-9]*(?:_[a-z0-9]+)+"
CITE = rf"(?:{ADDR}|{LABEL})"
# (a comment that begins with citations: "f_x", "f_x, f_y", "(f_x)", "f_x: ...", "label (...)", "engine: empty (f_x)")
HEAD_RE = re.compile(rf"^(?:engine:\s+[^()]*?\(\s*)?\(?\s*({CITE}(?:\s*,\s*{CITE})*)\s*(?:$|[):;,.]|\s+[(\-=]|\s+\+)")
# (a first line that ends with citations in parentheses: "... (f_x)", "... (label, label)")
TAIL_RE = re.compile(rf"\(\s*({CITE}(?:\s*,\s*{CITE})*)\s*\)\.?\s*$")
KEYWORDS = {"return", "if", "for", "while", "switch", "case", "else", "do", "using", "typedef", "static_assert",
            "sizeof", "new", "delete", "throw", "goto", "namespace", "decltype", "co_return", "alignof"}


# -- the sources: code and comments by line

TOKEN_RE = re.compile(r"//[^\n]*|/\*.*?(?:\*/|\Z)|\"(?:\\.|[^\"\\\n])*\"?|'(?:\\.|[^'\\\n])*'?", re.S)


def split_lines(text):
    """[(code, comment)] per line: the code with its comments and the insides of strings blanked, and the comments' text
    (several on a line joined by a space)"""
    code, com = [], [[]]
    pos = 0

    def put_code(s):
        parts = s.split("\n")
        code.append(parts[0])
        for p in parts[1:]:
            code.append("\n")
            com.append([])
            code.append(p)

    for m in TOKEN_RE.finditer(text):
        put_code(text[pos:m.start()])
        t = m.group(0)
        if t.startswith("//"):
            com[-1].append(t[2:])
        elif t.startswith("/*"):
            body = t[2:-2] if t.endswith("*/") else t[2:]
            lines = body.split("\n")
            com[-1].append(lines[0])
            for ln in lines[1:]:
                code.append("\n")
                com.append([ln])
            code.append(" ")
        else:
            code.append(t[0] + " " * (len(t) - 2) + t[-1] if len(t) > 1 else t)
        pos = m.end()
    put_code(text[pos:])
    lines = "".join(code).split("\n")
    return [(c, " ".join(x.strip() for x in k if x.strip())) for c, k in zip(lines, com)]


def balanced_strip(text, opener):
    """text without each opener(...) (a macro or attribute with its balanced parentheses)"""
    out = []
    i = 0
    for m in re.finditer(opener, text):
        if m.start() < i:
            continue
        j, depth = m.end(), 1
        while j < len(text) and depth:
            depth += {"(": 1, ")": -1}.get(text[j], 0)
            j += 1
        out.append(text[i:m.start()])
        i = j
    out.append(text[i:])
    return " ".join(out)


def clean_decl(text):
    text = re.sub(r"\[\[.*?\]\]", " ", text)
    for opener in (r"\bGUEST_\w+\s*\(", r"\b__attribute__\s*\(", r"\balignas\s*\(", r"\b__declspec\s*\(",
                   r"\bnoexcept\s*\("):
        text = balanced_strip(text, opener)
    while re.search(r"\btemplate\s*<", text):
        m = re.search(r"\btemplate\s*<", text)
        j, depth = m.end(), 1
        while j < len(text) and depth:
            depth += {"<": 1, ">": -1}.get(text[j], 0)
            j += 1
        text = text[:m.start()] + " " + text[j:]
    return " ".join(text.split())


NAME_RE = re.compile(r"((?:[A-Za-z_]\w*\s*(?:<[^()]*?>)?\s*::\s*)*(?:operator\s*(?:\(\)|[^\s(]+)|~?[A-Za-z_]\w*))\s*\($")


def function_name(stmt, cls):
    """the declared function's name, if the statement (before its ; or {) declares or defines one, else None"""
    text = clean_decl(stmt)
    if not text or text.startswith("#"):
        return None
    # (the first parenthesis outside template arguments)
    depth, k = 0, -1
    for j, c in enumerate(text):
        if c == "<":
            depth += 1
        elif c == ">":
            depth = max(0, depth - 1)
        elif c == "(" and depth == 0:
            k = j
            break
    if k < 0:
        return None
    m = NAME_RE.search(text[:k + 1])
    if not m:
        return None
    name = re.sub(r"\s+", "", m.group(1))
    prefix = text[:m.start()].strip()
    if re.search(r"[=.(]|->", prefix) or (prefix.split() or [""])[0] in KEYWORDS or name in KEYWORDS:
        return None
    if re.match(r"(?:struct|class|union|enum)\b", prefix) and "operator" not in name:
        return None
    rest = text[k:]
    depth, end = 0, None
    for j, c in enumerate(rest):
        depth += {"(": 1, ")": -1}.get(c, 0)
        if depth == 0:
            end = j
            break
    if end is None:
        return None
    after = rest[end + 1:].strip()
    if after and not re.match(r"(?:const\b|volatile\b|override\b|final\b|noexcept\b|&|->|=\s*(?:0|default|delete)\b|:|throw\b|$)", after):
        return None
    parts = name.split("::")
    is_ctor = parts[-1].startswith("~") or (len(parts) > 1 and parts[-1] == re.sub(r"<.*", "", parts[-2])) or \
        (cls is not None and parts[-1] == cls)
    if not prefix and not is_ctor:
        return None
    if prefix and not re.search(r"[A-Za-z_]", re.sub(r"\b(?:static|virtual|inline|constexpr|consteval|explicit|friend|extern|"
                                                        r"\"C\")\b", "", prefix)) and not is_ctor:
        return None
    return name


class Decl:
    __slots__ = ("name", "first", "last", "scope")

    def __init__(self, name, first, last, scope):
        self.name, self.first, self.last, self.scope = name, first, last, scope


def declarations(lines):
    """the functions declared or defined at namespace or class scope: Decl (name, first and last line, 0-based, of the
    declarator up to its ; or {, the enclosing namespaces and classes)"""
    out = []
    stack = []          # (kind, name): kind ns, class, func, other
    stmt, first = [], None
    cont = False        # (a preprocessor line continued)
    for ln, (code, _) in enumerate(lines):
        s = code.strip()
        if cont or s.startswith("#"):
            cont = s.endswith("\\")
            continue
        for piece in re.split(r"([;{}:])", code):
            if piece == ";" or piece == "{":
                text = "".join(stmt).strip()
                top = stack[-1][0] if stack else "ns"
                kind, name = "other", None
                cls = stack[-1][1] if stack and stack[-1][0] == "class" else None
                if top in ("ns", "class"):
                    fn = function_name(text, cls) if "(" in text else None
                    if fn:
                        out.append(Decl(fn, first if first is not None else ln, ln,
                                        [n for k, n in stack if k in ("ns", "class") and n]))
                        kind = "func"
                    elif piece == "{":
                        t = clean_decl(text)
                        m = re.match(r"(?:inline\s+)?namespace\s*([\w:]*)", t)
                        if m:
                            kind, name = "ns", m.group(1)
                        elif t.startswith("extern"):
                            kind = "ns"
                        else:
                            m = re.match(r"(?:typedef\s+)?(?:struct|class|union)\s+(?:\w+\s+)*?([A-Za-z_]\w*)\s*(?:final\s*)?(?::|$)", t)
                            if m:
                                kind, name = "class", m.group(1)
                if piece == "{":
                    stack.append((kind, name))
                stmt, first = [], None
            elif piece == "}":
                if stack:
                    stack.pop()
                stmt, first = [], None
            elif piece == ":" and stack and stack[-1][0] == "class" and "".join(stmt).strip() in ("public", "private", "protected"):
                stmt, first = [], None
            elif piece:
                if first is None and piece.strip():
                    first = ln
                stmt.append(piece)
        stmt.append(" ")
    return out


def head_citations(comment):
    """the citations a comment begins with"""
    t = comment.lstrip("/!< ").strip()
    m = HEAD_RE.match(t)
    return re.split(r"\s*,\s*", m.group(1)) if m else []


def tail_citations(comment):
    t = comment.lstrip("/!< ").strip()
    m = TAIL_RE.search(t)
    return re.split(r"\s*,\s*", m.group(1)) if m else []


def file_citations(lines):
    """(name, line (1-based), cited) for each declaration a comment beside it cites"""
    out = []
    for d in declarations(lines):
        cited = []
        for ln in range(d.first, d.last + 1):
            cited += head_citations(lines[ln][1]) or tail_citations(lines[ln][1])
        # (the comment block just above: comment-only lines, and the comment of the declaration's first line when it
        # ends the block: "GUEST_REPLACE(label) /// ... (f_...)" over its declaration)
        k = d.first - 1
        while k >= 0 and not lines[k][0].strip() and lines[k][1]:
            k -= 1
        if k + 1 < d.first:
            block = [lines[j][1].lstrip("/!< ").strip() for j in range(k + 1, d.first)]
            joined = " ".join(block + [lines[d.first][1].lstrip("/!< ").strip()])
            cited += head_citations(block[0]) or tail_citations(block[0]) or tail_citations(joined)
        seen = []
        for c in cited:
            if c not in seen:
                seen.append(c)
        if seen:
            out.append(("::".join(d.scope + [d.name]), d.first + 1, seen))
    return out


# -- the game's labels and image

def label_prefixes(repo):
    """the subsystem prefixes labels.txt's header lists ("# Prefixes: actor_, agl_, ...")"""
    text = (pathlib.Path(repo) / LABELS).read_text(encoding="utf-8")
    m = re.search(r"^# Prefixes:(.*?)(?=^[^#]|^#\s*$)", text, re.M | re.S)
    return sorted(set(re.findall(r"\b([a-z][a-z0-9]*(?:_[a-z0-9]+)*)_(?=[,.\s])", m.group(1)))) if m else []


def read_labels(repo):
    labels = {}
    path = pathlib.Path(repo) / LABELS
    for line in path.read_text(encoding="utf-8").splitlines():
        line = line.strip()
        if line and not line.startswith("#"):
            a, name = line.split()[:2]
            labels[name] = int(a, 16)
    return labels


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


# -- the map

def harvest(repo):
    """(rows, problems): rows [address, label, how, symbol, file] sorted; problems: (file:line, message). One row per
    game function and libs symbol (an overload's declarations share it); the file is the first that declares it (a
    header before its source), without a line, so an edit elsewhere in it leaves the map alone"""
    repo = pathlib.Path(repo)
    labels = read_labels(repo)
    prefix_re = re.compile(r"(?:%s)_" % "|".join(map(re.escape, label_prefixes(repo))))
    by_addr = {a: n for n, a in labels.items()}
    rows, problems = {}, []

    def add(addr, label, how, symbol, where):
        key = (addr, symbol)
        if key in rows:
            r = rows[key]
            if how not in r[2]:
                r[2].append(how)
        else:
            rows[key] = [addr, label or by_addr.get(addr, "-"), [how], symbol, where]

    inventory = repo / BOUNDARY
    if inventory.exists():
        for line in inventory.read_text(encoding="utf-8").splitlines():
            cols = line.split("\t")
            if len(cols) != 9 or cols[0] not in ("replace", "hook", "virtual_default"):
                continue
            addr = int(cols[2], 16)
            if cols[0] == "virtual_default":
                # (the port is the member GUEST_VIRTUAL_DEFAULT names, of the same class)
                path, ln = cols[8].rsplit(":", 1)
                text = (repo / path).read_text(encoding="utf-8").splitlines()[int(ln) - 1]
                m = re.search(r"GUEST_VIRTUAL_DEFAULT\(\s*\w+\s*,\s*(\w+)\s*,\s*(\w+)\s*\)", text)
                if not m or m.group(1) != cols[1]:
                    problems.append((cols[8], f"[ports] the inventory's default {cols[1]} is not on this line"))
                    continue
                add(addr, cols[1], "default", cols[6].rsplit("::", 1)[0] + "::" + m.group(2), path)
            else:
                add(addr, cols[1], cols[0], cols[6], cols[8].rsplit(":", 1)[0])

    for d in DIRS:
        for p in sorted((repo / d).rglob("*")):
            if p.suffix not in SUFFIXES or not p.is_file():
                continue
            rel = p.relative_to(repo).as_posix()
            lines = split_lines(p.read_text(encoding="utf-8", errors="replace"))
            for symbol, ln, cited in file_citations(lines):
                for c in cited:
                    if c.startswith("f_"):
                        add(int(c[2:], 16), None, "citation", symbol, rel)
                    elif c in labels:
                        add(labels[c], c, "citation", symbol, rel)
                    elif prefix_re.match(c):
                        problems.append((f"{rel}:{ln}", f"[ports-label] {c} cited beside {symbol}: no label of {LABELS}"))
    out = sorted(([f"{a:08x}", l, "+".join(sorted(h)), s, w] for a, l, h, s, w in rows.values()),
                 key=lambda r: (r[0], r[3]))
    return out, problems


def cited_addresses(repo):
    """(file:line, address) of every f_<address> in libs' and hrhost's sources, comments and code alike"""
    repo = pathlib.Path(repo)
    for d in DIRS:
        for p in sorted((repo / d).rglob("*")):
            if p.suffix not in SUFFIXES or not p.is_file():
                continue
            rel = p.relative_to(repo).as_posix()
            for ln, line in enumerate(p.read_text(encoding="utf-8", errors="replace").splitlines(), 1):
                for m in re.finditer(rf"\b{ADDR}\b", line):
                    yield f"{rel}:{ln}", int(m.group(0)[2:], 16)


def render(rows):
    return HEADER + "\t".join(COLUMNS) + "\n" + "".join("\t".join(r) + "\n" for r in rows)


def check(repo, export=None):
    """The lint's errors: ports.tsv stale, a cited label that labels.txt lacks, and with the game's image (export: the
    tools/re export folder; by default found as export_dir finds it) an f_<address> that names no function entry"""
    repo = pathlib.Path(repo)
    rows, problems = harvest(repo)
    errors = [f"{w}: {m}" for w, m in problems]
    path = repo / PORTS
    if not path.exists() or path.read_text(encoding="utf-8") != render(rows):
        errors.append(f"{PORTS}: [ports-stale] not what the sources and {BOUNDARY} give: python3 -I "
                      f"tools/boundary/ports.py --write (committed with the change)")
    export = export or export_dir(repo)
    if export is not None:
        entries = function_entries(export)
        for where, a in cited_addresses(repo):
            if a not in entries:
                errors.append(f"{where}: [ports-entry] f_{a:08x} is no function entry of the game (an address in a "
                              f"function names the function; data is g_<address>)")
        for r in rows:
            if int(r[0], 16) not in entries:
                errors.append(f"{r[4]}: [ports-entry] {r[3]} ports {r[1]} at f_{r[0]}: no function entry of the game")
    return errors


def main():
    p = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    p.add_argument("--repo", type=pathlib.Path, default=pathlib.Path(__file__).resolve().parents[2])
    p.add_argument("--write", action="store_true", help=f"rewrite {PORTS} (when it changes)")
    a = p.parse_args()
    rows, _ = harvest(a.repo)
    if a.write:
        path = a.repo / PORTS
        text = render(rows)
        if not path.exists() or path.read_text(encoding="utf-8") != text:
            path.write_text(text, encoding="utf-8")
            print(f"written: {PORTS}")
    hows = collections.Counter(h for r in rows for h in r[2].split("+"))
    print(f"{len(rows)} ports of {len({r[0] for r in rows})} game functions: " +
          ", ".join(f"{h} {n}" for h, n in sorted(hows.items())))
    export = export_dir(a.repo)
    if export is None:
        print("the game's image is not at hand (work/re/oot/export): f_<address> citations not checked")
    errors = check(a.repo, export)
    for e in errors:
        print(e, file=sys.stderr)
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
