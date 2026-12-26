"""A game function run on its own, outside the game: its code from the image, in Unicorn (work/venv). For a function that
works on memory it is given: what it writes and returns, against a port's. No system, no GPU, no other thread: the image's
globals are as the lift left them (constructors have not run), and a system call or an address nothing maps stops it,
named. `re emu` runs one call; a script that needs more (stand-ins that act, many inputs) uses Emu:

    import sys; sys.path.insert(0, "tools/re")
    import emu
    e = emu.Emu.of("oot")
    out = e.buf(16)
    e.hook("agl::AllocGPUMemBlockOfKind", lambda e: 1)       # its body replaced: x0 = the result (None: as it was)
    r = e.call("agl_vertex_pack", out, e.buf(struct.pack("<3f", 1, 2, 3)), ...)   # ints to x0.., floats to s0..
    e.read(out, 16), r.x0, r.s0, r.writes                 # writes: [(address, bytes)] outside the stack
"""
import os
import struct
import sys

import unicorn as uc
import unicorn.arm64_const as a64

HERE = os.path.dirname(os.path.abspath(__file__))
STACK, STACK_SIZE = 0x3000_0000, 0x10_0000
HEAP, HEAP_SIZE = 0x1000_0000, 0x1000_0000
TLS, RETURN = 0x3800_0000, 0x3900_0000
PAGE = 0x1000
CALLER_SAVED = list(range(0, 19))


class Stopped(Exception):
    """the function did not return: why, and where it was"""


class Result:
    def __init__(self, x0, v0, writes, calls):
        self.x0, self.v0, self.writes, self.calls = x0, v0, writes, calls
        self.s0, self.d0 = struct.unpack("<f", v0[:4])[0], struct.unpack("<d", v0[:8])[0]


class Emu:
    def __init__(self, game):
        self.g = game
        mu = self.mu = uc.Uc(uc.UC_ARCH_ARM64, uc.UC_MODE_ARM)
        mu.ctl_set_cpu_model(a64.UC_CPU_ARM64_MAX)
        size = (len(game.mem) + PAGE - 1) & ~(PAGE - 1)
        mu.mem_map(game.base, size)
        mu.mem_write(game.base, game.mem.tobytes())
        for at, n in ((STACK, STACK_SIZE), (HEAP, HEAP_SIZE), (TLS, PAGE), (RETURN, PAGE)):
            mu.mem_map(at, n)
        mu.reg_write(a64.UC_ARM64_REG_CPACR_EL1, 3 << 20)
        mu.reg_write(a64.UC_ARM64_REG_TPIDR_EL0, TLS)
        mu.reg_write(a64.UC_ARM64_REG_TPIDRRO_EL0, TLS)
        self.next, self.why, self.hooks = HEAP + 0x100, None, {}
        self.log, self.calls = {}, {}
        mu.hook_add(uc.UC_HOOK_MEM_WRITE, self._wrote)
        mu.hook_add(uc.UC_HOOK_MEM_INVALID, self._unmapped)
        mu.hook_add(uc.UC_HOOK_INTR, self._system)

    @staticmethod
    def of(name):
        sys.path.insert(0, HERE)
        import recmd
        return Emu(recmd.Game(os.path.join(recmd.ROOT, "games", name)))

    # ---- memory

    def buf(self, what, align=16):
        """memory of its own for the call, with these bytes or this many zeroes: its address (0xcd around it)"""
        data = bytes(what) if not isinstance(what, int) else b"\0" * what
        at = (self.next + align - 1) & ~(align - 1)
        self.next = at + len(data) + 0x40
        if self.next > HEAP + HEAP_SIZE:
            raise Stopped("no room for %#x bytes more" % len(data))
        self.mu.mem_write(at + len(data), b"\xcd" * 0x40)
        self.mu.mem_write(at, data)
        return at

    def read(self, at, n):
        return bytes(self.mu.mem_read(at, n))

    def write(self, at, data):
        self.mu.mem_write(at, bytes(data))

    def u64(self, at):
        return struct.unpack("<Q", self.read(at, 8))[0]

    def u32(self, at):
        return struct.unpack("<I", self.read(at, 4))[0]

    def x(self, i):
        return self.mu.reg_read(a64.UC_ARM64_REG_X0 + i)

    # ---- calls

    def hook(self, fn, answer):
        """fn's body replaced by answer(self): its int is x0, its float s0, None leaves them"""
        a = self.g.parse_addr(fn) if isinstance(fn, str) else fn

        def stand_in(mu, at, size, user):
            self.calls[a] = self.calls.get(a, 0) + 1
            r = answer(self)
            if isinstance(r, float):
                self._float(0, r)
            elif r is not None:
                mu.reg_write(a64.UC_ARM64_REG_X0, r & (1 << 64) - 1)
            mu.reg_write(a64.UC_ARM64_REG_PC, mu.reg_read(a64.UC_ARM64_REG_LR))

        if a in self.hooks:
            self.mu.hook_del(self.hooks[a])
        self.hooks[a] = self.mu.hook_add(uc.UC_HOOK_CODE, stand_in, begin=a, end=a)
        self.mu.ctl_flush_tb()      # (code Unicorn has translated already would run without the new hook)

    def call(self, fn, *args, steps=50_000_000):
        """fn(args): ints to x0.., floats to s0..; Stopped when it does not return within the steps"""
        a = self.g.parse_addr(fn) if isinstance(fn, str) else fn
        mu, nx, nv = self.mu, 0, 0
        for r in CALLER_SAVED:
            mu.reg_write(a64.UC_ARM64_REG_X0 + r, 0)
        for v in args:
            if isinstance(v, float):
                self._float(nv, v)
                nv += 1
            else:
                mu.reg_write(a64.UC_ARM64_REG_X0 + nx, v & (1 << 64) - 1)
                nx += 1
        if nx > 8 or nv > 8:
            raise Stopped("more than 8 arguments of a kind")
        mu.reg_write(a64.UC_ARM64_REG_SP, STACK + STACK_SIZE - 0x1000)
        mu.reg_write(a64.UC_ARM64_REG_LR, RETURN)
        self.log, self.calls, self.why = {}, {}, None
        try:
            mu.emu_start(a, RETURN, count=steps)
        except uc.UcError as e:
            self.why = self.why or str(e)
        pc = mu.reg_read(a64.UC_ARM64_REG_PC)
        if self.why or pc != RETURN:
            why = self.why or "not back after %d instructions" % steps
            raise Stopped("%s, at %s (lr %s)" % (why, self.where(pc), self.where(mu.reg_read(a64.UC_ARM64_REG_LR))))
        v0 = mu.reg_read(a64.UC_ARM64_REG_Q0).to_bytes(16, "little")
        return Result(self.x(0), v0, self._writes(), dict(self.calls))

    def where(self, a):
        return self.g.where(a) if self.g.func_of(a) is not None else "%#x" % a

    def _float(self, i, v):
        self.mu.reg_write(a64.UC_ARM64_REG_Q0 + i, struct.unpack("<I", struct.pack("<f", v))[0])

    def _wrote(self, mu, access, at, size, value, user):
        if not STACK <= at < STACK + STACK_SIZE:
            self.log[at] = max(size, self.log.get(at, 0))

    def _writes(self):
        out = []
        for at in sorted(self.log):
            end = at + self.log[at]
            if out and at <= out[-1][1]:
                out[-1][1] = max(out[-1][1], end)
            else:
                out.append([at, end])
        return [(a, self.read(a, b - a)) for a, b in out]

    def _unmapped(self, mu, access, at, size, value, user):
        kind = {uc.UC_MEM_READ_UNMAPPED: "a read of", uc.UC_MEM_WRITE_UNMAPPED: "a write to"}.get(access, "a jump to")
        self.why = "%s %#x, which nothing maps" % (kind, at)
        return False

    def _system(self, mu, number, user):
        self.why = "a system call or a trap"
        mu.emu_stop()


