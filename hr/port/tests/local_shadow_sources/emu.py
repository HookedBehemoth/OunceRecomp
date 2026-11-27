# Runs the engine's local shadow box sources and the pass entry's float sections under unicorn on random / edge
# inputs and writes the cases with the engine's results for host.cpp:
#   sources: light_local_shadow_update's camera terms 0x8049dde0..0x8049de7c (B1, B2), then 0x8049df48..0x8049e174
#            (B16 and the fades / D / intensity / AO fade / min depth with their out-of-line blocks; the getters
#            0x804a07a0 / 0x8049dc90 / 0x8049dc30 are replaced by stubs returning a pointer to the case's words;
#            f_8002b0a0 runs from the image)
#   bounds:  light_caster_list_bounds 0x831e67d0 (no shapes) / 0x831e67f8 (after the AABB vcall) .. 0x831e68cc
#   rect:    pass_local_shadow 0x80256044..0x80256144 (the frame buffer's size words)
#   end:     pass_local_shadow 0x80258f0c..0x8025905c (the scissor / viewport rectangle, all rotation blocks)
# Usage (repository root): work/venv/bin/python -I hr/port/tests/local_shadow_sources/emu.py <cases.bin>
#        [n_sources] [n_bounds] [n_rect] [n_end] [seed]
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

IMG = 'work/re/oot/export/image.bin'
B = 0x80000000
img = bytearray(open(IMG, 'rb').read())
DATA, STK = 0x100000, 0x400000
L, M, ENV, C18, CFG, FOCUS = DATA + 0x1000, DATA + 0x2000, DATA + 0x3000, DATA + 0x3400, DATA + 0x3500, DATA + 0x3600
MODEL, SPHERE, HOLDER = DATA + 0x4000, DATA + 0x4100, DATA + 0x5000
LSIZE, MSIZE, ENVSIZE = 0x900, 0xd00, 0x200
SP = STK + 0x4000
ROT = 0x84e9f6b8             # [g_84cb4c38]: the device rotation word

# the light-shadow config getters: x0 = &CFG[k]; ret
for k, a in enumerate((0x804a07a0, 0x8049dc90, 0x8049dc30)):
    v = CFG + 4 * k
    words = (0xd2800000 | ((v & 0xffff) << 5), 0xf2a00000 | (((v >> 16) & 0xffff) << 5), 0xd65f03c0)
    struct.pack_into('<3I', img, a - B, *words)

uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
for a in (DATA, STK):
    uc.mem_map(a, 0x10000)

SPECIAL = [0x7fc00000, 0xffc00000, 0x7f800001, 0x7f800000, 0xff800000, 0, 0x80000000, 1, 0x80000001,
           0x007fffff, 0x00800000, 0x7f7fffff, 0xff7fffff, 0x3f800000, 0xbf800000, 0x29cccccd, 0x29ccccce,
           0x1f13cd3b, 0x5f800000, 0x60000000, 0x3e99999a, 0x3f000000, 0x3727c5ac]
def fbits(x): return struct.unpack('<I', struct.pack('<f', x))[0]
def rf(rng, scale=100.0, special=0.08):
    r = rng.random()
    if r < special: return rng.choice(SPECIAL)
    if r < special + 0.03: return rng.getrandbits(32)
    if r < special + 0.08: return fbits(rng.choice([-1, 1]) * 2.0 ** rng.uniform(-40, 60))
    if r < special + 0.12: return fbits(float(rng.randint(-4, 4)))
    return fbits(rng.uniform(-scale, scale))
def put(buf, off, bits): struct.pack_into('<I', buf, off, bits & 0xffffffff)
def sreg(n, bits): uc.reg_write(UC_ARM64_REG_S0 + n, bits & 0xffffffff)
def rb(n): return bytearray(rng_g.getrandbits(8) for _ in range(n))

# Coverage of the sources section: the camera terms 0x8049dde0..0x8049de78 and the instructions statically reachable
# from 0x8049df48 before 0x8049e174 (607: the fades, D, the intensity, the AO fade and the min depth with their
# out-of-line blocks, the L+0x5f8 bit 7 / 13 / 24 and M+0xc08 == 1 paths included)
SRC_RUNS = ((0x8049dde0, 0x8049de78), (0x8049df48, 0x8049e170), (0x8049f2a0, 0x8049f45c), (0x8049f50c, 0x8049f5a8),
            (0x8049f5b8, 0x8049f660), (0x8049f710, 0x8049f82c), (0x8049f8b8, 0x8049f8d0), (0x8049f940, 0x8049f980),
            (0x8049f9b0, 0x8049f9e8), (0x8049fa0c, 0x8049fa64), (0x8049fdf4, 0x8049fdf8), (0x8049fea8, 0x8049feb0),
            (0x8049ff68, 0x8049ff7c), (0x804a0068, 0x804a009c), (0x804a0160, 0x804a0190), (0x804a01d4, 0x804a0330),
            (0x804a054c, 0x804a057c))
