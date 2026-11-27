# Runs the pass setup under unicorn and writes the cases for host.cpp:
#   kind 0: render_pass_desc_init 0x80554440 (L, E, i), whole (with its key builders), i in 0..0x22;
#   kind 1: f_80553cd0 0x80553cd0 (L, E), whole (its render_pass_desc_init calls run in the engine).
# Hooks: f_83613830 (E, 0x13) is patched to ret and returns the case's word at OUT+0x20 (x0), counting its calls
# (OUT+0x24, its last x1 at +0x28, x0 at +0x30); the listener's vfunc +0x48 is a stub at LSTUB counting its calls
# (OUT+0x38, w1 at +0x3c, x2 at +0x40, x3 at +0x48). w[g_84e9f6b8] is the case's (written into the image).
# Memory: one arena at A0 (regions below) filled per case from splitmix64 (seed), then the fields patched; the stack
# is the arena's last region (its bytes at the key's frame are render_pass_desc_init's residue).
# Inputs: every gate of f_80553cd0 either way, queue sets / config entries / shading records / shadows clamped by
# counts 0..2 (slots 0..3, 0xff), the probe set's lists (entry counts 0..6, first / last -3..8), the job list's
# counters and limits as in pass_jobs, rectangles and scales with special floats, channel slots 0..9 (outside: not
# modelled), the reflection format index 0..4 (the table's words in the image).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/pass_setup/emu.py <cases.bin> [n] [seed]
# File: u32 n, u32 regions, per region (in the order of REG) u64 base, u32 size; per case: u32 kind, u32 index, u64 seed, u32 a0 word; u32 n patches (u32 offset, u32 length, bytes);
# u32 n changes (u32 offset, u8 value: the engine's bytes outside the stack that differ from the patched fill).
import random, struct, sys
import numpy as np
from unicorn import *
from unicorn.arm64_const import *

B = 0x80000000
RPDI, RPDI_END = 0x80554440, 0x80555990
F553, F553_END = 0x80553cd0, 0x80554438
VFX = 0x83613830
G_A0 = 0x84e9f6b8
A0 = 0x10000000
END = 0x30000000
LSTUB = END + 0x100

REG = {}
_top = [0]
def region(name, size):
    REG[name] = (A0 + _top[0], size)
    _top[0] = (_top[0] + size + 0xff) & ~0xff
region('L', 0x3c90)
region('E', 0x5548)
region('shadows', 2 * 0x15d0)
region('ssettings', 0x1a00)
region('settings', 0x1590)
region('deferred', 0x1190)
region('psettings', 0x570)
region('views', 2 * 0x830)
region('config', 0x48)
region('entries', 2 * 0x53d8)
region('formats', 2 * 0x15c0)
region('channels', 4 * 0xc8)
region('shading', 0x20)
region('records', 2 * 0xec8)
region('reflection', 0x338)
region('tone', 0x10)
region('probes', 0xf18)
region('pentries', 6 * 0x1c0)
region('pkeys', 6 * 0xc0)
region('plist', 16 * 4)
region('jobs', 24 * 0x28)
region('pointers', 26 * 8)
region('out', 0x60)
region('listener', 0x60)
STACK_SIZE = 0x2000
region('stack', STACK_SIZE)
SIZE = _top[0]
STACK = REG['stack'][0]
SP0 = STACK + STACK_SIZE - 0x100

img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
struct.pack_into('<I', img, VFX - B, 0xd65f03c0)
# pointer authentication off: pacibsp / autibsp -> nop, retab -> ret (code words only; the words do not occur as data
# on these paths)
_w = np.frombuffer(bytes(img[:len(img) & ~3]), '<u4').copy()
_w[(_w == 0xd503237f) | (_w == 0xd50323ff)] = 0xd503201f
_w[_w == 0xd65f0fff] = 0xd65f03c0
img[:len(img) & ~3] = _w.tobytes()
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
uc.mem_map(A0, (SIZE + 0xfff) & ~0xfff)
uc.mem_map(END, 0x1000)
uc.mem_write(LSTUB, struct.pack('<I', 0xd65f03c0))
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
OUT = REG['out'][0]

