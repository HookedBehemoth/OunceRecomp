"""Deviations: the places where libs does not do what the game does, and the rules that keep them written down.

A deviation has a row in games/oot/deviations.tsv (id, kind, the game's function, what differs, why) and a tag where it
is in the code: a comment `DEVIATION(<id>)` (C or C++), or `OUNCE_DEVIATION(<id>);` in libs code, which also logs
"deviation: <id>" the first time the path runs (engine/engine_Deviation.h). Each tag names a row and each row has a tag.

What needs a tag, in libs/ and hrhost/ (a tag on the line or within two lines of it):
- prose that admits a difference: "(ours", "not the game's", "not the engine's", "libs does not", "libs makes no",
  "for now", "until ... is ported";
- a weak function body (`__attribute__((weak))` with a body): what runs when the integration defines nothing;
- an engine::Fatal whose message says libs lacks something ("libs does not", "which libs", "is not built",
  "not supported", "unknown class", "of its own", ...): a path of the game's that libs stops at instead of running;
- a function whose body is empty or one `return <constant>;` unless the line says it is the game's own: an f_<address>
  citation on the line of the definition, or "engine: ..." (as "// engine: empty (f_...)") on it or the line above.
  The bodies that were there before this rule are listed in libs/tools/stub_bodies.txt (path, function) until each is
  read against the game: a new one fails, and so does a listed one that is gone.
"""
import pathlib
import re

KINDS = {
    "stand-in": "libs does something simpler, or nothing, where the game does more",
    "own-layout": "libs keeps its own data or places where the game has others",
    "policy": "a difference chosen on purpose (the result only has to be equivalent)",
    "unported-path": "libs stops the game (engine::Fatal) on a path of the game's it does not have",
    "weak-default": "a weak body that runs only when the integration defines no strong one",
    "platform": "the host does what the console needs done another way",
}
REGISTRY = "games/oot/deviations.tsv"
STUBS = "libs/tools/stub_bodies.txt"
COLUMNS = ["id", "kind", "game", "what", "why"]
TAG_RE = re.compile(r"(?<![A-Za-z0-9])(?:OUNCE_)?DEVIATION\(([^)\s]*)\)")
ID_RE = re.compile(r"^[a-z][a-z0-9]*(?:-[a-z0-9]+)*$")
TAG_DIRS = ["libs/include", "libs/src", "hrhost", "games/oot/patches", "runtime"]
RULE_DIRS = ["libs/include", "libs/src", "hrhost"]
SUFFIXES = {".h", ".hpp", ".c", ".cpp"}
NEAR = 2

PROSE_RE = re.compile(r"\(ours\b|not the game's|not the engine's|libs does not|libs makes no|\bfor now\b|\buntil\b[^.;]{0,60}\bis ported", re.I)
WEAK_RE = re.compile(r"__attribute__\(\(weak\)\)")
FATAL_RE = re.compile(r"\b(?:engine::)?(?:Fatal|fatal)\s*\(")
LACKS_RE = re.compile(r"libs does not|which libs|is not built|not supported|unsupported|not ported|unknown (?:class|kind)|of its own", re.I)
CITE_RE = re.compile(r"\bf_[0-9a-f]{8}\b")
ENGINE_NOTE_RE = re.compile(r"\bengine:\s")


def files(repo, dirs):
    for d in dirs:
        base = repo / d
        if base.exists():
            yield from (p for p in sorted(base.rglob("*")) if p.suffix in SUFFIXES and p.is_file())


def read_registry(repo, errors):
    rows, path = {}, repo / REGISTRY
    if not path.exists():
        errors.append(f"{REGISTRY}: missing")
        return rows
    lines = path.read_text(encoding="utf-8").splitlines()
    if not lines or lines[0].split("\t") != COLUMNS:
        errors.append(f"{REGISTRY}:1: [deviation-registry] the header is not {chr(9).join(COLUMNS)!r}")
    for n, line in enumerate(lines[1:], start=2):
        if not line.strip() or line.startswith("#"):
            continue
        f = line.split("\t")
        where = f"{REGISTRY}:{n}"
        if len(f) != len(COLUMNS) or not all(x.strip() for x in f):
            errors.append(f"{where}: [deviation-registry] wants {len(COLUMNS)} non-empty tab-separated columns")
            continue
        if not ID_RE.match(f[0]):
            errors.append(f"{where}: [deviation-registry] id {f[0]!r}: lowercase words joined by '-'")
        if f[0] in rows:
            errors.append(f"{where}: [deviation-registry] id {f[0]} twice")
        if f[1] not in KINDS:
            errors.append(f"{where}: [deviation-registry] kind {f[1]!r} is not one of {', '.join(KINDS)}")
        rows[f[0]] = f
    return rows


