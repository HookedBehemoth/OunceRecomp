#!/usr/bin/env python3
"""Tests of tools/boundary's ports.py and vtables.py on small checkouts and images made here (meson test --suite libs;
the size prover's need tools/re's capstone: work/venv/bin/python -I tools/boundary/test_tools.py)."""
import array
import importlib.util
import pathlib
import sys
import tempfile
import unittest

HERE = pathlib.Path(__file__).resolve().parent
REPO = HERE.parents[1]


def load(name):
    spec = importlib.util.spec_from_file_location(name, HERE / f"{name}.py")
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    return m


ports = load("ports")
vtables = load("vtables")

LABELS = """# labels
# Prefixes: actor_, job_, vfx_,
#   world_.

80001000 heap_alloc_ptr        # the allocator
80001100 vfx_thing_construct   # a constructor
80002000 job_queue_push        # pushes
80002100 job_lock_own          # the default
80002200 vfx_draw_list_add     # adds
"""
BOUNDARY = ("# inventory\nkind\tlabel\taddress\tresult\tregisters\tstack\tsymbol\tsignature\tdeclared\n"
            "replace\tjob_queue_push\t0x80002000\tw0\tx0,x1\t0\tengine::JobQueue::Push\tbool(const void *)\tlibs/include/engine/q.h:7\n"
            "virtual_default\tjob_lock_own\t0x80002100\tnone\tx0\t0\tengine::JobQueue::Lock\tvoid()\tlibs/include/engine/q.h:8\n")
HEADER = """#pragma once
namespace engine {
struct JobQueue {
    int count = 0;   // f_80009999: not beside a function
    /// Pushes the job; false when it is
    GUEST_REPLACE(job_queue_push) /// queued already (f_80002000)
    bool Push(const void* p);
    GUEST_VIRTUAL_DEFAULT(0x20, job_lock_own, LockOwn) void Lock();
    void LockOwn();   // job_lock_own
    void Add(int x);  // vfx_draw_list_add
    void Wake(int index,
              int except);   // f_80002200, f_80002300
    /// f_80001100: makes it
    JobQueue();
    /// The thing it adds (vfx_missing_label)
    void Missing();
    void Part();      // vfx_draw_list_add's: a part only
};
}  // namespace engine
"""
SOURCE = """#include "engine/q.h"
namespace engine {
namespace {
// "f_80002400 in a string" is no citation
void Helper() {}   // (f_80002500)
}
void JobQueue::Add(int x) {   // f_80002200
    Push(nullptr);   // f_80002000: a call, no port
}
}
"""


def make_repo(root, header=HEADER):
    root = pathlib.Path(root)
    (root / "games/oot").mkdir(parents=True)
    (root / "games/oot/labels.txt").write_text(LABELS)
    (root / "games/oot/boundary.tsv").write_text(BOUNDARY)
    (root / "games/oot/vtables.txt").write_text("# vtables\n80003010 vt_a  # A\n80003030 vt_b\n")
    (root / "libs/include/engine").mkdir(parents=True)
    (root / "libs/include/engine/q.h").write_text(header)
    (root / "libs/src/engine").mkdir(parents=True)
    (root / "libs/src/engine/q.cpp").write_text(SOURCE)
    (root / "hrhost").mkdir()
    return root


def make_export(root, words, entries, code=(0x80001000, 0x80002000), symbols=()):
    """a tools/re export: words {address: u64} (code as u32 words packed two to a u64 are fine), function entries"""
    root = pathlib.Path(root)
    root.mkdir(parents=True)
    base, end = 0x80000000, 0x80004000
    mem = bytearray(end - base)
    for a, w in words.items():
        size = 4 if w < 1 << 32 and a < code[1] else 8
        mem[a - base:a - base + size] = w.to_bytes(size, "little")
    (root / "image.bin").write_bytes(bytes(mem))
    (root / "meta.tsv").write_text(f"base\t{base:#x}\nend\t{end:#x}\nmodule\tmain\t{base:#x}\t{end:#x}\t{code[0]:#x}\t{code[1]:#x}\n")
    (root / "names.tsv").write_text("".join(f"{a:x}\t{n}\t{n}\n" for a, n in symbols))
    (root / "funcs.bin").write_bytes(array.array("Q", [len(entries)] + sorted(entries)).tobytes())
    return root


