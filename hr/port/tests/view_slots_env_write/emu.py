# Runs the engine's view_system_slots_env_write 0x803503c0 (with view_ctx_object_get 0x836211c0 from the image)
# under unicorn on random object graphs and writes the cases with the engine's results for host_libs.cpp. pacibsp / retab
# are patched to nop / ret. Nothing is stubbed: the system texture set G is written to its global g_84ea1ba8.
# Random: the slot table's flags (bit 1 locks), the view byte, the sky's flags word, the counts (0, 1, 2, around the
# view, huge), the timer (±0, NaN, inf, denormals, random), the source's flags, the bf0 flag, the context object (null
# or not, its flag byte), G's words (zero or not).
# Usage (repository root):
#   work/venv/bin/python -I hr/port/tests/view_slots_env_write/emu.py <cases.bin> [n] [seed]
# File: u32 n, then per case: u32 chunk count, chunks (u64 address, u32 length, bytes), u64 params[6] (src, scene,
# ctx, slots, sim, G), u8 table[0x458] (the slot table after the call), u32 crc32 of the data region after the call.
import random, struct, sys, zlib
from unicorn import *
from unicorn.arm64_const import *

IMG = 'work/re/oot/export/image.bin'
B = 0x80000000
img = bytearray(open(IMG, 'rb').read())
for lo, hi in ((0x803503c0, 0x80350608), (0x836211c0, 0x836211d4)):
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w == 0xd503237f: struct.pack_into('<I', img, a - B, 0xd503201f)     # pacibsp -> nop
        if w == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)     # retab -> ret
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
DATA, DSIZE = 0x10000000, 0x20000           # host.cpp maps the same address
STK, STOP = 0x20000000, 0x20100000
uc.mem_map(DATA, DSIZE)
uc.mem_map(STK, 0x100000)
uc.mem_map(STOP, 0x1000)
SP = STK + 0x80000
G_SET = 0x84ea1ba8
TABLE = 0x458

COVER = {0x80350410: 'slot 24', 0x80350430: 'slots 25/12', 0x8035048c: 'sim running', 0x80350570: 'sim stopped',
         0x803504c0: 'slot 16', 0x803504e4: 'bf0 bit', 0x803505b4: 'ctx object', 0x803505f0: 'no ctx object',
         0x803504f4: 'slot 22', 0x80350508: 'slots 14/26', 0x8035054c: 'slot 26'}
hits = dict.fromkeys(COVER, 0)
RANGES = ((0x803503c0, 0x80350608), (0x836211c0, 0x836211d4))
seen = set()
def block(uc, a, size, ud):
    for x in range(a, a + size, 4):
        if any(lo <= x < hi for lo, hi in RANGES): seen.add(x)
uc.hook_add(UC_HOOK_BLOCK, block)
def cover():
    def on(uc, a, sz, ud): hits[a] += 1
    for a in COVER: uc.hook_add(UC_HOOK_CODE, on, begin=a, end=a)

SPECIAL = [0x7fc00000, 0xffc00000, 0x7f800001, 0x7f800000, 0xff800000, 0, 0x80000000, 1, 0x80000001, 0x3f800000,
           0xbf800000, 0x40400000]
def fbits(x): return struct.unpack('<I', struct.pack('<f', x))[0]

class Mem:
    def __init__(self):
        self.chunks, self.top = [], DATA
    def alloc(self, n, align=16):
        self.top = (self.top + align - 1) & ~(align - 1)
        a = self.top
        self.top += n
        assert self.top <= DATA + DSIZE
        return a
    def put(self, a, b):
        b = bytes(b)
        uc.mem_write(a, b)
        self.chunks.append((a, b))
    def new(self, b, align=16):
        a = self.alloc(len(b), align)
        self.put(a, b)
        return a

def rnd(rng, n): return bytes(rng.getrandbits(8) for _ in range(n))
def word(rng): return rng.choice([0, 0, rng.getrandbits(64), 0x10000 + rng.getrandbits(20)])
def count(rng, view): return rng.choice([0, 1, 2, view, view + 1, (view + rng.randint(-2, 2)) & 0xffffffff,
                                         rng.getrandbits(32), 0x80000000])

