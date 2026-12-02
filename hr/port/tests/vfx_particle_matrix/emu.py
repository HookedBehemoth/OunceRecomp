# Runs the engine's per-particle matrix f_81291390 (libs: nn::vfx::ParticleRenderer::CalcParticleMatrix,
# vfx_ParticleMatrix.cpp) under unicorn on random / edge inputs and writes the cases with the engine's matrix (q0..q3)
# for host_libs.cpp. The image's code runs with pacibsp / retab patched to nop / ret; its callees (the emitter's scale
# getter f_8003d210, vfx_emitter_rotation, vfx_emitter_translation, the attribute row getters f_812627d0 /
# f_812627f0 / f_81262810) and the constant tables it reads through g_84cad728 (the identity), g_84ca2be8 /
# g_84ca2bf0 (the sine / cosine polynomials) run / are read from the image.
# Follow types: 0 (the emitter's matrix: scale, rotation in degrees, translation in the set's matrix), 1 (the rows the
# particle kept), 2 (the kept axes at the emitter's position), others (the identity).
# Classes: 0 plain (angles within +-720 degrees, moderate values), 1 large angles (to +-36000 degrees: the engine
# reduces the angle with a fused multiply-add, libs with a separate one, so the reduced angle differs by up to an ulp
# of the angle), 2 specials (NaN, inf, huge, denormal inputs: degenerate).
# Usage (repository root):
#   work/venv/bin/python -I hr/port/tests/vfx_particle_matrix/emu.py <cases.bin> [n] [seed]
# File: u32 case count; per case: u32 chunk count, chunks (u64 address, u32 length, bytes) of the data region (zero
# elsewhere), u64 params[3] (renderer, render info, particle), u32 class, u32 follow type, u32 words[16] (the
# matrix's columns as q0..q3).
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

IMG = 'work/re/oot/export/image.bin'
B = 0x80000000
FN = 0x81291390
img = bytearray(open(IMG, 'rb').read())
COVER = [(0x81291390, 0x812917d4)]
for lo, hi in ((0x81291390, 0x812917d4), (0x8003d210, 0x8003d220), (0x8003d240, 0x8003d274),
               (0x8003c3e0, 0x8003c414), (0x812627d0, 0x81262828)):
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w in (0xd503237f, 0xd50323ff): struct.pack_into('<I', img, a - B, 0xd503201f)   # pacibsp / autibsp
        if w == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)                  # retab -> ret
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
DATA, DSIZE = 0x10000000, 0x200000          # host_libs.cpp maps the same addresses
STK, STOP = 0x20000000, 0x20100000
uc.mem_map(DATA, DSIZE)
uc.mem_map(STK, 0x100000)
uc.mem_map(STOP, 0x1000)
SP = STK + 0x80000

SPECIAL = [0x7fc00000, 0xffc00000, 0x7f800000, 0xff800000, 0, 0x80000000, 1, 0x80000001, 0x007fffff, 0x00800000,
           0x7f7fffff, 0xff7fffff, 0x4b000000, 0x5f000000]
def fbits(x): return struct.unpack('<I', struct.pack('<f', x))[0]

class Mem:
    """The data region: a bump allocator; every chunk goes to unicorn and into the case."""
    def __init__(self):
        self.chunks, self.top = [], DATA
    def alloc(self, n, align=16):
        self.top = (self.top + align - 1) & ~(align - 1)
        a = self.top
        self.top += n
        assert self.top <= DATA + DSIZE
        return a
    def new(self, b, align=16):
        b = bytes(b)
        a = self.alloc(len(b), align)
        uc.mem_write(a, b)
        self.chunks.append((a, b))
        return a

covered = set()
def on_block(uc, a, sz, ud): covered.add((a, sz))
uc.hook_add(UC_HOOK_BLOCK, on_block, begin=FN, end=0x812917d4)

def run(regs):
    for i, v in enumerate(regs): uc.reg_write([UC_ARM64_REG_X0, UC_ARM64_REG_X1, UC_ARM64_REG_X2][i], v)
    uc.reg_write(UC_ARM64_REG_SP, SP)
    uc.reg_write(UC_ARM64_REG_X30, STOP)
    uc.ctl_flush_tb()
    uc.emu_start(FN, STOP, count=100000)
    assert uc.reg_read(UC_ARM64_REG_PC) == STOP, hex(uc.reg_read(UC_ARM64_REG_PC))
    words = []
    for r in (UC_ARM64_REG_Q0, UC_ARM64_REG_Q1, UC_ARM64_REG_Q2, UC_ARM64_REG_Q3):
        v = uc.reg_read(r)
        words += [(v >> (32 * k)) & 0xffffffff for k in range(4)]
    return words

