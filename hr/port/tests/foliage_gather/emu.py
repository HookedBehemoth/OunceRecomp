# Runs foliage_gather_gate 0x82c03980 and mesh_drawer_gather_a 0x82c039c0 (libs gsys::FoliageGatherDrawer) under unicorn on
# random objects and writes the cases with the call log and the data region's writes for host_libs.cpp. Stubs: the NVN procs
# through their pfn cells (tiled cache action / tile size, DrawMeshTasksIndirect), f_801a7a60, f_801a5d00, f_801a4dd0,
# mesh_bind_name4 / 5, the entries' vfuncs +0x10 / +0x28 (logged; +0x28 answers at random).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/foliage_gather/emu.py <cases.bin> [n] [seed]
# File: u32 n, then per case: u32 which (0 the gate, 1 the drawer), u32 chunk count, chunks (u64 address, u32 length,
# bytes), u64 data top, u64 params[6] (this, record, ctx, w2, job, cmd), u64 w0, u32 log length, log (u32 id, u32 value
# count, u64 values, u64 return), u32 run count, runs (u64 address, u32 length, bytes).
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

IMG = 'work/re/oot/export/image.bin'
B = 0x80000000
img = bytearray(open(IMG, 'rb').read())
OWN = [(0x82c03980, 0x82c039b8), (0x82c039c0, 0x82c03df8)]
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
S_ACT, S_TILE, S_DRAW, S_V10, S_V28 = (STUBS + 0x10 * k for k in range(1, 6))
ALIGN_GET = 0x80365940
F_GLOBAL, C_GLOBAL = 0x84e42540, 0x84e9fcb8

uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff); uc.mem_write(B, bytes(img))
uc.mem_map(DATA, DSIZE); uc.mem_map(STUBS, 0x1000); uc.mem_map(STK, 0x100000); uc.mem_map(STOP, 0x1000)
uc.mem_write(STUBS, struct.pack('<I', 0xd65f03c0) * 0x400)

def rx(i): return uc.reg_read(XR[i])
def rw(i): return uc.reg_read(XR[i]) & M32
log, rng = [], None
def L(i, vals, ret=0): log.append((i, [v & M64 for v in vals], ret & M64))
def h_act(): L(1, [rx(0), rw(1)])
def h_tile(): L(2, [rx(0), rw(1), rw(2)])
def h_draw(): L(3, [rx(0), rx(1)])
def h_7a60(): L(4, [rx(0), rx(1)])
def h_5d00(): L(5, [rx(0), rx(1), rx(2)])
def h_bind(fn): return lambda: L(6, [fn, rx(0), rx(1), rw(2), rx(3), rw(4)])
def h_v10(): L(7, [uc.reg_read(UC_ARM64_REG_PC), rx(0), rx(1), rw(2)])
def h_v28():   # (return bit 63 of the log: the call made its vtable's +0x28 the default (host_libs.cpp replays the write))
    r = rng.choice([0x100, 0x40, 1, 0x10, rng.getrandbits(32)])
    flip = rng.random() < 0.3
    if flip: uc.mem_write(struct.unpack('<Q', bytes(uc.mem_read(rx(0), 8)))[0] + 0x28, struct.pack('<Q', ALIGN_GET))
    L(8, [uc.reg_read(UC_ARM64_REG_PC), rx(0)], r | (1 << 63 if flip else 0)); return r
STUB = {S_ACT: h_act, S_TILE: h_tile, S_DRAW: h_draw, 0x801a7a60: h_7a60, 0x801a5d00: h_5d00, 0x801a4dd0: h_bind(0x801a4dd0),
        0x801a2d70: h_bind(0x801a2d70), 0x801a6a40: h_bind(0x801a6a40), S_V10: h_v10, S_V28: h_v28}
def on_stub(uc_, a, sz, ud):
    r = STUB[a]()
    if r is not None: uc.reg_write(XR[0], r)
    uc.reg_write(UC_ARM64_REG_PC, rx(30))
for a in STUB: uc.hook_add(UC_HOOK_CODE, on_stub, begin=a, end=a)
def on_bad(uc_, a, sz, ud): raise RuntimeError('executed %x' % a)
uc.hook_add(UC_HOOK_CODE, on_bad, begin=ALIGN_GET, end=ALIGN_GET)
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
    def h(self, a, v): self.put(a, struct.pack('<H', v & 0xffff))
    def b(self, a, v): self.put(a, bytes([v & 0xff]))

