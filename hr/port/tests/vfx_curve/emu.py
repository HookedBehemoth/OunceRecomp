# Runs the engine's curve functions under unicorn on random and edge inputs, and writes each case with the engine's results
# for host_libs.cpp (libs' vfx_Curve). Kind 0: one curve function, found by its id with the engine's f_81464fd0, for every
# id that the game's effect files use for values that change with the emitter's time. Kind 1: f_812f5340 (a buffer's
# animated values) on values of those ways, 2 to 32 keys. Kind 2: f_812c9aa0 (an animated integer).
# In kinds 1 and 2 the curve's own function is a logging stub with random results.
# The image's PAC instructions are patched to nop / ret; fmodf is Python's.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/vfx_curve/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u32 kind, then
#   0: u64 id, u32 type (0 float, 1 two, 2 three, 3 integer), u32 looped, f32 time, random, period, the keys (0x400 bytes),
#      4 u32 result
#   1, 2: u32 log entries (9 u32 each), the region before and after (SIZE bytes each), u32 result
import math, random, struct, sys
import numpy as np
from unicorn import *
from unicorn.arm64_const import *

B, DATA, SIZE, STUB, STK, END = 0x80000000, 0x10000000, 0x3000, 0x20000000, 0x400000, 0x500000
IDS = [(0x3f0644511b8758be, 0, 8, 1), (0x0af02cdc79fed631, 0, 2, 1), (0x0c8aa9a907125e92, 2, 6, 1), (0x15c8596a69586e32, 0, 2, 0), (0x190924801cb7a05b, 0, 8, 0),
       (0x1b8a8a99feb47413, 2, 2, 0), (0x1cab0fd7cd7ad6f4, 2, 10, 1), (0x1d795e0411901f81, 1, 7, 0), (0x2b8f2bc4d17e2537, 2, 5, 1),
       (0x2f7067fc728f6b79, 0, 2, 0), (0x2ff871111e5cfd02, 2, 6, 0), (0x3051ccc8ae032054, 2, 11, 0), (0x34d6e7fcc2186045, 0, 7, 1),
       (0x3555d6f899d6a3bb, 2, 5, 0), (0x376d288c0aeafa2f, 1, 12, 0), (0x37a9d4de718a7711, 2, 10, 0), (0x3b69dd265fd979b3, 0, 13, 1),
       (0x43f31cd0c11ee14f, 3, 2, 0), (0x444e5655a61e4e9a, 2, 12, 0), (0x4663cd4cdb091c3b, 2, 9, 0), (0x47e500f73da9ac5c, 3, 2, 0),
       (0x4eea911e656f18dd, 0, 5, 1), (0x53bffd5862ae32fe, 2, 3, 0), (0x5739ae66ea6db6a9, 0, 12, 0), (0x585574c9b4bc22ff, 0, 6, 0),
       (0x5c66cb26a0dbcfe8, 0, 4, 1), (0x60f6e70e90fbfa6f, 2, 3, 1), (0x63d7c1f138915bc3, 2, 8, 0), (0x6aacd2040be8eff3, 0, 3, 0),
       (0x6f0e13732da70b7e, 2, 4, 0), (0x6f3270a9ab9803bd, 1, 6, 0), (0x742c2ded232b4fa9, 1, 3, 0), (0x7f17ad152a66fe9b, 0, 5, 0),
       (0x82fc7960eaeadd86, 1, 5, 1), (0x84a889979ec72d42, 0, 3, 1), (0x86411409e312d9fb, 3, 4, 0), (0x8aeab1e951606591, 0, 4, 0),
       (0x9a7407a13394ad97, 2, 2, 0), (0x9c675f87f2dc7c53, 2, 5, 1), (0xa3bce1a91c00fef2, 2, 4, 1), (0xa4584eb8317ccd02, 0, 10, 0),
       (0xa4f4f8c577617d09, 1, 5, 0), (0xa61027e8d3795ce9, 2, 2, 1), (0xa757f0ed473a209b, 2, 7, 1), (0xa9478df91e978ba7, 2, 8, 1),
       (0xabcf83bbf84875da, 2, 7, 1), (0xb1a59d26480815bf, 1, 17, 0), (0xb5b9c80ce0667185, 2, 6, 1), (0xbbc2ce216c520dce, 2, 2, 1),
       (0xbc62a0eda5a6fba3, 2, 4, 1), (0xc4f4dcbd45727e75, 0, 7, 0), (0xca5fb33cb24c187b, 2, 11, 1), (0xd02ae1309ff0ab9e, 1, 21, 0),
       (0xd1cd15ee67220a8a, 2, 11, 1), (0xd2c14c18b5d18320, 2, 7, 1), (0xe3ad9399507b42ca, 0, 4, 0), (0xe4bd1d0f07918409, 2, 13, 0),
       (0xf1b35ae9f8258eb3, 3, 3, 0), (0xf21baa6857797707, 2, 3, 1), (0xf46e9b02c8a6e02d, 0, 11, 0), (0xf559a89ba221d222, 2, 7, 0)]
