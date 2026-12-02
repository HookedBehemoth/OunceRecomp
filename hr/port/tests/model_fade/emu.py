# Runs the engine's f_805203f0 (a material's fade), f_80520520 (the view parameter of materials and views), the ModelUnit's
# view parameter setter 0x80520880 and model_variant_flag_set under unicorn on random material sets and writes the cases
# with the engine's results for host_libs.cpp. The unit's +0x198 is the engine's own or a stub that answers and logs.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/model_fade/emu.py <cases.bin> [n] [seed]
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

SPANS = [(0x805203f0, 0x8052051c), (0x80520520, 0x80520878), (0x80520880, 0x80520a20), (0x805203a0, 0x805203e4)]
U, VT, SET, ENT, VIEWS, CACHE, MOBJ, MPTR, SHAD, RES, TAB, TABP, RECS, OFFS, DIRTY, VALS = [OBJ + 0x1000 * i for i in range(16)]
M, V = 4, 3
st = {}
K_SET = STUB
def h_set():
    calls.append((arg(1) & 0xffffffff, arg(2) & 0xffffffff, s0()))
    return st['answers'][(arg(1) * 3 + arg(2)) % 8]
HOOKS.update({K_SET: h_set})
ready(SPANS)
w(U, 'Q', VT); w(U + 0x38, 'Q', SET)

def run(pc, *args):
    for i, v in enumerate(args): uc.reg_write(X[i], v & 0xffffffffffffffff)
    uc.reg_write(UC_ARM64_REG_SP, SP); uc.reg_write(UC_ARM64_REG_X30, STOP)
    try: uc.emu_start(pc, STOP, count=500000)
    except UcError:
        print('at', hex(uc.reg_read(UC_ARM64_REG_PC)), 'lr', hex(uc.reg_read(UC_ARM64_REG_X30)), file=sys.stderr); raise
    assert uc.reg_read(UC_ARM64_REG_PC) == STOP
    return uc.reg_read(X[0])

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 10000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    pick = rng.choice
    out.write(struct.pack('<I', n))
    for _ in range(n):
        calls.clear()
        op = pick([0, 0, 1, 2])
        mats, views, default = rng.randrange(0 if op == 1 else 1, M + 1), rng.randrange(0, V + 1), rng.random() < 0.7 or op == 2
        value = f32(pick([0.0, 1.0, 0.5, -0.5, 2.0, rng.uniform(-1, 2)]))
        m, v = rng.randrange(0, max(mats, 1)), rng.randrange(0, max(views, 1))
        if op == 1: m, v = (pick([m, -1]) if mats else -1), pick([v, -1])
        fade, ring, setf = rng.getrandbits(8), rng.getrandbits(16), rng.getrandbits(8)
        ptrs = rng.random() < 0.3
        st['answers'] = [pick([0, 1, 2, 3]) for _ in range(8)]
        w(VT + 0x198, 'Q', 0x80520880 if default else K_SET)
        w(U + 0x14, 'H', ring); w(U + 0x108, 'QQ', MOBJ, MPTR if ptrs else 0)
        w(SET, 'QQQIHHBB', CACHE, ENT, VIEWS, 0, mats, 0, views, setf)
        out.write(struct.pack('<4BiifIHBB8B', op, mats, views, default, m, v, value, fade, ring, setf, ptrs, *st['answers']))
        for k in range(M):
            w(ENT + 0x14 * k, 'IIIII', rng.getrandbits(32), rng.getrandbits(32) & pick([0xffffffff, 0x200, ~0x5c0 & 0xffffffff]), 0, 0, 0)
        for k in range(M * V): w(VIEWS + 0xc * k, 'III', rng.getrandbits(32), 0, 0)
        for k in range(V): w(CACHE + 0x78 * k + 0x74, 'B', 0)
        out.write(rd(ENT, 0x14 * M) + rd(VIEWS, 0xc * M * V))
        for k in range(M):
            at = MOBJ + 0x80 * (M - 1 - k if ptrs else k)
            param, typ, off, blk = pick([-1, 0, 1, 33]), pick([12, 13, 14, 15, 0, 16, 27, 28, 29, 30]), 4 * rng.randrange(0, 4), pick([-1, 0, 5])
            w(MPTR + 8 * k, 'Q', at); uc.mem_write(at, bytes(0x80))
            w(at, 'QQQ', SHAD + 0x100 * k, 0, DIRTY + 0x40 * k); w(at + 0x2c, 'B', rng.getrandbits(8) & 0xfe); w(at + 0x48, 'Q', VALS + 0x100 * k)
            w(SHAD + 0x100 * k + 0x10, 'Q', TABP + 8 * k); w(TABP + 8 * k, 'Q', TAB + 0x80 * k); w(TAB + 0x80 * k + 0x20, 'Q', RECS + 0x400 * k)
            w(SHAD + 0x100 * k + 0x60, 'Q', OFFS + 0x100 * k); w(SHAD + 0x100 * k + 0x88, 'Q', RES + 0x200 * k); w(RES + 0x200 * k + 0xc, 'h', param)
            vals = [f32(pick([0.0, 1.0, value, rng.uniform(-1, 2)])) for _ in range(24)]
            w(VALS + 0x100 * k, '24f', *vals); w(DIRTY + 0x40 * k, 'II', 0, 0)
            if param >= 0: w(RECS + 0x400 * k + 0x18 * param + 0x10, 'HB', off, typ); w(OFFS + 0x100 * k + 4 * param, 'i', blk)
            out.write(struct.pack('<hBHi', param, typ, off, blk) + rd(at + 0x2c, 1) + struct.pack('<24f', *vals))
        uc.reg_write(UC_ARM64_REG_S0, bits(value))
        r = 0
        if op == 0: run(0x805203f0, 0, U, m, fade)
        elif op == 1: run(0x80520520, SET, U, m, v)
        else: r = run(0x80520880, U, m, v) & 1
        out.write(struct.pack('<B', r) + rd(U + 0x14, 2) + rd(SET + 0x21, 1) + rd(ENT, 0x14 * M) + rd(VIEWS, 0xc * M * V))
        for k in range(M):
            at = MOBJ + 0x80 * (M - 1 - k if ptrs else k)
            out.write(rd(at + 0x2c, 1) + rd(DIRTY + 0x40 * k, 8) + rd(VALS + 0x100 * k, 96))
        out.write(struct.pack('<I', len(calls)) + b''.join(struct.pack('<III', *c) for c in calls))
    out.close()
    coverage(SPANS)

main()