def main():
    global rng
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 4000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out.write(struct.pack('<I', n))
    prev_top = DATA + DSIZE
    img_saved = {}
    for c in range(n):
        uc.mem_write(DATA, b'\0' * (prev_top - DATA))
        for a, b in img_saved.items(): uc.mem_write(a, b)
        uc.mem_write(SP - 0x1000, rng.randbytes(0x1000))
        m = Mem()
        which = rng.choice([0, 1, 1, 1])
        # (the pfn cells, the globals F and C)
        for got, stub in ((0x84cae7e8, S_ACT), (0x84cae7f0, S_TILE), (0x84cae7a8, S_DRAW)):
            img_saved.setdefault(got, bytes(uc.mem_read(got, 8)))
            m.q(got, m.new(struct.pack('<Q', stub)))
        for g in (F_GLOBAL, C_GLOBAL): img_saved.setdefault(g, bytes(uc.mem_read(g, 8)))
        F = m.alloc(0x2c0); m.q(F_GLOBAL, F)
        m.b(F + 0x31, rng.choice([2, 2, 2, 0, rng.getrandbits(8)])); m.b(F + 0x2b1, rng.choice([0, 0, 0, 1]))
        m.q(F + 0x120, rng.getrandbits(40))
        m.q(F + 0x2b0, rng.choice([0, 1 << 16, 1 << 14, 1 << 15, (1 << 16) | (1 << 15), rng.getrandbits(64)]))
        C = m.alloc(0x20); m.q(C_GLOBAL, C)
        m.w(C + 8, rng.choice([0, 0, 4, 1, 2, rng.getrandbits(32)])); m.h(C + 0x14, rng.getrandbits(16)); m.h(C + 0x16, rng.getrandbits(16))
        # (this, U, O, P, the table, the entries)
        self_ = m.alloc(0xb0); m.put(self_, rng.randbytes(0xb0))
        m.w(self_ + 8, rng.choice([0, 1, 4, 5, 6, 7, 9, 15, 16, rng.getrandbits(32)]))
        m.w(self_ + 0xa0, rng.choice([0, 1, 1, 3, 2]))
        U = m.alloc(0x348); m.q(self_ + 0x18, U)
        O = m.alloc(0xc18); m.q(U + 0x338, O); m.b(O + 0xc10, rng.choice([1, 1, 1, 0, 3]))
        nr = rng.choice([0, 1, 3]); m.w(U + 0x298, nr)
        tab = m.alloc(0x498 * max(nr, 1))
        for k in range(max(nr, 1)):
            ne = rng.choice([0, 1, 4]); m.w(tab + 0x498 * k + 0x480, ne); m.q(tab + 0x498 * k + 0x488, rng.getrandbits(40))
        m.q(U + 0x2a0, tab)
        P = m.alloc(0x1b8); m.put(P, rng.randbytes(0x1b8)); m.q(U + 0x340, P)
        nent = rng.choice([1, 2, 4]); m.w(P + 0x1a0, nent); m.w(P + 0x198, rng.choice([0, 1, 3, 5]))
        ents = m.alloc(0x90 * nent)
        for k in range(nent):
            E = ents + 0x90 * k
            m.put(E, rng.randbytes(0x90))
            vt = m.alloc(0x30); m.q(vt + 0x10, S_V10); m.q(vt + 0x28, rng.choice([ALIGN_GET, ALIGN_GET, S_V28])); m.q(E, vt)
        m.q(P + 0x1a8, ents)
        a20 = m.alloc(0x10); m.b(a20 + 8, rng.choice([1, 1, 0])); m.q(self_ + 0x20, a20)
        # (the context, its job, the record)
        ctx = m.alloc(0x70); m.put(ctx, rng.randbytes(0x70))
        m.b(ctx + 0x39, rng.choice([0, 0, 1, 2, 8, 0xa, 3])); m.b(ctx + 0x64, rng.choice([0, 1, 2, 3]))
        job = m.alloc(0xe0); cmd = rng.getrandbits(48); m.q(job + 0xd8, cmd); m.q(ctx + 0x28, job)
        rec = m.alloc(0x20); m.q(rec, ctx); m.put(rec + 8, rng.randbytes(0x18))
        w2 = rng.choice([0, 1, 2, 5, rng.getrandbits(32)])
        before = bytes(uc.mem_read(DATA, m.top - DATA))
        del log[:]
        for r in range(31): uc.reg_write(XR[r], 0)
        uc.reg_write(XR[0], self_); uc.reg_write(XR[1], rec); uc.reg_write(XR[2], w2)
        uc.reg_write(UC_ARM64_REG_SP, SP); uc.reg_write(UC_ARM64_REG_X30, STOP)
        uc.emu_start(0x82c03980 if which == 0 else 0x82c039c0, STOP, count=100000)
        w0 = rx(0) & M32
        after = bytes(uc.mem_read(DATA, m.top - DATA))
        runs, x = [], 0
        while x < len(after):
            if after[x] != before[x]:
                j = x
                while j < len(after) and after[j] != before[j]: j += 1
                runs.append((DATA + x, after[x:j])); x = j
            else: x += 1
        out.write(struct.pack('<II', which, len(m.chunks)))
        for a, b in m.chunks: out.write(struct.pack('<QI', a, len(b)) + b)
        out.write(struct.pack('<Q6QQ', m.top, self_, rec, ctx, w2, job, cmd, w0))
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
