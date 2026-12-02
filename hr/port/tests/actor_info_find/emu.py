# Runs the engine's actor info look-up f_81127000 (actor_info_lookup 0x802dbd90, murmur3_32) under unicorn, several names a
# table, and writes the cases with the engine's results for host_libs.cpp. Stubs: the mutex, actor_info_fill (sets the
# fields the rest reads), the table's hook, f_80972f70 (logged), memcpy.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/actor_info_find/emu.py <cases.bin> [n] [seed]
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


SPANS = [(0x81127000, 0x81127040), (0x802dbd90, 0x802dc068)]
TBL, HASH, IDX, RECS, BOUNDS, NAMES, REF, VT, EMPTY, ONE = [OBJ + 0x1000 * i for i in range(10)]
K_HOOK = STUB
st = {}
def bl(a):
    i = struct.unpack_from('<I', img, a - B)[0]; o = i & 0x3ffffff
    return a + 4 * (o - (1 << 26) if o >> 25 else o)
bls = {a: bl(a) for a in range(0x802dbd90, 0x802dc068, 4) if struct.unpack_from('<I', img, a - B)[0] >> 26 == 0x25}
def fill():
    r = arg(0); a0, bc, v = st['fill'][(r - RECS) // 0xd8 % len(st['fill'])]
    calls.append((1, (r - RECS) // 0xd8))
    w(r + 0xa0, 'Q', ONE if a0 else EMPTY); w(r + 0xbc, 'I', bc); w(r + 0xc8, 'Q', 0 if v == 0 else OBJ + 0x9800 + 0x100 * v)
HOOKS.update({K_HOOK: lambda: calls.append((2, (arg(1) - RECS) // 0xd8)), 0x80972f70: lambda: calls.append((3, (arg(0) - BOUNDS) // 0x40)),
              0x83c62370: lambda: (uc.mem_write(arg(0), rd(arg(1), arg(2))), arg(0))[1]})
HOOKS[bls[0x802dbf2c]] = fill
MUR = bls[min(bls)]
for a, t in bls.items():
    if t not in HOOKS and t != MUR: HOOKS[t] = lambda: None
ready(SPANS)
w(0x849a1930, 'Q', EMPTY); w(ONE, 'B', 1); w(VT, 'Q', K_HOOK); w(TBL + 0x150, 'Q', VT); w(0x84eb1888, 'Q', OBJ + 0xf000)
for v in (1, 2, 3):
    P = OBJ + 0x9800 + 0x100 * v
    w(P + 0x58, 'Q', ONE if v == 2 else EMPTY); w(P + 0x78, 'Q', ONE if v == 3 else EMPTY)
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
    POOL = [''.join(chr(rng.randrange(65, 91)) for _ in range(pick([1, 3, 8, 20, 62, 63, 64, 70]))) for _ in range(40)] + ['']
    for _ in range(n):
        slots, recs, bounds = pick([1, 3, 8, 16]), rng.randrange(0, 6), rng.randrange(1, 7)
        uc.mem_write(HASH, bytes(0x100)); uc.mem_write(RECS, b'\xcd' * (0xd8 * 8)); uc.mem_write(BOUNDS, bytes(0x400))
        if rng.random() < 0.3 and slots:
            for i in range(rng.randrange(0, slots)): w(HASH + 4 * i, 'I', rng.getrandbits(32) | 1)
        for i in range(16): w(IDX + 2 * i, 'h', pick([-1, 0, 1]))
        pre = rd(HASH, 64) + rd(IDX, 32)
        first = pick([0, 0, 0, 1, recs])
        has_idx = slots == 0 or rng.random() < 0.97
        done = rng.getrandbits(8)
        for i in range(8): w(BOUNDS + 0x40 * i + 0x3c, 'I', (done >> i & 1) << 8)
        fills = [(rng.getrandbits(1), pick([0, 1 << 15, 1 << 15, 1 << 15 | 1 << 18, rng.getrandbits(32)]), rng.randrange(0, 4)) for _ in range(6)]
        st['fill'] = fills
        has_idx = True
        w(TBL + 0x68, 'QQII', HASH, IDX, 0, slots); w(TBL + 0xa0, 'I', recs); w(TBL + 0xa8, 'Q', RECS); w(TBL + 0xb0, 'I', bounds); w(TBL + 0xb8, 'Q', BOUNDS); w(TBL + 0xc0, 'I', first)
        m = rng.randrange(1, 8)
        out.write(struct.pack('<IIIIBB', slots, recs, bounds, first, done, m) + pre)
        for a0, bc, v in fills: out.write(struct.pack('<BIB', a0, bc, v))
        for _ in range(m):
            calls.clear()
            name = pick(POOL[:6] if rng.random() < 0.6 else POOL)
            w(NAMES, '%ds' % (len(name) + 1), name.encode()); w(REF, 'Q', NAMES)
            r = run(0x81127000, TBL, REF)
            out.write(bytes([len(name)]) + name.encode() + struct.pack('<iB', (r - RECS) // 0xd8 if r else -1, len(calls)))
            for c in calls: out.write(bytes([c[0], c[1]]))
        out.write(rd(HASH, 64) + rd(IDX, 32) + rd(TBL + 0x78, 4) + rd(TBL + 0xc0, 4))
        for i in range(6): out.write(rd(RECS + 0xd8 * i + 0x10, 0x45))
    coverage(SPANS)

main()