def strip_code(text):
    """The text with comments and the insides of string and character literals blanked (newlines kept)"""
    out, i, n = [], 0, len(text)
    while i < n:
        c = text[i]
        if text.startswith("//", i):
            j = text.find("\n", i)
            j = n if j < 0 else j
            out.append(" " * (j - i))
            i = j
        elif text.startswith("/*", i):
            j = text.find("*/", i + 2)
            j = n if j < 0 else j + 2
            out.append("".join(ch if ch == "\n" else " " for ch in text[i:j]))
            i = j
        elif c in "\"'":
            j = i + 1
            while j < n and text[j] != c:
                j += 2 if text[j] == "\\" else 1
            out.append(c + " " * (min(j, n) - i - 1) + (c if j < n else ""))
            i = j + 1
        else:
            out.append(c)
            i += 1
    code = "".join(out)
    # (preprocessor lines, continued ones too)
    return re.sub(r"(?m)^[ \t]*#(?:[^\n]*\\\n)*[^\n]*", lambda m: re.sub(r"[^\n]", " ", m.group(0)), code)


KEYWORDS = {"if", "for", "while", "switch", "catch", "do", "else", "return", "new", "delete", "sizeof", "alignof",
            "decltype", "static_assert", "namespace", "class", "struct", "union", "enum", "requires", "co_return"}
CONST_RE = re.compile(r"(?:nullptr|true|false|[-+]?(?:0x[0-9a-fA-F]+|\d[\d.']*(?:e[-+]?\d+)?)[uUlLfF]*|'.{0,4}'|\{\s*\}|[\w:]+\{\s*\}|[A-Z]\w*(?:::\w+)+)")


def stub_bodies(text, code):
    """(line, qualified name, 'empty' | 'const') of each function defined here whose body is empty or returns a constant"""
    found, line_at = [], [0]
    for m in re.finditer("\n", text):
        line_at.append(m.end())
    import bisect
    lineno = lambda pos: bisect.bisect_right(line_at, pos)
    depth_open = []
    for m in re.finditer(r"[{}]", code):
        if m.group(0) == "{":
            depth_open.append(m.start())
            continue
        if not depth_open:
            continue
        start = depth_open.pop()
        body = code[start + 1:m.start()].strip()
        if body == "":
            kind = "empty"
        else:
            r = re.fullmatch(r"return\s+(.+?)\s*;", body, re.S)
            if not r or not CONST_RE.fullmatch(r.group(1).strip()):
                continue
            kind = "const"
        k = max(code.rfind(";", 0, start), code.rfind("{", 0, start), code.rfind("}", 0, start))
        head = code[k + 1:start]
        name = function_name(head)
        if name:
            found.append((lineno(start - len(head) + len(head) - len(head.lstrip())), name, kind))
    return found


def function_name(head):
    """The qualified name of a function definition's head (what precedes its '{'), or None: not a function, or a
    constructor, destructor, operator, lambda or control statement"""
    h = re.sub(r"__attribute__\s*\(\(.*?\)\)", " ", head, flags=re.S)
    h = re.sub(r"\[\[.*?\]\]", " ", h, flags=re.S)
    h = re.sub(r"^\s*(?:(?:public|private|protected)\s*:(?!:))+", "", h).strip()
    if not h.endswith(")") and not re.search(r"\)\s*(?:const|noexcept|override|final|volatile|&|&&|->[^()]*|\s)*$", h):
        return None
    # (the parameters: the last parenthesis group at the top level)
    end = h.rfind(")")
    depth, i = 0, end
    while i >= 0:
        if h[i] == ")":
            depth += 1
        elif h[i] == "(":
            depth -= 1
            if depth == 0:
                break
        i -= 1
    if i < 0:
        return None
    tail = h[end + 1:]
    if ":" in tail.replace("::", "") and "->" not in tail:
        return None   # (a constructor's initializers)
    before = h[:i].rstrip()
    m = re.search(r"(~?[A-Za-z_]\w*(?:\s*::\s*~?[A-Za-z_]\w*)*)$", before)
    if not m:
        return None
    name = re.sub(r"\s+", "", m.group(1))
    short = name.split("::")[-1]
    ret = before[:m.start()].strip()
    ret = re.sub(r"^template\s*<.*>\s*", "", ret, flags=re.S)
    ret = re.sub(r"\b(?:virtual|static|inline|constexpr|consteval|explicit|friend|extern\s*\"C\"|extern)\b", " ", ret).strip()
    if short in KEYWORDS or short.startswith("~") or "operator" in name or not ret:
        return None
    if re.search(r"[=(\[\]{};,]|\breturn$|\belse$|\bnew$", ret) or ret.split()[-1] in KEYWORDS:
        return None
    if len(name.split("::")) >= 2 and name.split("::")[-1] == name.split("::")[-2]:
        return None
    return name


