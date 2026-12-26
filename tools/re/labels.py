"""The names of the game's functions: games/<game>/labels.txt (game.toml's `labels`), `<address> <name> [# note]` a line,
a label of ours or the C++ name of libs' declaration (ounce/core/src/labels.rs reads the same). ounce build gives the
executable's f_<address> the symbol <name>.f_<address>.

  python -I tools/re/labels.py --game games/oot check                 the list alone (no build needed)
  python -I tools/re/labels.py --game games/oot name <address> ...    the names of addresses (for scripts)
"""
import os
import re
import sys

import tomllib
LINE = re.compile(r"^([0-9a-f]{8})\s+([a-z][a-z0-9_]*|\w+(?:::\w+)+(?:\(.*?\)(?: const)?)?)\s*(?:#\s?(.*))?$")


def labels_of(game):
    """the label file of a game folder (games/<game>): game.toml's `labels`, beside it"""
    with open(os.path.join(game, "game.toml"), "rb") as f:
        return os.path.join(game, tomllib.load(f)["labels"])


def read(path):
    """({address: name}, {address: note}) of the label file; exits on a malformed line, an address or a label listed
    twice (a C++ name may stand at several addresses: the boundary checks it), or lines not sorted by address"""
    labels, notes, seen, errors, last = {}, {}, {}, [], 0
    with open(path, encoding="utf-8") as f:
        for n, line in enumerate(f, 1):
            line = line.rstrip("\n")
            if not line.strip() or line.lstrip().startswith("#"):
                continue
            m = LINE.match(line)
            if not m:
                errors.append("%s:%d: not '<8 hex digits> <label or C++ name> [# note]': %r" % (path, n, line))
                continue
            a, name = int(m.group(1), 16), m.group(2)
            if a in labels:
                errors.append("%s:%d: %08x is listed twice (%s, %s)" % (path, n, a, labels[a], name))
            elif a < last:
                errors.append("%s:%d: %08x stands after %08x: sorted by address" % (path, n, a, last))
            if name in seen and "::" not in name:
                errors.append("%s:%d: the label %s is used twice (%08x, %08x)" % (path, n, name, seen[name], a))
            labels[a], notes[a], seen[name], last = name, (m.group(3) or "").strip(), a, a
    if errors:
        sys.exit("\n".join(errors))
    return labels, notes


def find(labels, text):
    """the addresses of a name; a C++ name without its parameters exits with its overloads when it has several"""
    found = [a for a, n in labels.items() if n == text]
    if not found:
        found = [a for a, n in labels.items() if n.split("(")[0] == text]
        if len(found) > 1:
            sys.exit("%s is one of\n  %s" % (text, "\n  ".join(labels[a] for a in found)))
    return found


def main(argv):
    if argv[:1] != ["--game"] or len(argv) < 2:
        sys.exit(__doc__)
    labels, _ = read(labels_of(argv[1]))
    if argv[2:] == ["check"]:
        print("labels: %d, each address and each label once" % len(labels))
        return 0
    if argv[2:3] == ["name"] and len(argv) > 3:
        for s in argv[3:]:
            a = int(s.replace("f_", ""), 16)
            print("%08x %s" % (a, labels.get(a, "-")))
        return 0
    sys.exit(__doc__)


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
