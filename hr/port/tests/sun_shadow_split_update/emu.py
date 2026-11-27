# Runs the engine's sun_shadow_split_update 0x80492370 (whole) under unicorn on random objects and writes each case
# with the engine's results for host.cpp. pacibsp / retab patched to nop / ret. The two callees are patched to ret and
# done in Python: f_80494020 (the target refresh) is logged; f_80037f60 (the debug print) is logged with its format,
# w3, x4 and the d registers its format reads (7, 4, 8 or 4; the others are not arguments), and sets the string
# header the code reads after it ([x0] = x0 + 0xc, [x0 + 8] = 0x400). Every run zeroes the registers, flushes the
# translation-block cache and must stop at the return address.
#
# Objects: every region is filled from xorshift64 (the host repeats it from the case's seed); then the patches below
# are written on top (the host applies the same list): the pointers, counts (some past the arrays' use: clamped
# indices), the flag word (every bit random), the quality level 0..3, floats (ordinary, ±0, ±inf, NaN with payloads
# and both signs, signalling NaNs, denormals, huge), the depth range null / valid / invalid, the B28 object null or
# not. A quarter of the cases draw every float as a special half the time, so two NaNs meet in one operation (the
# operand order) and inf − inf / 0 · inf occur. Q+0xe8 is -1..4, 0x80000001 or 0xffffffff: n = Q+0xe8 − (0 or 1)
# <= 4, the stack array's size. In the game Q+0xe8 is 3 (sun_shadow_quality_ctor 0x80dddae8) or this function's own
# 1 / 3 (0x80492b24), so n <= 3.
#
# Coverage: the distinct instructions executed in 0x80492370..0x80492e10 (680). Mutations: single-instruction
# changes planted in the engine; one is caught when the results (the changed bytes and the hook log) of the first
# 400 cases or of the next 400 storm cases differ from the unmutated engine's.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/sun_shadow_split_update/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u64 fill seed, u32 view index, u32 x3 (guest), u32 x5 (guest); u32 n patches
# (u8 region, u32 offset, u32 length, bytes); u32 n changes (u8 region, u32 offset, u8 value: the engine's bytes
# that differ from the filled and patched ones); u32 n log entries (u32 kind (0 refresh, 1 print), u64 x0 / format,
# i64 w3, u64 x4, 8 × u64 d).
import math, random, struct, sys
import numpy as np
from unicorn import *
from unicorn.arm64_const import *

B = 0x80000000
FN, FN_END = 0x80492370, 0x80492e10
RETAB = 0x80492e0c
REFRESH, PRINT = 0x80494020, 0x80037f60
FMT = {0x83e08288: 0, 0x83dc6ae7: 1, 0x83cef06d: 2, 0x83d7a4f2: 3}

# region id: (guest base, size)
REG = [
    (0x100000, 0x108),          # 0 Q
    (0x101000, 0x30),           # 1 views (3)
    (0x110000, 0x19e8),         # 2 K
    (0x120000, 3 * 0x15d0),     # 3 F (3)
    (0x130000, 0x60),           # 4 splits (0x20 per F)
    (0x131000, 0x60),           # 5 margins (0x20 per F)
    (0x140000, 12 * 0x628),     # 6 cascade records (4 per F)
    (0x150000, 6 * 0x14),       # 7 clip planes (6)
    (0x160000, 0x1e4),          # 8 C
    (0x161000, 0x6a4),          # 9 R+0x608
    (0x170000, 0x7224),         # 10 the env cascade record
    (0x180000, 0x230),          # 11 B28
    (0x181000, 3 * 0x790),      # 12 B28 records (3)
]
MUTABLE = [0, 1, 2, 3, 4, 5, 6, 7, 12]
STK, END = 0x400000, 0x500000

img0 = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
struct.pack_into('<I', img0, FN - B, 0xd503201f)
struct.pack_into('<I', img0, RETAB - B, 0xd65f03c0)
for a in (REFRESH, PRINT):
    struct.pack_into('<I', img0, a - B, 0xd65f03c0)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img0) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img0))
uc.mem_map(0x100000, 0x90000)
uc.mem_map(STK, 0x10000)
uc.mem_map(END, 0x1000)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)

