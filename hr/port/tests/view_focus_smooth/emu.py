# Runs the engine's view_focus_smooth 0x8035d270 (whole) under unicorn on random focus sets and owners and writes each
# case with the engine's results for host.cpp. math_powf 0x85751000 runs as the image's code (pacibsp / retab / autibsp
# patched to nop / ret / nop; it and its callees math_round, f_8571f880, f_85750a60 / a70 / a90 / ac0 read only
# their tables: no TLS, no errno), its arguments logged at its entry and its result at the return 0x8035d2d0; the host
# checks the arguments bitwise and returns that result. mtx34_inverse is patched to ret and done in Python: it writes a
# random 3x4 (ordinary, sometimes ±0 / inf / NaN entries with payloads) to x0 and logs x1. A quarter of the cases
# draw every float as a special (±0, ±inf, NaN with payloads, denormal) half the time, so two NaNs meet in one
# operation (the operand order) and inf − inf / 0 · inf occur. Every run zeroes the registers, flushes the
# translation-block cache and must stop at the return address.
# Coverage: the distinct instructions executed in 0x8035d270..0x8035d3d0 (88). Mutations: single-instruction changes
# planted in the engine; one is caught when the first 400 cases' results differ from the unmutated engine's.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/view_focus_smooth/emu.py <cases.bin> [n] [seed]
# File: u32 n, then 48 bytes of g_84ea1c80 + 8; per case: u32 view index, f32 step, u8 owner present,
# u8 transform (0 null, 1 the object), u8 attachment present; D (0x28 bytes), the views (3 × 0x28), O (0x1f8 bytes),
# the transform object (0x38), the attachment (0x40); u32 powf calls (u32 x, u32 y, u32 result); u32 inverse calls
# (u64 x1 as the matrix's source: 0 the transform, 1 the attachment, 2 the default; 12 u32 written); the views after.
import math, random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B = 0x80000000
FN, FN_END = 0x8035d270, 0x8035d3d0
POWF, POWF_RET = 0x85751000, 0x8035d2d0
POWF_PAC = [(0x85751000, 0xd503201f), (0x857511ac, 0xd503201f), (0x857511d4, 0xd503201f), (0x85751228, 0xd503201f),
            (0x85751258, 0xd503201f), (0x85751140, 0xd65f03c0), (0x857512ec, 0xd65f03c0), (0x85751314, 0xd65f03c0),
            (0x85751378, 0xd65f03c0), (0x8575138c, 0xd65f03c0)]   # pacibsp / autibsp -> nop, retab -> ret
INV = 0x8035d5a0
DEFAULT = 0x84ea1c80
D, VIEWS, OWNER, TRANS, ATT = 0x100000, 0x101000, 0x102000, 0x103000, 0x104000
STK, END = 0x400000, 0x500000

img0 = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
struct.pack_into('<I', img0, INV - B, 0xd65f03c0)
for a_, w_ in POWF_PAC:
    assert struct.unpack_from('<I', img0, a_ - B)[0] in (0xd503237f, 0xd50323ff, 0xd65f0fff), hex(a_)
    struct.pack_into('<I', img0, a_ - B, w_)
for a_ in (0x8035d274, 0x8035d3a4):          # pacibsp / autibsp -> nop
    struct.pack_into('<I', img0, a_ - B, 0xd503201f)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img0) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img0))
uc.mem_map(0x100000, 0x10000)
uc.mem_map(STK, 0x10000)
uc.mem_map(END, 0x1000)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
DEFAULT_M = bytes(img0[DEFAULT + 8 - B:DEFAULT + 8 + 48 - B])

st = {}
def fbits(x): return struct.unpack('<I', struct.pack('<f', x))[0]
def fspecial(rng):
    return rng.choice([0x00000000, 0x80000000, 0x7f800000, 0xff800000, 0x7fc00000, 0xffc00000,
                       0x7fc00000 | rng.getrandbits(22), 0xffc00000 | rng.getrandbits(22),
                       0x7f800000 | (1 + rng.getrandbits(22)), 0xff800000 | (1 + rng.getrandbits(22)),
                       rng.getrandbits(23), 0x7f7fffff, rng.getrandbits(32)])
