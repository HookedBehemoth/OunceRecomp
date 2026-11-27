# Runs the engine's grid mesh code under unicorn on random / edge inputs and writes the cases with the engine's results
# for host.cpp: the index count f_80902060, terrain_streams_create's grid loop body 0x80902624..0x80902750, the mesh
# fill f_80902210 (vfunc +0x48: f_809023c0 -> f_809014a0 and f_80900500 -> f_80900580, all the image's code through
# the real vtable 0x84c789a0 and the divide functor), and f_80900580 / f_809014a0 called directly with random ranges.
# pacibsp / retab / autibsp are patched to nop / ret / nop. Nothing is stubbed.
# Usage (repository root):
#   work/venv/bin/python -I hr/port/tests/terrain_grid_mesh/emu.py <cases.bin> [n per kind] [seed]
# File: u32 n per kind (5 kinds), then per case: u32 kind, u32 chunk count, chunks (u64 address, u32 length, bytes),
# u64 params[16], u32 result length, result (the data region after the call, or the count word).
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

IMG = 'work/re/oot/export/image.bin'
B = 0x80000000
img = bytearray(open(IMG, 'rb').read())
for lo, hi in ((0x80900500, 0x80902800), (0x83acb700, 0x83acb740)):
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w == 0xd503237f: struct.pack_into('<I', img, a - B, 0xd503201f)     # pacibsp -> nop
        if w == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)     # retab -> ret
        if w == 0xd50323ff: struct.pack_into('<I', img, a - B, 0xd503201f)     # autibsp -> nop
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
DATA, DSIZE = 0x10000000, 0x80000           # host.cpp maps the same address
STK, STOP = 0x20000000, 0x20100000
uc.mem_map(DATA, DSIZE)
uc.mem_map(STK, 0x100000)
uc.mem_map(STOP, 0x1000)
SP = STK + 0x80000
VTABLE = 0x84c789a0
FUNCTOR_VT = 0x84c77c30                     # [g_84cd9130] + 0x10
DIVIDE = 0x83acb720

COVER = {0x80900798: 'strip lead', 0x809007fc: 'strip lead only', 0x8090071c: 'strip flag 0', 0x8090068c: 'strip flag 1',
         0x80901624: 'vtx y chunks', 0x80901508: 'vtx x chunks', 0x809020b0: 'count loop'}
hits = dict.fromkeys(COVER, 0)
def cover():
    def on(uc, a, sz, ud): hits[a] += 1
    for a in COVER: uc.hook_add(UC_HOOK_CODE, on, begin=a, end=a)

class Mem:
    def __init__(self):
        self.chunks, self.top = [], DATA
    def alloc(self, n, align=16):
        self.top = (self.top + align - 1) & ~(align - 1)
        a = self.top
        self.top += n
        assert self.top <= DATA + DSIZE
        return a
    def put(self, a, b):
        b = bytes(b)
        uc.mem_write(a, b)
        self.chunks.append((a, b))
    def new(self, b, align=16):
        a = self.alloc(len(b), align)
        self.put(a, b)
        return a

def run(pc, regs, stack=b'', until=STOP):
    for r, v in regs: uc.reg_write(r, v)
    uc.reg_write(UC_ARM64_REG_SP, SP)
    uc.mem_write(SP, stack + bytes(0x40))
    uc.reg_write(UC_ARM64_REG_X30, STOP)
    uc.ctl_flush_tb()
    uc.emu_start(pc, until, count=2000000)
    assert uc.reg_read(UC_ARM64_REG_PC) == until, hex(uc.reg_read(UC_ARM64_REG_PC))

def cells(rng, top):
    return rng.choice([0, 1, 2, 6, 7, 8, 13, 14, 16, 32, rng.randint(0, top), rng.randint(0, top)])

def mesh(cx, cy, flags, base=0, first=0):
    return struct.pack('<QQQIIIIIIII', VTABLE, 0, 0, 0, base, ((cx + 1) * (cy + 1)) & 0xffffffff, first, 0, flags, cx, cy)

def case_count(rng, m):
    cx, cy = cells(rng, 200), cells(rng, 200)
    if rng.random() < 0.05: cx = rng.getrandbits(32)
    flags = rng.choice([0, 1, 0x20000001, 0x60000001, rng.getrandbits(32)])
    a = m.new(mesh(cx, cy, flags))
    run(0x80902060, [(UC_ARM64_REG_X0, a)])
    return [cx, cy, flags], struct.pack('<I', uc.reg_read(UC_ARM64_REG_X0) & 0xffffffff)

def case_init(rng, m):
    i = rng.randint(0, 44)
    vs = m.new(bytes(0x398))
    ist = m.new(bytes(0xb0))
    vc, ic = rng.choice([0, rng.getrandbits(16), rng.getrandbits(32)]), rng.choice([0, rng.getrandbits(16), rng.getrandbits(32)])
    m.put(vs + 0x390, struct.pack('<I', vc))
    m.put(ist + 0xa8, struct.pack('<I', ic))
    obj = m.new(bytes(rng.getrandbits(8) for _ in range(0x38)))
    run(0x80902624, [(UC_ARM64_REG_X0, obj), (UC_ARM64_REG_X22, VTABLE), (UC_ARM64_REG_X23, i),
                     (UC_ARM64_REG_X27, vs), (UC_ARM64_REG_X28, ist), (UC_ARM64_REG_X19, vs + 0x170),
                     (UC_ARM64_REG_X20, 0xfffffffe), (UC_ARM64_REG_X25, 6), (UC_ARM64_REG_X26, 4)], until=0x80902750)
    return [obj, vs, ist, i], None