# ---- re emu

TYPES = {"f32": "f", "f64": "d", "u8": "B", "u16": "H", "u32": "I", "u64": "Q"}


def argument(e, text):
    """(the value, (address, size) of the memory it points to or None)"""
    kind, _, rest = text.partition(":")
    if not rest:
        return int(text, 0), None
    if kind == "f":
        return float(rest), None
    if kind == "buf":
        n = int(rest, 0)
        return (lambda a: (a, (a, n)))(e.buf(n))
    if kind == "hex":
        data = bytes.fromhex(rest)
    elif kind == "str":
        data = rest.encode() + b"\0"
    elif kind in TYPES:
        v = [float(x) if kind[0] == "f" else int(x, 0) for x in rest.split(",")]
        data = struct.pack("<%d%s" % (len(v), TYPES[kind]), *v)
    else:
        raise ValueError(text)
    return (lambda a: (a, (a, len(data))))(e.buf(data))


def words(data):
    """the bytes as 32-bit words, with their value as a float where that is a plausible number"""
    if len(data) % 4:
        return data.hex()
    out = []
    for k in range(0, len(data), 4):
        u, f = struct.unpack("<I", data[k:k + 4])[0], struct.unpack("<f", data[k:k + 4])[0]
        out.append("%08x(%g)" % (u, f) if u and 1e-6 < abs(f) < 1e9 else "%08x" % u)
    return " ".join(out)


def command(g, args, out):
    e, given, values, k, steps = Emu(g), [], [], 1, 50_000_000
    while k < len(args):
        if args[k] == "--stub":
            fn, _, v = args[k + 1].partition("=")
            value = None if not v else float(v[2:]) if v.startswith("f:") else int(v, 0)
            e.hook(fn, lambda _, value=value: value)
            k += 2
        elif args[k] == "--steps":
            steps, k = int(args[k + 1], 0), k + 2
        else:
            try:
                v, mem = argument(e, args[k])
            except ValueError:
                sys.exit("re: emu: what is %r? an int, f:<float>, buf:<size>, hex:, str:, %s:<a>,<b>..." % (args[k], ":, ".join(TYPES)))
            values.append(v)
            if mem:
                given.append((k - 1, mem))
            k += 1
    a = g.parse_addr(args[0])
    try:
        r = e.call(a, *values, steps=steps)
    except Stopped as s:
        sys.exit("re: emu: %s did not return: %s" % (g.name(a), s))
    out("%s @ %#x: x0 %#x  s0 %g  d0 %g" % (g.name(a), a, r.x0, r.s0, r.d0))
    for at, n in r.calls.items():
        out("stub %s: %d calls" % (g.name(at), n))
    for at, data in r.writes:
        owner = next(("argument %d +%#x" % (i + 1, at - b) for i, (b, n) in given if b <= at < b + n), None)
        out("wrote %#x bytes at %s" % (len(data), owner or self_place(g, at)))
        for j in range(0, len(data), 32):
            out("  +%#x: %s" % (j, words(data[j:j + 32])))


def self_place(g, at):
    return "%#x (%s)" % (at, "the image" if g.base <= at < g.end else "memory no argument gave")