class Sources(unittest.TestCase):
    def test_split_lines(self):
        lines = ports.split_lines('int a; // one\nchar* s = "// no"; /* two\nthree */ int b;\n')
        self.assertEqual(lines[0], ("int a; ", "one"))
        self.assertEqual(lines[1][1], "two")
        self.assertNotIn("no", lines[1][0])
        self.assertEqual(lines[2], ("  int b;", "three"))

    def test_declarations(self):
        lines = ports.split_lines(HEADER)
        names = {d.name: d for d in ports.declarations(lines)}
        self.assertEqual(set(names), {"Push", "Lock", "LockOwn", "Add", "Wake", "JobQueue", "Missing", "Part"})
        self.assertEqual(names["Push"].scope, ["engine", "JobQueue"])
        self.assertEqual((names["Wake"].first, names["Wake"].last), (10, 11))
        # (a call in a body is no declaration)
        self.assertEqual([d.name for d in ports.declarations(ports.split_lines(SOURCE))], ["Helper", "JobQueue::Add"])

    def test_citations(self):
        self.assertEqual(ports.head_citations("/ f_80001100: makes it"), ["f_80001100"])
        self.assertEqual(ports.head_citations("f_80002200, f_80002300"), ["f_80002200", "f_80002300"])
        self.assertEqual(ports.head_citations("engine: empty (f_80c97390)"), ["f_80c97390"])
        self.assertEqual(ports.head_citations("vfx_draw_list_add's: a part only"), [])
        self.assertEqual(ports.tail_citations("The holder's job ends (frame_list_end_submit)"), ["frame_list_end_submit"])
        self.assertEqual(ports.tail_citations("as f_80001100 does it"), [])


class Ports(unittest.TestCase):
    def test_harvest(self):
        with tempfile.TemporaryDirectory() as d:
            repo = make_repo(d)
            rows, problems = ports.harvest(repo)
            got = {(r[0], r[2], r[3]) for r in rows}
            self.assertEqual(got, {
                ("80002000", "citation+replace", "engine::JobQueue::Push"),
                ("80002100", "citation+default", "engine::JobQueue::LockOwn"),
                ("80002200", "citation", "engine::JobQueue::Add"),
                ("80002200", "citation", "engine::JobQueue::Wake"),
                ("80002300", "citation", "engine::JobQueue::Wake"),
                ("80001100", "citation", "engine::JobQueue::JobQueue"),
                ("80002500", "citation", "engine::Helper"),
            })
            self.assertEqual({r[4] for r in rows if r[3] == "engine::JobQueue::Add"}, {"libs/include/engine/q.h"})
            self.assertEqual([m for _, m in problems],
                             ["[ports-label] vfx_missing_label cited beside engine::JobQueue::Missing: no label of games/oot/labels.txt"])

    def test_check(self):
        with tempfile.TemporaryDirectory() as d:
            repo = make_repo(pathlib.Path(d) / "repo")
            export = make_export(pathlib.Path(d) / "export", {}, {0x80001000, 0x80001100, 0x80002000, 0x80002100,
                                                                  0x80002200, 0x80002300, 0x80002500})
            errors = ports.check(repo, export)
            self.assertTrue(any("[ports-stale]" in e for e in errors))
            # (the cited address of a field, no function's entry; a label that labels.txt lacks)
            self.assertTrue(any("q.h:4: [ports-entry] f_80009999" in e for e in errors), errors)
            self.assertTrue(any("q.cpp:4: [ports-entry] f_80002400" in e for e in errors), errors)
            self.assertTrue(any("[ports-label] vfx_missing_label" in e for e in errors))
            rows, _ = ports.harvest(repo)
            (repo / ports.PORTS).write_text(ports.render(rows))
            fixed = HEADER.replace("f_80009999", "g_80009999").replace(" (vfx_missing_label)", "")
            (repo / "libs/include/engine/q.h").write_text(fixed)
            (repo / "libs/src/engine/q.cpp").write_text(SOURCE.replace("f_80002400", "g_80002400"))
            self.assertEqual(ports.check(repo, export), [])
            # (a citation more: the map is stale)
            (repo / "libs/include/engine/q.h").write_text(fixed.replace("void Missing();", "void Missing();   // f_80001000"))
            self.assertEqual([e.split(": ")[1].split("]")[0] for e in ports.check(repo, export)], ["[ports-stale"])


