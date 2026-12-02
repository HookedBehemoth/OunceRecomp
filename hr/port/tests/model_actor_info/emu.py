# Runs the engine's model_unit_actor_info_flags 0x80511b90 under unicorn on random infos and actor records and writes the
# cases with the engine's results for host_libs.cpp. f_81127000 (the actor table's look-up) is a stub.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/model_actor_info/emu.py <cases.bin> [n] [seed]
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

SPANS = [(0x80511b90, 0x80511d40)]
INFO, UNIT, HOLD, REC, SW, VAL, NAMES = [OBJ + 0x1000 * i for i in range(7)]
st = {}
def lookup():
    calls.append(q(arg(1)))
    return REC if st['found'] else 0
HOOKS.update({0x81127000: lookup})
ready(SPANS)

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
        named, known, st['found'], sw, val = [rng.random() < 0.7 for _ in range(5)]
        flags = rng.getrandbits(32) & pick([0xffffffff, 0x1ff, 0])
        b = bytes(pick([0, 1, 1, 2, rng.getrandbits(8)]) for _ in range(0x80))
        v = [f32(rng.uniform(-50, 50)) for _ in range(7)]
        if rng.random() < 0.1: v[1:4] = v[4:7]
        uc.mem_write(INFO, bytes(0x98)); w(INFO + 8, 'Q', NAMES if named else NAMES + 0x20); w(NAMES, '16s', b'Enemy_Actor'); w(NAMES + 0x20, 'B', 0)
        w(INFO + 0x20, 'ff', 7.0, 8.0); w(INFO + 0x88, 'I', flags)
        w(UNIT + 0x78, 'Q', HOLD); w(HOLD + 8, 'Q', REC if known else 0)
        w(REC, 'Q', SW if sw else 0); w(REC + 0x14, '8s', b'Rec'); w(REC + 0xc8, 'Q', VAL if val else 0)
        uc.mem_write(SW, b); w(VAL + 0xa8, 'f', v[0]); w(VAL + 0xbc, '6f', *v[1:])
        run(0x80511b90, INFO, UNIT)
        out.write(struct.pack('<5BI', named, known, st['found'], sw, val, flags) + b + struct.pack('<7f', *v))
        name = q(INFO + 8)
        out.write(struct.pack('<BB', 0 if name == NAMES else 1 if name == NAMES + 0x20 else 2 if name == REC + 0x14 else 3, len(calls)) + rd(INFO + 0x20, 8) + rd(INFO + 0x88, 4))
    out.close()
    coverage(SPANS)

main()