def case(rng):
    m = Mem()
    view = rng.choice([0, 1, 2, 5, rng.getrandbits(8)])
    # the slot table
    t = bytearray(rnd(rng, TABLE))
    t[8] = view
    t[0xa] = rng.choice([0, 2, rng.getrandbits(8)])
    slots = m.new(t)
    # the scene objects
    bd0_arr = m.new(rnd(rng, 0x10))
    bd0 = m.new(struct.pack('<QIIQ', 0, count(rng, view), 0, bd0_arr))
    n8 = view + 1
    bd8_arr = m.new(rnd(rng, 0x20 * n8))
    bd8 = m.new(struct.pack('<QIIQ', 0, count(rng, view), 0, bd8_arr))
    bf0 = bytearray(rnd(rng, 0x48))
    bf0[0x40] = rng.choice([0, 1, rng.getrandbits(8)])
    struct.pack_into('<Q', bf0, 0x10, word(rng))
    bf0a = m.new(bf0)
    sky = bytearray(0xbc8)
    struct.pack_into('<Q', sky, 0x528, rng.getrandbits(64))
    struct.pack_into('<I', sky, 0xbc0, rng.choice([0, 4, 0x24, 0x44, 0x64, 0x60, rng.getrandbits(32)]))
    skya = m.new(sky)
    scene = bytearray(0xca0)
    struct.pack_into('<QQ', scene, 0xbd0, bd0, bd8)
    struct.pack_into('<Q', scene, 0xbf0, bf0a)
    struct.pack_into('<Q', scene, 0xc98, skya)
    scenea = m.new(scene)
    # the context (+0x2f00 + 0x1f0: O' or 0; O = O' + 0x848, its +0x472 flag)
    ctx = m.alloc(0x2f00 + 0x1f8)
    obj = 0
    if rng.random() < 0.7:
        o = bytearray(0x848 + 0x480)
        o[0x848 + 0x472] = rng.getrandbits(8)
        obj = m.new(o)
    m.put(ctx + 0x2f00 + 0x1f0, struct.pack('<Q', obj))
    # the source
    src = bytearray(rnd(rng, 0x18))
    struct.pack_into('<H', src, 0xa, rng.choice([0, 1, 2, 3, rng.getrandbits(16)]))
    srca = m.new(src)
    # the sim
    sim = bytearray(0x1e8)
    timer = rng.choice([rng.choice(SPECIAL), fbits(rng.uniform(-3, 3)), rng.getrandbits(32), fbits(3.0)])
    struct.pack_into('<IIQ', sim, 0x20, count(rng, view), 0, rng.getrandbits(64))
    struct.pack_into('<I', sim, 0x1e4, timer)
    sima = m.new(sim)
    # G
    g = bytearray(0x48)
    for off in (0x18, 0x20, 0x30, 0x38, 0x40): struct.pack_into('<Q', g, off, word(rng))
    ga = m.new(g)
    uc.mem_write(G_SET, struct.pack('<Q', ga))
    uc.reg_write(UC_ARM64_REG_X0, srca); uc.reg_write(UC_ARM64_REG_X1, scenea); uc.reg_write(UC_ARM64_REG_X2, ctx)
    uc.reg_write(UC_ARM64_REG_X3, slots); uc.reg_write(UC_ARM64_REG_X4, sima)
    uc.reg_write(UC_ARM64_REG_SP, SP); uc.reg_write(UC_ARM64_REG_X30, STOP)
    uc.ctl_flush_tb()
    uc.emu_start(0x803503c0, STOP, count=100000)
    assert uc.reg_read(UC_ARM64_REG_PC) == STOP
    return m, [srca, scenea, ctx, slots, sima, ga], bytes(uc.mem_read(slots, TABLE)), zlib.crc32(bytes(uc.mem_read(DATA, DSIZE)))

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 5000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    cover()
    out.write(struct.pack('<I', n))
    zero = bytes(DSIZE)
    for _ in range(n):
        uc.mem_write(DATA, zero)
        m, params, table, crc = case(rng)
        out.write(struct.pack('<I', len(m.chunks)))
        for a, b in m.chunks: out.write(struct.pack('<QI', a, len(b)) + b)
        out.write(struct.pack('<6Q', *params) + table + struct.pack('<I', crc))
    print('coverage: %d / %d' % (len(seen), sum((hi - lo) // 4 for lo, hi in RANGES)), file=sys.stderr)
    print('blocks: ' + ', '.join('%s %d' % (COVER[a], hits[a]) for a in COVER), file=sys.stderr)

main()
