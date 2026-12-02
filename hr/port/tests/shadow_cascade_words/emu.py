# Runs the engine's ubo_shadow_cascade_write 0x80425950 from B9 (0x80425b1c, the cascade part; x19 a1, x20 A, w27 the
# view, x23 / x24 the 16 bytes at [g_84caa408] as B0 loads them) to 0x80425ec4 (after the m9 store) under unicorn, and
# writes each case with the block memory's m7 (0x100 bytes), m8 (16), m9 (8) and m25's first 0x128 bytes for
# host.cpp, which runs hr/port/shadow/shadow_cascade_words.cpp on the same bytes and compares bitwise.
# Image code run as is (the cascade part, libc_memcpy, ubo_alignment_get as the block's alignment slot). Every member
# entry's format byte is 0 (g_83f49262[0] = 4: the memcpy path; f_8353e530 is never reached). g_84d65840 (the identity
# at run time) and [g_84caa408] are random per case.
# Cases: random modules, configs, sun shadows, records and view inverses; a tenth of the cases draw floats as specials
# half the time, the others none (with specials in every case nearly all would be set apart by host_libs.cpp). Every run zeroes the registers and the stack, flushes the translation-block cache and must
# stop at the stop address (assert).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/shadow_cascade_words/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u32 blob count, per blob (u32 address, u32 length, bytes); u32 output count, u32 outputs.
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B = 0x80000000
START, STOP = 0x80425b1c, 0x80425ec4
IDENT, TEXP = 0x84d65840, 0x84caa408

DATA = 0x10000000
A, CFG, F, RECS, SPL, A1, V0 = 0x10000000, 0x10001000, 0x10003000, 0x10006000, 0x10008000, 0x10008100, 0x10009000
VT, LAY, ENT, BLK, IDB, TEXB = 0x1000a000, 0x1000a100, 0x1000a200, 0x1000b000, 0x1000c000, 0x1000c100
STK = 0x400000

img0 = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
struct.pack_into('<Q', img0, TEXP - B, TEXB)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img0) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img0))
uc.mem_map(DATA, 0x10000)
uc.mem_map(STK, 0x10000)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)

COV = set(range(0x80425b1c, STOP, 4)) | set(range(0x80426100, 0x80426404, 4))
hits = set()
def block(uc, addr, size, ud):
    for a in range(addr, addr + size, 4):
        if a in COV: hits.add(a)
uc.hook_add(UC_HOOK_BLOCK, block)

SP = [0.06]
def fb(x): return struct.unpack('<I', struct.pack('<f', x))[0]
def fspecial(rng):
    return rng.choice([0x00000000, 0x80000000, 0x7f800000, 0xff800000, 0x7fc00000, 0xffc00000,
                       0x7fc00000 | rng.getrandbits(22), 0xffc00000 | rng.getrandbits(22),
                       0x7f800000 | (1 + rng.getrandbits(22)), rng.getrandbits(23), rng.getrandbits(32)])
def rf(rng): return fspecial(rng) if rng.random() < SP[0] else fb(rng.uniform(-10, 10))
def floats(rng, n): return struct.pack('<%dI' % n, *[rf(rng) for _ in range(n)])
def rbytes(rng, n): return bytearray(rng.getrandbits(8) for _ in range(n))