def rd(fmt, a): return struct.unpack('<' + fmt, bytes(uc.mem_read(a, struct.calcsize('<' + fmt))))
def wr(fmt, a, *v): uc.mem_write(a, struct.pack('<' + fmt, *v))

def vfx(uc, addr, size, ud):
    x0, x1 = uc.reg_read(UC_ARM64_REG_X0), uc.reg_read(UC_ARM64_REG_X1)
    (ret,) = rd('I', OUT + 0x20)
    (n,) = rd('I', OUT + 0x24)
    wr('II', OUT + 0x24, n + 1, x1 & 0xffffffff)
    wr('Q', OUT + 0x30, x0)
    uc.reg_write(UC_ARM64_REG_X0, ret)
uc.hook_add(UC_HOOK_CODE, vfx, begin=VFX, end=VFX)

def listener(uc, addr, size, ud):
    (n,) = rd('I', OUT + 0x38)
    wr('IIQQ', OUT + 0x38, n + 1, uc.reg_read(UC_ARM64_REG_X1) & 0xffffffff, uc.reg_read(UC_ARM64_REG_X2),
       uc.reg_read(UC_ARM64_REG_X3))
uc.hook_add(UC_HOOK_CODE, listener, begin=LSTUB, end=LSTUB)

RANGES = [(RPDI, RPDI_END), (F553, F553_END)]
RANGE = set()
for lo, hi in RANGES: RANGE.update(range(lo, hi, 4))
hits = set()
def block(uc, addr, size, ud):
    for a in range(addr, addr + size, 4):
        if a in RANGE: hits.add(a)
for lo, hi in RANGES: uc.hook_add(UC_HOOK_BLOCK, block, begin=lo, end=hi - 1)

M64 = np.uint64(0xffffffffffffffff)
def fill(seed):
    with np.errstate(over='ignore'):
        n = (SIZE + 7) // 8
        z = np.uint64(seed) + (np.arange(1, n + 1, dtype=np.uint64) * np.uint64(0x9e3779b97f4a7c15))
        z = (z ^ (z >> np.uint64(30))) * np.uint64(0xbf58476d1ce4e5b9)
        z = (z ^ (z >> np.uint64(27))) * np.uint64(0x94d049bb133111eb)
        z = z ^ (z >> np.uint64(31))
    return bytearray(z.astype('<u8').tobytes()[:SIZE])

def fbits(x): return struct.unpack('<I', struct.pack('<f', x))[0]
def fspecial(rng):
    return rng.choice([0x00000000, 0x80000000, 0x7f800000, 0xff800000, 0x7fc00000, 0xffc00000,
                       0x7fc00000 | rng.getrandbits(22), 0x7f800000 | (1 + rng.getrandbits(22)),
                       rng.getrandbits(23), 0x80000000 | rng.getrandbits(23), 0x7f7fffff, 0xff7fffff,
                       0x4f800000, 0x4f7fffff, 0xbf800000, rng.getrandbits(32)])
def fval(rng, lo, hi):
    return fspecial(rng) if rng.random() < 0.1 else fbits(rng.uniform(lo, hi))