SP = [0.06]                                  # the case's special rate (make: 0.5 in a quarter of the cases)
def fval(rng, lo, hi, sp=None):
    return fspecial(rng) if rng.random() < (SP[0] if sp is None else max(sp, SP[0])) else fbits(rng.uniform(lo, hi))

def hook(uc, addr, size, ud):
    if addr == POWF:
        x, y = uc.reg_read(UC_ARM64_REG_S0) & 0xffffffff, uc.reg_read(UC_ARM64_REG_S1) & 0xffffffff
        st['pow'].append([x, y, None])
    elif addr == POWF_RET:
        st['pow'][-1][2] = uc.reg_read(UC_ARM64_REG_S0) & 0xffffffff
    elif addr == INV:
        x0, x1 = uc.reg_read(UC_ARM64_REG_X0), uc.reg_read(UC_ARM64_REG_X1)
        src = {TRANS + 8: 0, ATT + 0x10: 1, DEFAULT + 8: 2}.get(x1, 0xff)
        m = st['inv']
        uc.mem_write(x0, struct.pack('<12I', *m))
        st['invlog'].append((src, m))
for a in (POWF, POWF_RET, INV):
    uc.hook_add(UC_HOOK_CODE, hook, begin=a, end=a)

RANGE = set(range(FN, FN_END, 4))
hits = set()
def block(uc, addr, size, ud):
    for a in range(addr, addr + size, 4):
        if a in RANGE: hits.add(a)
uc.hook_add(UC_HOOK_BLOCK, block, begin=FN, end=FN_END - 1)

def make(rng):
    SP[0] = 0.5 if rng.random() < 0.25 else 0.06
    view = rng.choice([0, 0, 1, 2, 3, 0xffffffff])
    step = fval(rng, 0, 3)
    owner = rng.random() > 0.05
    trans = 1 if rng.random() > 0.08 else 0
    att = rng.random() < 0.6
    d = bytearray(rng.getrandbits(8) for _ in range(0x28))
    struct.pack_into('<I', d, 8, rng.choice([0, 1, 2, 3])); struct.pack_into('<Q', d, 0x10, VIEWS)
    struct.pack_into('<I', d, 0x18, fval(rng, 0, 1))
    d[0x20] = rng.choice([0, 1, 2, 0xff])
    d[0x21] = rng.getrandbits(8)
    views = bytearray()
    for _ in range(3):
        views += struct.pack('<10I', *[fval(rng, 0, 200) for _ in range(4)], *[rng.getrandbits(32) for _ in range(6)])
    o = bytearray(rng.getrandbits(8) for _ in range(0x1f8))
    struct.pack_into('<Q', o, 0x78, TRANS if trans else 0)
    struct.pack_into('<H', o, 0x8a, rng.choice([0, 1, 2, 3, 0x20, 0x22, 0x21, rng.getrandbits(16)]))
    struct.pack_into('<Q', o, 0x1f0, ATT if att else 0)
    tr = bytes(rng.getrandbits(8) for _ in range(0x38))
    at = bytes(rng.getrandbits(8) for _ in range(0x40))
    inv = [fval(rng, -500, 500, 0.08) for _ in range(12)]
    return view, step, owner, trans, att, bytes(d), bytes(views), bytes(o), tr, at, inv

