# Runs the engine's draw_run_list_intersect 0x814e6dc0 (the intersection of two sorted submesh run lists) under unicorn
# and writes the cases with the engine's results for host.cpp / host_libs.cpp.
# Inputs: two run lists of 0..8 runs (6 bytes: first, count, LOD) ending in a count-0 run whose first and LOD are
# random (the walk reads the next run's first before it checks its count); gaps of 0 (adjacent runs) and more, counts
# 1.., LODs 0..7 or any u16; 10 %: values near 0xffff (first + count past 16 bits); 5 %: unsorted / overlapping
# lists. The output region (0x40 runs) starts filled with 0xcd.
# File: u32 n; per case: list a (16 runs), list b (16 runs), the output region after (0x40 runs), u32 the result.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/run_list/emu.py <cases.bin> [n] [seed]
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B = 0x80000000
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
for lo, hi in ((0x814e6dc0, 0x814e6eb8),):
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w in (0xd503237f, 0xd50323ff):
            struct.pack_into('<I', img, a - B, 0xd503201f)
        elif w == 0xd65f0fff:
            struct.pack_into('<I', img, a - B, 0xd65f03c0)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
D, STK, STUB = 0x10000000, 0x20000000, 0x30000000
END = STUB + 0x800
uc.mem_map(D, 0x10000)
uc.mem_map(STK, 0x10000)
uc.mem_map(STUB, 0x1000)
uc.mem_write(STUB, struct.pack('<I', 0xd65f03c0) * 0x400)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)


def run(entry, args, stop=END, sp_words=None):
    uc.reg_write(UC_ARM64_REG_SP, STK + 0x8000)
    if sp_words:
        for off, v in sp_words:
            uc.mem_write(STK + 0x8000 + off, struct.pack('<Q', v))
    for r, v in zip((UC_ARM64_REG_X0, UC_ARM64_REG_X1, UC_ARM64_REG_X2, UC_ARM64_REG_X3, UC_ARM64_REG_X4,
                     UC_ARM64_REG_X5, UC_ARM64_REG_X6, UC_ARM64_REG_X7), args):
        uc.reg_write(r, v & 0xffffffffffffffff)
    uc.reg_write(UC_ARM64_REG_X30, END)
    uc.ctl_flush_tb()
    uc.emu_start(entry, stop, count=100000)
    assert uc.reg_read(UC_ARM64_REG_PC) == stop, hex(uc.reg_read(UC_ARM64_REG_PC))
    return uc.reg_read(UC_ARM64_REG_X0)

A, BL, OUT = D, D + 0x100, D + 0x200
NR, NOUT = 16, 0x40


def run_list(rng):
    big = rng.random() < 0.1
    k = rng.randrange(0, 9)
    pos = rng.randrange(0xff00, 0xfff0) if big else rng.randrange(0, 40)
    runs = []
    for _ in range(k):
        pos += rng.choice([0, 0, 1, 2, rng.randrange(0, 20)])
        c = rng.choice([1, 1, 2, 3, rng.randrange(1, 30)])
        lod = rng.choice([0, 1, 2, rng.randrange(8), rng.getrandbits(16)])
        runs.append([pos & 0xffff, c, lod])
        pos += c
    if rng.random() < 0.05 and runs:
        rng.shuffle(runs)
        if rng.random() < 0.5:
            runs[0][1] = rng.randrange(1, 60)
    runs.append([rng.choice([0, rng.getrandbits(16), pos & 0xffff]), 0, rng.choice([0, rng.getrandbits(16)])])
    while len(runs) < NR:
        runs.append([rng.getrandbits(16), rng.getrandbits(16), rng.getrandbits(16)])
    return b''.join(struct.pack('<3H', *r) for r in runs)


def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 100000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out.write(struct.pack('<I', n))
    for _ in range(n):
        a, b = run_list(rng), run_list(rng)
        uc.mem_write(A, a)
        uc.mem_write(BL, b)
        uc.mem_write(OUT, b'\xcd' * (6 * NOUT))
        r = run(0x814e6dc0, (OUT, A, BL)) & 0xffffffff
        out.write(a + b + bytes(uc.mem_read(OUT, 6 * NOUT)) + struct.pack('<I', r))


main()