log = []
def callee(uc, addr, size, ud):
    x = [uc.reg_read(UC_ARM64_REG_X0 + i) for i in range(6)]
    if addr == REFRESH:
        log.append((0, x[0], 0, 0, [0] * 8))
    else:
        fmt = FMT[x[2]]
        d = [uc.reg_read(UC_ARM64_REG_D0 + i) for i in range((7, 4, 8, 4)[fmt])] + [0] * (1, 4, 0, 4)[fmt]
        log.append((1, fmt, x[3] & 0xffffffff, x[4], d))
        uc.mem_write(x[0], struct.pack('<QI', x[0] + 0xc, 0x400))
uc.hook_add(UC_HOOK_CODE, callee, begin=REFRESH, end=REFRESH)
uc.hook_add(UC_HOOK_CODE, callee, begin=PRINT, end=PRINT)

RANGE = set(range(FN, FN_END, 4))
hits = set()
def block(uc, addr, size, ud):
    for a in range(addr, addr + size, 4):
        if a in RANGE: hits.add(a)
uc.hook_add(UC_HOOK_BLOCK, block, begin=FN, end=FN_END - 1)

M64 = (1 << 64) - 1
def xorshift_fill(seed, n):
    s = seed or 1
    out = bytearray(n)
    for i in range(0, n, 8):
        s ^= (s << 13) & M64; s ^= s >> 7; s ^= (s << 17) & M64
        out[i:i + 8] = struct.pack('<Q', s)[:min(8, n - i)]
    return out, s

def fbits(x): return struct.unpack('<I', struct.pack('<f', x))[0]

def fspecial(rng):
    return rng.choice([0x00000000, 0x80000000, 0x7f800000, 0xff800000, 0x7fc00000, 0xffc00000,
                       0x7fc00000 | rng.getrandbits(22), 0xffc00000 | rng.getrandbits(22),
                       0x7f800000 | (1 + rng.getrandbits(22)), 0xff800000 | (1 + rng.getrandbits(22)),
                       rng.getrandbits(23), 0x80000000 | rng.getrandbits(23), 0x7f7fffff, 0xff7fffff,
                       rng.getrandbits(32)])

SP = [0.06]                                  # the case's special rate (case: 0.5 in a quarter of the cases)
def fval(rng, lo, hi, sp=None):
    if rng.random() < (SP[0] if sp is None else sp): return fspecial(rng)
    return fbits(rng.uniform(lo, hi))

