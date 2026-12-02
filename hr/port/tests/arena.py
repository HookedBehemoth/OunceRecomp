# Test support: an engine function under unicorn on a case built in one memory region (the arena), which the host maps at
# the same address and uses in place (arena.h). Calls are stubs: on(address, fn); fn may log words (the host replays them
# in order) and returns the call's result in x0 (None: left).
# Case file: u32 n; per case: u32 kind, u32 argument count, u64 arguments (x0.., then the s0.. bits), u32 the arena's used
# bytes, the bytes before, u32 the changed words, (u32 offset, u32 word) each, u32 log entries, (u32 tag, u32 count, u64
# words) each, u64 the result (x0, or s0's bits).
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B, RET, NOP = 0x80000000, 0xd65f03c0, 0xd503201f
DATA, DSIZE, STK, STOP, STUB = 0x10000000, 0x200000, 0x20000000, 0x20100000, 0x30000000
SREG = [UC_ARM64_REG_S0 + i for i in range(8)]
XREG = [UC_ARM64_REG_X0 + i for i in range(8)]
PLT_MEMCPY, PLT_MEMSET, PLT_EXP2F, PLT_TANF, PFN_FLAGS, PFN_FLUSH = 0x83c62370, 0x83c62360, 0x83c61de0, 0x83c61dd0, 0x84d673b8, 0x84d67390
def f32(x): return struct.unpack('<f', struct.pack('<f', x))[0] if abs(x) < 3.4e38 or x != x else (float('inf') if x > 0 else float('-inf'))
def fb(x): return struct.unpack('<I', struct.pack('<f', x))[0]
def bf(w): return struct.unpack('<f', struct.pack('<I', w & 0xffffffff))[0]
def q(*v): return struct.pack('<%dQ' % len(v), *(x & 0xffffffffffffffff for x in v))

