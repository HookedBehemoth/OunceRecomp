#!/usr/bin/env python3
"""The test of tools/boundary/vtables.py's size prover on a small image made here. It needs tools/re's capstone:
work/venv/bin/python -I tools/boundary/test_vtables.py. (The vtable checks are ounce lint's, tested in
ounce/builder/src/lint/vtables.rs.)"""
import array
import importlib.util
import pathlib
import tempfile
import unittest

HERE = pathlib.Path(__file__).resolve().parent
REPO = HERE.parents[1]


def load(name):
    spec = importlib.util.spec_from_file_location(name, HERE / f"{name}.py")
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    return m


vtables = load("vtables")

F1, F2 = 0x80001000, 0x80001100
WORDS = {0x80003010: F1, 0x80003018: F2, 0x80003030: F1, 0x80003038: 0, 0x80003050: F1, 0x80003058: F2,
         0x80003060: 0x80003800}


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
        self.labels = {0x80001000: "engine::heap_alloc"}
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
            export = make_export(pathlib.Path(d) / "e", WORDS, set(funcs))
            image = vtables.Image(export)
            g = FakeGame(funcs, export / "image.bin", image.base)
            got = vtables.prove_sizes(g, image, [("vt_a", A), ("vt_b", B), ("vt_c", C)])
            image.mem.close()   # (Windows removes no mapped file)
        self.assertEqual(got, {"vt_a": ([0x48], ["f_80001200"]), "vt_b": ([0x30], ["f_80001300"]),
                               "vt_c": ([0x60], ["f_80001400"])})


if __name__ == "__main__":
    unittest.main()
