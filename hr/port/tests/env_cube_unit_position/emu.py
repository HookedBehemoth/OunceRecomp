# Runs the engine's env_cube_unit_position 0x8034d860 (with f_8034d790 as is) under unicorn and writes each case with
# the engine's results for host_libs.cpp, which runs libs' CubeProbeCopy::UpdateUnitPosition on the same bytes (mapped at the
# same addresses) and compares bitwise: the return value, the mutex calls and a crc32 of the whole data region.
# Image code run as is (pacibsp patched to nop, retab to ret): 0x8034d790..0x8034d974. Patched to ret and logged:
# os_lock_mutex 0x83c62460, os_unlock_mutex 0x83c62470.
# Cases: a ring of 2..6 units under the owner's head, random source index, delay, flags and unit fields; the weights
# draw specials a quarter of the time.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/env_cube_unit_position/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u32 blob count, per blob (u32 address, u32 length, bytes); u32 event count, per event (u32
# length, u32 words); u32 return, u32 crc32 of the region.
import random, struct, sys, zlib
from unicorn import *
from unicorn.arm64_const import *

B = 0x80000000
FN = 0x8034d860
COVER = [(0x8034d790, 51), (0x8034d860, 69)]
LOCK, UNLOCK = 0x83c62460, 0x83c62470
DATA, SIZE = 0x10000000, 0x20000
O, L, UNITS = 0x10000000, 0x10000100, 0x10001000
STK, END = 0x400000, 0x500000

img0 = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
for lo, n in COVER:
    for a_ in range(lo, lo + 4 * n, 4):
        w_ = struct.unpack_from('<I', img0, a_ - B)[0]
        if w_ in (0xd503237f, 0xd503233f): struct.pack_into('<I', img0, a_ - B, 0xd503201f)
        elif w_ in (0xd65f0fff, 0xd65f0bff): struct.pack_into('<I', img0, a_ - B, 0xd65f03c0)
for a_ in (LOCK, UNLOCK):
    struct.pack_into('<I', img0, a_ - B, 0xd65f03c0)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img0) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img0))
uc.mem_map(DATA, SIZE)
uc.mem_map(STK, 0x10000)
uc.mem_map(END, 0x1000)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)

st = {}
def hook(uc, addr, size, ud):
    st['ev'].append((1 if addr == LOCK else 2, uc.reg_read(UC_ARM64_REG_X0) - DATA))
for a_ in (LOCK, UNLOCK):
    uc.hook_add(UC_HOOK_CODE, hook, begin=a_, end=a_)
COV = set()
for lo, n in COVER: COV.update(range(lo, lo + 4 * n, 4))
hits = set()
def block(uc, addr, size, ud):
    for a in range(addr, addr + size, 4):
        if a in COV: hits.add(a)
uc.hook_add(UC_HOOK_BLOCK, block)

def fb(x): return struct.unpack('<I', struct.pack('<f', x))[0]
def rf(rng, sp):
    if rng.random() < sp:
        return rng.choice([0, 0x80000000, 0x7f800000, 0xff800000, 0x7fc00000, 0xffc00000, 0x7f800001,
                           0xff812345, rng.getrandbits(32)])
    return fb(rng.uniform(-3, 3))