def case(rng, seed):
    SP[0] = 0.5 if rng.random() < 0.25 else 0.06
    fill = {}
    s = seed
    for r, (base, size) in enumerate(REG):
        fill[r], s = xorshift_fill(s, size)
    P = []
    def put(r, off, data): P.append((r, off, bytes(data)))
    def u32(r, off, v): put(r, off, struct.pack('<I', v & 0xffffffff))
    def u64(r, off, v): put(r, off, struct.pack('<Q', v))
    def f32(r, off, b): u32(r, off, b)
    # Q
    u64(0, 0x8, REG[2][0])
    u32(0, 0x10, rng.choice([0, 1, 2, 3, 3, 3]))
    u64(0, 0x18, REG[1][0])
    put(0, 0x20, [rng.choice([0, 1, 1, 2, 0xff])])
    put(0, 0x21, [rng.choice([0, 1, 2, 2, 3])])
    flags = rng.getrandbits(32)
    planes = SP[0] == 0.5 and rng.random() < 0.7   # a storm case through the clip planes
    if planes: flags |= 4
    if rng.random() < 0.5: flags |= 1
    u32(0, 0x24, flags)
    for off in range(0x30, 0x78, 4):
        if rng.random() < 0.5: f32(0, off, fval(rng, 0, 20))
    for off in range(0x78, 0x8a, 2):
        put(0, off, struct.pack('<H', rng.choice([rng.randrange(0, 0x10000), rng.choice([256, 512, 1024, 2048, 4096])])))
    f32(0, 0x98, fval(rng, 0, 1))
    f32(0, 0x9c, fval(rng, 1, 100))
    for off in (0xa4, 0xa8, 0xac, 0xb4, 0xb8, 0xbc, 0xc0, 0xd0, 0xd4, 0xd8):
        f32(0, off, fval(rng, -5, 200))
    f32(0, 0xdc, fval(rng, 0, 1))
    u32(0, 0xe8, rng.choice([-1, 0, 1, 2, 3, 3, 4, 0x80000001, 0xffffffff]))
    for off in (0xec, 0xf0, 0xf4, 0xf8, 0xfc, 0x100, 0x104):
        f32(0, off, fval(rng, -2, 4))
    # views
    for i in range(3):
        f32(1, 0x10 * i + 0, fval(rng, 0, 150))
        f32(1, 0x10 * i + 8, fval(rng, 0, 1.5))
    # K
    u32(2, 0xd58, rng.choice([0, 1, 2, 3]))
    u64(2, 0xd60, REG[3][0])
    u32(2, 0x19d8, rng.randrange(0, 8))
    u64(2, 0x19e0, REG[7][0])
    # F
    for i in range(3):
        b = 0x15d0 * i
        u64(3, b + 0x330, REG[4][0] + 0x20 * i)
        u64(3, b + 0x378, REG[5][0] + 0x20 * i)
        u32(3, b + 0x388, rng.choice([0, 1, 2, 3, 4, 4, rng.getrandbits(32)]))
        u64(3, b + 0x390, REG[6][0] + 4 * 0x628 * i)
    # C
    for j in range(12):
        f32(8, 0xd8 + 4 * j, fval(rng, -2, 2) if rng.random() < 0.8 else fval(rng, -500, 500))
    f32(8, 0x1c8, fval(rng, 0.01, 50))
    f32(8, 0x1cc, fval(rng, 50, 3000))
    f32(8, 0x1d0, fval(rng, 0.2, 1.8))
    f32(8, 0x1dc, fval(rng, -0.5, 1.5))
    f32(8, 0x1e0, fval(rng, -2, 2))
    # R + 0x608, the env cascade record
    u32(9, 0, 1 if planes else rng.choice([1, 1, 0x21, 0, 0x20, 3, rng.getrandbits(32)]))
    f32(9, 0x6a0, fval(rng, 0, 500))
    f32(10, 0x7220, fval(rng, 0, 500))
    # B28
    u32(11, 0x220, rng.choice([0, 1, 2, 3]))
    u64(11, 0x228, REG[12][0])
    x3 = 0 if rng.random() < 0.15 and not planes else REG[9][0]
    x5 = 0 if rng.random() < 0.2 else REG[11][0]
    view = rng.choice([0, 0, 0, 1, 2, 3, 0xffffffff, 0x80000001])
    return fill, P, view, x3, x5

def run_case(fill, P, view, x3, x5):
    mem = {r: bytearray(fill[r]) for r in fill}
    for r, off, data in P:
        mem[r][off:off + len(data)] = data
    for r, (base, size) in enumerate(REG):
        uc.mem_write(base, bytes(mem[r]))
    del log[:]
    for i in range(29): uc.reg_write(UC_ARM64_REG_X0 + i, 0)
    for i in range(32): uc.reg_write(UC_ARM64_REG_Q0 + i, 0)
    uc.reg_write(UC_ARM64_REG_NZCV, 0)
    for r_, v in ((UC_ARM64_REG_X0, REG[0][0]), (UC_ARM64_REG_X1, view), (UC_ARM64_REG_X2, REG[8][0]),
                  (UC_ARM64_REG_X3, x3), (UC_ARM64_REG_X4, REG[10][0]), (UC_ARM64_REG_X5, x5),
                  (UC_ARM64_REG_SP, STK + 0x8000), (UC_ARM64_REG_X30, END)):
        uc.reg_write(r_, v)
    uc.ctl_flush_tb()
    uc.emu_start(FN, END, count=100000)
    assert uc.reg_read(UC_ARM64_REG_PC) == END, hex(uc.reg_read(UC_ARM64_REG_PC))
    changes = []
    for r in MUTABLE:
        base, size = REG[r]
        after = np.frombuffer(bytes(uc.mem_read(base, size)), np.uint8)
        before = np.frombuffer(bytes(mem[r]), np.uint8)
        for i in np.nonzero(after != before)[0]:
            changes.append((r, int(i), int(after[i])))
    return changes, [(k, a, b, c, list(d)) for k, a, b, c, d in log]

