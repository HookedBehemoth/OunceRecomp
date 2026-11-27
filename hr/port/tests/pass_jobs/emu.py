# Runs the job cut and the job claim under unicorn and writes the cases for host.cpp:
#   kind 0: the job cut, f_80492e10's first copy 0x80492edc..0x80492fdc (B0's tail, B1..B11, B49, B53) entered at
#           0x80492edc with x1 = L, x2 = P, x8 = Q, x14 = K and stopped at B12 0x80492fdc;
#   kind 1: the claim, job_scheduler 0x800813ec..0x8008141c (with 0x80083004) entered with x9 = &slot (slot = L)
#           and stopped at 0x8008141c (an entry: w27 its index) or 0x80081624 (no entry). The outcome is written to
#           the region's first 16 bytes (u64 1 / 0, u64 w27) for the host to match.
# Inputs: L's job switch +0x3c08 zero or not and +0x3b19 bit 1 either way; K's item mask inside Q's required mask or
# not; Q counts 0, 1, small, 100, negative and 0x7fffffff; records per job 0, 1, 3, 10, 0xffffffff; max jobs -1, 0,
# 1, 3, 8; hint modes 0..4 and random; entry counters below and past the entry limit (0, 1, 3, 8, 100); pointer
# counters -2..6 with pointer limits -1, 0, 3, 20; run counters around the job count, entry limits below them.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/pass_jobs/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u32 kind, u64 L, u64 P, u64 Q, u64 K, u32 region length, the region before, after.
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B = 0x80000000
D, RS = 0x10000000, 0x10000
STK = 0x20000000
CUT, CUT_END = 0x80492edc, 0x80492fdc
CLAIM, CLAIM_TAKE, CLAIM_DONE = 0x800813ec, 0x8008141c, 0x80081624
RANGES = [(CUT, CUT_END), (0x804933e8, 0x804933f4), (0x80493418, 0x80493430), (CLAIM, CLAIM_TAKE),
          (0x80083004, 0x8008300c)]
OUT = D
ENTRIES, POINTERS = 20, 24

img = open('work/re/oot/export/image.bin', 'rb').read()
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, img)
uc.mem_map(D, RS)
uc.mem_map(STK, 0x100000)

RANGE = set()
for lo, hi in RANGES:
    RANGE.update(range(lo, hi, 4))
hits = set()

def code(uc, addr, size, ud):
    hits.add(addr)

for lo, hi in RANGES:
    uc.hook_add(UC_HOOK_CODE, code, begin=lo, end=hi - 4)

def done(uc, addr, size, ud):
    uc.emu_stop()

uc.hook_add(UC_HOOK_CODE, done, begin=CLAIM_DONE, end=CLAIM_DONE)

def case(rng):
    mem = bytearray(rng.randbytes(RS))
    top = [0x20]
    def alloc(n):
        a = D + top[0]
        top[0] = (top[0] + n + 15) & ~15
        return a
    def put(a, fmt, *v):
        struct.pack_into('<' + fmt, mem, a - D, *v)
    L = alloc(0x3c90)
    Q = alloc(0x30)
    K = alloc(0xc0)
    ents = alloc(ENTRIES * 0x28)
    ptrs = alloc(POINTERS * 8) + 16
    P = rng.getrandbits(64)
    put(D + 0x10, 'Q', L)                         # the claim's slot (x9)
    put(L + 0x3b19, 'B', rng.getrandbits(8) | (2 if rng.random() < 0.8 else 0))
    put(L + 0x3c08, 'Q', 0 if rng.random() < 0.1 else rng.getrandbits(64))
    put(L + 0x3c10, 'I', rng.choice((0, 1, 3, 8, 100)))
    put(L + 0x3c18, 'Q', ents)
    put(L + 0x3c20, 'I', rng.choice((0, 0, 1, 2, 5, 9)))
    put(L + 0x3c28, 'i', rng.choice((-2, -1, 0, 0, 1, 2, 4, 6)))
    put(L + 0x3c2c, 'i', rng.choice((-1, 0, 3, 20, 20)))
    put(L + 0x3c30, 'Q', ptrs)
    put(L + 0x3c38, 'I', rng.choice((0, 1, 1, 3, 10, 0xffffffff)))
    put(L + 0x3c3c, 'i', rng.choice((-1, 0, 1, 3, 8, 8)))
    put(L + 0x3c84, 'i', rng.choice((-1, 0, 1, 2, 3, 5, 7, 30)))
    req = rng.getrandbits(32)
    put(Q + 0x10, 'I', req)
    put(Q + 0x2c, 'i', rng.choice((0, 1, 2, 5, 7, 17, 100, -5, 0x7fffffff, rng.getrandbits(31))))
    km = req & rng.getrandbits(32) if rng.random() < 0.8 else rng.getrandbits(32)
    put(K, 'I', km)
    put(K + 0xbc, 'I', rng.choice((0, 1, 2, 3, 4, rng.getrandbits(32))))
    return mem, L, P, Q, K, top[0]

def main():
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 4000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out = open(sys.argv[1], 'wb')
    out.write(struct.pack('<I', n))
    for k in range(n):
        kind = k & 1
        mem, L, P, Q, K, size = case(rng)
        uc.mem_write(D, bytes(mem))
        uc.reg_write(UC_ARM64_REG_SP, STK + 0xf0000)
        uc.ctl_flush_tb()
        if kind == 0:
            for r, v in ((UC_ARM64_REG_X1, L), (UC_ARM64_REG_X2, P), (UC_ARM64_REG_X8, Q), (UC_ARM64_REG_X14, K)):
                uc.reg_write(r, v)
            uc.emu_start(CUT, CUT_END)
            assert uc.reg_read(UC_ARM64_REG_PC) == CUT_END, hex(uc.reg_read(UC_ARM64_REG_PC))
        else:
            uc.reg_write(UC_ARM64_REG_X9, D + 0x10)
            uc.emu_start(CLAIM, CLAIM_TAKE)
            pc = uc.reg_read(UC_ARM64_REG_PC)
            assert pc in (CLAIM_TAKE, CLAIM_DONE), hex(pc)
            w27 = uc.reg_read(UC_ARM64_REG_X27) & 0xffffffff
            uc.mem_write(OUT, struct.pack('<QQ', 1 if pc == CLAIM_TAKE else 0, w27 if pc == CLAIM_TAKE else 0))
        after = bytes(uc.mem_read(D, size))
        out.write(struct.pack('<IQQQQI', kind, L, P, Q, K, size))
        out.write(bytes(mem[:size]))
        out.write(after)
    miss = sorted(RANGE - hits)
    print('coverage: %d / %d' % (len(RANGE & hits), len(RANGE)), file=sys.stderr)
    print('unreached: ' + (' '.join('%x' % a for a in miss) or 'none'), file=sys.stderr)

main()