def make(rng):
    sp = 0.25 if rng.random() < 0.25 else 0.02
    blobs = []
    n = rng.randint(2, 6)
    uoff = rng.choice([0x20, 0x2000])
    roff = rng.choice([0x40, 0x2100])
    units = [UNITS + 0x3000 * i for i in range(n)]
    nodes = [u + uoff for u in units]
    head = L + 0x228
    lb = bytearray(0x700)
    ring = [head] + nodes
    def nxt(i): return ring[(i + 1) % len(ring)]
    def prv(i): return ring[(i - 1) % len(ring)]
    struct.pack_into('<QQ', lb, 0x228, prv(0), nxt(0))
    cnt = n if rng.random() < 0.9 else rng.choice([0, 1, 2])
    struct.pack_into('<Ii', lb, 0x238, cnt, uoff)
    first = rng.choice([0, 0, L + 0x600])
    struct.pack_into('<Q', lb, 0x240, first)
    struct.pack_into('<Ii', lb, 0x250, rng.getrandbits(8), roff)
    blobs.append((L, lb))
    for i, u in enumerate(units):
        blobs.append((nodes[i], struct.pack('<QQ', prv(i + 1), nxt(i + 1))))
        f = bytearray(0x20)
        if rng.random() < 0.8: struct.pack_into('<Q', f, rng.choice([0, 8]), rng.getrandbits(64) | 1)
        if rng.random() < 0.2: struct.pack_into('<Q', f, rng.choice([0x10, 0x18]), rng.getrandbits(64) | 1)
        blobs.append((u + 0x180, f))
        blobs.append((u + 0x278, struct.pack('<3I', *[rf(rng, sp) for _ in range(3)])))
        g = bytearray(0x10)
        if rng.random() < 0.2: struct.pack_into('<Q', g, 0, rng.getrandbits(64) | 1)
        fl = rng.getrandbits(32)
        fl = fl | 1 if rng.random() < 0.9 else fl & ~1
        struct.pack_into('<I', g, 8, fl)
        blobs.append((u + 0x2d70, g))
    ob = bytearray(rng.getrandbits(8) for _ in range(0x50))
    struct.pack_into('<Q', ob, 8, L)
    struct.pack_into('<5I', ob, 0x18, *[rf(rng, sp) for _ in range(5)])
    ob[0x3b] = rng.choice([0, 1, 0, 1, 2, 5, 200])
    ob[0x3d] = rng.choice([0, 0, 0, 1, 2, 0xff, 0x80, 0x7f]) & 0xff
    fl = rng.getrandbits(32)
    fl = fl | 1 if rng.random() < 0.9 else fl & ~1
    fl = fl | 0x80 if rng.random() < 0.2 else fl & ~0x80
    struct.pack_into('<I', ob, 0x40, fl)
    blobs.append((O, ob))
    if first: blobs.append((first, bytes(0x10)))
    return blobs

def run(blobs):
    uc.mem_write(DATA, bytes(SIZE))
    for addr, b in blobs: uc.mem_write(addr, bytes(b))
    st['ev'] = []
    uc.mem_write(STK, bytes(0x10000))
    for i in range(29): uc.reg_write(UC_ARM64_REG_X0 + i, 0)
    for i in range(32): uc.reg_write(UC_ARM64_REG_Q0 + i, 0)
    uc.reg_write(UC_ARM64_REG_NZCV, 0)
    uc.reg_write(UC_ARM64_REG_X0, O)
    uc.reg_write(UC_ARM64_REG_SP, STK + 0x8000)
    uc.reg_write(UC_ARM64_REG_X30, END)
    uc.ctl_flush_tb()
    uc.emu_start(FN, END, count=100000)
    assert uc.reg_read(UC_ARM64_REG_PC) == END
    return st['ev'], uc.reg_read(UC_ARM64_REG_X0) & 0xffffffff, zlib.crc32(bytes(uc.mem_read(DATA, SIZE)))

def main():
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 3000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    with open(sys.argv[1], 'wb') as out:
        out.write(struct.pack('<I', n))
        for _ in range(n):
            blobs = make(rng)
            ev, ret, crc = run(blobs)
            o = struct.pack('<I', len(blobs))
            for addr, b in blobs: o += struct.pack('<II', addr, len(b)) + bytes(b)
            o += struct.pack('<I', len(ev))
            for e in ev: o += struct.pack('<I%dI' % len(e), len(e), *e)
            o += struct.pack('<II', ret, crc)
            out.write(o)
    miss = sorted(COV - hits)
    print('coverage: %d / %d' % (len(COV & hits), len(COV)), file=sys.stderr)
    print('unreached: ' + (' '.join('%x' % a for a in miss) or 'none'), file=sys.stderr)

main()
