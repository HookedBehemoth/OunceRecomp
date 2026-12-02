# Writes the cases for host_libs.cpp (what is tested and what is stubbed: its head comment).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/terrain_scene_marks/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u32 kind, u32 arguments, u32 isPrepared, the region before, u32 log count, per entry u32 id,
# u64 argument, u64 result, u32 size, text; the region after.
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *
B, D, RSIZE, STK, STUB = 0x80000000, 0x10000000, 0x8000, 0x20000000, 0x30000000
QUEUE = 0x40000000
SCENE, SYS, NODES, RES, RPTR, DESC, DPTR, ROOT = D, D + 0x3800, D + 0x4400, D + 0x5400, D + 0x6000, D + 0x6800, D + 0x7c00, D + 0x7d00
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
FNR = ((0x80a371d0, 0x80a37308), (0x83a79610, 0x83a79830), (0x83a6a850, 0x83a6aa00), (0x83a6aa00, 0x83a6ab04), (0x83ac9fd0, 0x83aca0ac), (0x83a748a0, 0x83a74950))
for lo, hi in FNR + ((0x80a37310, 0x80a38108), (0x808fca20, 0x808fcc30)):
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w in (0xd503237f, 0xd50323ff): struct.pack_into('<I', img, a - B, 0xd503201f)
        elif w == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)
struct.pack_into('<BB', img, 0x84eb0920 - B, 7, 0x1f)
for o, size in ((0x60, 0x10), (0x80, 8)): struct.pack_into('<Qi', img, 0x84eb0920 + o - B, 0x84eb0920 + o + 0xc, size)
struct.pack_into('<Q', img, 0x84eb0cf8 - B, SYS)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff), uc.mem_write(B, bytes(img))
for a, n in ((D, RSIZE), (STK, 0x100000), (STUB, 0x1000), (QUEUE, 0x40000)): uc.mem_map(a, n)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
X = [UC_ARM64_REG_X0 + i for i in range(29)] + [UC_ARM64_REG_X29, UC_ARM64_REG_X30]
x = lambda i: uc.reg_read(X[i])
st, hits = {}, set()
def text(p):
    b = b''
    while not b.endswith(b'\0'): b += bytes(uc.mem_read(p + len(b), 1))
    return b[:-1]
def ret(): uc.reg_write(UC_ARM64_REG_PC, x(30))
def q(a): return struct.unpack('<Q', uc.mem_read(a, 8))[0]
def memcpy(uc, a, s, u):
    if x(2): uc.mem_write(x(0), bytes(uc.mem_read(x(1), x(2))))
    ret()
def write(p, t):
    top, size = struct.unpack('<Qi', uc.mem_read(p, 12))
    t = t[:size - 1]
    uc.mem_write(top, t + b'\0'); uc.reg_write(X[0], len(t)); ret()
def fmt(uc, a, s, u): write(x(0), text(x(1)).replace(b'%s', text(x(2))))
def char(uc, a, s, u): write(x(0), text(x(2)).replace(b'%c', bytes([x(3) & 255])))
def path(uc, a, s, u):                                   # the engine's text of 0x104 bytes
    assert text(x(2)) == b'%s/%s/%s'
    p = x(0)
    uc.mem_write(p, struct.pack('<Qi', p + 12, 0x104) + b'/'.join(text(x(k)) for k in (3, 4, 5)) + b'\0'); ret()
def alloc(uc, a, s, u):
    assert x(1) == 0x40000 and x(2) & 0xffffffff == 0xfffffff8
    st['log'].append((1, x(0), QUEUE if st['memory'] else 0, b'')); uc.reg_write(X[0], st['log'][-1][2]); ret()
def free(uc, a, s, u): st['log'].append((2, x(0), 0, b'')); ret()
def find(uc, a, s, u):
    r = st['rng'].randrange(3)
    uc.mem_write(x(1), bytes([r and 1])); st['log'].append((3, x(0), r and 1, text(q(x(2))))); ret()
def prepare(uc, a, s, u):
    st['log'].append((4, 0, st['prepared'], text(q(x(0))))); uc.reg_write(X[0], st['prepared']); ret()
for a, f in ((0x83c62370, memcpy), (0x80062b70, fmt), (0x8022a4b0, char), (0x82e37da0, char), (0x80a34d00, path), (0x8005ea70, alloc),
             (0x805034e0, free), (0x8348b090, find), (0x83acc560, prepare)): uc.hook_add(UC_HOOK_CODE, f, begin=a, end=a)
for lo, hi in FNR + ((0x80a35704, 0x80a35828),): uc.hook_add(UC_HOOK_CODE, lambda uc, a, s, u: hits.add(a), begin=lo, end=hi - 4)

