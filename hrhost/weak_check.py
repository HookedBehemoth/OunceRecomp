#!/usr/bin/env python3
"""The last step of building hookshot_hrhost.so (hrhost/meson.build): 
weak_check.py <linked.so> <its link map> <libs.a> <allowed.txt> <out.so>

libs has weak versions of engine functions that the rest of the link should define. Where nothing does, the linker uses
the weak one without a word. This fails the build when the module uses one that allowed.txt does not list, and when
allowed.txt lists one that the module no longer uses."""
import os, re, shutil, subprocess, sys

ELF_WEAK = "WEAK"


def symbols(path):
    """(object, section index, binding, visibility, name) of each symbol defined in an ELF file or archive"""
    obj, out = path, []
    text = subprocess.run(["readelf", "-sW", path], check=True, capture_output=True, text=True).stdout
    for line in text.splitlines():
        if line.startswith("File: "):
            obj = line[6:]
        f = line.split()
        if len(f) >= 8 and f[0][:-1].isdigit() and f[6] not in ("UND", "ABS"):
            out.append((obj, f[6], f[4], f[5], f[7]))
    return out


def grouped(path):
    """The (object, section index) pairs inside a COMDAT group: inline functions and templates, weak by their nature"""
    obj, out, inside = path, set(), False
    text = subprocess.run(["readelf", "-gW", path], check=True, capture_output=True, text=True).stdout
    for line in text.splitlines():
        if line.startswith("File: "):
            obj, inside = line[6:], False
        elif "group section" in line:
            inside = True
        f = line.split()
        if inside and len(f) == 3 and f[0] == "[" and f[1].endswith("]"):
            out.add((obj, f[1][:-1]))
        elif inside and len(f) == 2 and f[0].startswith("[") and f[0][1:-1].isdigit():
            out.add((obj, f[0][1:-1]))
    return out


def section_names(path):
    """(object, section index) -> name"""
    obj, out = path, {}
    text = subprocess.run(["readelf", "-SW", path], check=True, capture_output=True, text=True).stdout
    for line in text.splitlines():
        if line.startswith("File: "):
            obj = line[6:]
        m = re.match(r"\s*\[\s*(\d+)\] (\S+)", line)
        if m:
            out[obj, m[1]] = m[2]
    return out


def demangle(names):
    text = subprocess.run(["c++filt"], input="\n".join(names), check=True, capture_output=True, text=True).stdout
    return dict(zip(names, text.splitlines()))


def linked_sections(path):
    """(object's name, section) of each input section in the link map. (The linked file's own symbols do not tell: the
    link makes them local)"""
    out = set()
    for line in open(path, errors="replace"):
        m = re.search(r" \S*?([^/\s(]+\.o)\)?:\((\.\S+)\)$", line.rstrip())
        if m:
            out.add((m[1], m[2]))
    return out


def main():
    linked, link_map, libs, allowed_path, out = sys.argv[1:]
    inline, names = grouped(libs), section_names(libs)
    weak = {}
    for obj, section, binding, visibility, name in symbols(libs):
        if binding == ELF_WEAK and (obj, section) not in inline:
            weak.setdefault(name, set()).add((re.split(r"[/(\[]", obj.rstrip(")]"))[-1], names[obj, section]))
    present = linked_sections(link_map)
    shared = sorted(n for n, places in weak.items() if not any(s.endswith("." + n) for _, s in places))
    used = {n for n, places in weak.items() if places & present}
    allowed = {l.split()[0] for l in open(allowed_path) if l.strip() and not l.startswith("#")}
    known = demangle(sorted(used | allowed | set(shared)))
    errors = []
    if not weak:
        errors.append("no weak function found in libs: is the archive the right one?")
    if not any(s.startswith(".text") for _, s in present):
        errors.append(f"no section read from {link_map}")
    for n in shared:
        errors.append(f"not in a section of its own (-ffunction-sections), so this check cannot see it: {known[n]}")
    for n in sorted(used - allowed):
        errors.append(f"libs' weak version is used: {known[n]}  ({n})")
    for n in sorted(allowed - used):
        errors.append(f"listed in {os.path.basename(allowed_path)}, but no longer used: {known[n]}  ({n})")
    if errors:
        if os.path.exists(out):
            os.remove(out)
        sys.exit("hookshot_hrhost.so: " + "\nhookshot_hrhost.so: ".join(errors))
    shutil.copy2(linked, out)
    os.utime(out)


main()