SRC_RANGE = set(a for lo, hi in SRC_RUNS for a in range(lo, hi + 4, 4))
hits = set()
def block(uc, addr, size, ud):
    for a in range(addr, addr + size, 4):
        if a in SRC_RANGE: hits.add(a)
uc.hook_add(UC_HOOK_BLOCK, block, begin=0x8049dde0, end=0x804a0580)

stopped = []
def run(begin, until, count=20000):
    stopped.clear()
    uc.ctl_flush_tb()
    uc.emu_start(begin, until, count=count)
    pc = uc.reg_read(UC_ARM64_REG_PC)
    assert pc == until, (hex(begin), hex(pc))

def sources(rng, out):
    lb = bytearray(rng.getrandbits(8) for _ in range(LSIZE))
    mb = bytearray(rng.getrandbits(8) for _ in range(MSIZE))
    env = bytearray(rng.getrandbits(8) for _ in range(ENVSIZE))
    sc = rng.choice([1.0, 10.0, 100.0, 1000.0])
    for k in range(3):
        lo, hi = rf(rng, sc), rf(rng, sc)
        a, b = struct.unpack('<2f', struct.pack('<2I', lo, hi))
        if a == a and b == b and a > b and rng.random() < 0.9: lo, hi = hi, lo
        put(lb, 0x650 + 4 * k, lo); put(lb, 0x65c + 4 * k, hi)
        put(lb, 0x6c4 + 4 * k, rf(rng, 5))
        put(lb, 0x6a4 + 4 * k, rf(rng, sc))
        put(lb, 0x698 + 4 * k, rf(rng, 2))
    for k in range(9): put(lb, 0x5fc + 4 * k, rf(rng, 2, 0.05))
    if rng.random() < 0.1:
        for k in (0x600, 0x60c, 0x618): put(lb, k, rng.choice([0, 0x80000000, 0x7f7fffff, 0x7f800000, 1]))
    for off in (0x7b8, 0x7bc, 0x82c, 0x830): put(lb, off, rf(rng, 100))
    fl = rng.getrandbits(32)
    for bit in (7, 11, 12, 13, 14, 17, 24, 30):
        if rng.random() < 0.6: fl = (fl & ~(1 << bit)) | ((rng.random() < 0.4) << bit)
    put(lb, 0x5f8, fl)
    t = rng.choice(list(range(14)) * 3 + [rng.getrandbits(32), -1, 0x7fffffff, 32, 33])
    put(lb, 0x7e8, t)
    mode = rng.choice([0, 1, 1, 2, rng.getrandbits(32)])
    mode0 = mode if rng.random() < 0.8 else rng.choice([0, 1, 2])
    put(mb, 0xc08, mode)
    r = rng.random()
    c34 = (rf(rng, 1) if r < 0.3 else fbits(rng.uniform(0, 1)) if r < 0.75 else
           rng.choice([0, 0x80000000, 0x3e99999a, 0x3e999999, 0x3f000000, 0x3f000001, 0x3f800000, 0x7fc00000]))
    put(mb, 0xc34, c34)
    mb[0xbc8] = rng.choice([0, 1, 1, 1, 3, rng.getrandbits(8)])
    for off in (0xac4, 0xae0, 0xae8): mb[off] = rng.getrandbits(8)
    mb[0xae1] = rng.choice([0, 1, 1, rng.getrandbits(8)])
    put(mb, 0xae4, rf(rng, 1)); put(mb, 0xaec, rf(rng, 100)); put(mb, 0xaf0, rf(rng, 100))
    for k in range(3): put(mb, 0xac8 + 4 * k, rf(rng, 2))
    struct.pack_into('<Q', mb, 0xc50, ENV); struct.pack_into('<Q', mb, 0xc18, C18)
    struct.pack_into('<Q', mb, 0xab0, DATA + 0x8000); put(mb, 0xaa8, 1)
    for k in range(3): put(env, 0x198 + 4 * k, rf(rng, 2))
    r = rng.random()
    put(env, 0x178, rf(rng, 2) if r < 0.6 else fbits(rng.uniform(0, 1)))
    cfg = [rf(rng, 100), rf(rng, 100), rf(rng, 2)]
    if rng.random() < 0.7:     # start < end mostly
        a, b = struct.unpack('<2f', struct.pack('<2I', cfg[0], cfg[1]))
        if a == a and b == b and a > b: cfg[0], cfg[1] = cfg[1], cfg[0]
    focus = [rf(rng, sc) for _ in range(3)]
    mat = [rf(rng, 2, 0.03) for _ in range(12)]
    if rng.random() < 0.1: mat = [rf(rng, 1e3, 0.1) for _ in range(12)]
    if rng.random() < 0.03:    # the eye at the origin and the sphere on it: the AO fade's zero vector (B391)
        mat = [rf(rng, 2, 0.03) if k % 4 != 3 else 0 for k in range(12)]
        for k in range(3): put(lb, 0x6a4 + 4 * k, rng.choice([0, 0x80000000, 1]))
    s1arg = rf(rng, 2)
    uc.mem_write(L, bytes(lb)); uc.mem_write(M, bytes(mb)); uc.mem_write(ENV, bytes(env))
    uc.mem_write(C18 + 0x150, struct.pack('<Q', CFG + 0x40))
    uc.mem_write(CFG, struct.pack('<3I', *cfg))
    uc.mem_write(FOCUS, struct.pack('<3I', *focus))
    stk = bytearray(rng.getrandbits(8) for _ in range(0x200))
    struct.pack_into('<Q', stk, 0x20, FOCUS); put(stk, 0x50, mode0); put(stk, 0xe0, s1arg)
    m = lambda r_, c: mat[4 * r_ + c]
    put(stk, 0xdc, m(0, 0)); put(stk, 0xa0, m(1, 0)); put(stk, 0xc0, m(2, 0)); put(stk, 0xb0, m(2, 1))
    uc.mem_write(SP, bytes(stk))
    uc.reg_write(UC_ARM64_REG_SP, SP); uc.reg_write(UC_ARM64_REG_X20, M)
    for n, v in ((15, m(0, 1)), (12, m(0, 2)), (11, m(0, 3)), (13, m(1, 1)), (10, m(1, 2)), (9, m(1, 3)),
                 (8, m(2, 2)), (14, m(2, 3))):
        sreg(n, v)
    run(0x8049dde0, 0x8049de7c)
    uc.reg_write(UC_ARM64_REG_X27, L)
    for n, off in ((0, 0x650), (1, 0x65c), (2, 0x654), (3, 0x660), (4, 0x658), (5, 0x664)):
        sreg(n, struct.unpack_from('<I', lb, off)[0])
    run(0x8049df48, 0x8049e174)
    out.write(bytes(lb)); out.write(bytes(mb)); out.write(bytes(env))
    out.write(struct.pack('<3I3I12III', *cfg, *focus, *mat, mode0 & 0xffffffff, s1arg))
    out.write(bytes(uc.mem_read(L, LSIZE)))