def main():
    n, rng = int(sys.argv[2]), random.Random(int(sys.argv[3]))
    st['rng'] = rng
    out = open(sys.argv[1], 'wb'); out.write(struct.pack('<I', n))
    for i in range(n):
        m = bytearray(RSIZE)
        def put(f, a, *v): struct.pack_into('<' + f, m, a - D, *v)
        def s(a, size, t): put('Qi', a, a + 12, size), put('%ds' % size, a + 12, t)
        put('I', SCENE, rng.getrandbits(32)), put('Q', SCENE + 0x48, ROOT), put('20s', ROOT, rng.choice((b'Field', b'a%b', b'%x%y', b'')))
        for k in range(4): s(SCENE + 0x2db8 + 0x110 * k, 0x100, (b'one', b'two', b'three', b'')[k])
        put('Q', SYS + 0x20, rng.getrandbits(40)), put('Q', SYS + 0x1d0, rng.choice((0, 0x1234, 0x5678, 0x9abc)))
        s(SYS + 0x4d0, 0x100, rng.choice((b'', b'work', b'a/b', b'%V%/c', b'.'))), put('I', SYS + 0xaa8, rng.choice((0, 0x20, 0x20, 0xdf, 0xff)))
        nd = rng.randrange(6)
        put('I', SCENE + 0x80, nd), put('Q', SCENE + 0x88, DPTR)
        slots = rng.sample(range(32), 6)
        for k in range(nd):
            d = DESC + 0x200 * k
            put('Q', DPTR + 8 * k, d), put('BB', d, k, slots[k])
            put('H', d + 8, rng.choice((0, 0, 0, 0x1000, 0x2000, 0x3000)) | (rng.getrandbits(16) & 0xcfff))
            s(d + 0x60, 0x10, b'Height'), put('B', d + 0x98, 6)
            t = rng.choice((b'', b'S')); s(d + 0x80, 8, t), put('B', d + 0x99, len(t))
        count = rng.randrange(1, 12)
        full = rng.random() < .5
        for k in range(count):
            a = NODES + 0x80 * k
            mask = sum(1 << v for v in slots[:max(nd, 1)] if rng.random() < (.9 if full else .5)) | rng.choice((0, 1 << slots[5]))
            put('I', a + 0xc, mask), put('Q', a + 0x10, RPTR + 0x40 * k)
            for c in range(8):
                if rng.random() < .92: put('Q', RPTR + 0x40 * k + 8 * c, RES + 0x18 * (8 * k + c))
                put('I', RES + 0x18 * (8 * k + c) + 0x14, rng.getrandbits(32))
            if k: put('Q', a + 0x18, 0)
            put('10s', a + 0x40, b'n%d' % k), put('B', a + 0x4a, 2 if k < 10 else 3)
        kids = list(range(1, count))
        for k in range(count):
            for c in range(4):
                if kids and kids[0] > k and (full or rng.random() < .6):
                    put('Q', NODES + 0x80 * k + 0x20 + 8 * c, NODES + 0x80 * kids.pop(0))
        put('Q', SCENE + 8, NODES)
        kind, arg = rng.randrange(2), rng.randrange(4)
        st['memory'], st['prepared'], st['log'] = rng.random() < .95, rng.randrange(2), []
        uc.mem_write(D, bytes(m)), out.write(struct.pack('<III', kind, arg, st['prepared']) + bytes(m))
        uc.reg_write(UC_ARM64_REG_SP, STK + 0x80000)
        uc.ctl_flush_tb()
        if kind == 0:
            uc.mem_write(STK + 0x1000, struct.pack('<Q', SYS))
            for r, v in ((19, SCENE), (27, 0xabcdef0), (22, STK + 0x1000), (21, arg)): uc.reg_write(X[r], v)
            uc.emu_start(0x80a35704, 0x80a35828, count=3000000); end = 0x80a35828
        else:                                             # one node, both ways
            uc.mem_write(STK + 0x1000, struct.pack('<QB', SCENE, arg))
            for r, v in ((0, STK + 0x1000), (1, NODES), (30, STUB)): uc.reg_write(X[r], v)
            uc.emu_start(0x83a79610, STUB, count=3000000); end = STUB
        assert uc.reg_read(UC_ARM64_REG_PC) == end, hex(uc.reg_read(UC_ARM64_REG_PC))
        out.write(struct.pack('<I', len(st['log'])))
        for k, a, r, t in st['log']: out.write(struct.pack('<IQQI', k, a, r, len(t)) + t)
        out.write(bytes(uc.mem_read(D, RSIZE)))
    total = {a for lo, hi in FNR for a in range(lo, hi, 4)}
    print('coverage: %d; unreached: %s' % (len(hits), ' '.join('%x' % a for a in sorted(total - hits)[:60])), file=sys.stderr)
main()
