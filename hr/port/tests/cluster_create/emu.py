# Runs view_frustum_cluster_init 0x80c5ea90 with ubo_object_init 0x80c5f080 under unicorn. The heap is a bump allocator
# (its virtual +0x30; +0x80 the free size). Stubs that log: ubo_object_pool_alloc 0x805215b0 (it gives the block memory),
# view_frustum_cluster_header_write 0x800759b0, nvnMemoryPoolFlushMappedRange; nvnMemoryPoolGetFlags answers the case's.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/cluster_create/emu.py <cases.bin> [n] [seed]
# File: u32 n, u64 base, u32 size; per case: u32 has a heap argument, u32 fail, u32 pool flags, u32 has a pool, u64 free
#       size, arena, u32 log length, log (u64 kind, 4 values), arena after.
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *
B = 0x80000000
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
OWN = [(0x80c5ea90, 0x80c5f080), (0x80c5f080, 0x80c5f1e0)]
for lo, hi in OWN:
    for a in range(lo, hi, 4):
        v = struct.unpack_from('<I', img, a - B)[0]
        if v in (0xd503237f, 0xd50323ff): struct.pack_into('<I', img, a - B, 0xd503201f)
        if v == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)
A0, SIZE, STK, END = 0x10000000, 0x8000, 0x20000000, 0x30000000
OBJ, SET, NEXT, POOLOBJ = A0, A0 + 0x640, A0 + 0x700, 0x10100000
HEAP, HEAP2, VT, MGR = END + 0x100, END + 0x110, END + 0x200, END + 0x300
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
x = lambda i: uc.reg_read(UC_ARM64_REG_X0 + i)
w = lambda i: x(i) & 0xffffffff
ret = lambda v: uc.reg_write(UC_ARM64_REG_X0, v)
log, st = [], {}
L = lambda *v: log.append((list(v) + [0] * 5)[:5])
def bump(n):
    p = st['p']; st['p'] = (p + n + 15) & ~15; assert st['p'] <= A0 + SIZE
    return p
def alloc():
    L(1, x(0), x(1), x(2))
    if x(1) == st['fail']: ret(0); return
    ret(bump(x(1)))
def free():
    L(2, x(0)); ret(st['free'] - st['p'])
def pool():
    b = x(0); size, = struct.unpack('<I', bytes(uc.mem_read(b + 0x40, 4)))
    L(3, b, x(1), w(2), w(3))
    uc.mem_write(b + 0x18, struct.pack('<QQ', bump(size), 0x5000)); uc.mem_write(b + 0x30, struct.pack('<Q', POOLOBJ if st['pool'] else 0))
    uc.mem_write(b + 0x48, struct.pack('<HB', w(3), st['copy'] << 4 | w(2)))
STUBS = {0x805215b0: pool, 0x800759b0: lambda: L(4, x(0), w(1)), END + 0x400: alloc, END + 0x410: free,
         END + 0x420: lambda: ret(st['flags']), END + 0x430: lambda: L(5, x(0), x(1), x(2)), 0x83c61dd0: None}
del STUBS[0x83c61dd0]
for a in STUBS:
    if a >= B: struct.pack_into('<I', img, a - B, 0xd65f03c0)
q = lambda a: struct.unpack_from('<Q', img, a - B)[0]
tls = None
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff); uc.mem_write(B, bytes(img))
uc.mem_map(A0, SIZE); uc.mem_map(STK, 0x10000); uc.mem_map(END, 0x1000)
for a in STUBS:
    if a < B: uc.mem_write(a, struct.pack('<I', 0xd65f03c0))
    uc.hook_add(UC_HOOK_CODE, lambda u, a, s, d: STUBS[a](), begin=a, end=a)
