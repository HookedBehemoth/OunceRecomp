"""The game's settings classes, read out of its image, and libs' descriptions of them (libs/settings) against it.

Every settings class (game::gfx::WaterFogParam, 1914 in oot) has a virtual table with functions that give its name and
size, and that hand each of its values to a callback. Run in Unicorn (emu.py) on an empty object, they tell each value's
name, type, offset and own byte. Cached in work/re/<game>/settings.json.

    re settings list [<text>]    the classes whose name has the text
    re settings show <class>...  a class as the .settings file libs would have of it, without the comments, and the line
                                 of games/<game>/patches/image_symbols.h it needs
    re settings check            whether libs/settings/*.settings have the game's names, types and order, and the places
                                 ounce works out from them are the game's (ounce lint)
"""
import collections
import glob
import json
import os
import struct
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
# a virtual function every settings class shares: a class's table is found by a pointer to it. The others by their slot:
SHARED = "settings_text_visit"
NAME, SIZE, GROUPS, REFERENCES, VALUES = 3, 5, 7, 8, 9
# a value's accessor prints it: (its size, the format) -> its type
TYPES = {(4, "%f"): "f32", (4, "%d"): "s32", (4, ""): "s32", (4, "%u"): "u32", (8, "%llu"): "u64",
         (1, ""): "bool", (8, ""): "string", (8, "%f, %f"): "Float2", (12, "%f, %f, %f"): "Float3", (16, "%f, %f, %f, %f"): "Color"}


def extract(g):
    """{class: {size, types, values: [[name, type, offset, own byte]]}}, the values in the class's order"""
    import emu
    e = emu.Emu(g)
    shared = g.by_label.get(SHARED) or sys.exit("re: settings: games/%s/labels.txt has no %s" % (g.game, SHARED))
    seen, printed, types, ints = [], [], {}, collections.Counter()
    callback = emu.RETURN + 0x100
    visitor = e.buf(struct.pack("<Q", e.buf(struct.pack("<64Q", *[callback] * 64))) + b"\0" * 0x100)
    obj = e.buf(0x8000)

    def text(a):
        return e.read(a, 256).split(b"\0")[0].decode("ascii", "replace")

    def visit(e):
        """what the callback is given: 8 words, and the value's accessor (a virtual table, the value) on the stack"""
        w = struct.unpack("<8Q", e.read(e.x(1), 64))
        seen.append((w, next((struct.unpack("<QQ", e.read(a, 16)) for a in (w[1], w[5]) if emu.STACK <= a < emu.STACK + emu.STACK_SIZE), None)))
        return 0

    e.hook(callback, visit)
    e.hook("util_buffer_format", lambda e: printed.append(text(e.x(1))) or 0)

    def run(fn):
        seen.clear()
        e.call(fn, obj, visitor, steps=2_000_000)
        return list(seen)

    def type_of(vtable):
        if vtable not in types:
            accessor = e.buf(struct.pack("<QQ", vtable, e.buf(0x200)))
            size = e.call(g.u64(vtable + 0x58), accessor).x0
            printed.clear()
            try:
                e.call(g.u64(vtable + 0x30), accessor, e.buf(0x400), steps=100_000)
            except emu.Stopped:
                pass        # (a type that prints through what the game sets up: its size alone names it)
            form = printed[0] if printed else ""
            types[vtable] = TYPES.get((size, form), "u8[%#x]" % size)
        return types[vtable]

    out = {}
    for p in g.pointers(shared):
        slot = [g.u64(p + 8 * i) for i in range(VALUES + 1)]
        if not g.in_code(slot[VALUES]) or not g.in_code(slot[NAME]):
            continue
        values, owners = [], set()

        def value(w, ctype, at):
            owners.add(w[1])
            values.append(((w[1], w[3] & 0xffffffff), [text(w[0]), ctype, at - obj, w[2] - obj]))

        for w, accessor in run(slot[VALUES]):
            ints[accessor[0]] += type_of(accessor[0]) == "s32"
            value(w, accessor[0], accessor[1])
        references = {w[2]: (text(w[5]), w[7]) for w, _ in run(slot[REFERENCES])}
        for w, _ in run(slot[GROUPS]):
            name, at = references.get(w[2], ("[]", w[5]))
            value(w, name.replace("__", "::"), at)
        out[text(e.call(slot[NAME]).x0).replace("__", "::")] = {
            "size": e.call(slot[SIZE]).x0, "types": sorted(owners), "values": [v for _, v in sorted(values)]}
    # (an enum prints as a number, too, but each has an accessor of its own: the one most values share is s32's)
    types.update({a: "enum" for a, _ in ints.most_common()[1:] if types[a] == "s32"})
    for c in out.values():
        for v in c["values"]:
            v[1] = types.get(v[1], v[1])
    return out


