# Runs the engine's functions on a model's unit list under unicorn and writes the cases with the engine's results for
# host_libs.cpp: the shape block rows shape_user_param_write 0x800a8ae0, f_80511d50, f_8050ee60, f_800a8e20; the
# environment record f_831e6570 (f_8050fb60); the variant flag f_80946670; the switch f_831f0050; the point f_807e5bb0.
# The buffers' map and flush, the casts, f_80513080 and the parameter by name are stubs.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/model_lists/emu.py <cases.bin> [n] [seed]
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


SPANS = [(0x800a8ae0, 0x800a8da8), (0x80511d50, 0x80511e18), (0x8050ee60, 0x8050f090), (0x800a8e20, 0x800a9388), (0x8050fb60, 0x8050fdb0),
         (0x831e6570, 0x831e65cc), (0x80946670, 0x809466dc), (0x831f0050, 0x831f00cc), (0x807e5bb0, 0x807e5d18)]
LIST, SPH, G, REC, INFO, HOLD, IREC, SETS, VAL, BUFS, UNITS, VTS = [OBJ + 0x1000 * i for i in range(12)]
SHPS, DIRT, BLK = OBJ + 0xd000, OBJ + 0xe000, OBJ + 0x10000
NU, N, SLOTS, M, V = 2, 2, 8, 3, 2
st = {}
slot_of = lambda a: (a - BUFS) // 0x48
unit_of = lambda a: (a - UNITS) // 0x400
K_CAST, K_COUNT, K_MATS = [STUB + 0x10 * i for i in range(3)]
HOOKS.update({K_CAST: lambda: arg(0) if st['cast'][unit_of(arg(0))] else 0, K_COUNT: lambda: st['shapes'], K_MATS: lambda: st['mats'],
              0x800a8df0: lambda: BLK + 0x100 * slot_of(arg(0)), 0x800a9510: lambda: 0,
              0x80513080: lambda: calls.append((1, unit_of(arg(1)), arg(0) & 0xffffffff)),
              0x809856a0: lambda: calls.append((2, unit_of(arg(0)), struct.unpack('<I', struct.pack('<f', s0()))[0] if isinstance(s0(), float) else s0()))})
ready(SPANS)
w(q(0x84cb5a08), 'Q', G); w(G + 0xa0, 'Q', G + 0x200); w(G + 0x200, 'Q', G + 0x300)
uc.mem_write(q(0x84ca3058), b'\1')
ENV = OBJ + 0xf000
w(0x84e5e258, 'Q', ENV); w(ENV + 0x1e0, 'Q', 0x1234)
w(LIST + 0x20, 'I', 0); w(LIST + 0x28, 'Q', LIST + 0x300)
for u in range(NU):
    w(LIST + 0x300 + 8 * u, 'Q', LIST + 0x400 + 8 * u); w(LIST + 0x400 + 8 * u, 'Q', UNITS + 0x400 * u)
    w(LIST + 0x500 + 8 * u, 'Q', LIST + 0x400 + 8 * u)