def run(c):
    view, step, owner, trans, att, d, views, o, tr, at, inv = c
    for a, b in ((D, d), (VIEWS, views), (OWNER, o), (TRANS, tr), (ATT, at)):
        uc.mem_write(a, b)
    st.update(pow=[], invlog=[], inv=inv)
    for i in range(29): uc.reg_write(UC_ARM64_REG_X0 + i, 0)
    for i in range(32): uc.reg_write(UC_ARM64_REG_Q0 + i, 0)
    uc.reg_write(UC_ARM64_REG_NZCV, 0)
    for r_, v in ((UC_ARM64_REG_X0, D), (UC_ARM64_REG_X1, view), (UC_ARM64_REG_X2, OWNER if owner else 0),
                  (UC_ARM64_REG_SP, STK + 0x8000), (UC_ARM64_REG_X30, END)):
        uc.reg_write(r_, v)
    uc.reg_write(UC_ARM64_REG_S0, step)
    uc.ctl_flush_tb()
    try:
        uc.emu_start(FN, END, count=100000)
    except UcError:
        print('fault at %x' % uc.reg_read(UC_ARM64_REG_PC), file=sys.stderr); raise
    assert uc.reg_read(UC_ARM64_REG_PC) == END, hex(uc.reg_read(UC_ARM64_REG_PC))
    return bytes(uc.mem_read(VIEWS, 0x78)), [tuple(p) for p in st['pow']], list(st['invlog'])

MUTS = [
    (0x8035d2bc, 1 << 12),   # csel lo -> hs
    (0x8035d2c0, 1 << 12),   # fsub -> fadd (1 - D+0x18; the smaddl's sign needs a count above 2^31: not mappable)
    (0x8035d2d4, 1 << 12),   # fsub -> fadd
    (0x8035d2dc, 1 << 15),   # fmadd -> fmsub
    (0x8035d2f8, 1 << 20),   # tbnz #1 -> #3
    (0x8035d320, 1 << 12),   # csel eq -> ne
    (0x8035d340, 1 << 15),   # fmadd -> fmsub
    (0x8035d348, 1 << 15),   # fmsub -> fmadd
    (0x8035d380, 1 << 15),   # fmsub -> fmadd
    (0x8035d3c8, 4 << 10),   # add x8, x8, #8 -> #12
    (0x8035d3b0, 1),         # b.eq -> b.ne
    # operand order (seen only with NaN operands: the storm cases)
    (0x8035d338, (1 << 5) | (1 << 16)),   # fadd s0, s1, s0 -> s0, s0, s1 (two NaNs)
    (0x8035d2dc, (2 << 5) | (2 << 16)),   # fmadd s0, s2, s0, s1 -> s0, s0, s2, s1 (two NaNs)
    (0x8035d348, (3 << 5) | (3 << 16)),   # fmsub s5, s1, s2, s0 -> s5, s2, s1, s0 (the negated operand's NaN)
]

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 5000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out.write(struct.pack('<I', n)); out.write(DEFAULT_M)
    keep = []
    for i in range(n):
        c = make(rng)
        res = run(c)
        if i < 400: keep.append((c, res))
        view, step, owner, trans, att, d, views, o, tr, at, inv = c
        out.write(struct.pack('<IIBBB', view, step, owner, trans, att))
        out.write(d); out.write(views); out.write(o); out.write(tr); out.write(at)
        after, pw, il = res
        out.write(struct.pack('<I', len(pw)))
        for p in pw: out.write(struct.pack('<3I', *p))
        out.write(struct.pack('<I', len(il)))
        for src, m in il: out.write(struct.pack('<Q12I', src, *m))
        out.write(after)
    miss = sorted(RANGE - hits)
    print('coverage: %d / %d' % (len(RANGE & hits), len(RANGE)), file=sys.stderr)
    print('unreached: ' + (' '.join('%x' % a for a in miss) or 'none'), file=sys.stderr)
    caught, missed = 0, []
    for addr, mask in MUTS:
        w = struct.unpack_from('<I', img0, addr - B)[0]
        uc.mem_write(addr, struct.pack('<I', w ^ mask))
        def differs(c, res):
            try: return run(c) != res
            except UcError: return True          # a fault is a difference
        if any(differs(c, res) for c, res in keep): caught += 1
        else: missed.append('%x' % addr)
        uc.mem_write(addr, struct.pack('<I', w))
    print('mutations: %d / %d' % (caught, len(MUTS)) + (' (not caught: %s)' % ' '.join(missed) if missed else ''),
          file=sys.stderr)

main()
