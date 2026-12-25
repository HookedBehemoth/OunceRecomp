"""The game's settings classes, read out of its image, and their layout table for libs (libs/settings/layout.tsv).

Every settings class (game::gfx::WaterFogParam, 1915 in oot) has a virtual table with functions that give its name and
size, and that hand each of its values to a callback. Run in Unicorn (emu.py) on an empty object, they tell each value's
name, type, offset and own byte. Cached in work/re/<game>/settings.json.

    re settings list [<text>]    the classes whose name has the text
    re settings show <class>...  a class as the .settings file libs would have of it, without the comments
    re settings table            writes the layout table: the classes that libs/settings/*.settings describe
    re settings check            whether the table still is what `table` would write (ounce lint)
"""
import collections
import glob
import json
import os
import re
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
FOLDER = os.path.join(os.path.dirname(os.path.dirname(HERE)), "libs", "settings")
TABLE = os.path.join(FOLDER, "layout.tsv")
HEAD = """\
# The settings classes in the game's memory, read out of its image by `re --game oot settings table`: do not edit.
# A class: its name, its size, its type object. Its values: name, type, offset, own byte (bit 0: the object sets it)
"""
# a virtual function every settings class shares: a class's table is found by a pointer to it. The others by their slot:
SHARED = "settings_text_visit"
NAME, SIZE, GROUPS, REFERENCES, VALUES = 3, 5, 7, 8, 9
# a value's accessor prints it: (its size, the format) -> its type
TYPES = {(4, "%f"): "f32", (4, "%d"): "s32", (4, ""): "s32", (4, "%u"): "u32", (8, "%llu"): "u64",
         (1, ""): "bool", (8, ""): "string", (8, "%f, %f"): "Float2", (12, "%f, %f, %f"): "Float3", (16, "%f, %f, %f, %f"): "Color"}


def extract(g):
    """{class: {size, type, values: [[name, type, offset, own byte]]}}"""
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
            values.append((w[2] - obj, [text(w[0]), ctype, at - obj, w[2] - obj]))

        for w, accessor in run(slot[VALUES]):
            ints[accessor[0]] += type_of(accessor[0]) == "s32"
            value(w, accessor[0], accessor[1])
        references = {w[2]: (text(w[5]), w[7]) for w, _ in run(slot[REFERENCES])}
        for w, _ in run(slot[GROUPS]):
            name, at = references.get(w[2], ("[]", w[5]))
            value(w, name.replace("__", "::"), at)
        # (the own bytes are in the order of the class's values)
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


def table(found):
    """the layout table's text: the classes of libs/settings/*.settings"""
    names = set()
    for path in glob.glob(os.path.join(FOLDER, "*.settings")):
        names |= set(re.findall(r"^class\s+([\w:]+)", open(path, encoding="utf-8").read(), re.M))
    out = [HEAD]
    for name in sorted(names):
        c = find(found, name)
        if len(c["types"]) != 1:
            sys.exit("re: settings: %s has values of a class it extends: the table has no way to say so yet" % name)
        out.append("%s\t%#x\t%#x\n" % (name, c["size"], c["types"][0]))
        out += ["\t%s\t%s\t%#x\t%#x\n" % tuple(v) for v in c["values"]]
    return "".join(out)


def show(name, c):
    """the class as a .settings file"""
    space = name.rpartition("::")[0] + "::"
    rows = [(v[0], "Unknown[]" if v[1] == "[]" else v[1].removeprefix(space)) for v in c["values"]]
    width = max((len(n) for n, _ in rows), default=0)
    return "class %s {\n%s}" % (name, "".join("    %-*s  %s\n" % (width, n, t) for n, t in rows))


def command(g, args):
    what, args = args[0], args[1:]
    if what == "list":
        print("\n".join(n for n in classes(g) if not args or args[0].lower() in n.lower()))
    elif what == "show" and args:
        print("\n\n".join(show(n, find(classes(g), n)) for n in args))
    elif what == "table":
        with open(TABLE, "w", encoding="utf-8", newline="\n") as f:
            f.write(table(classes(g)))
    elif what == "check":
        have, want = open(TABLE, encoding="utf-8").read().split("\n"), table(classes(g)).split("\n")
        wrong = next((i for i, (a, b) in enumerate(zip(have, want)) if a != b), min(len(have), len(want)))
        if have != want:
            line = lambda lines: (lines[wrong:wrong + 1] or ["nothing"])[0].strip().replace("\t", " ") or "nothing"  # noqa: E731
            sys.exit("libs/settings/layout.tsv:%d: [settings] is `%s`, the game's image gives `%s` (re --game oot settings table)" % (
                wrong + 1, line(have), line(want)))
    else:
        sys.exit(__doc__)
