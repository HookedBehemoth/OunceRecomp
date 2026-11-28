"""Checks that ounce_renderer.so loads: the executable links it as a needed library and the loader binds it at the
executable's start, so one unresolved symbol stops the game before main. Every undefined, non-weak symbol that is not
the C or C++ runtime's must be a row of renderer/api/host_exports.h (the executable exports exactly those, ounce/builder
link.rs) and, when the executable is given, one it exports. A failure usually means a call the renderer makes in the
executable lacks its row, a host function lacks __attribute__((weak)), or an extern of one of our globals sits inside an
anonymous namespace.

With a sysroot (meson configure -Dsysroot=, as the release and ounce build configure it), each versioned reference
(memcpy@GLIBC_2.14) must be defined, of that version, by the sysroot's C and compiler runtime libraries: the game is
linked against the sysroot and its link refuses any other.

    check_symbols.py <nm> <so> <stamp out> <host_exports.h> [<exe>] [<sysroot>]
"""
import os
import re
import subprocess
import sys

RUNTIME = ("@GLIBC", "@CXXABI", "@GLIBCXX", "@GCC")
# (the sysroot's shared libraries a renderer may name, sysroot.rs)
SYSROOT_LIBS = ("ld-linux-x86-64.so.2", "libc.so.6", "libm.so.6", "libpthread.so.0", "libdl.so.2", "librt.so.1", "libgcc_s.so.1")
SYSROOT_DIRS = ("lib/x86_64-linux-gnu", "usr/lib/x86_64-linux-gnu")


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
    sysroot = sys.argv[6] if len(sys.argv) > 6 and sys.argv[6] else None
    versioned = None
    if sysroot:
        versioned = set()
        for lib in SYSROOT_LIBS:
            for d in SYSROOT_DIRS:
                p = os.path.join(sysroot, d, lib)
                if os.path.isfile(p):
                    versioned.update(q[-1].replace("@@", "@") for q in nm(tool, p, "--defined-only") if "@" in q[-1])
                    break
    exported = host_exports(rows)
    if exe and not os.path.exists(exe):
        raise SystemExit("check_symbols: no executable at %s (meson configure -Dexe=)" % exe)
    defined = {p[-1] for p in nm(tool, exe, "--defined-only")} if exe else None
    bad = []
    for parts in nm(tool, so, "--undefined-only"):
        if len(parts) < 2 or parts[0] != "U":   # ("w": weak, the host supplies it or not)
            continue
        name = parts[1]
        if versioned is not None and "@" in name:
            if name not in versioned:
                bad.append(name + "  (not in the sysroot " + sysroot + ")")
            continue
        if any(r in name for r in RUNTIME):
            continue
        if name not in exported:
            bad.append(name + "  (no row of renderer/api/host_exports.h)")
        elif defined is not None and name not in defined:
            bad.append(name + "  (not exported by " + os.path.basename(exe) + ")")
    if bad:
        print("%s has %d unresolved symbol(s); it would not load:" % (os.path.basename(so), len(bad)))
        print("\n".join("    " + b for b in bad[:20]))
        if any("(not in the sysroot" not in b for b in bad):
            print("  a host function wants __attribute__((weak)); one of our own globals wants an extern at")
            print("  namespace scope, not inside an anonymous namespace")
        else:
            print("  a symbol version newer than the sysroot's glibc: a header or library of the system's, not the sysroot's")
        if os.path.exists(stamp):
            os.remove(stamp)
        return 1
    open(stamp, "w").write("ok %s\n" % (exe or "the rows only"))
    return 0


if __name__ == "__main__":
    sys.exit(main())