def make_case(rng, m):
    r = rng.random()
    cls = 0 if r < 0.75 else 1 if r < 0.85 else 2
    r = rng.random()
    follow = 0 if r < 0.45 else 1 if r < 0.65 else 2 if r < 0.85 else rng.choice([3, 4, -1, 0x7fffffff, -0x80000000, 100])
    exact = cls == 0 and rng.random() < 0.15        # small integers / quarter turns: every product exact
    def val(lo, hi):
        if cls == 2 and rng.random() < 0.25: return rng.choice(SPECIAL)
        if exact: return fbits(float(rng.randint(-4, 4)) * rng.choice([1.0, 0.5]))
        return fbits(rng.uniform(lo, hi))
    def angle():
        if cls == 2 and rng.random() < 0.25: return rng.choice(SPECIAL)
        if exact: return fbits(float(rng.choice([0, 90, 180, 270, -90, -180, 360, 45, 30])))
        if cls == 1: return fbits(rng.uniform(-36000, 36000))
        r = rng.random()
        if r < 0.1: return fbits(rng.choice([90.0, 180.0, -90.0, -180.0, 270.0, 0.0, 360.0, 540.0, -540.0, 450.0]))
        return fbits(rng.uniform(-720, 720))
    def vec(f, *a): return struct.pack('<3I', *[f(*a) for _ in range(3)])

    # the emitter: 0xc00 random bytes, then the fields CalcParticleMatrix reads
    em = bytearray(rng.randbytes(0xc00))
    scale = m.new(vec(val, -5, 5))
    rot = m.new(vec(angle))
    rot_range = m.new(vec(angle) if cls != 0 or rng.random() < 0.5 else bytes(12))
    trans = m.new(vec(val, -100, 100))
    trans_range = m.new(vec(val, -50, 50))
    struct.pack_into('<Q', em, 0x530, scale)
    struct.pack_into('<QQ', em, 0x538, rot, rot_range)
    em[0x548:0x554] = struct.pack('<3I', *[fbits(rng.uniform(-1, 1)) if not exact else fbits(rng.choice([-1.0, 0.0, 1.0]))
                                           for _ in range(3)])
    struct.pack_into('<QQ', em, 0x558, trans, trans_range)
    em[0x568:0x574] = struct.pack('<3I', *[fbits(rng.uniform(-1, 1)) if not exact else fbits(rng.choice([-1.0, 0.0, 1.0]))
                                           for _ in range(3)])

    # the particle records: rows of 16 bytes at offsets in the record (the row getters' +0x08), the record stride
    stride = rng.choice([0x30, 0x40, 0x50, 0x60, 0x80, 0x100])
    offs = [rng.randrange(0, stride - 15, 4) for _ in range(3)]
    cap = rng.randint(1, 40)
    particle = rng.randrange(cap)
    pre = 0
    if rng.random() < 0.05: pre = rng.randint(1, 4); particle = -rng.randint(1, pre)   # (a negative index, sign-extended)
    recs = bytearray(rng.randbytes(stride * (cap + pre)))
    base = stride * (pre + particle)
    for o in offs:
        recs[base + o:base + o + 16] = struct.pack('<4I', *[val(-3, 3) for _ in range(4)])
    recs_a = m.new(recs)
    data = recs_a + stride * pre
    for k, o in enumerate(offs):
        struct.pack_into('<QQIi', em, 0x818 + 0x18 * k, rng.getrandbits(64), o, rng.getrandbits(32),
                         rng.choice([0, 0, 3, 1, -1]))
    attrs = struct.pack('<QQQ', data, rng.getrandbits(64), stride) + rng.randbytes(0x78)
    em_a = m.new(em)
    # (the render info's attribute buffer: the emitter's own +0x1f8, or one apart)
    if rng.random() < 0.7:
        uc.mem_write(em_a + 0x1f8, attrs)
        m.chunks.append((em_a + 0x1f8, attrs))
        attrs_a = em_a + 0x1f8
    else:
        attrs_a = m.new(attrs)

    # the set: its matrix's columns (+0x70..+0xb0; w lanes random)
    eset = bytearray(rng.randbytes(0x388))
    for c in range(4):
        lo, hi = (-2, 2) if c < 3 else (-500, 500)
        eset[0x70 + 16 * c:0x80 + 16 * c] = struct.pack('<4I', val(lo, hi), val(lo, hi), val(lo, hi),
                                                        rng.getrandbits(32))
    eset_a = m.new(eset)

    follow_a = m.new(struct.pack('<i', follow) + rng.randbytes(12))
    ren = bytearray(rng.randbytes(0x220))
    struct.pack_into('<Q', ren, 0x200, follow_a)
    ren_a = m.new(ren)
    info = bytearray(rng.randbytes(0xd0))
    struct.pack_into('<QQQ', info, 0x40, eset_a, em_a, attrs_a)
    info_a = m.new(info)
    params = [ren_a, info_a, particle & 0xffffffffffffffff]
    words = run([ren_a, info_a, particle & 0xffffffff])
    return params, cls, follow, words

def main():
    path = sys.argv[1]
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 3000
    seed = int(sys.argv[3]) if len(sys.argv) > 3 else 1
    rng = random.Random(seed)
    f = open(path, 'wb')
    f.write(struct.pack('<I', n))
    classes = [0, 0, 0]
    for _ in range(n):
        m = Mem()
        uc.mem_write(DATA, bytes(DSIZE))
        params, cls, follow, words = make_case(rng, m)
        classes[cls] += 1
        f.write(struct.pack('<I', len(m.chunks)))
        for a, b in m.chunks: f.write(struct.pack('<QI', a, len(b)) + b)
        f.write(struct.pack('<3Q', *params))
        f.write(struct.pack('<II', cls, follow & 0xffffffff))
        f.write(struct.pack('<16I', *words))
    f.close()
    ins = set()
    for a, sz in covered:
        for p in range(a, a + sz, 4): ins.add(p)
    total = set(p for lo, hi in COVER for p in range(lo, hi, 4))
    reached = ins & total
    miss = sorted(total - reached)
    print('classes: %d plain, %d large angles, %d specials' % tuple(classes), file=sys.stderr)
    print('coverage: %d / %d' % (len(reached), len(total)), file=sys.stderr)
    print('unreached: ' + ' '.join('%x' % a for a in miss[:40]), file=sys.stderr)

main()
