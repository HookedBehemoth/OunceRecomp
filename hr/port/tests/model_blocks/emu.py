# Runs the engine's shape_world_write_units 0x8009ba60 under unicorn on random models and writes the cases with the
# engine's calls for host_libs.cpp. The shapes' world matrix and blend shape writes are stubs that log.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/model_blocks/emu.py <cases.bin> [n] [seed]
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


SPANS = [(0x8009ba60, 0x8009bb44)]
U, SHP, SKEL, WORLD, RESS = [OBJ + 0x1000 * i for i in range(5)]
N = 5
MODEL = U + 0xd8
HOOKS.update({0x814e86b0: lambda: calls.append((4, (arg(0) - SHP) // 0x70, (arg(2) - WORLD) // 0x40 | (arg(1) & 0xff) << 16, arg(3))),
              0x814e7dc0: lambda: calls.append((5, (arg(0) - SHP) // 0x70, arg(1), 0))})
ready(SPANS)
w(MODEL + 0x20, 'QQ', SKEL, SHP); w(SKEL + 0x20, 'Q', WORLD)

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
        shapes, mflags, copy = rng.randrange(0, N + 1), rng.getrandbits(8), rng.randrange(0, 4)
        w(MODEL + 0x1c, 'H', shapes); w(MODEL + 0x78, 'B', mflags)
        out.write(struct.pack('<BBB', shapes, mflags, copy))
        for k in range(N):
            per, flags, skin, bone = pick([0, 0, 1]), rng.getrandbits(32) | pick([0, 0xc]), pick([0, 0, 1, 4]), rng.randrange(0, 8)
            a, R = SHP + 0x70 * k, RESS + 0x80 * k
            w(a, 'QIBB', R, flags, 1, per); w(R + 0x54, 'H', bone); w(R + 0x5a, 'B', skin)
            out.write(struct.pack('<BIBH', per, flags, skin, bone))
        run(0x8009ba60, MODEL, copy)
        out.write(struct.pack('<I', len(calls)) + b''.join(struct.pack('<IIII', *[x & 0xffffffff for x in c]) for c in calls))
    out.close()
    coverage(SPANS)

main()
