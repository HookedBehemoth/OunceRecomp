# The frame's first step, scene_view_frame_reset 0x8035c940, under unicorn on a random pipeline. ubo_object_set_copy runs
# from the image (the blocks have no memory). Logging stubs: every other call (the queue build's, the listener, the
# environment files', the probes', the object +0x3108's, the probe part's, the part +0x1b58's).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/frame_begin/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u32 frame counter, u32 object result; the region's 0x9000 bytes before, after; u32 log length,
# entries of 3 u64 (id, a, b).
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B, D, SIZE, STK, END = 0x80000000, 0x10000000, 0x9000, 0x20000000, 0x30000000
START, STOP = 0x8035c940, 0x8035cb54
L, OPT, POPT, PROBES, OBJ, OVR, ENDW, BLK, LIS, VT, LIST, VTB = (0x0, 0x4000, 0x5600, 0x5c00, 0x7000, 0x7200, 0x7300, 0x7400, 0x7600, 0x7700, 0x7800, 0x7900)
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
PAC = {0xd503237f: 0xd503201f, 0xd503233f: 0xd503201f, 0xd65f0fff: 0xd65f03c0, 0xd65f0bff: 0xd65f03c0}
for lo, hi in ((START, STOP), (0x80c55070, 0x80c55144)):
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w in PAC: struct.pack_into('<I', img, a - B, PAC[w])
gq = lambda a: struct.unpack_from('<Q', img, a - B)[0]
FRAMEP, ALIGN, LISTEN = gq(0x84ca6db8), gq(0x84cb56e0), END + 0x100
CALLS = {0x8035cb60: 1, LISTEN: 2, 0x8035cc70: 3, 0x8035d6a0: 4, 0x835bbed0: 5, 0x836122a0: 6, 0x8035c700: 7}
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xffffff) & ~0xfff)
uc.mem_write(B, bytes(img))
for base, size in ((D, SIZE), (STK, 0x10000), (END, 0x1000)): uc.mem_map(base, size)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
uc.mem_write(FRAMEP, struct.pack('<Q', END + 0x800))
st = {}
def on_call(uc, a, sz, ud):
    x = lambda i: uc.reg_read(UC_ARM64_REG_X0 + i)
    i = CALLS[a]
    st['log'].append((i, x(0), x(1) & 0xffff if i == 1 else x(1) & 0xff if i == 4 else x(1) & 0xffffffff if i == 2 else x(1) if i == 7 else 0))
    if i == 5:      # the object's flag after the call
        uc.mem_write(END + 0x970, struct.pack('<H', st['on'] << 7))
    uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
for a in CALLS: uc.hook_add(UC_HOOK_CODE, on_call, begin=a, end=a)
hits = set()
uc.hook_add(UC_HOOK_BLOCK, lambda uc, a, sz, ud: hits.update(range(a, a + sz, 4)), begin=START, end=STOP - 1)

def make(rng):
    d = bytearray(rng.randbytes(SIZE))
    def q(o, v): struct.pack_into('<Q', d, o, v)
    def w(o, v): struct.pack_into('<I', d, o, v)
    def p(o, v, null): q(o, 0 if rng.random() < null else D + v)
    p(L + 0x168, OPT, 0); d[OPT + 0x15e8] = rng.choice((1, 1, 0, 2))
    p(L + 0x2f08, POPT, 0); d[POPT + 0x540] = rng.choice((1, 1, 0, 2)); d[POPT + 0x480] = rng.choice((1, 1, 0, 2))
    p(L + 0x30f0, PROBES, .2)
    q(L + 0x3108, 0 if rng.random() < .2 else END + 0x970 - 0x2a70)
    p(L + 0x3b60, LIS, .3); p(LIS, VT, 0); q(VT + 0x40, LISTEN)
    for k in range(2):
        b = BLK + 0x90 * k
        p(L + 0x3b48 + 8 * k, b, .25); p(b, VTB, 0); q(b + 0x38, 0)
    q(VTB + 0x28, ALIGN)
    d[L + 0x3b3a] = rng.choice((0, 1, 1, 5))
    cap = rng.choice((0, 1, 2, 8))
    w(L + 0x32b0, rng.randint(0, cap)); w(L + 0x32b4, cap); p(L + 0x32b8, LIST, 0)
    p(L + 0x3b90, OVR, .2); p(L + 0x32f0, ENDW, .3)
    return bytes(d)

out, n, seed = sys.argv[1], int(sys.argv[2]) if len(sys.argv) > 2 else 3000, int(sys.argv[3]) if len(sys.argv) > 3 else 1
rng = random.Random(seed)
with open(out, 'wb') as fo:
    fo.write(struct.pack('<I', n))
    for c in range(n):
        d, counter = make(rng), rng.getrandbits(32)
        st.update(log=[], on=rng.getrandbits(1))
        uc.mem_write(D, d); uc.mem_write(END + 0x80c, struct.pack('<I', counter))
        for r, v in ((UC_ARM64_REG_X0, D + L), (UC_ARM64_REG_SP, STK + 0x8000), (UC_ARM64_REG_X30, END)): uc.reg_write(r, v)
        uc.emu_start(START, END, count=100000)
        assert uc.reg_read(UC_ARM64_REG_PC) == END, hex(uc.reg_read(UC_ARM64_REG_PC))
        fo.write(struct.pack('<2I', counter, st['on']) + d + bytes(uc.mem_read(D, SIZE)))
        fo.write(struct.pack('<I', len(st['log'])) + b''.join(struct.pack('<3Q', *e) for e in st['log']))
cover = set(range(START, STOP, 4))
print('coverage: %d / %d' % (len(hits & cover), len(cover)), file=sys.stderr)
miss = sorted(cover - hits)
if miss: print('unreached:', ' '.join(hex(a) for a in miss[:60]), file=sys.stderr)
