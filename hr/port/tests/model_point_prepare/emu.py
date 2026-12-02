# Runs the engine's list step f_835afb50 with f_800ac970 under unicorn on random units whose sphere vfunc (+0x2e8) is a stub or
# the default, and writes which units were updated for host_libs.cpp. A default unit with shapes runs twice, through
# f_800ac970 and through model_shape_spheres_update 0x835b97a0 (which libs' UpdateModelShapeSpheres is tested against by
# cull_shapes): both must leave the same memory. The sphere and box functions are the engine's own.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/model_point_prepare/emu.py <cases.bin> [n] [seed]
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


SPANS = [(0x835afb50, 0x835afb94), (0x800ac970, 0x800acd14)]
LIST, ENTS, UNITS, VT, ITEMS, IDX, ENTRIES, RES, SPH, LINKS, SKEL = [OBJ + 0x1000 * i for i in range(1, 12)]
MATS, BOXES, LODS, LOCAL = OBJ + 0x10000, OBJ + 0x12000, OBJ + 0x14000, OBJ + 0x16000
K_VF, K_GET = STUB, STUB + 0x10
st = {}
HOOKS[K_VF] = lambda: calls.append((arg(0) - UNITS) // 0x400)
HOOKS[K_GET] = lambda: q(ITEMS + 8 * arg(1))
HOOKS[0x83c62370] = lambda: (uc.mem_write(arg(0), rd(arg(1), arg(2))), arg(0))[1]
ready(SPANS)
def run(pc, *args):
    for i, v in enumerate(args): uc.reg_write(X[i], v & 0xffffffffffffffff)
    uc.reg_write(UC_ARM64_REG_SP, SP); uc.reg_write(UC_ARM64_REG_X30, STOP)
    try: uc.emu_start(pc, STOP, count=500000)
    except UcError:
        print('at', hex(uc.reg_read(UC_ARM64_REG_PC)), 'lr', hex(uc.reg_read(UC_ARM64_REG_X30)), file=sys.stderr); raise
    assert uc.reg_read(UC_ARM64_REG_PC) == STOP
    return uc.reg_read(X[0])




def whole(rng, u):
    """one default unit with shapes: f_800ac970 against 0x835b97a0"""
    U = UNITS + 0x400 * u
    n = rng.randrange(1, 4)
    w(U, 'Q', VT + 0x400); w(VT + 0x400 + 0x2e8, 'Q', q(0x84ca3158) if rng.random() < 2 else 0); w(VT + 0x400 + 0x1f0, 'Q', rng.choice([q(0x84ca3100), K_GET]))
    w(U + 0x60, 'Q', U + 0x68); w(U + 0x12, 'H', 0x200 | rng.getrandbits(16)); w(U + 0x24, 'H', n); w(U + 0x30, 'Q', IDX); w(U + 0xf8, 'Q', SKEL)
    w(U + 0x118, 'Q', SPH + 0x800); w(U + 0x100, 'Q', ENTRIES); w(U + 0x158, 'Q', ITEMS); w(U + 0x2fc, 'H', rng.getrandbits(16)); w(U + 0x2d0, '3f', *[rng.uniform(-9, 9) for _ in range(3)])
    w(SKEL + 0x20, 'Q', MATS)
    for i in range(64): w(MATS + 4 * i, 'f', rng.uniform(-3, 3))
    for k in range(6):
        E, R = ENTRIES + 0x70 * k, RES + 0x80 * k
        w(IDX + 2 * k, 'H', k); w(ITEMS + 8 * k, 'Q', ITEMS + 0x100 + 0x80 * k); w(ITEMS + 0x100 + 0x80 * k + 0x18, 'H', k); w(ITEMS + 0x100 + 0x80 * k + 0x54, 'I', rng.choice([0, 1, 0x40]))
        uc.mem_write(E, bytes(0x70)); uc.mem_write(R, bytes(0x80))
        w(E, 'Q', R); w(E + 0x38, 'Q', SPH + 0x20 * k); w(E + 0x40, 'Q', 0); w(R + 0x48, 'Q', LINKS + 0x700 * 0); w(R + 0x50, 'H', k)
        w(R + 0x54, 'H', 0); w(R + 0x5b, 'B', 1)
        for o in range(0x10, 0x38, 8): w(E + o, 'Q', SPH + 0xa00)
        w(E + 0x48, 'Q', SPH + 0xa00); w(E + 0x58, 'Q', SPH + 0xa00); w(R + 0x38, 'Q', SPH + 0xa00); w(R + 0x40, 'Q', SPH + 0xa00); w(R + 0x30, 'Q', SPH + 0xa00)
    w(LINKS + 0x640, 'Q', 0)
    if rng.random() < 0.5: w(LINKS + 0x640, 'Q', LINKS + 0x800); w(LINKS + 0x800, 'QQ', RES + 0x80 * 5, 0)
    for i in range(0x200): w(SPH + 0xa00 + 4 * i, 'f', rng.uniform(0.1, 3)) if i < 0x100 else None
    before = rd(OBJ, 0x18000)
    run(0x800ac970, U)
    a = rd(OBJ, 0x18000)
    uc.mem_write(OBJ, before)
    run(0x835b97a0, U)
    assert rd(OBJ, 0x18000) == a, 'f_800ac970 and model_shape_spheres_update differ'
    uc.mem_write(OBJ, before)

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 10000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out.write(struct.pack('<I', n))
    for _ in range(n):
        calls.clear()
        if rng.random() < 0.3: whole(rng, 0)
        cnt = rng.randrange(0, 5)
        w(LIST + 0x30, 'i', cnt); w(LIST + 0x38, 'Q', ENTS)
        out.write(bytes([cnt]))
        for i in range(4):
            U = UNITS + 0x400 * i
            own, state, empty = rng.random() < 0.7, rng.getrandbits(16), rng.random() < 0.3
            w(ENTS + 8 * i, 'Q', ENTS + 0x100 + 8 * i); w(ENTS + 0x100 + 8 * i, 'Q', U)
            w(U, 'Q', VT + 0x400 if empty else VT); w(VT + 0x2e8, 'Q', K_VF); w(VT + 0x400 + 0x2e8, 'Q', q(0x84ca3158))
            w(U + 0x60, 'Q', U + 0x68 if own else SPH); w(U + 0x12, 'H', state); w(U + 0x24, 'H', 0)
            out.write(struct.pack('<BHB', own, state, empty))
        run(0x835afb50, LIST)
        out.write(bytes([len(calls)]) + bytes(calls) + b''.join(rd(UNITS + 0x400 * i + 0x12, 2) for i in range(4)))
    coverage(SPANS)

main()
