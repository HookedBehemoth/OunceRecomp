# Writes the cases for host_libs.cpp (what is tested and what is stubbed: its head comment).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/foliage_frame_begin/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: s32 cull view count, u32 has query, the region before, u32 log count, per entry u32 id, u64 x 3;
# the region after.
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *
B, D, RSIZE, STK, STUB = 0x80000000, 0x10000000, 0xa000, 0x20000000, 0x30000000
SYS, TIMER, VIEWS, CULL = D + 0x3000, D + 0x3800, D + 0x4000, D + 0x6000
LO, HI = 0x805879e0, 0x80587b28
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
for a in range(LO, HI, 4):
    w = struct.unpack_from('<I', img, a - B)[0]
    if w in (0xd503237f, 0xd50323ff): struct.pack_into('<I', img, a - B, 0xd503201f)
    elif w == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)
G = lambda a: struct.unpack_from('<Q', img, a - B)[0]
for a, v in ((G(0x84c9f2c8), SYS), (0x84eb4b20, TIMER)): struct.pack_into('<Q', img, a - B, v)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff), uc.mem_write(B, bytes(img))
for a, n in ((D, RSIZE), (STK, 0x100000), (STUB, 0x1000)): uc.mem_map(a, n)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
X = [UC_ARM64_REG_X0 + i for i in range(29)] + [UC_ARM64_REG_X29, UC_ARM64_REG_X30]
x = lambda i: uc.reg_read(X[i])
st, hits = {}, set()
def log(id, n, result=None):
    def f(uc, a, s, u):
        st['log'].append((id, x(0), x(1) if n > 1 else 0, x(2) if n > 2 else 0))
        if id == 4: uc.reg_write(X[0], st['query'])
        uc.reg_write(UC_ARM64_REG_PC, x(30))
    return f
def copy(uc, a, s, u): uc.mem_write(x(0), bytes(uc.mem_read(x(1), x(2)))), uc.reg_write(UC_ARM64_REG_PC, x(30))
for a, f in ((0x80586fd0, log(1, 1)), (0x80361c80, log(2, 1)), (0x80587c80, log(3, 3)), (0x80587b30, log(4, 1)), (0x82c1efd0, log(5, 1)),
             (0x83c62370, copy)): uc.hook_add(UC_HOOK_CODE, f, begin=a, end=a)
uc.hook_add(UC_HOOK_CODE, lambda uc, a, s, u: hits.add(a), begin=LO, end=HI - 4)

def main():
    n, rng = int(sys.argv[2]), random.Random(int(sys.argv[3]))
    out = open(sys.argv[1], 'wb'); out.write(struct.pack('<I', n))
    for i in range(n):
        m = bytearray(rng.randbytes(RSIZE))
        def put(f, a, *v): struct.pack_into('<' + f, m, a - D, *v)
        nv, nc = rng.randrange(0, 5), rng.choice((-1, 0, 1, 2, 4, 7))
        put('I', D + 0x2a40, rng.choice((0, 7, 0xfffffffd, 0xfffffffe, 0xffffffff)))
        put('QQ', D + 0x338, D + 0x9000, D + 0x9800), put('I', D + 0x298, nv), put('Q', D + 0x2a0, VIEWS)
        for j in range(nv): put('i', VIEWS + 0x498 * j + 4, rng.choice((-1, 0, 1, 2, 3, 0x8000, 0x10001)))
        for j in range(7): put('H', CULL + 0x830 * j, rng.choice((0, 1, 2, 3, 0x8000, 0xffff)))
        st['log'], st['query'] = [], rng.choice((0, D + 0x9900))
        put('I', TIMER + 0x10, struct.unpack('<I', struct.pack('<f', rng.uniform(0, 3)))[0])
        uc.mem_write(D, bytes(m)), out.write(struct.pack('<iI', nc, st['query'] != 0) + bytes(m))
        uc.reg_write(UC_ARM64_REG_SP, STK + 0x80000)
        for r, v in ((0, D), (1, CULL), (2, nc & 0xffffffff), (30, STUB)): uc.reg_write(X[r], v)
        uc.ctl_flush_tb()
        uc.emu_start(LO, STUB, count=100000)
        assert uc.reg_read(UC_ARM64_REG_PC) == STUB
        out.write(struct.pack('<I', len(st['log'])))
        for e in st['log']: out.write(struct.pack('<I3Q', *e))
        out.write(bytes(uc.mem_read(D, RSIZE)))
    print('coverage: %d / %d' % (len(hits), (HI - LO) // 4), file=sys.stderr)
main()