def case(rng, kind):
    P = []
    def put(name, off, data):
        P.append((REG[name][0] - A0 + off, bytes(data)))
    def u8(n, o, v): put(n, o, [v & 0xff])
    def u16(n, o, v): put(n, o, struct.pack('<H', v & 0xffff))
    def u32(n, o, v): put(n, o, struct.pack('<I', v & 0xffffffff))
    def u64(n, o, v): put(n, o, struct.pack('<Q', v & 0xffffffffffffffff))
    def ptr(n, o, to, p_null=0.0, off=0):
        u64(n, o, 0 if rng.random() < p_null else REG[to][0] + off)
    def opt(): return rng.choice([0, 1, 1, 1, 2])
    def bit(p=0.5): return 1 if rng.random() < p else 0
    # L
    for i in range(0x23):
        u8('L', 0x140 + i, rng.choice([3, 3, 3, 1, 2, 0, rng.getrandbits(8)]))
    ptr('L', 0x168, 'settings')
    ptr('L', 0x1b60, 'deferred')
    ptr('L', 0x1b70, 'config')
    ptr('L', 0x2050, 'tone')
    u8('L', 0x27c0, opt())
    u32('L', 0x29f8, fval(rng, -1, 2))
    u64('L', 0x2ed0, 0 if rng.random() < 0.4 else rng.getrandbits(64))
    ptr('L', 0x2ed8, 'shading', 0.3)
    u8('L', 0x2ee1, rng.getrandbits(8) if rng.random() < 0.3 else 0)
    u32('L', 0x2ee8, rng.choice([-1, 0, 1, 1, 2]))
    u8('L', 0x2ef9, rng.getrandbits(8) if rng.random() < 0.4 else 0)
    ptr('L', 0x2f08, 'psettings')
    ptr('L', 0x30f0, 'probes', 0.3)
    ptr('L', 0x30f8, 'reflection', 0.3)
    u32('L', 0x3b24, rng.getrandbits(32))
    ptr('L', 0x3b60, 'listener', 0.3)
    # the shadow module A = L+0xae0
    ptr('L', 0xae8, 'ssettings')
    u16('L', 0xd14, rng.getrandbits(16))
    u32('L', 0xd58, rng.choice([0, 1, 2, 2]))
    ptr('L', 0xd60, 'shadows')
    u32('L', 0xe40, rng.getrandbits(32) | (0xf if rng.random() < 0.6 else 0))
    u8('L', 0xe50, rng.getrandbits(8))
    u8('L', 0xe51, rng.choice([-1, 0, 1, 2, 5]))
    u8('L', 0xe52, rng.choice([-1, 0, 1, 2, 3]))
    u32('L', 0x18e8, rng.getrandbits(32))
    u32('L', 0x18f4, rng.choice([0, 1, 512, 2048, -1, -300, rng.getrandbits(32)]))
    u8('L', 0x190c, rng.getrandbits(8))
    # the queue sets and the job list
    u32('L', 0x3278, rng.choice([0, 1, 2, 2]))
    ptr('L', 0x3280, 'views')
    u8('L', 0x3b15, rng.getrandbits(8) | (0x40 if rng.random() < 0.7 else 0))
    u8('L', 0x3b19, rng.getrandbits(8) | (2 if rng.random() < 0.8 else 0))
    u64('L', 0x3c08, 0 if rng.random() < 0.1 else rng.getrandbits(64))
    u32('L', 0x3c10, rng.choice([0, 1, 3, 8, 24, 24]))
    ptr('L', 0x3c18, 'jobs')
    u32('L', 0x3c20, rng.choice([0, 0, 1, 2, 5, 9, 30]))
    u32('L', 0x3c28, rng.choice([-2, -1, 0, 0, 1, 2, 4, 6]))
    u32('L', 0x3c2c, rng.choice([-1, 0, 3, 24, 24]))
    ptr('L', 0x3c30, 'pointers', off=16)
    u32('L', 0x3c38, rng.choice([0, 1, 1, 3, 10, 0xffffffff]))
    u32('L', 0x3c3c, rng.choice([-1, 0, 1, 3, 8, 8]))
    for s in range(2):
        for q in range(6):
            b = 0x830 * s + 0x1d8 + 0x100 * q
            req = rng.getrandbits(32) if rng.random() < 0.3 else 0xffffffff
            u32('views', b + 0x10, req)
            u32('views', b + 0x14, rng.getrandbits(32) if rng.random() < 0.8 else 0)
            u32('views', b + 0x1c, rng.getrandbits(32))
            u32('views', b + 0x2c, rng.choice([0, 1, 2, 5, 17, -3, 100, rng.getrandbits(31)]))
    # E
    u8('E', 8, rng.choice([0, 0, 1, 1, 2, 3, 0xff]))
    u32('E', 0x54d8, rng.getrandbits(32))
    u16('E', 0x54dc, rng.getrandbits(16))
    u8('E', 0x54df, rng.choice([-1, 0, 1, 1, 2, 100]))
    u8('E', 0x5228, rng.getrandbits(8))
    # the shadows
    for i in range(2):
        b = 0x15d0 * i
        u32('shadows', b + 0x250, rng.choice([-1, 0, 1, 2, 3, 4, 4, 6, 0x22]))
        u32('shadows', b + 0x408, rng.choice([0, 1, 1024, 2048, -5, rng.getrandbits(32)]))
        u32('shadows', b + 0x428, rng.choice([0, 1, 1024, 2048, -5, rng.getrandbits(32)]))
        u8('shadows', b + 0x488, rng.choice([0, 1, rng.getrandbits(8)]))
    u8('ssettings', 0xa40, rng.choice([1, 1, 1, 0, 2]))
    u8('ssettings', 0x4e0, rng.choice([1, 1, 1, 0, 2]))
    u8('ssettings', 0x19f8, rng.getrandbits(8) if rng.random() < 0.3 else 0)
    u8('ssettings', 0x520, opt())
    # the settings
    for o in (0x5a0, 0x720, 0x760, 0x780, 0x7c0, 0x7e0, 0x800):
        u8('settings', o, rng.choice([0, 1, 1, 1, 2]) if o != 0x5a0 else rng.getrandbits(8))
    u8('settings', 0x1588, rng.choice([0, 0, 1, 0x80]))
    for o in (0x580, 0x5c0, 0x6e0, 0x700, 0x740, 0x9a0, 0x9c0):
        u8('deferred', o, opt() if o not in (0x5c0, 0x700) else rng.getrandbits(8))
    u8('deferred', 0x1188, rng.getrandbits(8))
    u8('psettings', 0x540, opt())
    u8('psettings', 0x560, opt())
    u8('tone', 0, opt())
    u32('tone', 4, rng.getrandbits(32))
    # the pass configuration
    u32('config', 8, rng.choice([0, 1, 2, 2]))
    ptr('config', 0x10, 'entries')
    u32('config', 0x18, rng.getrandbits(32))
    for o in (0x20, 0x24, 0x30, 0x3c, 0x44):
        u32('config', o, rng.getrandbits(32))
    for i in range(2):
        b = 0x53d8 * i
        u32('entries', b, rng.getrandbits(32))
        u8('entries', b + 6, rng.getrandbits(8))
        for o in (0x50, 0x3a10, 0x3eb0, 0x4350):
            for j in range(4):
                u32('entries', b + o + 4 * j, fval(rng, -100, 2000))
        for j in range(9):
            for o in (0x60, 0x3a20):
                if rng.random() < 0.5: u64('entries', b + o + 8 * j, 0)
                else: ptr('entries', b + o + 8 * j, 'channels', off=0xc8 * rng.randrange(4))
        ptr('entries', b + 0x5338, 'formats', off=0x15c0 * rng.randrange(2))
    for i in range(4):
        u8('channels', 0xc8 * i + 0xc0, rng.getrandbits(8))
    for i in range(2):
        b = 0x15c0 * i
        u32('formats', b + 0x510, rng.getrandbits(5) if rng.random() < 0.7 else rng.getrandbits(32) & ~0x1f)
        u32('formats', b + 0xaa8, rng.getrandbits(32) if rng.random() < 0.5 else 0)
        for o in (0xc60, 0xd88, 0xeb0, 0xfd8, 0x1100):
            u8('formats', b + o, rng.randrange(10))
    # the shading set, the reflection, the probes
    u8('shading', 8, rng.getrandbits(8))
    u32('shading', 0x10, rng.choice([0, 1, 2]))
    ptr('shading', 0x18, 'records')
    u32('reflection', 0x2e8, rng.randrange(5))
    u32('reflection', 0x330, fval(rng, -2, 2))
    u32('reflection', 0x334, fval(rng, -2, 2))
    for q in range(2):
        b = 0x48 + 0x100 * q
        u32('probes', b + 0x10, rng.getrandbits(32) if rng.random() < 0.3 else 0xffffffff)
        u32('probes', b + 0x2c, rng.choice([0, 1, 2, 5, 17, -3, 100]))
    u32('probes', 0x248, rng.choice([0, 1, 3, 6]))
    ptr('probes', 0x250, 'pkeys')
    for k in range(6):
        u32('pkeys', 0xc0 * k, rng.getrandbits(32) if rng.random() < 0.3 else 0)
        u32('pkeys', 0xc0 * k + 0xbc, rng.choice([0, 1, 2, 3, 4, rng.getrandbits(32)]))
    u32('probes', 0xee8, rng.choice([0, 1, 2, 3, 6]))
    ptr('probes', 0xef0, 'pentries')
    u32('probes', 0xf00, rng.choice([0, 1, 4, 16]))
    ptr('probes', 0xf08, 'plist')
    for j in range(6):
        b = 0x1c0 * j
        u64('pentries', b + 0x160, 0 if rng.random() < 0.3 else rng.getrandbits(64))
        u8('pentries', b + 0x1b8, rng.choice([-3, 0, 0, 1, 3, 5, 6, 7]))
        u8('pentries', b + 0x1b9, rng.choice([-1, 0, 1, 2, 4, 6, 7, 8]))
    # the listener and the hooks' words
    u64('listener', 0, REG['listener'][0] + 0x10)
    u64('listener', 0x10 + 0x48, LSTUB)
    u32('out', 0x20, rng.getrandbits(32))
    return P

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 4000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out.write(struct.pack('<II', n, len(REG)))
    for name, (base, size) in REG.items():
        out.write(struct.pack('<QI', base, size))
    lo = REG['stack'][0] - A0
    for c in range(n):
        kind = c & 1
        seed = rng.getrandbits(64)
        index = rng.randrange(0x23) if kind == 0 else 0
        a0w = rng.choice([0, rng.getrandbits(32)])
        P = case(rng, kind)
        mem = fill(seed)
        for off, data in P:
            mem[off:off + len(data)] = data
        uc.mem_write(A0, bytes(mem))
        uc.mem_write(G_A0, struct.pack('<I', a0w))
        for i in range(29): uc.reg_write(UC_ARM64_REG_X0 + i, 0)
        uc.reg_write(UC_ARM64_REG_X0, REG['L'][0])
        uc.reg_write(UC_ARM64_REG_X1, REG['E'][0])
        uc.reg_write(UC_ARM64_REG_X2, index)
        uc.reg_write(UC_ARM64_REG_SP, SP0)
        uc.reg_write(UC_ARM64_REG_X30, END)
        uc.ctl_flush_tb()
        try:
            uc.emu_start(RPDI if kind == 0 else F553, END, count=2000000)
        except UcError as err:
            raise SystemExit('case %d kind %d index %#x: %s at pc %#x lr %#x' % (
                c, kind, index, err, uc.reg_read(UC_ARM64_REG_PC), uc.reg_read(UC_ARM64_REG_X30)))
        assert uc.reg_read(UC_ARM64_REG_PC) == END, hex(uc.reg_read(UC_ARM64_REG_PC))
        after = np.frombuffer(bytes(uc.mem_read(A0, lo)), np.uint8)
        before = np.frombuffer(bytes(mem[:lo]), np.uint8)
        idx = np.nonzero(after != before)[0]
        out.write(struct.pack('<IIQI', kind, index, seed, a0w))
        out.write(struct.pack('<I', len(P)))
        for off, data in P:
            out.write(struct.pack('<II', off, len(data))); out.write(data)
        out.write(struct.pack('<I', len(idx)))
        for i in idx:
            out.write(struct.pack('<IB', int(i), int(after[i])))
    miss = sorted(RANGE - hits)
    print('coverage: %d / %d' % (len(RANGE & hits), len(RANGE)), file=sys.stderr)
    print('unreached: ' + (' '.join('%x' % a for a in miss) or 'none'), file=sys.stderr)
    print('arena: %#x bytes at %#x' % (SIZE, A0), file=sys.stderr)

main()