uc.mem_write(VT + 0x30, struct.pack('<Q', END + 0x400)); uc.mem_write(VT + 0x80, struct.pack('<Q', END + 0x410))
for h in (HEAP, HEAP2): uc.mem_write(h, struct.pack('<Q', VT))
uc.mem_write(q(0x84c9dff0), struct.pack('<Q', MGR)); uc.mem_write(MGR + 8, struct.pack('<Q', HEAP2))
uc.mem_write(0x84d673b8, struct.pack('<Q', END + 0x420)); uc.mem_write(q(0x84cad820), struct.pack('<Q', END + 0x420)); uc.mem_write(0x84d67390, struct.pack('<Q', END + 0x430))
uc.mem_write(0x84e9f668, struct.pack('<Q', MGR))
# the thread's value: none (the manager's current heap)
TLS = 0x83c61cf0
uc.mem_write(TLS, struct.pack('<II', 0xd2800000, 0xd65f03c0))
seen = set()
for lo, hi in OWN: uc.hook_add(UC_HOOK_BLOCK, lambda u, a, s, d: seen.update(range(a, a + s, 4)), begin=lo, end=hi - 1)
out = open(sys.argv[1], 'wb')
n = int(sys.argv[2]) if len(sys.argv) > 2 else 1000
rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
out.write(struct.pack('<IQI', n, A0, SIZE))
UVT, SVT = q(0x84cb56f0) + 0x10, q(0x84cb4fc0) + 0x10
for c in range(n):
    m = bytearray(rng.randbytes(SIZE))
    put = lambda a, v, k=4: m.__setitem__(slice(a - A0, a - A0 + k), (v & ((1 << 8 * k) - 1)).to_bytes(k, 'little'))
    put(OBJ + 0x430, UVT, 8); put(OBJ + 0x4b8, SVT, 8); put(OBJ + 0x548, SVT, 8)
    for o in (0x4b8, 0x548): put(OBJ + o + 0x88, rng.choice([0x10, 0x20, 0x100]))
    for k in range(3): put(SET + 4 * k, rng.randrange(1, 64))
    types = rng.choice([0, 1, 2, 3, 5]); put(SET + 0x10, types | rng.choice([0, 0x100, 0xabc00])); put(SET + 0x14, rng.choice([0, 1, 100, -7, rng.randrange(4000)]))
    put(OBJ + 0x5d8, rng.randrange(3)); put(OBJ + 0x5e0, NEXT - 0x40, 8)
    st.update(p=NEXT, fail=types * 4 if types and rng.random() < .1 and types * 4 != 0x10 and types * 4 != 12 else 0, free=rng.getrandbits(40), pool=int(rng.random() < .7), flags=rng.choice([0, 4, 5, 0x12, 6]), copy=rng.randrange(2))
    heap = int(rng.random() < .85); free = st['free']
    uc.mem_write(A0, bytes(m)); uc.mem_write(STK, rng.randbytes(0x10000)); del log[:]
    for r, v in ((UC_ARM64_REG_X30, END), (UC_ARM64_REG_SP, STK + 0xf000), (UC_ARM64_REG_X0, OBJ), (UC_ARM64_REG_X1, SET), (UC_ARM64_REG_X2, HEAP if heap else 0)): uc.reg_write(r, v)
    try: uc.emu_start(0x80c5ea90, END, count=100000)
    except UcError: print(hex(uc.reg_read(UC_ARM64_REG_PC)), c, log[-3:], file=sys.stderr); raise
    assert uc.reg_read(UC_ARM64_REG_PC) == END
    out.write(struct.pack('<5IQ', heap, st['fail'], st['flags'], st['pool'], st['copy'], free) + bytes(m) + struct.pack('<I', len(log)) + b''.join(struct.pack('<5Q', *e) for e in log) + bytes(uc.mem_read(A0, SIZE)))
out.close()
tot = {a for lo, hi in OWN for a in range(lo, hi, 4) if struct.unpack_from('<I', img, a - B)[0]}
print('coverage: %d / %d' % (len(tot & seen), len(tot)), file=sys.stderr)
print('unreached: ' + ' '.join('%x' % a for a in sorted(tot - seen)), file=sys.stderr)