def tagged_near(tags, lineno, before=NEAR, after=NEAR):
    return any(n in tags for n in range(lineno - before, lineno + after + 1))


def check(repo, write_stubs=False):
    repo = pathlib.Path(repo).resolve()
    errors = []
    rows = read_registry(repo, errors)
    used = set()
    for path in files(repo, TAG_DIRS):
        rel = path.relative_to(repo).as_posix()
        for n, line in enumerate(path.read_text(encoding="utf-8", errors="replace").splitlines(), start=1):
            for m in TAG_RE.finditer(line):
                if m.group(1) in ("id", "<id>") and rel.startswith("libs/"):
                    continue   # (the documentation of the tag itself)
                used.add(m.group(1))
                if m.group(1) not in rows:
                    errors.append(f"{rel}:{n}: [deviation-unknown] DEVIATION({m.group(1)}) has no row in {REGISTRY}")
    for ident in sorted(set(rows) - used):
        errors.append(f"{REGISTRY}: [deviation-untagged] {ident} is tagged nowhere ({', '.join(TAG_DIRS)})")

    listed, stub_path = set(), repo / STUBS
    if stub_path.exists():
        listed = {tuple(l.split("\t")[:2]) for l in stub_path.read_text(encoding="utf-8").splitlines() if l and not l.startswith("#")}
    seen_stubs = set()
    for path in files(repo, RULE_DIRS):
        rel = path.relative_to(repo).as_posix()
        text = path.read_text(encoding="utf-8", errors="replace")
        lines = text.splitlines()
        tags = {n for n, l in enumerate(lines, start=1) if TAG_RE.search(l)}
        for n, line in enumerate(lines, start=1):
            if PROSE_RE.search(line) and not tagged_near(tags, n):
                errors.append(f"{rel}:{n}: [deviation-prose] says it differs from the game without a DEVIATION(<id>) tag: {line.strip()[:100]}")
            if WEAK_RE.search(line) and "extern" not in line and "(" in WEAK_RE.sub("", line) and not tagged_near(tags, n, after=0):
                if "{" in line or (n < len(lines) and lines[n].strip().startswith("{")):
                    errors.append(f"{rel}:{n}: [deviation-weak] a weak body stands in for the integration's without a DEVIATION(<id>) tag")
            if FATAL_RE.search(line) and "void Fatal" not in line and "void fatal" not in line:
                message = " ".join(lines[max(0, n - 4):n])
                if LACKS_RE.search(message) and not tagged_near(tags, n, after=0, before=4):
                    errors.append(f"{rel}:{n}: [deviation-fatal] stops on a path libs does not have without a DEVIATION(<id>) tag (kind unported-path)")
        if not rel.startswith("libs/"):
            continue
        for n, name, kind in stub_bodies(text, strip_code(text)):
            near = lines[max(0, n - 2):n]
            if tagged_near(tags, n, after=1) or CITE_RE.search(lines[n - 1]) or any(ENGINE_NOTE_RE.search(l) for l in near):
                continue
            key = (rel, name)
            seen_stubs.add(key)
            if key not in listed and not write_stubs:
                errors.append(f"{rel}:{n}: [stub-body] {name} is {kind}: cite the game's function on its line (f_...), "
                              f"note it (// engine: empty (f_...)) or tag it DEVIATION(<id>)")
    if write_stubs:
        head = ("# Functions of libs whose body is empty or returns a constant, there before the rule of libs/tools/deviations.py:\n"
                "# path, then the function. Read each against the game; then cite it, note it or tag it, and remove its line.\n")
        stub_path.write_text(head + "".join(f"{p}\t{n}\n" for p, n in sorted(seen_stubs)), encoding="utf-8")
    else:
        for p, n in sorted(listed - seen_stubs):
            errors.append(f"{STUBS}: [stub-body] {p} {n} is no longer an uncited empty or constant body: remove its line")
    return errors


def count_stubs(repo):
    """The listed bodies (the census counts them)"""
    path = pathlib.Path(repo) / STUBS
    return sum(1 for l in path.read_text(encoding="utf-8").splitlines() if l and not l.startswith("#")) if path.exists() else 0