img = np.frombuffer(open('work/re/oot/export/image.bin', 'rb').read(), dtype='<u4').copy()
img[(img == 0xd503237f) | (img == 0xd50323ff)] = 0xd503201f
img[img == 0xd65f0fff] = 0xd65f03c0
FMOD, FIND, UPDATE, INT = 0x83c61d80, 0x81464fd0, 0x812f5340, 0x812c9aa0
img[(FMOD - B) // 4] = 0xd65f03c0
img = bytearray(img.tobytes())
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff); uc.mem_write(B, bytes(img))
for a, n in ((DATA, 0x4000), (STUB, 0x1000), (STK, 0x20000), (END, 0x1000)): uc.mem_map(a, n)
uc.mem_write(STUB, struct.pack('<I', 0xd65f03c0) * 0x400)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
R, W = uc.reg_read, uc.reg_write
S = [UC_ARM64_REG_S0 + i for i in range(3)]
st = {}
def f32(v): return struct.unpack('<f', struct.pack('<I', v & 0xffffffff))[0]
def bits(v): return struct.unpack('<I', struct.pack('<f', v))[0]
def sreg(i): return R(UC_ARM64_REG_V0 + i) & 0xffffffff
def on_fmod(u, a, s, x):
    n, m = f32(sreg(0)), f32(sreg(1))
    try: v = math.fmod(n, m)
    except ValueError: v = math.nan
    W(UC_ARM64_REG_V0, bits(v))
uc.hook_add(UC_HOOK_CODE, on_fmod, begin=FMOD, end=FMOD)
def on_stub(u, a, s, x):
    t = (a - STUB) >> 4   # type * 2 + looped
    r = [st['rng'].getrandbits(32) & 0xbfffffff for _ in range(3)]
    st['log'].append([t, R(UC_ARM64_REG_X0) & 0xffffffff, sreg(0)] + ([sreg(1), sreg(2)] if t & 1 else [0, 0]) + r + [0])
    if t >> 1 == 3: W(UC_ARM64_REG_X0, r[0])
    else: W(UC_ARM64_REG_V0, r[0] | r[1] << 32 | r[2] << 64)
uc.hook_add(UC_HOOK_CODE, on_stub, begin=STUB, end=STUB + 0xfff)
def run(pc, **regs):
    for i in range(29): W(UC_ARM64_REG_X0 + i, 0)
    for k, v in regs.items(): W(UC_ARM64_REG_X0 + int(k[1:]), v)
    W(UC_ARM64_REG_SP, STK + 0x18000); W(UC_ARM64_REG_X30, END)
    uc.emu_start(pc, END, count=100000)
    assert R(UC_ARM64_REG_PC) == END, hex(R(UC_ARM64_REG_PC))
FN = {}
for i, t, n, l in IDS:
    run(FIND, x1=i); FN[i] = R(UC_ARM64_REG_X0)
    assert FN[i]
KEY = (8, 0x10, 0x20, 8)   # a key's size; its time is at 4, 8, 0x10, 4
TIME = (4, 8, 0x10, 4)
def make_keys(rng, t, n):
    d = bytearray(rng.randbytes(0x400)); times = sorted(rng.choice([0.0, 1.0, 5.0, 10.0, rng.uniform(0, 60), rng.uniform(0, 1)]) for _ in range(n))
    if rng.random() < 0.1: rng.shuffle(times)
    for i in range(n):
        for c in range((1, 2, 3, 1)[t]):
            if t == 3: struct.pack_into('<I', d, KEY[t] * i, rng.getrandbits(32))
            else: struct.pack_into('<f', d, KEY[t] * i + 4 * c, rng.choice([0.0, 1.0, -2.5, rng.uniform(-100, 100)]))
        if t == 2: struct.pack_into('<f', d, KEY[t] * i + 12, 0.0)
        struct.pack_into('<f', d, KEY[t] * i + TIME[t], times[i])
    return d, times
