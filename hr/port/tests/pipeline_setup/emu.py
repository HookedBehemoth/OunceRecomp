# Runs the render pipeline's queue setup 0x80279140 whole, with 0x8027bab0, 0x8027be90 and 0x802792a0, under unicorn.
# Stubs that only log: vfx_group_has_emitters 0x8027be40 (answers 0 or 1), the name's lookup 0x80277050, the mutex, the
# storage blocks' virtual +0x40 (the other virtual returns).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/pipeline_setup/emu.py <cases.bin> [n] [seed]
# File: u32 n, u64 base, u32 size; per case: u32 has a manager, arena before, u32 log length, log (u32 id, 4 x u64), arena after.
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B = 0x80000000
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
OWN = [(0x80279140, 0x80279294), (0x8027bab0, 0x8027be28), (0x8027be90, 0x8027bfd8), (0x802792a0, 0x802793f4), (0x8007f690, 0x8007f69c)]
for lo, hi in OWN:
    for a in range(lo, hi, 4):
        v = struct.unpack_from('<I', img, a - B)[0]
        if v in (0xd503237f, 0xd50323ff): struct.pack_into('<I', img, a - B, 0xd503201f)
        if v == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)
A0, STK, END = 0x10000000, 0x20000000, 0x30000000
top = [0]
def region(n):
    a = A0 + top[0]; top[0] += (n + 15) & ~15; return a
PIPE, VIEWS, MGR, SYS = region(0x3cc8), region(3 * 0x5548), region(0x1418), region(0x100)
GROUPS, QSET, QPTR, QV = region(3 * 0x100), region(0x40), region(8), region(4 * 0x78)
TAB, REC, OWNER = region(4 * 6 * 4 * 8), region(8 * 0x18), region(8 * 0x20)
MODELS, MPTR, ACT, NAMES = region(6 * 0x68), region(6 * 8), region(6 * 8), region(4 * 0x80)
BLK, LAY, MEMB, DATA = region(2 * 0x90), region(0x20), region(0x20), region(0x400)
SIZE = (top[0] + 0xfff) & ~0xfff
VT, V28, V40 = END + 0x400, END + 0x100, END + 0x110
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
x = lambda i: uc.reg_read(UC_ARM64_REG_X0 + i)
w = lambda i: x(i) & 0xffffffff
log, st = [], {}
def L(*v): log.append((list(v) + [0] * 5)[:5])
def has():
    r = int(st['rng'].random() < st['p']); L(1, x(0), w(1), x(2), r); uc.reg_write(UC_ARM64_REG_X0, r)
STUBS = {0x8027be40: has, 0x80277050: lambda: L(2, x(0)), 0x83c62460: lambda: L(3, x(0)), 0x83c62470: lambda: L(4, x(0)),
         V40: lambda: L(5, x(0), w(1)), V28: lambda: None}
for a in STUBS:
    if a >= B: struct.pack_into('<I', img, a - B, 0xd65f03c0)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff); uc.mem_write(B, bytes(img))
