# Runs draw_shape 0x8008f8e0 (render/draw_shape.h) under unicorn on random items, contexts and delegates and writes the
# cases with the call log and the data region's writes for host_libs.cpp. Stubs: draw_material_bind (a random answer), the
# geometry mode proc ([g_84d67d90]), the delegate's invoke / member function / class slots +0x20 / +0x30 / +0x58 (logged).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/draw_shape/emu.py <cases.bin> [n] [seed]
# File: u32 n, then per case: u32 chunk count, chunks (u64 address, u32 length, bytes), u64 data top, u64 params[5]
# (SI, ctx, cmd, w2, w3), u32 log length, log (u32 id, u32 value count, u64 values, u64 return), u32 run count, runs.
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

IMG = 'work/re/oot/export/image.bin'
B = 0x80000000
img = bytearray(open(IMG, 'rb').read())
OWN = [(0x8008f8e0, 0x8008fbf8)]
for lo, hi in OWN:
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w in (0xd503237f, 0xd50323ff): struct.pack_into('<I', img, a - B, 0xd503201f)
        if w == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)
DATA, DSIZE = 0x10000000, 0x80000
STUBS, STK, STOP = 0x30000000, 0x20000000, 0x20100000
SP = STK + 0x80000
XR = [getattr(sys.modules['unicorn.arm64_const'], 'UC_ARM64_REG_X%d' % i) for i in range(31)]
M32, M64 = 0xffffffff, (1 << 64) - 1
S_GEOM, S_INVA, S_OTHER, S_MEMBER, S_G20, S_S30, S_S58, S_G20DEF = (STUBS + 0x10 * k for k in range(1, 9))
FN_A, INV_B, FN_B = 0x83ac90d0, 0x82c015e0, 0x82c01120

uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff); uc.mem_write(B, bytes(img))
uc.mem_map(DATA, DSIZE); uc.mem_map(STUBS, 0x1000); uc.mem_map(STK, 0x100000); uc.mem_map(STOP, 0x1000)
uc.mem_write(STUBS, struct.pack('<I', 0xd65f03c0) * 0x400)

def rx(i): return uc.reg_read(XR[i])
def rw(i): return uc.reg_read(XR[i]) & M32
def mem(a, n): return bytes(uc.mem_read(a, n))
log, rng = [], None
def L(i, vals, ret=0): log.append((i, [v & M64 for v in vals], ret & M64))
def h_bind():
    r = rng.choice([0, 1, 1, 1, 2, 3]); L(1, [rx(0), rx(1), rw(2)], r); return r
def h_geom(): L(2, [rx(0), rw(1)])
def recv(reg): return list(struct.unpack('<4Q', mem(rx(reg), 0x20)))
def h_inv(): L(3, [S_OTHER, rx(0)] + recv(1))
def h_member(): L(4, [uc.reg_read(UC_ARM64_REG_PC), rx(0)] + recv(1))
def h_g20():
    r = rng.choice([0, 1, 1, 2, 3]); L(5, [rx(0)], r); return r
def h_s30(): L(6, [rx(0), rw(1)] + recv(2))
def h_s58(): L(7, [rx(0), rw(2)] + recv(1))
STUB = {0x8008fc00: h_bind, S_GEOM: h_geom, S_OTHER: h_inv, S_MEMBER: h_member, FN_A: h_member, FN_B: h_member, S_G20: h_g20, S_S30: h_s30, S_S58: h_s58}
def on_stub(uc_, a, sz, ud):
    r = STUB[a]()
    if r is not None: uc.reg_write(XR[0], r)
    uc.reg_write(UC_ARM64_REG_PC, rx(30))
for a in STUB: uc.hook_add(UC_HOOK_CODE, on_stub, begin=a, end=a)
def on_bad(uc_, a, sz, ud): raise RuntimeError('executed %x' % a)
for a in (INV_B, S_INVA, S_G20DEF): uc.hook_add(UC_HOOK_CODE, on_bad, begin=a, end=a)
seen = set()
def on_block(uc_, a, size, ud):
    for x in range(a, a + size, 4): seen.add(x)