def case_fill(rng, m):
    cx, cy = cells(rng, 40), cells(rng, 40)
    flags = rng.choice([0x20000001, 0x60000001, 0, 0x40000000, rng.getrandbits(32)])
    base, first = rng.choice([0, rng.randint(0, 200)]), rng.choice([0, rng.randint(0, 200)])
    vtx = m.new(bytes((base + (cx + 1) * (cy + 1)) * 8 + 64))
    idx = m.new(bytes((first + 8 * (cx + 2) * (cy + 2) + 64) * 2))
    a = m.new(mesh(cx, cy, flags, base, first))
    run(0x80902210, [(UC_ARM64_REG_X0, a), (UC_ARM64_REG_X1, vtx), (UC_ARM64_REG_X2, idx)])
    return [a, vtx, idx], None

def case_strip(rng, m):
    a = rng.choice([0, 0, 1, rng.randint(0, 20)])
    b = a + rng.choice([0, 1, 2, rng.randint(0, 20)]) if rng.random() < 0.95 else rng.randint(0, 20)
    c = rng.choice([0, 0, rng.randint(0, 20)])
    d = c + rng.choice([0, 1, 2, rng.randint(0, 20)]) if rng.random() < 0.9 else rng.randint(0, 20)
    flag = rng.choice([0, 1, 2, 3, rng.getrandbits(32)])
    base = rng.choice([0, rng.randint(0, 1000), rng.getrandbits(32)])
    chunk = rng.choice([0, 0, 1, 2, 7, rng.randint(0, 12)])
    lead = rng.choice([0, 1, 2, 3, 0xff])
    dst = m.new(bytes(0x4000))
    run(0x80900580, [(UC_ARM64_REG_X0, dst), (UC_ARM64_REG_X1, a), (UC_ARM64_REG_X2, b), (UC_ARM64_REG_X3, c),
                     (UC_ARM64_REG_X4, d), (UC_ARM64_REG_X5, flag), (UC_ARM64_REG_X6, base), (UC_ARM64_REG_X7, chunk)],
        stack=struct.pack('<Q', lead))
    return [dst, a, b, c, d, flag, base, chunk, lead], None

def case_vertices(rng, m):
    x0 = rng.choice([0, 0, rng.randint(0, 20)])
    x1 = x0 + rng.choice([0, 1, 2, rng.randint(0, 25)]) if rng.random() < 0.95 else rng.randint(0, 20)
    y0 = rng.choice([0, 0, rng.randint(0, 20)])
    y1 = y0 + rng.choice([0, 1, 2, rng.randint(0, 25)]) if rng.random() < 0.95 else rng.randint(0, 20)
    du = rng.choice([0, 1, x1, x1 - x0, 32, 7, rng.getrandbits(32), rng.randint(0, 100)]) & 0xffffffff
    dv = rng.choice([0, 1, y1, y1 - y0, 32, 7, rng.getrandbits(32), rng.randint(0, 100)]) & 0xffffffff
    chunk = rng.choice([0, 0, 1, 2, 7, rng.randint(0, 12)])
    offu, offv, stride = rng.choice([(0, 4, 8), (4, 0, 8), (0, 4, 12), (8, 0, 16)])
    functor = m.new(struct.pack('<QQ', FUNCTOR_VT, DIVIDE))
    n = (x1 - x0 + 1) * (y1 - y0 + 1) if x1 >= x0 and y1 >= y0 else 0
    dst = m.new(bytes(n * stride + 32))
    run(0x809014a0, [(UC_ARM64_REG_X0, functor), (UC_ARM64_REG_X1, dst), (UC_ARM64_REG_X2, offu),
                     (UC_ARM64_REG_X3, offv), (UC_ARM64_REG_X4, stride), (UC_ARM64_REG_X5, du),
                     (UC_ARM64_REG_X6, dv), (UC_ARM64_REG_X7, x0)],
        stack=struct.pack('<QQQQ', x1, y0, y1, chunk))
    return [dst, offu, offv, stride, du, dv, x0, x1, y0, y1, chunk], None

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 5000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    cover()
    zero = bytes(DSIZE)
    skipped = [0] * 5
    kinds = (case_count, case_init, case_fill, case_strip, case_vertices)
    out.write(struct.pack('<5I', *([n] * 5)))
    for kind, fn in enumerate(kinds):
        for i in range(n):
            while True:                     # a case the engine itself cannot finish (it faults or runs away) is redrawn
                uc.mem_write(DATA, zero)
                m = Mem()
                try:
                    params, res = fn(rng, m)
                    break
                except (UcError, AssertionError):
                    skipped[kind] += 1
            out.write(struct.pack('<II', kind, len(m.chunks)))
            for a, b in m.chunks: out.write(struct.pack('<QI', a, len(b))); out.write(b)
            out.write(struct.pack('<16Q', *(params + [0] * (16 - len(params)))))
            if res is None: res = bytes(uc.mem_read(DATA, m.top - DATA))
            out.write(struct.pack('<I', len(res))); out.write(res)
    out.close()
    for a, name in COVER.items(): print('%-16s %8d' % (name, hits[a]), file=sys.stderr)
    print('redrawn (engine faults / runs away):', skipped, file=sys.stderr)

main()