class Emu:
    T_FLUSH = 100
    def __init__(self, ranges, code=(), img_patches=()):
        """ranges: the functions under test (counted); code: further image code that runs as it is"""
        img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
        for lo, hi in list(ranges) + list(code):
            for a in range(lo, hi, 4):
                w = struct.unpack_from('<I', img, a - B)[0]
                if w in (0xd503237f, 0xd50323ff): struct.pack_into('<I', img, a - B, NOP)
                if w == 0xd65f0fff: struct.pack_into('<I', img, a - B, RET)
        self.img = img
        self.uc = uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
        uc.mem_map(B, (len(img) + 0xfff) & ~0xfff); uc.mem_write(B, bytes(img))
        for a, n in ((DATA, DSIZE), (STK, 0x100000), (STOP, 0x1000), (STUB, 0x1000)): uc.mem_map(a, n)
        uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
        self.ranges, self.cov, self.stubs = ranges, set(), 0
        def block(u, a, size, d):
            for x in range(a, a + size, 4):
                if any(lo <= x < hi for lo, hi in ranges): self.cov.add(x)
        uc.hook_add(UC_HOOK_BLOCK, block)
        # the shared calls: memcpy / memset (done, not logged), a block's alignment, the pool's flags, its flush
        def memcpy():
            d, s, n = self.x(0), self.x(1), self.x(2)
            if n: uc.mem_write(d, bytes(uc.mem_read(s, n)))
        def memset():
            if self.x(2): uc.mem_write(self.x(0), bytes([self.x(1) & 255]) * self.x(2))
        self.on(PLT_MEMCPY, memcpy); self.on(PLT_MEMSET, memset)
        self.s_align = self.stub(lambda: self.align)
        fl = self.stub(lambda: struct.unpack('<I', uc.mem_read(self.x(0) + 0x108, 4))[0])
        fs = self.stub(lambda: self.log(self.T_FLUSH, self.x(0), self.x(1), self.x(2)))
        uc.mem_write(PFN_FLAGS, q(fl)); uc.mem_write(PFN_FLUSH, q(fs))
    def x(self, i): return self.uc.reg_read(XREG[i])
    def s(self, i): return self.uc.reg_read(SREG[i]) & 0xffffffff
    def set_s(self, i, w): self.uc.reg_write(SREG[i], w & 0xffffffff)
    def u64(self, a): return struct.unpack('<Q', self.uc.mem_read(a, 8))[0]
    def u32(self, a): return struct.unpack('<I', self.uc.mem_read(a, 4))[0]
    def log(self, tag, *w): self.entries.append((tag, [v & 0xffffffffffffffff for v in w]))
    def on(self, addr, fn):
        """a call to addr runs fn instead"""
        self.uc.mem_write(addr, struct.pack('<I', RET))
        def hook(u, a, size, d):
            r = fn()
            if r is not None: u.reg_write(UC_ARM64_REG_X0, r & 0xffffffffffffffff)
        self.uc.hook_add(UC_HOOK_CODE, hook, begin=addr, end=addr)
    def stub(self, fn):
        a = STUB + 16 * self.stubs; self.stubs += 1
        self.on(a, fn); return a
    # ---- the case's objects
    def begin(self, rng):
        self.rng, self.top, self.entries = rng, DATA + 0x100, []
        self.uc.mem_write(DATA, bytes(DSIZE))
        self.align = rng.choice([1, 0x40, 0x100])
        self.put(DATA, 'I', self.align)
    def alloc(self, n, align=16):
        self.top = (self.top + align - 1) & ~(align - 1); a = self.top; self.top += n
        assert self.top <= DATA + DSIZE; return a
    def new(self, b, align=16):
        a = self.alloc(len(b), align); self.uc.mem_write(a, bytes(b)); return a
    def put(self, a, fmt, *v): self.uc.mem_write(a, struct.pack('<' + fmt, *v))
    def rnd(self, n): return bytearray(self.rng.getrandbits(8) for _ in range(n))
    def vtable(self, **slots):
        """slots: v28=address"""
        t = bytearray(0x100)
        for k, a in slots.items(): struct.pack_into('<Q', t, int(k[1:], 16), a)
        return self.new(t)
    def block(self, size):
        """a uniform block's 0x88 bytes (agl::UniformBlock), its layout, memory and pool made"""
        rng, b = self.rng, self.rnd(0x88)
        layout = self.new(struct.pack('<Q', self.new(struct.pack('<IIII', 1, rng.choice([0, 0x10]), 0, 0))))
        inner = self.rnd(0x108); struct.pack_into('<Q', inner, 0x100, self.alloc(0x1000 + 12 * size, 64)); inner = self.new(inner)
        mem = self.rnd(0x18); struct.pack_into('<Q', mem, 0x10, inner); mem = self.new(mem)
        pool = self.rnd(0x118); struct.pack_into('<I', pool, 0x108, rng.choice([0, 4, 0xfffffff, rng.getrandbits(32)]))
        struct.pack_into('<Q', b, 0, self.vtable(v28=self.s_align))
        struct.pack_into('<QQQ', b, 0x10, layout, 0, rng.choice([0, 0x40, 0x30]))
        struct.pack_into('<QQIIH', b, 0x30, rng.choice([0, self.new(pool)]), mem, size + 0x10, 0, rng.choice([1, 2]))
        b[0x4a] = rng.choice([2, 0x12])
        return b
    def run(self, out, kind, func, xs=(), ss=(), count=3000000, float_result=False):
        uc, n = self.uc, (self.top - DATA + 3) & ~3
        before = bytes(uc.mem_read(DATA, n))
        for i, v in enumerate(xs): uc.reg_write(XREG[i], v & 0xffffffffffffffff)
        for i, w in enumerate(ss): self.set_s(i, w)
        uc.reg_write(UC_ARM64_REG_SP, STK + 0x80000); uc.reg_write(UC_ARM64_REG_LR, STOP)
        uc.ctl_flush_tb()
        uc.emu_start(func, STOP, count=count)
        assert uc.reg_read(UC_ARM64_REG_PC) == STOP, hex(uc.reg_read(UC_ARM64_REG_PC))
        after = bytes(uc.mem_read(DATA, n))
        args = list(xs) + list(ss)
        n4 = n
        diff = [i for i in range(0, n4, 4) if before[i:i + 4] != after[i:i + 4]]
        out.write(struct.pack('<II', kind, len(args)) + q(*args) + struct.pack('<I', n4) + before[:n4] + struct.pack('<I', len(diff)))
        for i in diff: out.write(struct.pack('<I', i) + after[i:i + 4])
        out.write(struct.pack('<I', len(self.entries)))
        for t, w in self.entries: out.write(struct.pack('<II', t, len(w)) + q(*w))
        out.write(q(self.s(0) if float_result else self.x(0)))
    def report(self):
        total = [x for lo, hi in self.ranges for x in range(lo, hi, 4)]
        print('coverage: %d / %d' % (len(self.cov), len(total)), file=sys.stderr)
        print('unreached: ' + ' '.join('%x' % x for x in total if x not in self.cov)[:3000], file=sys.stderr)

def main(case, report, default=1500):
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else default
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out.write(struct.pack('<I', n))
    for _ in range(n): case(rng, out)
    out.close(); report()
