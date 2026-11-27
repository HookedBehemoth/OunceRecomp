# Runs pass_key_draw 0x8028a2a0 (render/pass_key_draw.h) under unicorn on random queues, key records and jobs and
# writes the cases with the call log and the data region's writes for host.cpp. Stubs: libc_memcmp / libc_memcpy (real),
# the observer's two slots (enabled returns a random word), nvnCommandBufferCallCommands ([[g_84cadab0]]: the handles
# logged), pass_draw_inline (logged). w[[g_84ca2dd8]] is 0 (the inline call copy is not reached).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/pass_key_draw/emu.py <cases.bin> [n] [seed]
# File: u32 n, then per case: u32 chunk count, chunks (u64 address, u32 length, bytes), u64 data top, u64 params[3]
# (O, holder, K), u32 log length, log (u32 id, u32 value count, u64 values, u64 return), u32 run count, runs (u64
# address, u32 length, bytes after).
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

IMG = 'work/re/oot/export/image.bin'
B = 0x80000000
img = bytearray(open(IMG, 'rb').read())
OWN = [(0x8028a2a0, 0x8028a7e8)]
for lo, hi in OWN:
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w in (0xd503237f, 0xd50323ff): struct.pack_into('<I', img, a - B, 0xd503201f)
        if w == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)
def img64(a): return struct.unpack_from('<Q', img, a - B)[0]
DATA, DSIZE = 0x10000000, 0x80000
STUBS, STK, STOP = 0x30000000, 0x20000000, 0x20100000
SP = STK + 0x80000
XR = [getattr(sys.modules['unicorn.arm64_const'], 'UC_ARM64_REG_X%d' % i) for i in range(31)]
M32, M64 = 0xffffffff, (1 << 64) - 1
S_ENABLED, S_NOTIFY, S_CALL = (STUBS + 0x10 * k for k in range(1, 4))
NO_EVENTS = 0x835c3bb0

uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff); uc.mem_write(B, bytes(img))
uc.mem_map(DATA, DSIZE); uc.mem_map(STUBS, 0x1000); uc.mem_map(STK, 0x100000); uc.mem_map(STOP, 0x1000)
uc.mem_write(STUBS, struct.pack('<I', 0xd65f03c0) * 0x400)

def rx(i): return uc.reg_read(XR[i])
def rw(i): return uc.reg_read(XR[i]) & M32
def mem(a, n): return bytes(uc.mem_read(a, n))
def q(a): return struct.unpack('<Q', mem(a, 8))[0]

log, rng = [], None
def L(i, vals, ret=0): log.append((i, [v & M64 for v in vals], ret & M64))
def h_memcmp():
    a, b = mem(rx(0), rx(2)), mem(rx(1), rx(2))
    return 0 if a == b else (1 if a > b else M32)
def h_memcpy(): uc.mem_write(rx(0), mem(rx(1), rx(2)))
def h_enabled():
    r = rng.choice([0, 1, 1, 2, 3, rng.getrandbits(32)]); L(1, [S_ENABLED, rx(0)], r); return r
def h_notify(): L(2, [S_NOTIFY, rx(0)] + list(struct.unpack('<6Q', mem(rx(1), 0x30))))
def h_call():
    n = rw(1); L(3, [rx(0), n] + list(struct.unpack('<%dQ' % n, mem(rx(2), 8 * n))))
def h_inline(): L(4, [rx(0), rx(1), rx(2), rx(3), q(rx(4)), rw(5), rx(6), rx(7)])
STUB = {0x83c61f00: h_memcmp, 0x83c62370: h_memcpy, S_ENABLED: h_enabled, S_NOTIFY: h_notify, S_CALL: h_call, 0x80681320: h_inline}
def on_stub(uc_, a, sz, ud):
    r = STUB[a]()
    if r is not None: uc.reg_write(XR[0], r)
    uc.reg_write(UC_ARM64_REG_PC, rx(30))
for a in STUB: uc.hook_add(UC_HOOK_CODE, on_stub, begin=a, end=a)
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

