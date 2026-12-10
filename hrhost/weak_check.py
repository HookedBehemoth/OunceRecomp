#!/usr/bin/env python3
"""weak_check.py <libs.a> <link map> <allowed.txt> [--name <what was linked>] [--copy <linked> <out>]
                [--undefined <linked executable> <undefined_allowed.txt>]

libs has weak versions of engine functions that the rest of the link should define. Where nothing does, the linker uses
the weak one without a word. This fails when the link (read from its map, made with --gc-sections) kept one that
allowed.txt does not list, and when allowed.txt lists one that it no longer keeps. Run on the game's executable, which
links libs statically, after its link (ounce build: ounce/builder/src/commands.rs), and as the last step of building
hookshot_hrhost.so (hrhost/meson.build), which --copy installs once it passes. The weak bodies that remain are
deviations: games/oot/deviations.tsv, kind weak-default.

--undefined checks the other way round, on a link that is not loaded beside the executable (the executable itself): a
weak reference of libs' that nothing in the link defines (`__attribute__((weak)) extern`, an engine global the image
header's IMAGE_ALIAS should name) is 0 at run time, without a word from the linker. One the link keeps (an undefined
weak symbol in the linked file's symbol table) always fails. One in code the link drops (--gc-sections, or an archive
member it never pulls in) fails unless undefined_allowed.txt lists it: a port not yet wired into the game. A name that
list holds and the link now defines, or libs no longer refers to, fails too, so the list only shrinks."""
import argparse, os, re, shutil, subprocess, sys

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


def weak_undefined(path):
    """The names an ELF file or archive refers to weakly and does not define itself"""
    weak, defined = set(), set()
    text = subprocess.run(["readelf", "-sW", path], check=True, capture_output=True, text=True).stdout
    for line in text.splitlines():
        f = line.split()
        if len(f) >= 8 and f[0][:-1].isdigit():
            if f[6] != "UND":
                defined.add(f[7])
            elif f[4] == ELF_WEAK:
                weak.add(f[7])
    return weak - defined


def linked_symbols(path):
    """(defined, undefined) names of a linked file's symbol table (.symtab: local ones included)"""
    defined, undefined = set(), set()
    text = subprocess.run(["readelf", "-sW", path], check=True, capture_output=True, text=True).stdout
    for line in text.splitlines():
        f = line.split()
        if len(f) >= 8 and f[0][:-1].isdigit() and f[7]:
            (undefined if f[6] == "UND" else defined).add(f[7])
    return defined, undefined - defined


def undefined_errors(libs, linked, allowed_path, known):
    """--undefined's errors: libs' weak references that the linked file does not define"""
    defined, undefined = linked_symbols(linked)
    if not defined:
        return [f"{linked} has no symbol table to check libs' weak references against"]
    missing = weak_undefined(libs) - defined
    allowed = {l.split()[0] for l in open(allowed_path) if l.strip() and not l.startswith("#")}
    names = known(sorted(missing | allowed))
    errors = []
    for n in sorted(missing & undefined):
        errors.append(f"libs' weak reference is linked, and nothing defines it (it is 0 at run time): {names[n]}  ({n})")
    for n in sorted(missing - undefined - allowed):
        errors.append(f"libs refers weakly to what nothing in the link defines: {names[n]}  ({n}): define it (the image "
                      f"header's IMAGE_ALIAS) or drop the reference")
    base = os.path.basename(allowed_path)
    for n in sorted(allowed - missing):
        errors.append(f"listed in {base}, but defined in the link or no longer referred to: {names[n]}  ({n})")
    return errors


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
    p = argparse.ArgumentParser()
    p.add_argument("libs")
    p.add_argument("link_map")
    p.add_argument("allowed")
    p.add_argument("--name", default="hookshot_hrhost.so")
    p.add_argument("--copy", nargs=2, metavar=("LINKED", "OUT"))
    p.add_argument("--undefined", nargs=2, metavar=("LINKED", "ALLOWED"))
    a = p.parse_args()
    libs, link_map, allowed_path = a.libs, a.link_map, a.allowed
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
    if a.undefined:
        errors += undefined_errors(libs, a.undefined[0], a.undefined[1], demangle)
    if errors:
        if a.copy and os.path.exists(a.copy[1]):
            os.remove(a.copy[1])
        sys.exit(f"{a.name}: " + f"\n{a.name}: ".join(errors))
    if a.copy:
        shutil.copy2(*a.copy)
        os.utime(a.copy[1])
    print(f"{a.name}: no weak body of libs' is linked beyond {os.path.basename(allowed_path)}'s {len(allowed)}")
    if a.undefined:
        print(f"{a.name}: every weak reference of libs' is defined, but {os.path.basename(a.undefined[1])}'s unlinked ones")


main()
