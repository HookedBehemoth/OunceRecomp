"""Checks that ounce_renderer.so loads: the executable links it as a needed library and the loader binds it at the
executable's start, so one unresolved symbol stops the game before main. Every undefined, non-weak symbol that is not
the C or C++ runtime's must be a row of renderer/api/host_exports.h (the executable exports exactly those, ounce/builder
link.rs) and, when the executable is given, one it exports. A failure usually means a call the renderer makes in the
executable lacks its row, a host function lacks __attribute__((weak)), or an extern of one of our globals sits inside an
anonymous namespace.

    check_symbols.py <nm> <so> <stamp out> <host_exports.h> [<exe>]
"""
import os
import re
import subprocess
import sys

RUNTIME = ("@GLIBC", "@CXXABI", "@GLIBCXX", "@GCC")


def host_exports(path):
    text = open(path).read()
    body = text[text.index("#define MKWVK_HOST_EXPORTS(X)"):]
    names = []
    for line in body.splitlines()[1:]:
        m = re.match(r"\s*X\(([^,]+),\s*(\w+),", line)
        if not m:
            break
        names.append(m.group(2))
    return set(names)


def nm(tool, path, which):
    out = subprocess.run([tool, "-D", which, path], capture_output=True, text=True, check=True).stdout
    return [line.split() for line in out.splitlines() if line.split()]


def main():
    tool, so, stamp, rows = sys.argv[1:5]
    exe = sys.argv[5] if len(sys.argv) > 5 and sys.argv[5] else None
    exported = host_exports(rows)
    if exe and not os.path.exists(exe):
        raise SystemExit("check_symbols: no executable at %s (meson configure -Dexe=)" % exe)
    defined = {p[-1] for p in nm(tool, exe, "--defined-only")} if exe else None
    bad = []
    for parts in nm(tool, so, "--undefined-only"):
        if len(parts) < 2 or parts[0] != "U":   # ("w": weak, the host supplies it or not)
            continue
        name = parts[1]
        if any(r in name for r in RUNTIME):
            continue
        if name not in exported:
            bad.append(name + "  (no row of renderer/api/host_exports.h)")
        elif defined is not None and name not in defined:
            bad.append(name + "  (not exported by " + os.path.basename(exe) + ")")
    if bad:
        print("%s has %d unresolved symbol(s); it would not load:" % (os.path.basename(so), len(bad)))
        print("\n".join("    " + b for b in bad[:20]))
        print("  a host function wants __attribute__((weak)); one of our own globals wants an extern at")
        print("  namespace scope, not inside an anonymous namespace")
        if os.path.exists(stamp):
            os.remove(stamp)
        return 1
    open(stamp, "w").write("ok %s\n" % (exe or "the rows only"))
    return 0


if __name__ == "__main__":
    sys.exit(main())