def crc32x(crc, d):
    for k in range(64): crc = (crc >> 1) ^ (0xedb88320 & -((crc ^ (d >> k)) & 1) & M32)
    return crc

def main():
    global rng
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 4000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out.write(struct.pack('<I', n))
    prev_top = DATA + DSIZE
    for c in range(n):
        uc.mem_write(DATA, b'\0' * (prev_top - DATA))
        uc.mem_write(SP - 0x2000, rng.randbytes(0x2000))
        m = Mem()
        m.q(0x84ca2dd8, m.new(struct.pack('<I', 0)))
        m.q(0x84cadab0, m.new(struct.pack('<Q', S_CALL)))
        holder = m.alloc(0xe0); cmd = m.alloc(0x40); m.q(holder + 0xd8, cmd)
        o = m.alloc(0x600)
        m.w(o + 0xc, rng.choice([0, 0, 0, 1, rng.getrandbits(16)]))
        vt = m.new(struct.pack('<3Q', S_NOTIFY, 0, rng.choice([S_ENABLED, S_ENABLED, NO_EVENTS])))
        m.q(o + 0x568, vt); m.q(o + 0x5e8, rng.getrandbits(48))
        key = bytearray(rng.randbytes(0xe0))
        struct.pack_into('<I', key, 0, rng.choice([1, 3, 0xffffffff, rng.getrandbits(32), 0]))
        qq = m.alloc(0x100)
        m.w(qq + 0x14, rng.choice([1, 0xffffffff, rng.getrandbits(32), 0])); m.w(qq + 0x2c, rng.choice([1, 5, 0, -1, rng.getrandbits(32)]))
        nk = rng.choice([0, 1, 2, 3, 5, 8, -1])
        limit = rng.choice([nk, nk, 1, 0, 100]) if nk > 0 else rng.choice([0, 1])
        m.w(qq + 0x40, nk); m.w(qq + 0x30, max(limit, 0))
        nalloc = max(nk, limit, 1)
        recs = m.alloc(0xe0 * nalloc)
        crc = 0xffffffff
        for i in range(14): crc = crc32x(crc, struct.unpack_from('<Q', key, 8 * i)[0])
        hit = rng.random() < 0.7
        which = rng.randrange(nalloc)
        for r in range(nalloc):
            rb = bytearray(rng.randbytes(0xe0))
            same = hit and r == which
            if same or rng.random() < 0.3: rb[0:0x70] = key[0:0x70]
            if rng.random() < 0.15: rb[rng.randrange(0x70)] ^= 1 << rng.randrange(8)
            if same or rng.random() < 0.4: struct.pack_into('<I', rb, 0xc0, (~crc) & M32)
            nj = rng.choice([0, 1, 2, 3, 5, 9, 17, -1])
            struct.pack_into('<i', rb, 0xc8, nj)
            jl = m.alloc(8 * max(nj, 1))
            for j in range(max(nj, 0)):
                jb = bytearray(rng.randbytes(0x70)); jb[0x58] = rng.choice([1, 1, 0, rng.getrandbits(8)])
                struct.pack_into('<i', jb, 0x68, rng.choice([rng.randint(-5, 50), rng.getrandbits(32) - (1 << 31)]))
                m.q(jl + 8 * j, m.new(jb))
            struct.pack_into('<Q', rb, 0xd0, jl)
            m.put(recs + 0xe0 * r, rb)
        m.q(qq + 0x38, recs)
        outw = m.alloc(8) if rng.random() < 0.7 else 0
        struct.pack_into('<Q', key, 0xc0, qq); struct.pack_into('<Q', key, 0xd0, outw)
        k = m.new(key)
        before = mem(DATA, m.top - DATA)
        del log[:]
        for r in range(31): uc.reg_write(XR[r], 0)
        uc.reg_write(XR[0], o); uc.reg_write(XR[1], holder); uc.reg_write(XR[2], k)
        uc.reg_write(UC_ARM64_REG_SP, SP); uc.reg_write(UC_ARM64_REG_X30, STOP)
        uc.emu_start(0x8028a2a0, STOP, count=1000000)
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
        out.write(struct.pack('<Q3Q', m.top, o, holder, k))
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