class Vtables(unittest.TestCase):
    F1, F2 = 0x80001000, 0x80001100
    WORDS = {0x80003010: F1, 0x80003018: F2, 0x80003030: F1, 0x80003038: 0, 0x80003050: F1, 0x80003058: F2,
             0x80003060: 0x80003800}

    def test_image(self):
        with tempfile.TemporaryDirectory() as d:
            image = vtables.Image(make_export(pathlib.Path(d) / "e", self.WORDS, {self.F1, self.F2}))
            self.assertEqual((image.slots(0x80003010), image.slots(0x80003030), image.slots(0x80003050)), (2, 1, 2))
            self.assertIsNone(image.start_error(0x80003010))
            self.assertIn("inside a vtable", image.start_error(0x80003018))
            self.assertIn("no code pointer", image.start_error(0x80003020))

    def test_check(self):
        with tempfile.TemporaryDirectory() as d:
            header = HEADER.replace("struct JobQueue {", "struct GUEST_CLASS(vt_a) JobQueue {") + \
                "static_assert(sizeof(engine::JobQueue) == 0x40);\n"
            repo = make_repo(pathlib.Path(d) / "repo", header)
            export = make_export(pathlib.Path(d) / "e", self.WORDS, {self.F1, self.F2})
            errors = vtables.check(repo, export)
            self.assertTrue(any("[vtable-stale]" in e for e in errors))
            self.assertTrue(any("[vtable-unused] vt_b" in e for e in errors))
            (repo / vtables.FACTS).write_text(vtables.render([["vt_a", "80003010", "2", "0x48", "f_80001200"],
                                                              ["vt_b", "80003030", "1", "-", "-"]]))
            (repo / "games/oot/vtables.txt").write_text("80003010 vt_a\n80003030 vt_b\n80003018 vt_c\n")
            errors = vtables.check(repo, export)
            self.assertTrue(any("[vtable-start] vt_c at 0x80003018 is inside a vtable" in e for e in errors), errors)
            (repo / "games/oot/vtables.txt").write_text("80003010 vt_a\n80003030 vt_b\n")
            (repo / "libs/include/engine/b.h").write_text("struct GUEST_CLASS(vt_b) B {};\n")
            errors = vtables.check(repo, export)
            self.assertEqual(len(errors), 1)
            self.assertIn("q.h:3: [class-size] JobQueue asserts sizeof 0x40; the game allocates 0x48", errors[0])
            (repo / vtables.KNOWN).parent.mkdir(parents=True)
            (repo / vtables.KNOWN).write_text("JobQueue\tvt_a\ta finding\n")
            self.assertEqual(vtables.check(repo, export), [])
            (repo / "libs/include/engine/q.h").write_text(header.replace("== 0x40", "== 0x48"))
            self.assertIn("[class-size-known] JobQueue (vt_a) asserts the game's size now", vtables.check(repo, export)[0])
            (repo / vtables.FACTS).write_text(vtables.render([["vt_a", "80003010", "3", "0x48", "f_80001200"],
                                                              ["vt_b", "80003030", "1", "-", "-"]]))
            self.assertTrue(any("vt_a: 2 slots in the image, the table says 3" in e for e in vtables.check(repo, export)))


def a64(pc, op, *a):
    """the A64 words the size tests need"""
    if op == "movz_w":
        return 0x52800000 | a[1] << 5 | a[0]
    if op == "movz_x":
        return 0xD2800000 | a[1] << 5 | a[0]
    if op == "movk_x16":
        return 0xF2A00000 | a[1] << 5 | a[0]
    if op == "bl":
        return 0x94000000 | ((a[0] - pc) >> 2 & 0x3FFFFFF)
    if op == "mov_x":
        return 0xAA0003E0 | a[1] << 16 | a[0]
    if op == "str_x":
        return 0xF9000000 | a[1] << 5 | a[0]
    if op == "ldr_x":
        return 0xF9400000 | a[1] << 5 | a[0]
    if op == "ret":
        return 0xD65F03C0
    raise ValueError(op)


