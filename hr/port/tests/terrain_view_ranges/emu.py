# Runs the engine's LOD range functions under unicorn and writes the cases for host.cpp: 0 tera_lod_ratios 0x80a3c0d0,
# 1 tera_lod_ranges_scale 0x80a3bfc0, 2 tera_view_ranges_update 0x80a3a1f0, 3 tera_view_set_size 0x80a3a2d0.
# Inputs: floats from a set with qNaN / sNaN of both signs and payloads, +-inf, +-0, denormals, the game's values (m
# 0.7, h 0.5, f 1, size 16, W 1000 x 1..4) and random ones; views with 0..5 stages (each stage object's vtable +0x20 a
# logging stub returning stage +0x18, as the Ground stage's f_807fae20), b view+0xc 0..6 and random, arg bit 0 set or
# not, sizes <= 0 / NaN. tera_view_meshes_select 0x80a3abe0 is a logging stub; g_84d66840 is set to a sentinel before
# the call and logged when changed; pacibsp / retab patched.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/terrain_view_ranges/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u32 kind, the region before (R bytes), u64 x0..x2, u32 s0, s1, s2 (bits), then the engine's:
# u32 log count, per entry u32 id (1 a stage's +0x20 (a = the stage), 2 the mesh select (a = x0, b = w1), 3 the
# g_84d66840 store (b)), u64 a, u64 b; the region after (R bytes).
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B = 0x80000000
D, R = 0x10000000, 0x4000
STK, STUB = 0x20000000, 0x30000000
END = STUB + 0x800
RANGES_STUB = STUB + 0x100
MESHES, GLOBAL = 0x80a3abe0, 0x84d66840
SENTINEL = 0xdeadbeef
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
for lo, hi in ((0x80a3a1f0, 0x80a3a41c),):
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w == 0xd503237f:
            struct.pack_into('<I', img, a - B, 0xd503201f)
        elif w == 0xd65f0fff:
            struct.pack_into('<I', img, a - B, 0xd65f03c0)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
uc.mem_map(D, R)
uc.mem_map(STK, 0x10000)
uc.mem_map(STUB, 0x1000)
uc.mem_write(STUB, struct.pack('<I', 0xd65f03c0) * 0x400)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
log = []

def hook(uc, addr, size, ud):
    x0 = uc.reg_read(UC_ARM64_REG_X0)
    if addr == RANGES_STUB:
        log.append((1, x0, 0))
        uc.reg_write(UC_ARM64_REG_X0, x0 + 0x18)
    else:
        log.append((2, x0, uc.reg_read(UC_ARM64_REG_X1) & 0xffffffff))
    uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))

uc.hook_add(UC_HOOK_CODE, hook, begin=RANGES_STUB, end=RANGES_STUB)
uc.hook_add(UC_HOOK_CODE, hook, begin=MESHES, end=MESHES)

def fbits(rng, game):
    r = rng.random()
    if r < 0.04: return rng.choice((0x7fc00000, 0xffc00000, 0x7fa00001, 0xff800123, 0x7f800001, 0x7fc12345))
    if r < 0.07: return rng.choice((0x7f800000, 0xff800000))
    if r < 0.10: return rng.choice((0, 0x80000000, 1, 0x807fffff, 0x00400000))
    if r < 0.50: return struct.unpack('<I', struct.pack('<f', game))[0]
    if r < 0.75: return struct.unpack('<I', struct.pack('<f', rng.uniform(-2, 2) * rng.choice((1, 100, 1e-3, 1e30))))[0]
    return rng.getrandbits(32)

def case(rng, kind):
    mem = bytearray(rng.getrandbits(8) for _ in range(R))
    s = [0, 0, 0]
    x = [0, 0, 0]
    if kind == 0:
        x = [D + 0x100, 0, 0]
        s = [fbits(rng, 0.7), fbits(rng, 0.5), 0]
        pc = 0x80a3c0d0
    elif kind == 1:
        for i in range(32):
            struct.pack_into('<I', mem, 0x300 + 4 * i, fbits(rng, rng.random()))
        struct.pack_into('<I', mem, 0x100, fbits(rng, 2000.0))
        x = [D + 0x100, D + 0x300, 0]
        s = [fbits(rng, 1.0), 0, 0]
        pc = 0x80a3bfc0
    else:
        v = 0x1000
        mem[v + 0xc] = rng.choice((0, 1, 2, 3, 4, 5, 6, rng.getrandbits(8)))
        struct.pack_into('<I', mem, v + 0x3c, fbits(rng, 0.7))
        struct.pack_into('<I', mem, v + 0x55c, fbits(rng, 1.0))
        n = rng.choice((0, 1, 2, 3, 5))
        struct.pack_into('<i', mem, v + 0xf0, n)
        struct.pack_into('<Q', mem, v + 0xf8, D + 0x800)
        for i in range(n):
            st = 0x2000 + 0x200 * i
            struct.pack_into('<Q', mem, 0x800 + 8 * i, D + st)
            struct.pack_into('<Q', mem, st, D + 0x900)                 # the vtable
        struct.pack_into('<Q', mem, 0x900 + 0x20, RANGES_STUB)
        if kind == 2:
            x = [D + v, rng.choice((0, 1, 2, 3, rng.getrandbits(32))), 0]
            pc = 0x80a3a1f0
        else:
            struct.pack_into('<II', mem, 0x700 + 0x20, fbits(rng, 1000.0), fbits(rng, rng.choice((1.0, 2.0, 4.0))))
            x = [D + v, D + 0x700, 0]
            s = [fbits(rng, rng.choice((16.0, 0.0, -1.0))), 0, 0]
            pc = 0x80a3a2d0
    uc.mem_write(D, bytes(mem))
    uc.mem_write(GLOBAL, struct.pack('<I', SENTINEL))
    for r, val in zip((UC_ARM64_REG_X0, UC_ARM64_REG_X1, UC_ARM64_REG_X2), x):
        uc.reg_write(r, val)
    for r, val in zip((UC_ARM64_REG_Q0, UC_ARM64_REG_Q1, UC_ARM64_REG_Q2), s):
        uc.reg_write(r, val)
    uc.reg_write(UC_ARM64_REG_SP, STK + 0x8000)
    uc.reg_write(UC_ARM64_REG_X30, END)
    log.clear()
    uc.ctl_flush_tb()
    uc.emu_start(pc, END)
    assert uc.reg_read(UC_ARM64_REG_PC) == END, hex(uc.reg_read(UC_ARM64_REG_PC))
    g = struct.unpack('<I', uc.mem_read(GLOBAL, 4))[0]
    if g != SENTINEL:
        log.append((3, 0, g))
    return bytes(mem), x, s

def main():
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 4000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out = open(sys.argv[1], 'wb')
    out.write(struct.pack('<I', n))
    for c in range(n):
        kind = c % 4
        before, x, s = case(rng, kind)
        out.write(struct.pack('<I', kind) + before + struct.pack('<3Q3I', *x, *s))
        out.write(struct.pack('<I', len(log)))
        for i, a, b in log:
            out.write(struct.pack('<IQQ', i, a, b))
        out.write(bytes(uc.mem_read(D, R)))

main()