def bounds(rng, out):
    lb = bytearray(rng.getrandbits(8) for _ in range(LSIZE))
    for k in range(6): put(lb, 0x650 + 4 * k, rf(rng, 100, 0.12))
    if rng.random() < 0.2:
        for k in range(3): put(lb, 0x650 + 4 * k, 0x7f7fffff); put(lb, 0x65c + 4 * k, 0xff7fffff)
    sc = rng.choice([0.01, 1.0, 100.0])
    box = [rf(rng, 100) for _ in range(6)]
    if rng.random() < 0.15: box[4] = box[1]                   # a flat box in y
    if rng.random() < 0.1: box[4] = fbits(struct.unpack('<f', struct.pack('<I', box[1]))[0] + 5e-6)
    sph = [rf(rng, 100) for _ in range(3)] + [rf(rng, sc * 50)]
    count = rng.choice([0, 1, 2, 0xffff])
    uc.mem_write(L, bytes(lb))
    uc.mem_write(MODEL, bytes(0x100)); uc.mem_write(MODEL + 0x60, struct.pack('<Q', SPHERE))
    uc.mem_write(MODEL + 0x24, struct.pack('<H', count))
    uc.mem_write(SPHERE, struct.pack('<4I', *sph))
    uc.mem_write(SP + 0x18, struct.pack('<6I', *box))
    uc.reg_write(UC_ARM64_REG_SP, SP); uc.reg_write(UC_ARM64_REG_X21, MODEL); uc.reg_write(UC_ARM64_REG_X20, L)
    sreg(8, 0x3727c5ac); sreg(9, 0x3dcccccd); uc.reg_write(UC_ARM64_REG_D10, 0)
    if count == 0:
        run(0x831e67d0, 0x831e68cc)
    else:
        # after the vcall: the ldp from sp+0x18..
        for n, off in ((3, 0x28), (1, 0x2c), (4, 0x18), (2, 0x1c), (0, 0x20), (5, 0x24)):
            sreg(n, box[(off - 0x18) // 4])
        run(0x831e6804, 0x831e68cc)
    out.write(bytes(lb)); out.write(struct.pack('<6I4IH', *box, *sph, count))
    out.write(bytes(uc.mem_read(L, LSIZE)))

def rect(rng, out):
    w, h = rng.choice([0, 1, 2, 1280, 720, 0xffff, rng.getrandbits(16)]), rng.choice([0, 1, 3, 720, rng.getrandbits(16)])
    kind = rng.choice([0, 1, 2, 3, 3, 4, rng.getrandbits(16)])
    mip = rng.choice([0, 0, 1, 2, 5, 15, 16, 31, 32, 33, 40, 0xff, rng.getrandbits(8)])
    stk = bytearray(0x500)
    struct.pack_into('<HH', stk, 0x448, w, h); struct.pack_into('<H', stk, 0x452, kind); stk[0x4de] = mip
    uc.mem_write(SP, bytes(stk))
    uc.reg_write(UC_ARM64_REG_SP, SP); uc.reg_write(UC_ARM64_REG_X22, SP + 0x198)
    run(0x80256044, 0x80256144)
    out.write(struct.pack('<HHHB', w, h, kind, mip)); out.write(bytes(uc.mem_read(SP + 0x298, 0x18)))

def end(rng, out):
    r = rng.random()
    if r < 0.5:
        W, H = fbits(float(rng.randint(1, 2048))), fbits(float(rng.randint(1, 2048)))
        vp = [0, 0, W, H] if rng.random() < 0.5 else [fbits(rng.uniform(-10, 100)) for _ in range(4)]
    else:
        W, H = rf(rng, 2000, 0.2), rf(rng, 2000, 0.2)
        vp = [rf(rng, 2000, 0.2) for _ in range(4)]
    rot = rng.choice([0, 1, 2, 3, 4, 5, 0, 1, 2, 6, -1, 0x7fffffff, rng.getrandbits(32)])
    stk = bytearray(0x300)
    struct.pack_into('<6I', stk, 0x298, W, H, *vp)
    struct.pack_into('<Q', stk, 0x190, HOLDER)
    uc.mem_write(SP, bytes(stk))
    uc.mem_write(ROT, struct.pack('<I', rot & 0xffffffff))
    uc.mem_write(HOLDER + 0xd8, struct.pack('<Q', 0x1234))
    uc.reg_write(UC_ARM64_REG_SP, SP); uc.reg_write(UC_ARM64_REG_X27, HOLDER)
    run(0x80258f0c, 0x8025905c)
    res = [uc.reg_read(UC_ARM64_REG_X1 + k) & 0xffffffff for k in range(4)]
    out.write(struct.pack('<6Ii4I', W, H, *vp, struct.unpack('<i', struct.pack('<I', rot & 0xffffffff))[0], *res))

def main():
    global rng_g
    out = open(sys.argv[1], 'wb')
    n = [int(sys.argv[k]) if len(sys.argv) > k else d for k, d in ((2, 20000), (3, 20000), (4, 5000), (5, 20000))]
    rng = random.Random(int(sys.argv[6]) if len(sys.argv) > 6 else 1)
    rng_g = rng
    out.write(struct.pack('<4I', *n))
    for fn, cnt in zip((sources, bounds, rect, end), n):
        for _ in range(cnt): fn(rng, out)
    out.close()
    miss = sorted(SRC_RANGE - hits)
    print('coverage: %d / %d' % (len(SRC_RANGE & hits), len(SRC_RANGE)), file=sys.stderr)
    print('unreached: ' + (' '.join('%x' % a for a in miss) or 'none'), file=sys.stderr)
    # mutations in the sources section (the bit 7 / 13 / 24 and M+0xc08 == 1 paths first): caught when the first 400
    # sources cases' results differ from the unmutated engine's
    import io
    def sources_bytes():
        global rng_g
        r = random.Random(12345); rng_g = r; b = io.BytesIO()
        for _ in range(400):
            try: sources(r, b)
            except (UcError, AssertionError): b.write(b'fault')
        return b.getvalue()
    ref = sources_bytes()
    muts = [(0x8049e128, 1 << 19), (0x8049e150, 1 << 19), (0x8049e13c, 1 << 19), (0x8049e144, 1 << 10),
            (0x8049e158, 1 << 10), (0x8049e0c0, 1 << 10), (0x8049f510, 1 << 19), (0x8049f5c4, 1 << 19),
            (0x8049e0f4, 1 << 19), (0x8049e120, 1 << 19)]
    caught = 0
    for addr, mask in muts:
        w = struct.unpack_from('<I', img, addr - B)[0]
        uc.mem_write(addr, struct.pack('<I', w ^ mask))
        if sources_bytes() != ref: caught += 1
        else: print('mutation not caught: %x' % addr, file=sys.stderr)
        uc.mem_write(addr, struct.pack('<I', w))
    print('mutations: %d / %d' % (caught, len(muts)), file=sys.stderr)

main()