w(LIST + 0x38, 'Q', LIST + 0x500)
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
        op = rng.randrange(0, 8)
        st.update(cast=[rng.random() < 0.8 for _ in range(NU)], shapes=rng.randrange(0, N + 1), mats=rng.randrange(0, M + 1))
        cnt, default = rng.randrange(0, NU + 1), rng.random() < 0.5
        w(LIST + 0x20, 'I', cnt); w(LIST + 0x30, 'I', cnt)
        vals = [f32(rng.uniform(-4, 4)) for _ in range(9)]
        if rng.random() < 0.2: vals[1] = vals[0]
        idx, flag, value, view, rkind, r824 = rng.randrange(0, 8), rng.randrange(0, 32), rng.getrandbits(8), pick([-1, 0, 1]), pick([13, 0, 12]), rng.getrandbits(32)
        offs = [4 * rng.randrange(0, 16) for _ in range(16)]
        for i, o in enumerate(offs): w(G + 0x300 + 0xc * i + 4, 'I', o)
        fill = rng.getrandbits(8)
        uc.mem_write(BLK, bytes([fill]) * (0x100 * NU * N * SLOTS))
        out.write(struct.pack('<BBBB2B', op, cnt, st['shapes'], st['mats'], *st['cast']) + struct.pack('<9f', *vals) + struct.pack('<iIBiiI', idx, flag, value, view, rkind, r824) + struct.pack('<16IB', *offs, fill))
        for u in range(NU):
            a, vt = UNITS + 0x400 * u, VTS + 0x400 * u
            ring, has = rng.getrandbits(16), rng.random() < 0.8
            w(a, 'Q', vt); w(vt, 'Q', q(0x84ca3010) if u == 0 and st['cast'][0] else K_CAST); w(vt + 0x1e8, 'Q', K_COUNT); w(vt + 0xc8, 'Q', K_MATS)
            if default: w(vt + 0x1e8, 'Q', q(0x84ca30f8))
            s = [f32(x) for x in (rng.uniform(-5, 5), rng.uniform(-5, 5), rng.uniform(-5, 5), pick([rng.uniform(0, 3), rng.uniform(0, 20)]))]
            if rng.random() < 0.1: s[:3] = [0.0, 0.0, 0.0]
            w(a + 8, 'I', has); w(a + 0x60, 'Q', SPH + 0x10 * u); w(SPH + 0x10 * u, '4f', *s)
            w(a + 0x14, 'H', ring); w(a + 0xf4, 'H', st['shapes']); w(a + 0x100, 'Q', SHPS + 0x100 * u); w(a + 0x160, 'Q', DIRT + 0x100 * u)
            w(a + 0x78, 'Q', HOLD + 0x20 * u); w(HOLD + 0x20 * u + 0x18, 'Q', INFO + 0x100 * u); w(a + 0x38, 'Q', SETS + 0x200 * u)
            I, iflags, nrec, setf = INFO + 0x100 * u, rng.getrandbits(32), rng.randrange(1, M + 1), rng.getrandbits(8)
            w(I + 0x10, 'I', nrec); w(I + 0x18, 'Q', IREC + 0x100 * u); w(I + 0x28, 'I', 7); w(I + 0x88, 'I', iflags)
            rf = [rng.getrandbits(16) for _ in range(M)]
            for m in range(M): w(IREC + 0x100 * u + 0xc * m + 8, 'H', rf[m])
            S = SETS + 0x200 * u
            w(S, 'QQQ', S + 0x180, S + 0x40, S + 0x100); w(S + 0x1c, 'H', st['mats']); w(S + 0x20, 'BB', V, setf); 
            e = b''.join(struct.pack('<IIIHHI', rng.getrandbits(32) & pick([0xffffffff, 0xfffffffa]), rng.getrandbits(32), 0, 0, rng.getrandbits(16), 0) for _ in range(M))
            v = b''.join(struct.pack('<III', rng.getrandbits(32) & pick([0xffffffff, 0xfffffffc, 0xfffffffd]), 0, 0) for _ in range(M * V))
            uc.mem_write(S + 0x40, e); uc.mem_write(S + 0x100, v)
            out.write(struct.pack('<HB4f', ring, has, *s) + struct.pack('<IBB', iflags, nrec, setf) + struct.pack('<%dH' % M, *rf) + e + v)
            for k in range(N):
                copies, per, stride, d = rng.randrange(0, 3), pick([0, 1]), rng.randrange(0, 3), [rng.getrandbits(64), rng.getrandbits(64)]
                A = SHPS + 0x100 * u + 0x70 * k
                w(A + 0xc, 'BBBB', copies, per, 0, stride); w(A + 0x20, 'Q', BUFS + 0x48 * SLOTS * (N * u + k)); w(DIRT + 0x100 * u + 0x10 * k, 'QQ', *d)
                out.write(struct.pack('<BBBQQ', copies, per, stride, *d))
        w(VAL, '9f', *vals)
        if op == 0: run(0x800a8ae0, UNITS, idx, VAL)
        elif op == 1: run(0x80511d50, 0, LIST, VAL)
        elif op == 2:
            uc.reg_write(UC_ARM64_REG_S0, bits(vals[8])); run(0x8050ee60, 0, LIST, VAL)
        elif op == 3: run(0x800a8e20, 0, LIST, VAL, VAL + 24)
        elif op == 4:
            w(REC + 0x7e8, 'i', rkind); w(REC + 0x824, 'I', r824); run(0x831e6570, REC, LIST)
        elif op == 5: run(0x80946670, SETS, flag, value, view)
        elif op == 6: run(0x831f0050, 0, LIST, value)
        else:
            w(VAL + 0x40, '4f', *vals[:4]); run(0x807e5bb0, LIST, VAL + 0x40)
        out.write(rd(VAL + 0x40, 16) if op == 7 else bytes(16))
        for u in range(NU):
            out.write(rd(UNITS + 0x400 * u + 0x14, 2) + rd(INFO + 0x100 * u + 0x28, 4) + rd(INFO + 0x100 * u + 0x88, 4))
            for m in range(M): out.write(rd(IREC + 0x100 * u + 0xc * m + 8, 2))
            S = SETS + 0x200 * u
            out.write(rd(S + 0x21, 1) + rd(S + 0x40, 0x14 * M) + rd(S + 0x100, 0xc * M * V))
            for k in range(N): out.write(rd(DIRT + 0x100 * u + 0x10 * k, 16))
        out.write(rd(BLK, 0x100 * NU * N * SLOTS))
        out.write(struct.pack('<I', len(calls)) + b''.join(struct.pack('<III', *c) for c in calls))
    out.close()
    coverage(SPANS)

main()