# the kinds' first numbers: plain and looped, by type
FIRST = ((0x292, 0x2b1), (0x34c, 0x36b), (0x406, 0x425), (0x634, 0x653))
def make_state(rng, d, o, t, l, n):
    struct.pack_into('<Q', d, o, STUB + ((t * 2 + l) << 4))
    e = o + (0x10 if t == 2 else 8) + KEY[t] * n
    struct.pack_into('<QQ', d, e, DATA + 0x2f00 + 4 * rng.randrange(16), DATA + 0x2f00 + 4 * rng.randrange(16))
    if not l: d[e + 8:e + 16] = rng.randbytes(8)
def make(rng, kind):
    d = bytearray(rng.randbytes(SIZE))
    def Q(o, v): struct.pack_into('<Q', d, o, v)
    def w(o, v): struct.pack_into('<i', d, o, v)
    n = rng.choice([0, 1, 2, 3, 4]) if kind == 1 else 1
    Q(0x40, DATA + 0x100); w(0x48, n); d[0x50] = rng.choice([1, 1, 1, 0, 2])
    for i in range(n):
        o = 0x200 + 0x30 * i; Q(0x100 + 8 * i, DATA + o)
        t = 3 if kind == 2 else rng.randrange(4); l = rng.randrange(2); keys = rng.choice([2, 3, 31, 32, rng.randrange(2, 33)])
        Q(o, DATA + 0x2e00 + 0x10 * i); w(o + 8, (0, 1, 2, 5)[t]); Q(o + 0x10, DATA + 0x400 + 0x600 * i)
        w(o + 0x18, FIRST[t][l] + keys - 2)
        make_state(rng, d, 0x400 + 0x600 * i, t, l, keys)
        if kind == 2 and rng.random() < 0.25: w(o + 0x18, 5); Q(o + 0x10, DATA + 0x2f00 + 4 * rng.randrange(16))
    return d
n = int(sys.argv[2]) if len(sys.argv) > 2 else 6000
rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
st['rng'] = rng
with open(sys.argv[1], 'wb') as out:
    out.write(struct.pack('<I', n))
    for k in range(n):
        kind = 0 if k < 2 * len(IDS) else rng.choice([0, 0, 1, 2])
        st['log'] = []
        if kind == 0:
            i, t, keys, l = IDS[k % len(IDS)] if k < 2 * len(IDS) else rng.choice(IDS)
            d, times = make_keys(rng, t, keys)
            v = [rng.choice([rng.uniform(0, 70), rng.choice(times), rng.choice(times) + 0.01, -1.0, 0.0]), rng.choice([0.0, rng.random()]),
                 rng.choice([60.0, 10.0, rng.uniform(0.5, 80), 100.0])]
            uc.mem_write(DATA, bytes(d))
            # the caller's stubs: only what the function's type takes
            for c in range(3): W(UC_ARM64_REG_V0 + c, bits(v[c]) if c == 0 or l else 0x7fc00000)
            run(FN[i], x0=DATA)
            q = R(UC_ARM64_REG_V0)
            r = [R(UC_ARM64_REG_X0) & 0xffffffff, 0, 0, 0] if t == 3 else [q >> (32 * c) & 0xffffffff if c < (1, 2, 3)[t] else 0 for c in range(4)]
            out.write(struct.pack('<IQIIfff', 0, i, t, l, *v) + bytes(d) + struct.pack('<4I', *r))
        else:
            d = make(rng, kind); uc.mem_write(DATA, bytes(d))
            if kind == 1: run(UPDATE, x0=DATA, x1=DATA + 0x2d00); res = 0
            else: run(INT, x0=DATA + 0x210, x1=DATA + 0x2d00); res = R(UC_ARM64_REG_X0) & 0xffffffff
            out.write(struct.pack('<II', kind, len(st['log'])))
            for e in st['log']: out.write(struct.pack('<9I', *e))
            out.write(bytes(d) + bytes(uc.mem_read(DATA, SIZE)) + struct.pack('<I', res))