def classes(g):
    """the classes by name, from the cache unless the image or this file is newer"""
    path = os.path.join(g.cache, "settings.json")
    key = [os.path.getmtime(os.path.join(g.cache, "export", "image.bin")), open(__file__, encoding="utf-8").read()]
    try:
        cached = json.load(open(path, encoding="utf-8"))
        if cached["key"] == key:
            return cached["classes"]
    except (OSError, ValueError, KeyError):
        pass
    found = extract(g)
    with open(path + ".%d" % os.getpid(), "w", encoding="utf-8") as f:
        json.dump({"key": key, "classes": found}, f)
    os.replace(f.name, path)
    return found


def find(found, name):
    return found.get(name) or sys.exit("re: settings: the game has no settings class %s (re settings list)" % name)


def alias(name, c):
    return "IMAGE_ALIAS(%#x, %s::s_pType);" % (c["types"][-1], name)


def show(name, c):
    """the class as a .settings file"""
    if len(c["types"]) != 1:
        return "// %s has values of a class it extends: no .settings file can say so yet" % name
    space = name.rpartition("::")[0] + "::"
    rows = [(v[0], "Unknown[]" if v[1] == "[]" else v[1].removeprefix(space)) for v in c["values"]]
    width = max((len(n) for n, _ in rows), default=0)
    return "class %s {\n%s}\n// image_symbols.h: %s" % (name, "".join("    %-*s  %s\n" % (width, n, t) for n, t in rows), alias(name, c))


def compare(g, found):
    """what of libs/settings is not as the game has it: a line `<file>:<line>: [settings] ...` each"""
    ounce = os.path.join(ROOT, "ounce", "target", "release", "ounce")
    files = [os.path.relpath(p, ROOT) for p in sorted(glob.glob(os.path.join(ROOT, "libs", "settings", "*.settings")))]
    run = subprocess.run([ounce, "tool", "settings", "--layout"] + files, cwd=ROOT, capture_output=True, text=True)
    if run.returncode:
        return run.stderr.splitlines()
    described = []
    for row in (l.split("\t") for l in run.stdout.splitlines()):
        if len(row) == 3:
            described.append((row, []))
        else:
            described[-1][1].append((row[0], [row[1], row[2], int(row[3], 16), int(row[4], 16)]))
    names = open(os.path.join(g.dir, "patches", "image_symbols.h"), encoding="utf-8").read()
    wrong = []

    def say(at, what, *of):
        wrong.append("%s: [settings] %s" % (at, what % of))

    for (at, name, size), have in described:
        c = found.get(name)
        if not c or len(c["types"]) != 1:
            say(at, "the game has no settings class %s with values of its own alone", name)
            continue
        if alias(name, c) not in names:
            say(at, "games/%s/patches/image_symbols.h has no %s", g.game, alias(name, c))
        want, here = {v[0]: v for v in c["values"]}, {v[0] for _, v in have}
        before = len(wrong)
        for line, v in have:
            if v[0] not in want:
                say(line, "%s has no value %s", name, v[0])
            elif v[1] != want[v[0]][1]:
                say(line, "%s is %s in the game, not %s", v[0], want[v[0]][1], v[1])
        missing = [n for n in want if n not in here]
        if missing:
            say(at, "%s also has %s", name, ", ".join(missing))
        if len(wrong) != before:
            continue    # (the places follow from the rest)
        for (line, v), w in zip(have, c["values"]):
            if v[0] != w[0]:
                say(line, "the game has %s here, not %s: the order is the game's", w[0], v[0])
                break
            if v != w:
                say(line, "%s is at %#x (own byte %#x) in the game, not %#x (%#x)", v[0], w[2], w[3], v[2], v[3])
        else:
            if int(size, 16) != c["size"]:
                say(at, "%s has %#x bytes in the game, not %s", name, c["size"], size)
    return wrong


def command(g, args):
    what, args = args[0], args[1:]
    if what == "list":
        print("\n".join(n for n in classes(g) if not args or args[0].lower() in n.lower()))
    elif what == "show" and args:
        print("\n\n".join(show(n, find(classes(g), n)) for n in args))
    elif what == "check":
        wrong = compare(g, classes(g))
        if wrong:
            sys.exit("\n".join(wrong))
    else:
        sys.exit(__doc__)
