# Runs the wind parts of the engine's model_component_calc under unicorn: 0x82dfb66c..0x82dfb6d8 (one element of the
# component's wind list, over and over) and 0x82dfc08c..0x82dfc2cc (the models' ratio and strength), and writes the
# cases with the engine's results and calls for host_libs.cpp.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/model_wind/emu.py <cases.bin> [n] [seed]
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

IMG = 'work/re/oot/export/image.bin'
B = 0x80000000
img = bytearray(open(IMG, 'rb').read())
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (max(len(img), 0x05000000) + 0xffff) & ~0xffff)
OBJ, STK, STUB = 0x100000, 0x400000, 0x500000
uc.mem_map(OBJ, 0x40000); uc.mem_map(STK, 0x10000); uc.mem_map(STUB, 0x1000)
STOP = STUB + 0x800
SP = STK + 0x8000
X = [UC_ARM64_REG_X0 + i for i in range(29)]
w = lambda a, fmt, *v: uc.mem_write(a, struct.pack('<' + fmt, *v))
rd = lambda a, n: bytes(uc.mem_read(a, n))
pw = lambda a, v: struct.pack_into('<Q', img, a - B, v)
arg = lambda i: uc.reg_read(X[i])
s0 = lambda: uc.reg_read(UC_ARM64_REG_S0)
q = lambda a: struct.unpack('<Q', rd(a, 8))[0]
f32 = lambda x: struct.unpack('<f', struct.pack('<f', x))[0]
bits = lambda x: struct.unpack('<I', struct.pack('<f', x))[0]
calls = []
reached = set()
HOOKS = {}
def hook(uc, a, sz, ud):
    r = HOOKS[a]()
    if r is not None: uc.reg_write(X[0], r & 0xffffffffffffffff)
    uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
def ready(spans):
    uc.mem_write(B, bytes(img)); uc.mem_write(STUB, struct.pack('<I', 0xd65f03c0) * 0x400)
    for a in HOOKS: uc.hook_add(UC_HOOK_CODE, hook, begin=a, end=a)
    for lo, hi in spans: uc.hook_add(UC_HOOK_CODE, lambda uc, a, sz, ud: reached.add(a), begin=lo, end=hi - 1)
def coverage(spans):
    total = [x for lo, hi in spans for x in range(lo, hi, 4) if struct.unpack_from('<I', img, x - B)[0] not in (0, 0xd503201f)]
    missed = [hex(x) for x in total if x not in reached]
    print(f'coverage: {len(total) - len(missed)} / {len(total)}', file=sys.stderr)
    if missed: print('unreached: ' + ' '.join(missed), file=sys.stderr)

SPANS = [(0x82dfb66c, 0x82dfb6d8), (0x82dfc08c, 0x82dfc2cc), (0x82dfca8c, 0x82dfca94), (0x82dfcb1c, 0x82dfcb2c), (0x82dfcd3c, 0x82dfcd4c)]
COMP, ACT, A, U, ML, HOLD, P, NODES, D, GG, EL, VT, G = [OBJ + 0x2000 * i for i in range(13)]
K_CAST, K_LIST = STUB, STUB + 0x10
st = {}
RATIO, STRENGTH = 0x84caa238, 0x84caa228
pw(RATIO, G + 0x100); pw(STRENGTH, G + 0x200); pw(0x84c9e740, G); pw(0x84ca5b30, G + 0x300); pw(0x84ca5b28, G + 0x310)
HOOKS.update({0x809856a0: lambda: calls.append((arg(0) - 0x700000, 0 if arg(1) == G + 0x100 else 1, s0())),
              K_CAST: lambda: arg(0) if st['cast'] else 0, K_LIST: lambda: q(arg(0) + 0x18)})
