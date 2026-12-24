"""tools/re/emu.py on a few instructions of its own: arguments and results, the writes it reports, a stand-in, and the
stops (an address nothing maps, a system call, no return). Skipped where there is no unicorn (work/venv has it)."""
import os
import struct
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "..", "tools", "re"))
try:
    import emu
except ImportError as e:
    print("re_emu: skipped: %s" % e)
    sys.exit(0)

BASE = 0x80000000
CODE = {
    "add_store": (0x000, [0x8B010000, 0xB9000040, 0xD65F03C0]),               # add x0, x0, x1; str w0, [x2]; ret
    "calls": (0x100, [0xA9BF7BFD, 0x9400003F, 0x91000400, 0xA8C17BFD, 0xD65F03C0]),   # bl callee; add x0, x0, #1
    "callee": (0x200, [0xD4000001, 0xD65F03C0]),                              # svc #0; ret
    "adds": (0x300, [0x1E212800, 0xD65F03C0]),                                # fadd s0, s0, s1; ret
    "forever": (0x400, [0x14000000]),                                         # b .
}


class Fake:
    """what Emu takes of recmd.Game"""
    base = BASE

    def __init__(self):
        self.mem = bytearray(0x1000)
        for at, ins in CODE.values():
            self.mem[at:at + 4 * len(ins)] = struct.pack("<%dI" % len(ins), *ins)
        self.end = BASE + len(self.mem)

    class _Bytes(bytearray):
        def tobytes(self):
            return bytes(self)

    def parse_addr(self, name):
        return BASE + CODE[name][0]

    def func_of(self, a):
        return None


def stops(e, words, *call, **kw):
    try:
        e.call(*call, **kw)
    except emu.Stopped as s:
        assert words in str(s), s
        return
    raise AssertionError("%s returned" % call[0])


g = Fake()
g.mem = Fake._Bytes(g.mem)
e = emu.Emu(g)
out = e.buf(8)
r = e.call("add_store", 5, 7, out)
assert r.x0 == 12 and r.writes == [(out, struct.pack("<I", 12))] and e.u32(out) == 12, r.writes
assert e.call("adds", 1.5, 2.25).s0 == 3.75
stops(e, "nothing maps", "add_store", 1, 2, 0x5000)
stops(e, "a system call", "calls")
stops(e, "not back after 1000", "forever", steps=1000)
e.hook("callee", lambda e: 41)
r = e.call("calls")
assert r.x0 == 42 and r.calls == {BASE + 0x200: 1}, (r.x0, r.calls)
v, (at, n) = emu.argument(e, "f32:1,-2")
assert e.read(at, n) == struct.pack("<2f", 1, -2) and v == at
print("re_emu: ok")