# planted mutations: (address, xor mask on the instruction word)
MUTS = [
    (0x80492440, 1 << 12),   # fcsel gt -> le (the fovy ratio clamp)
    (0x80492474, 1 << 12),   # fcsel mi -> pl (the focus min)
    (0x804924f8, 1 << 15),   # fmadd -> fmsub (plane 0)
    (0x80492580, 1 << 15),   # fnmsub -> fnmadd (plane 1)
    (0x8049269c, 1 << 15),   # plane 3
    (0x8049283c, 1 << 12),   # cset mi -> pl (the dropped cascade)
    (0x80492a58, 1 << 15),   # fmadd -> fmsub (the skip limit)
    (0x80492ad8, 1 << 12),   # csel lo -> hs (the record index)
    (0x80492a24, 1 << 12),   # csel lt -> ge (F+0x250)
    (0x80492968, 1 << 12),   # csel lo -> hs (the B28 record; its smaddl -> umaddl is unobservable: the index is
                             # below a count of at most 3 here, so never negative)
    (0x804929e0, 1 << 12),   # fmul -> fdiv (the ResoScale)
    (0x80492810, 1 << 12),   # fsub -> fadd (the far)
    (0x804928f8, 1 << 6),    # mov w13, #3 -> #1
    (0x80492b14, 1 << 6),    # mov w8, #1 -> #3
    (0x80492be0, 4 << 10),   # ldr s2, [x21, #0x1e0] -> #0x1f0 (the print)
    (0x804929ec, 1 << 10),   # add w8, w9, #7 -> #6
    # operand order (seen only with two NaN operands: the storm cases)
    (0x804924dc, (23 << 5) | (23 << 16)),   # fadd s7, s16, s7 -> s7, s7, s16 (plane 0)
    (0x804924f8, (2 << 5) | (2 << 16)),     # fmadd s6, s4, s6, s17 -> s6, s6, s4, s17 (plane 0)
    (0x80492564, (2 << 5) | (2 << 16)),     # fadd s16, s18, s16 -> s16, s16, s18 (plane 1; its fnmsub's n / m
                                            # swap at 0x804925a8 is unobservable: s6's NaN reaches the plane first)
    (0x80492844, (1 << 5) | (1 << 16)),     # fmadd s2, s5, s4, s2 -> s2, s4, s5, s2 (split 2)
]

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 5000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out.write(struct.pack('<I', n))
    keep, nstorm = [], 0
    for c in range(n):
        seed = rng.getrandbits(64) | 1
        fill, P, view, x3, x5 = case(rng, seed)
        changes, lg = run_case(fill, P, view, x3, x5)
        if c < 400 or (SP[0] == 0.5 and nstorm < 400):
            keep.append(((fill, P, view, x3, x5), (changes, lg)))
            nstorm += c >= 400
        out.write(struct.pack('<QIII', seed, view, x3, x5))
        out.write(struct.pack('<I', len(P)))
        for r, off, data in P:
            out.write(struct.pack('<BII', r, off, len(data))); out.write(data)
        out.write(struct.pack('<I', len(changes)))
        for r, off, v in changes:
            out.write(struct.pack('<BIB', r, off, v))
        out.write(struct.pack('<I', len(lg)))
        for k, a, b, cc, d in lg:
            out.write(struct.pack('<IQqQ8Q', k, a, b if b < (1 << 31) else b - (1 << 32), cc, *d))
    miss = sorted(RANGE - hits)
    print('coverage: %d / %d' % (len(RANGE & hits), len(RANGE)), file=sys.stderr)
    print('unreached: ' + (' '.join('%x' % a for a in miss) or 'none'), file=sys.stderr)
    caught, missed = 0, []
    for addr, mask in MUTS:
        w = struct.unpack_from('<I', img0, addr - B)[0]
        uc.mem_write(addr, struct.pack('<I', w ^ mask))
        def differs(args, res):
            try: return run_case(*args) != res
            except UcError: return True          # a fault is a difference
        if any(differs(args, res) for args, res in keep): caught += 1
        else: missed.append('%x' % addr)
        uc.mem_write(addr, struct.pack('<I', w))
    print('mutations: %d / %d' % (caught, len(MUTS)) + (' (not caught: %s)' % ' '.join(missed) if missed else ''),
          file=sys.stderr)

main()
