"""The module-definition file of what the renderer imports from the executable: the rows of
renderer/api/host_exports.h's MKWVK_HOST_EXPORTS, the module named ounce_host.exe (renderer/vk_host_windows.cpp maps
that name to the process's own module). The builder exports the same rows from the executable (ounce/builder link.rs).

    host_exports_def.py <host_exports.h> <out.def>
"""
import re
import sys


def main():
    src, out = sys.argv[1:3]
    text = open(src).read()
    body = text[text.index("#define MKWVK_HOST_EXPORTS(X)"):]
    names = []
    for line in body.splitlines()[1:]:
        m = re.match(r"\s*X\(([^,]+),\s*(\w+),", line)
        if not m:
            break
        names.append(m.group(2))
    if not names:
        raise SystemExit("host_exports_def: no rows in " + src)
    with open(out, "w") as f:
        f.write('LIBRARY "ounce_host.exe"\nEXPORTS\n' + "".join("    %s\n" % n for n in names))


if __name__ == "__main__":
    main()