uc.mem_map(A0, SIZE); uc.mem_map(STK, 0x10000); uc.mem_map(END, 0x1000)
for a in (V28, V40): uc.mem_write(a, struct.pack('<I', 0xd65f03c0))
for k in range(2): uc.mem_write(VT + 0x80 * k + 0x28, struct.pack('<Q', V28)); uc.mem_write(VT + 0x80 * k + 0x40, struct.pack('<Q', V40 if k else 0x834bc140))
for a in STUBS: uc.hook_add(UC_HOOK_CODE, lambda u, a, s, d: STUBS[a](), begin=a, end=a)
seen = set()
for lo, hi in OWN: uc.hook_add(UC_HOOK_BLOCK, lambda u, a, s, d: seen.update(range(a, a + s, 4)), begin=lo, end=hi - 1)
out = open(sys.argv[1], 'wb')
n = int(sys.argv[2]) if len(sys.argv) > 2 else 1000
rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
out.write(struct.pack('<IQI', n, A0, SIZE))
for c in range(n):
    m = bytearray(rng.randbytes(0x4000) * (SIZE // 0x4000 + 1))[:SIZE]
    put = lambda a, v, k=4: m.__setitem__(slice(a - A0, a - A0 + k), (v & ((1 << 8 * k) - 1)).to_bytes(k, 'little'))
    put(PIPE + 0x130, rng.choice([0, 1, 2, 3])); put(PIPE + 0x138, VIEWS, 8); put(PIPE + 0x3b88, QSET, 8)
    for k in range(3):
        v = VIEWS + 0x5548 * k; put(v + 8, rng.randrange(4), 1); put(v + 0x54de, rng.getrandbits(8) | (3 if rng.random() < .8 else 0), 1)
        put(v + 0x5f8, GROUPS + 0x100 * k, 8); put(GROUPS + 0x100 * k + 0xf8, rng.choice([-1, 0, 1, 2, 4]))
    put(MGR + 0x1030, SYS, 8); put(MGR + 0x13ec, rng.choice([0xffffffff, rng.getrandbits(32), rng.getrandbits(32), 0]))
    put(QSET + 0x38, QPTR, 8); put(QPTR, QV, 8)
    for v in range(4):
        for t in range(6):
            q = QV + 0x78 * v + 8 + 0x10 * t; tb = TAB + (v * 6 + t) * 32; put(q, tb, 8); put(q + 8, rng.choice([0, 1, 2, 4]), 2)
            for k in range(4): put(tb + 8 * k, REC + 0x18 * rng.randrange(8), 8)
    for k in range(8): put(REC + 0x18 * k + 0x10, OWNER + 0x20 * k, 8); put(OWNER + 0x20 * k + 0x18, rng.randrange(8), 2)
    ml = PIPE + 0x3310
    put(ml + 0x28, rng.choice([0, 1, 3, 6])); put(ml + 0x30, MPTR, 8); put(ml + 0x284, rng.choice([0, 1, 3, 6])); put(ml + 0x288, ACT, 8)
    for k in range(6): put(MPTR + 8 * k, MODELS + 0x68 * k, 8); put(MODELS + 0x68 * k + 0x60, rng.choice([0, 1, 1, 2]), 1)
    off = rng.choice([0, 0x10, 0x50]); put(ml + 0x84, off)
    chain = [ml + 0x70] + [NAMES + 0x80 * k + off for k in range(rng.randrange(5))]
    for a, b in zip(chain, chain[1:] + chain[:1]): put(a + 8, b, 8); put(b, a, 8)
    for k in range(2):
        b = BLK + 0x90 * k; put(b, VT + 0x80 * rng.randrange(2), 8); put(b + 0x10, LAY + 0x10 * k, 8); put(b + 0x18, DATA + 0x100 * k, 8)
        put(LAY + 0x10 * k, MEMB + 0x10 * k, 8); put(MEMB + 0x10 * k + 4, 4 * rng.randrange(0x20))
    put(PIPE + 0x3b48, rng.choice([0, BLK, BLK]), 8); put(PIPE + 0x3b50, BLK + 0x90, 8)
    st.update(rng=rng, p=rng.choice([0, .2, .9])); mgr = rng.random() < .9
    uc.mem_write(0x84ea2ea8, struct.pack('<Q', MGR if mgr else 0))
    uc.mem_write(A0, bytes(m)); uc.mem_write(STK, rng.randbytes(0x10000)); del log[:]
    for r, v in ((UC_ARM64_REG_X30, END), (UC_ARM64_REG_SP, STK + 0xf000), (UC_ARM64_REG_X0, PIPE)): uc.reg_write(r, v)
    uc.emu_start(0x80279140, END, count=200000); assert uc.reg_read(UC_ARM64_REG_PC) == END
    out.write(struct.pack('<I', mgr) + bytes(m) + struct.pack('<I', len(log)) + b''.join(struct.pack('<I4Q', *e) for e in log) + bytes(uc.mem_read(A0, SIZE)))
out.close()
tot = {a for lo, hi in OWN for a in range(lo, hi, 4) if struct.unpack_from('<I', img, a - B)[0]}
print('coverage: %d / %d' % (len(tot & seen), len(tot)), file=sys.stderr)
print('unreached: ' + ' '.join('%x' % a for a in sorted(tot - seen)), file=sys.stderr)