def make(rng):
    SP[0] = 0.5 if rng.random() < 0.1 else 0.0       # specials in a tenth of the cases (a used special sets a case apart)
    blobs = []
    view = rng.choice([0, 0, 1, 1, 2, 5, 31, 33])
    cfg = rbytes(rng, 0x2000)
    cfg[0xa40] = 1 if rng.random() < 0.9 else rng.choice([0, 2])
    cfg[0x4e0] = 1 if rng.random() < 0.95 else 0
    cfg[0x19f8] = rng.getrandbits(8) & ~1 if rng.random() < 0.95 else 1
    struct.pack_into('<I', cfg, 0x1b38, rf(rng))
    cfg[0x1bd8] = rng.choice([0, 1, 1, 2])
    blobs.append((CFG, cfg))
    a = rbytes(rng, 0x400)
    struct.pack_into('<Q', a, 8, CFG)
    struct.pack_into('<IIQ', a, 0x278, rng.choice([1, 2, 2]), 0, F)
    en = rng.getrandbits(32)
    en = en | (1 << (view & 31)) if rng.random() < 0.9 else en & ~(1 << (view & 31))
    struct.pack_into('<I', a, 0x360, en)
    struct.pack_into('<I', a, 0x374, rf(rng))
    blobs.append((A, a))
    fs = rbytes(rng, 2 * 0x15d0)
    for k in range(2):
        b = 0x15d0 * k
        struct.pack_into('<i', fs, b + 0x250, rng.choice([-1, 0, 1, 2, 3, 4, 4, 5]))
        struct.pack_into('<Q', fs, b + 0x330, SPL)
        struct.pack_into('<IIQ', fs, b + 0x388, rng.choice([0, 1, 2, 4, 4]), 0, RECS)
        for o in (0x408, 0x428):
            struct.pack_into('<i', fs, b + o, rng.choice([0, 1, -1, 1024, 2048, -0x80000000, rng.getrandbits(31)]))
    blobs.append((F, fs))
    recs = rbytes(rng, 4 * 0x628)
    for k in range(4): recs[0x628 * k + 0x2a8:0x628 * k + 0x2e8] = floats(rng, 16)
    blobs.append((RECS, recs))
    blobs.append((SPL, floats(rng, 8)))
    a1 = rbytes(rng, 0x20); a1[8] = view; struct.pack_into('<Q', a1, 0x18, V0)
    blobs.append((A1, a1))
    v0 = rbytes(rng, 0x480)
    v0[0x30:0x60] = floats(rng, 12)
    struct.pack_into('<Q', v0, 0x3e0, VT)
    struct.pack_into('<QQ', v0, 0x3f0, LAY, BLK)
    struct.pack_into('<I', v0, 0x420, 0x800)
    v0[0x42b] = rng.getrandbits(8) & ~8
    blobs.append((V0, v0))
    vt = bytearray(0x40); struct.pack_into('<Q', vt, 0x28, 0x8002a580); blobs.append((VT, vt))
    blobs.append((LAY, struct.pack('<Q', ENT)))
    ent = bytearray(26 * 12)
    for m, o in ((7, 0), (8, 0x100), (9, 0x110), (25, 0x200)):
        struct.pack_into('<IIHH', ent, 12 * m, 4, o, 4, 0)
    blobs.append((ENT, ent))
    blobs.append((IDB, floats(rng, 16)))
    blobs.append((TEXB, floats(rng, 4)))
    return blobs

def run(blobs, limit=100000):
    uc.mem_write(DATA, bytes(0x10000))
    for addr, b in blobs: uc.mem_write(addr, bytes(b))
    uc.mem_write(IDENT, bytes(uc.mem_read(IDB, 64)))
    uc.mem_write(STK, bytes(0x10000))
    for i in range(29): uc.reg_write(UC_ARM64_REG_X0 + i, 0)
    for i in range(32): uc.reg_write(UC_ARM64_REG_Q0 + i, 0)
    uc.reg_write(UC_ARM64_REG_NZCV, 0)
    t = struct.unpack('<QQ', uc.mem_read(TEXB, 16))
    for r_, v in ((UC_ARM64_REG_X19, A1), (UC_ARM64_REG_X20, A), (UC_ARM64_REG_X27, uc.mem_read(A1 + 8, 1)[0]),
                  (UC_ARM64_REG_X23, t[0]), (UC_ARM64_REG_X24, t[1]), (UC_ARM64_REG_SP, STK + 0x8000),
                  (UC_ARM64_REG_X29, STK + 0x8800)):
        uc.reg_write(r_, v)
    uc.ctl_flush_tb()
    uc.emu_start(START, STOP, count=limit)
    assert uc.reg_read(UC_ARM64_REG_PC) == STOP, hex(uc.reg_read(UC_ARM64_REG_PC))
    m = uc.mem_read(BLK, 0x400)
    return (list(struct.unpack('<64I', m[0:0x100])) + list(struct.unpack('<4I', m[0x100:0x110]))
            + list(struct.unpack('<2I', m[0x110:0x118])) + list(struct.unpack('<74I', m[0x200:0x328])))

def main():
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 3000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    with open(sys.argv[1], 'wb') as out:
        out.write(struct.pack('<I', n))
        for i in range(n):
            c = make(rng)
            outs = run(c)
            o = struct.pack('<I', len(c))
            for addr, b in c: o += struct.pack('<II', addr, len(b)) + bytes(b)
            out.write(o + struct.pack('<I%dI' % len(outs), len(outs), *outs))
    miss = sorted(COV - hits)
    print('coverage: %d / %d' % (len(COV & hits), len(COV)), file=sys.stderr)
    print('unreached: ' + (' '.join('%x' % a for a in miss) or 'none'), file=sys.stderr)

main()