for lo, hi in OWN: uc.hook_add(UC_HOOK_BLOCK, on_block, begin=lo, end=hi - 1)

class Mem:
    def __init__(self): self.chunks, self.top = [], DATA
    def alloc(self, n, align=16):
        self.top = (self.top + align - 1) & ~(align - 1); a = self.top; self.top += n
        assert self.top <= DATA + DSIZE
        return a
    def put(self, a, b):
        b = bytes(b); uc.mem_write(a, b); self.chunks.append((a, b))
    def new(self, b, align=16):
        a = self.alloc(len(b), align); self.put(a, b); return a
    def q(self, a, v): self.put(a, struct.pack('<Q', v & M64))
    def w(self, a, v): self.put(a, struct.pack('<I', v & M32))
    def b(self, a, v): self.put(a, bytes([v & 0xff]))

def main():
    global rng
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 4000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out.write(struct.pack('<I', n))
    prev_top = DATA + DSIZE
    for c in range(n):
        uc.mem_write(DATA, b'\0' * (prev_top - DATA))
        uc.mem_write(SP - 0x1000, rng.randbytes(0x1000))
        m = Mem()
        m.q(0x84d67d90, S_GEOM)
        m.q(0x84cd9190, S_INVA); m.q(0x84ca3020, S_G20DEF)
        # (the globals G and F)
        G = m.alloc(0xab0); G68 = m.alloc(0x160)
        m.q(0x84eb0cf8, G); m.q(G + 0x68, G68)
        nt = rng.choice([0, 1, 4, 8]); m.w(G68 + 0x150, nt)
        m.q(G68 + 0x158, m.new(bytes(rng.choice([0xff, 0, 1, 2, 3, rng.getrandbits(8)]) for _ in range(2 * max(nt, 1) + 2))))
        m.w(G + 0xaa8, rng.choice([0xc, 0xf, 4, rng.getrandbits(32)])); m.w(G + 0x200, rng.choice([0, 0, 1]))
        F = m.alloc(0x2c0); m.q(0x84e42540, F)
        m.b(F + 0x141, rng.choice([0, 0, 1])); m.b(F + 0x2b0, rng.choice([0, 0, 2, 1]))
        F0 = m.alloc(0x340); m.q(F + 0xf0, F0); F3 = m.alloc(0x10); m.q(F0 + 0x338, F3); m.w(F3 + 8, rng.choice([2, 2, 0, 3]))
        # (the item, its resource, the context)
        si = m.alloc(0x90); res = m.alloc(0x6a8)
        m.put(si, rng.randbytes(0x90)); m.q(si + 0x68, res)
        m.b(res + 0x69e, rng.choice([0, 1, 1, 2, rng.getrandbits(8)]))
        ctx = m.alloc(0x70); m.put(ctx, rng.randbytes(0x70))
        m.b(ctx + 0x3b, rng.choice([0, 1, 2])); m.b(ctx + 0x62, rng.choice([0xff, 0xff, 0, 3, 0x80, rng.getrandbits(8)]))
        m.b(ctx + 0x39, rng.randint(0, 14)); m.b(ctx + 0x38, rng.choice([0, 1, 2, 5]))
        job = m.alloc(0xe0); cmd = rng.getrandbits(48); m.q(job + 0xd8, cmd); m.q(ctx + 0x28, job)
        # (the delegate)
        D = m.alloc(0x28)
        inv = rng.choice([S_INVA, S_INVA, INV_B, INV_B, S_OTHER])
        m.q(D + 8, m.new(struct.pack('<Q', inv)))
        obj = m.alloc(0x40); m.put(obj, rng.randbytes(0x40))
        vt = m.alloc(0x60); m.q(vt + 0x20, rng.choice([S_G20, S_G20DEF])); m.q(vt + 0x30, S_S30); m.q(vt + 0x58, S_S58)
        fn = rng.choice([FN_A, FN_B, S_MEMBER, 0])
        virt = rng.random() < 0.25
        adj_off = rng.choice([0, 0, 8])
        self_ = obj + adj_off
        m.q(self_, vt)
        if virt:
            m.q(vt + 0x40, fn or S_MEMBER); fnf = 0x40; adj = (adj_off << 1) | 1   # (a null virtual function: the engine's call would fault)
        else:
            fnf = fn; adj = adj_off << 1
        m.q(D + 0x10, rng.choice([obj, obj, obj, 0])); m.q(D + 0x18, fnf); m.q(D + 0x20, adj)
        m.w(self_ + 0xc, rng.choice([3, 3, 1, rng.getrandbits(32)]))
        T = m.alloc(0x1e40); m.q(self_ + 0x18, T)
        m.w(T, rng.choice([0xc, 0xf, 4])); ntt = rng.choice([0, 1, 4, 300]); m.w(T + 0x1e28, ntt)
        tab = m.alloc(0xf8 * 5)
        for k in range(5): m.b(tab + 0xf8 * k + 0xc6, rng.choice([1, 1, 0]))
        m.q(T + 0x1e30, tab)
        # (f_82c01120's: U = [this+0x18] overlaps T: its +0x288 / +0x290)
        m.w(T + 0x288, rng.choice([0, 1, 3, 8, -1])); e = m.alloc(0xc * 8)
        for k in range(8): m.b(e + 0xc * k + 8, rng.choice([1, 1, 0])); m.w(e + 0xc * k + 4, rng.choice([0, 5, -1]))
        m.q(T + 0x290, e)
        o20 = m.alloc(0x58); m.q(o20 + 0x50, rng.choice([res, res, 0])); m.q(self_ + 0x20, o20)
        m.q(si + 0x88, D)
        w2, w3 = rng.getrandbits(32), rng.getrandbits(32)
        before = mem(DATA, m.top - DATA)
        del log[:]
        for r in range(31): uc.reg_write(XR[r], 0)
        uc.reg_write(XR[0], si); uc.reg_write(XR[1], ctx); uc.reg_write(XR[2], w2); uc.reg_write(XR[3], w3)
        uc.reg_write(UC_ARM64_REG_SP, SP); uc.reg_write(UC_ARM64_REG_X30, STOP)
        uc.emu_start(0x8008f8e0, STOP, count=100000)
        after = mem(DATA, m.top - DATA)
        runs, x = [], 0
        while x < len(after):
            if after[x] != before[x]:
                j = x
                while j < len(after) and after[j] != before[j]: j += 1
                runs.append((DATA + x, after[x:j])); x = j
            else: x += 1
        out.write(struct.pack('<I', len(m.chunks)))
        for a, b in m.chunks: out.write(struct.pack('<QI', a, len(b)) + b)
        out.write(struct.pack('<Q5Q', m.top, si, ctx, cmd, w2, w3))
        out.write(struct.pack('<I', len(log)))
        for i, vals, r in log: out.write(struct.pack('<II', i, len(vals)) + struct.pack('<%dQ' % len(vals), *vals) + struct.pack('<Q', r))
        out.write(struct.pack('<I', len(runs)))
        for a, b in runs: out.write(struct.pack('<QI', a, len(b)) + b)
        prev_top = m.top
    out.close()
    allx = [a for lo, hi in OWN for a in range(lo, hi, 4)]
    miss = [a for a in allx if a not in seen]
    print('coverage: %d / %d' % (len(allx) - len(miss), len(allx)), file=sys.stderr)
    rs, st, pv = [], None, None
    for a in miss:
        if st is None: st = pv = a
        elif a == pv + 4: pv = a
        else: rs.append((st, pv)); st = pv = a
    if st is not None: rs.append((st, pv))
    print('unreached: ' + ' '.join('%x..%x' % r if r[0] != r[1] else '%x' % r[0] for r in rs), file=sys.stderr)

main()
