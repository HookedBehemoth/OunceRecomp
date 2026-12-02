# Runs the engine's integer curve evaluation f_80382f90 (with the step, baked and bool readers and the three key searches)
# under unicorn on random curves, several frames a cache, and writes the cases with the engine's results for host_libs.cpp.
# Half the curves have flag bit 14 (f_814efff0: the cache keeps the value). No stubs.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/anim_curve_int/emu.py <cases.bin> [n] [seed]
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


SPANS = [(0x80382f90, 0x80382fd8), (0x80382fdc, 0x8038308c), (0x814ed040, 0x814ed1b0), (0x814ed1c0, 0x814ed338), (0x814ed340, 0x814ed4b4),
         (0x814ed9b0, 0x814eda1c), (0x814eda20, 0x814eda8c), (0x814eda90, 0x814edafc), (0x814edb00, 0x814edb1c), (0x814edb20, 0x814edb3c),
         (0x814efe40, 0x814eff70), (0x814effa4, 0x814efff0), (0x814efff0, 0x814f00f4), (0x814efc70, 0x814efd18), (0x814ef080, 0x814ef1ec),
         (0x814ef200, 0x814ef37c), (0x814ef380, 0x814ef4fc), (0x814ef500, 0x814ef6a4), (0x814ef6c0, 0x814ef868),
         (0x814edb40, 0x814edb5c), (0x814edb60, 0x814edbd8), (0x814edbe0, 0x814edc08)]
ready(SPANS)
CURVE, CACHE, FRAMES, KEYS = OBJ, OBJ + 0x100, OBJ + 0x1000, OBJ + 0x2000
def run(pc, frame, *args):
    uc.reg_write(UC_ARM64_REG_S0, bits(frame))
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
        ft, kt, ct, pre, post = rng.randrange(3), rng.randrange(3), rng.randrange(4, 8), rng.randrange(4), rng.randrange(4)
        nk = rng.randrange(2, 12)
        cached, scaled = rng.getrandbits(1), rng.getrandbits(1)
        fscale = pick([1.0, 0.5, 2.0])
        start = pick([0, 0, rng.randrange(0, 40)]) if ft == 2 else pick([0, rng.randrange(0, 40), -rng.randrange(1, 30)])
        frames = [start]
        for i in range(nk - 1): frames.append(frames[-1] + rng.randrange(1, 9))
        end = frames[-1]
        if ft == 0: fb = struct.pack(f'<{nk}f', *[float(x) for x in frames])
        elif ft == 1:
            fx = [x * 32 for x in frames]
            for i in range(1, nk - 1): fx[i] += rng.randrange(0, 31)
            fb = struct.pack(f'<{nk}h', *fx)
        else: fb = bytes(frames)
        if cached and scaled and ft: fb = struct.pack(f'<{nk}' + ('H' if ft == 1 else 'B'), *[x - frames[0] for x in frames]); end = start + (frames[-1] - start) * fscale; frames = [start + (x - start) * fscale for x in frames]
        fb = fb.ljust(0x80, b'\x7f')
        keys = bytes(rng.getrandbits(8) for _ in range(0x400))
        flags = ft | kt << 2 | ct << 4 | pre << 8 | post << 12 | rng.getrandbits(1) << 15 | (cached << 14 | scaled << 10 if cached else 0)
        if cached and not (ct == 6 or (ct == 4 and kt)): keys = struct.pack('<256f', *[rng.uniform(-900, 900) for _ in range(256)])
        off, delta = rng.randrange(-1000, 1000), rng.randrange(-50, 50)
        uc.mem_write(FRAMES, fb); uc.mem_write(KEYS, keys)
        curve = struct.pack('<QQHHIfff', FRAMES, KEYS, flags, nk, 0, start, end, fscale) + (struct.pack('<fff', rng.uniform(-2, 2), rng.uniform(-90, 90), rng.uniform(-40, 40)) if cached else struct.pack('<iiI', off, delta, 0))
        uc.mem_write(CURVE, curve)
        out.write(curve + fb + keys)
        uc.mem_write(CACHE, struct.pack('<f', float('inf')) + b'\0' * 0x2c)
        m = rng.randrange(1, 9)
        out.write(struct.pack('<B', m))
        at = rng.uniform(start, end)
        for _ in range(m):
            k = rng.random()
            if k < 0.35: at = f32(rng.uniform(start - 2 * (end - start), end + 2 * (end - start)))
            elif k < 0.5: at = float(pick(frames))
            elif k < 0.55: at = float(pick([start, end]))
            else: at = f32(at + rng.uniform(-6, 6))
            r = run(0x80382f90, at, CURVE, CACHE) & 0xffffffff
            out.write(struct.pack('<fI', at, r) + rd(CACHE, 12) + rd(CACHE + 0xc, 4) + rd(CACHE + 0x1c, 1))
    coverage(SPANS)

main()