class FakeGame:
    """the part of tools/re's Game the size prover reads"""

    def __init__(self, funcs, image_path, base):
        self.funcs = funcs          # {entry: [(op, args...)]}
        self.code = {}
        for entry, ops in funcs.items():
            for k, op in enumerate(ops):
                self.code[entry + 4 * k] = a64(entry + 4 * k, *op)
        self.entry_set = set(funcs)
        self.jt, self.plt, self.mangled = {}, {}, {}
        self.labels = {0x80001000: "heap_alloc_ptr"}
        self.mem = pathlib.Path(image_path).read_bytes()
        self.base = base

    def read(self, a, n):
        out = b""
        for k in range(0, n, 4):
            w = self.code.get(a + k)
            out += w.to_bytes(4, "little") if w is not None else self.mem[a + k - self.base:a + k - self.base + 4]
        return out

    def body(self, entry):
        return [entry + 4 * k for k in range(len(self.funcs.get(entry, [])))]

    def resolve(self, t):
        return t

    def func_of(self, pc):
        return next((e for e in self.funcs if e <= pc < e + 4 * len(self.funcs[e])), None)

    def name(self, a):
        return self.labels.get(a, f"f_{a:08x}")

    def adrp_refs(self, v):
        out = []
        for pc, w in self.code.items():
            if w == a64(pc, "movz_x", 8, v & 0xFFFF):
                out.append((pc, None))
        return out

    def callers(self, f):
        return [pc for pc, w in self.code.items() if w == a64(pc, "bl", f)], []


@unittest.skipUnless(importlib.util.find_spec("capstone"), "tools/re's decoder (capstone) is not installed here")
class Sizes(unittest.TestCase):
    def test_prove(self):
        vtables.load_re(REPO)
        A, B, C = 0x80003010, 0x80003030, 0x80003050
        alloc, ctor = 0x80001000, 0x80001100

        def vt(v):
            return [("movz_x", 8, v & 0xFFFF), ("movk_x16", 8, v >> 16)]
        funcs = {
            alloc: [("ret",)],
            ctor: vt(A) + [("str_x", 8, 0), ("ret",)],
            # (allocated, then constructed: A of 0x48)
            0x80001200: [("movz_w", 0, 0x48), ("bl", alloc), ("mov_x", 19, 0), ("bl", ctor), ("mov_x", 0, 19), ("ret",)],
            # (inline: B of 0x30)
            0x80001300: [("movz_w", 0, 0x30), ("bl", alloc)] + vt(B) + [("str_x", 8, 0), ("ret",)],
            # (A's constructor, then C's vtable over it: C of 0x60, no A)
            0x80001400: [("movz_w", 0, 0x60), ("bl", alloc), ("mov_x", 19, 0), ("bl", ctor)] + vt(C) +
                        [("str_x", 8, 19), ("ret",)],
            # (A's constructor, then a word the analysis cannot read: nothing proven)
            0x80001500: [("movz_w", 0, 0x70), ("bl", alloc), ("mov_x", 19, 0), ("bl", ctor), ("ldr_x", 8, 20),
                         ("str_x", 8, 19), ("ret",)],
        }
        with tempfile.TemporaryDirectory() as d:
            export = make_export(pathlib.Path(d) / "e", Vtables.WORDS, set(funcs))
            image = vtables.Image(export)
            g = FakeGame(funcs, export / "image.bin", image.base)
            got = vtables.prove_sizes(g, image, [("vt_a", A), ("vt_b", B), ("vt_c", C)])
        self.assertEqual(got, {"vt_a": ([0x48], ["f_80001200"]), "vt_b": ([0x30], ["f_80001300"]),
                               "vt_c": ([0x60], ["f_80001400"])})


if __name__ == "__main__":
    unittest.main()