ready(SPANS)
DEFLIST = struct.unpack_from('<Q', img, 0x84cd9d58 - B)[0]
w(G, 'Q', G + 0x400); w(G + 0x300, 'B', 1); w(VT + 0x1000, 'Q', K_CAST)
NAN = 0x7fc00000

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 10000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    pick = rng.choice
    out.write(struct.pack('<I', n))
    S = lambda r: uc.reg_read(UC_ARM64_REG_S0 + r)
    for _ in range(n):
        calls.clear()
        # the wind vector
        ne = rng.randrange(0, 5)
        vec = [NAN, 0, 0]
        out.write(struct.pack('<i', ne))
        for k in range(ne):
            rec = [[NAN if k == 0 and rng.random() < 0.2 else bits(rng.uniform(-9, 9)), bits(rng.uniform(-9, 9)), bits(rng.uniform(-9, 9))] for _ in range(2)]
            cur = pick([0, 1, 1, 2, -1])
            w(EL + 0x10, 'Q', EL + 0x100)
            for i in range(2): w(EL + 0x100 + 0x70 + 0xf8 * i + 0x28, '3I', *rec[i])
            w(EL + 0x100 + 0x261, 'b', cur)
            for r, v in ((28, EL + 0x40), (20, -0x40 & 0xffffffffffffffff), (16, NAN), (27, 0xf8), (26, vec[0])): uc.reg_write(X[r], v)
            uc.reg_write(UC_ARM64_REG_S11, vec[1]); uc.reg_write(UC_ARM64_REG_S10, vec[2])
            uc.reg_write(UC_ARM64_REG_S15, bits(0.5)); uc.reg_write(UC_ARM64_REG_S14, 0)
            uc.reg_write(UC_ARM64_REG_SP, SP)
            uc.emu_start(0x82dfb66c, 0x82dfb6d8, count=200)
            assert uc.reg_read(UC_ARM64_REG_PC) == 0x82dfb6d8
            vec = [uc.reg_read(X[26]) & 0xffffffff, S(11), S(10)]
            out.write(struct.pack('<6Ib', *rec[0], *rec[1], cur) + struct.pack('<3I', *vec))
        # the parameters
        has_a, has_u, has_list, sysm = [rng.random() < 0.95 for _ in range(4)]
        own, vals, link, st['cast'] = [rng.getrandbits(8) for _ in range(3)], [f32(pick([1.0, 0.0, rng.uniform(0, 3)])) for _ in range(3)], pick([0, 1, 2, 3, 4, 4, 4]), rng.random() < 0.8
        scale, dflags, has_d = f32(rng.uniform(0, 2)), rng.getrandbits(32), rng.random() < 0.5
        gflags, has_g = rng.getrandbits(32), rng.random() < 0.5
        count = pick([0, 1, 3])
        mag = 0.0 if vec[0] == NAN else sum(struct.unpack('<f', struct.pack('<I', v))[0] ** 2 for v in vec) ** 0.5
        cache = [pick([NAN, bits(rng.uniform(0, 4)), bits(x), bits(1.0), 0]) for x in (vals[0], 0.0)]
        for a in (COMP, ACT, A, U, ML, P, NODES, D, GG): uc.mem_write(a, bytes(0x800))
        w(COMP + 0x18, 'Q', ACT); w(COMP + 0x28, 'Q', P); w(COMP + 0x15c, 'II', *cache); w(ACT + 0x270, 'Q', A if has_a else 0)
        w(A + 8, 'Q', U if has_u else 0); w(A + 0x460, 'Q', D if has_d else 0); w(A + 0x1b0, 'Q', GG if has_g else 0)
        w(U, 'Q', VT); w(VT + 0xf8, 'Q', pick([DEFLIST, K_LIST])); w(U + 0x18, 'Q', ML if has_list else 0)
        w(ML + 0x20, 'i', count); w(ML + 0x28, 'Q', HOLD)
        for i in range(3): w(HOLD + 8 * i, 'Q', HOLD + 0x100 + 8 * i); w(HOLD + 0x100 + 8 * i, 'Q', 0x700000 + i)
        w(G + 0x400 + 0x1e0, 'Q', 1 if sysm else 0); w(P + 0x150, 'Q', NODES)
        for i in range(3):
            N = NODES + 0x200 * i
            w(N, 'Q', VT + 0x1000); w(N + 0x64, 'f', vals[i]); w(N + 0x69, 'B', own[i])
            w(N + 0x10, 'Q', 0 if link == 0 or i == 2 else 1); w(N + 0x18, 'Q', 0 if link == 1 else N + 0x100); w(N + 0x20, 'I', 3)
            w(N + 0x100, 'QII', 0 if link == 3 else NODES + 0x200 * min(i + 1, 2), 0, 4 if link == 2 else 3)
        w(D + 0xa8, 'I', dflags); w(D + 0x11c4, 'f', scale); w(GG + 0x154, 'I', gflags)
        uc.reg_write(X[27], COMP); uc.reg_write(X[26], vec[0]); uc.reg_write(UC_ARM64_REG_S11, vec[1]); uc.reg_write(UC_ARM64_REG_S10, vec[2])
        uc.reg_write(UC_ARM64_REG_SP, SP); w(SP + 0x60, 'Q', 0)
        uc.emu_start(0x82dfc08c, 0x82dfc2cc, count=5000)
        assert uc.reg_read(UC_ARM64_REG_PC) == 0x82dfc2cc
        active = has_a and has_u and has_list and sysm
        out.write(struct.pack('<B3B3fBB', active, *own, *vals, link, st['cast']))
        out.write(struct.pack('<fBB', scale, has_d and bool(dflags >> 14 & 1), has_g and bool(gflags & 2)) + struct.pack('<iII', count, *cache))
        out.write(rd(COMP + 0x15c, 8) + struct.pack('<I', len(calls)) + b''.join(struct.pack('<III', *c) for c in calls))
    out.close()
    coverage(SPANS)

main()
