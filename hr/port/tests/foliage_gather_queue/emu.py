# Runs the gather query functions under unicorn and writes the cases for host_libs.cpp: pop 0x80587b30, push 0x82c235c0,
# post 0x82c213e0, submit 0x82c1ef30, readback 0x82c1efd0,
# reset 0x82c1f020, the counter list 0x82c1d340 (actor_records_read_b; no memory pool: nothing to flush). One thread: the cases never reach the waits (a wait fails the
# run). The block's member table is at [layout]: member 0's offset and type.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/foliage_gather_queue/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u32 kind, u64 query, u32 no system, the region before, u64 result, the region after.
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *
B, D, RSIZE, STK, STUB = 0x80000000, 0x10000000, 0x6000, 0x20000000, 0x30000000
END = STUB + 0x800
SYS, QUEUE, SLOTS, Q, BLOCKS, LAYOUT, CPU, CTX = D, D + 0x400, D + 0x500, D + 0x800, D + 0xa00, D + 0xc00, D + 0xd00, D + 0x1000
FNS = [(0x80587b30, 0x80587c70), (0x82c235c0, 0x82c236e8), (0x82c213e0, 0x82c21424), (0x82c1ef30, 0x82c1f220), (0x82c1d340, 0x82c1d5c0), (0x80c583d0, 0x80c58490), (0x82c21e40, 0x82c21f00),
       (0x82c23530, 0x82c235c0), (0x82c22af0, 0x82c22afc)]
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
for lo, hi in FNS:
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w in (0xd503237f, 0xd50323ff): struct.pack_into('<I', img, a - B, 0xd503201f)
        elif w == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)
PSYS = struct.unpack_from('<Q', img, 0x84c9f2c8 - B)[0]
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
for a, n in ((D, RSIZE), (STK, 0x100000), (STUB, 0x1000)): uc.mem_map(a, n)
uc.mem_write(STUB, struct.pack('<I', 0xd65f03c0) * 0x400)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
ret = lambda uc, a, s, u: uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
uc.hook_add(UC_HOOK_CODE, ret, begin=0x83c61e50, end=0x83c61e50)
def waited(uc, a, s, u): raise RuntimeError('a wait')
uc.hook_add(UC_HOOK_CODE, waited, begin=0x8012f790, end=0x8012f790)
X0, X1 = UC_ARM64_REG_X0, UC_ARM64_REG_X1

def main():
    n, rng = int(sys.argv[2]), random.Random(int(sys.argv[3]))
    out = open(sys.argv[1], 'wb'); out.write(struct.pack('<I', n))
    for i in range(n):
        m = bytearray(rng.getrandbits(8) for _ in range(RSIZE))
        def put(f, a, *v): struct.pack_into('<' + f, m, a - D, *v)
        def ring(a, slots):
            cap = rng.choice((1, 2, 4, 8))
            r = rng.choice((0, 5, 0xfffffffc, rng.randrange(1 << 40)))
            k = rng.choice((0, rng.randrange(cap + 1), cap))
            put('iIQQQ', a, cap, 0, slots, r, r + k)
            for j in range(cap): put('QQ', slots + 16 * ((r + j) & (cap - 1)), Q + 0x40 * rng.randrange(4) if rng.random() < 0.8 or j >= k else 0, r + j + (1 if j < k else 0))
        ring(QUEUE, SLOTS)
        ctxs = rng.choice((0, 1, 1, 1))
        node = CTX + 0x2f00
        put('QQIi', SYS + 0xb8, *((node, node) if ctxs else (SYS + 0xb8, SYS + 0xb8)), ctxs, 0x2f00)
        put('QQ', node, SYS + 0xb8, SYS + 0xb8)
        ring(CTX + 0x2ad0, CTX + 0x3000)
        q = Q + 0x40 * rng.randrange(4)
        put('I', q + 8, rng.choice((0, 0, 0, 1, 2, 3)))
        put('III', q + 0x18, 0, rng.randrange(4), rng.randrange(3)), put('I', q + 0x28, 2), put('Q', q + 0x30, BLOCKS)
        for j in range(2):
            put('QQQ', BLOCKS + 0x90 * j, D + 0x2000 - 0x2000 + 0xe00, 0, LAYOUT), put('Q', BLOCKS + 0x90 * j + 0x18, CPU + 0x40 * j)
        put('Q', LAYOUT, LAYOUT + 0x40), put('IHH', LAYOUT + 0x44, 4 * rng.randrange(8), 0, 0)
        for j in range(32): put('i', CPU + 4 * j, rng.choice((-5, 0, 0x3ff, 0x400, 0x401, 7, 0x7fffffff)))
        put('QQQQQQ', D + 0xe00, *[STUB] * 6)
        put('B', D + 0x1400 + 9, rng.getrandbits(8)), put('I', D + 0x1428, rng.randrange(3)), put('I', D + 0x1430, 2), put('Q', D + 0x1438, BLOCKS)
        for j in range(2): put('Q', BLOCKS + 0x90 * j + 0x30, 0)
        put('IBB', LAYOUT + 0x50, 4 * rng.randrange(8), 0, 0)
        put('B', LAYOUT + 0x4a, rng.randrange(12))
        kind, nosys = rng.randrange(7), rng.random() < 0.15
        arg = 0 if kind == 1 and rng.random() < 0.1 else q
        uc.mem_write(D, bytes(m)), uc.mem_write(PSYS, struct.pack('<Q', 0 if nosys else SYS))
        uc.reg_write(X0, (QUEUE, QUEUE, SYS, q, q, q, D + 0x1400)[kind]), uc.reg_write(X1, arg)
        uc.reg_write(UC_ARM64_REG_SP, STK + 0xf0000), uc.reg_write(UC_ARM64_REG_X30, END)
        uc.ctl_flush_tb(); uc.emu_start((0x80587b30, 0x82c235c0, 0x82c213e0, 0x82c1ef30, 0x82c1efd0, 0x82c1f020, 0x82c1d340)[kind], END)
        assert uc.reg_read(UC_ARM64_REG_PC) == END
        r = uc.reg_read(X0)
        r = r if kind == 0 else r & 1 if kind == 1 else 0 if kind >= 4 else r & 0xffffffff
        out.write(struct.pack('<IQI', kind, arg, nosys) + bytes(m) + struct.pack('<Q', r) + bytes(uc.mem_read(D, RSIZE)))
main()
