# Runs job_phase_per_list 0x800766e0 (whole) under unicorn and writes the cases for host.cpp. Its callees are stubs
# (patched to ret) that log their arguments: id 0 ubo_view_small_block_write (x0), 1 f_8035f5c0 (x0..x4, s0..s3),
# 2 view_slots_shadow_bind (x0, x1), 3 f_807f6630 (x0, x1), 4 f_835a4690 (x0..x4, s0..s3), 5 f_8027d960 (x0, x1),
# 6 f_80553cd0 (x0, x1), 7 f_8084df50 (x0, x1), 8 f_8360a980 (x0..x3), 9 f_80075c00 (x0, x1), 10 f_835bbce0 (x0),
# 11 f_80802990 (x0..x2), 12 nn::os::YieldThread, 13 the listener's vfunc +0x38 (x0..x4), 14 the default listener's
# list walk (entered at B8 0x80076798 and skipped to B16: w[obj+0x68], w4).
# Inputs: element counts 0..3 with 54dc bit 0 either way, claim counters from below 0 to past 0x2b with limits 0..4,
# every case's gates either way, item / block counts 0..3, the listener absent, custom or default (obj+0x70 bit 0
# either way).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/job_phases/emu.py <cases.bin> [n] [seed]
# File: u32 n, u32 regions, per region u64 base, u32 size; per case: u64 seed; u32 n patches (u32 offset, u32
# length, bytes); u32 n changes (u32 offset, u8 value); u32 n log entries (u32 id, 5 × u64 x, 4 × u32 s).
import random, struct, sys
import numpy as np
from unicorn import *
from unicorn.arm64_const import *

B = 0x80000000
FN, FN_END = 0x800766e0, 0x80076b44
DEFAULT_WALK, WALK_END = 0x80076798, 0x80076830
DEFAULT_LISTENER = 0x83b73f10
STUBS = {0x80075d40: 0, 0x8035f5c0: 1, 0x803594d0: 2, 0x807f6630: 3, 0x835a4690: 4, 0x8027d960: 5,
         0x80553cd0: 6, 0x8084df50: 7, 0x8360a980: 8, 0x80075c00: 9, 0x835bbce0: 10, 0x80802990: 11,
         0x83c62df0: 12}
NX = {0: 1, 1: 5, 2: 2, 3: 2, 4: 5, 5: 2, 6: 2, 7: 2, 8: 4, 9: 2, 10: 1, 11: 3, 12: 0, 13: 5}
NS = {1: 4, 4: 4}
A0 = 0x10000000
END = 0x30000000
LSTUB = END + 0x100
SP0 = END + 0x80000 - 0x100

REG = {}
_top = [0]
def region(name, size):
    REG[name] = (A0 + _top[0], size)
    _top[0] = (_top[0] + size + 0xff) & ~0xff
region('L', 0x3c90)
region('E', 3 * 0x5548)
region('claims', 5 * 8)
region('config', 0x18)
region('entries', 2 * 0x53d8)
region('views', 2 * 0x830)
region('isettings', 0x908)
region('items', 0x2470)
region('itemlist', 4 * 8)
region('settings', 0x690)
region('psettings', 0x5e8)
region('probes', 0x12b8)
region('cameras', 4 * 0x480)
region('listener', 0x100)
SIZE = _top[0]

img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
for a in STUBS:
    struct.pack_into('<I', img, a - B, 0xd65f03c0)
_w = np.frombuffer(bytes(img[:len(img) & ~3]), '<u4').copy()
_w[(_w == 0xd503237f) | (_w == 0xd50323ff)] = 0xd503201f     # pointer authentication off
_w[_w == 0xd65f0fff] = 0xd65f03c0
img[:len(img) & ~3] = _w.tobytes()
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
uc.mem_map(A0, (SIZE + 0xfff) & ~0xfff)
uc.mem_map(END, 0x80000)
uc.mem_write(LSTUB, struct.pack('<I', 0xd65f03c0))
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)

log = []
def x(i): return uc.reg_read(UC_ARM64_REG_X0 + i)
def s(i): return uc.reg_read(UC_ARM64_REG_S0 + i)
def entry(id_):
    xs = [x(i) for i in range(NX[id_])] + [0] * (5 - NX[id_])
    ss = [s(i) & 0xffffffff for i in range(NS.get(id_, 0))] + [0] * (4 - NS.get(id_, 0))
    log.append((id_, xs, ss))
def stub(uc, addr, size, ud):
    entry(STUBS[addr])
for a in STUBS:
    uc.hook_add(UC_HOOK_CODE, stub, begin=a, end=a)
uc.hook_add(UC_HOOK_CODE, lambda uc, a, s_, d: entry(13), begin=LSTUB, end=LSTUB)
def walk(uc, addr, size, ud):
    obj = x(0)
    (w68,) = struct.unpack('<I', bytes(uc.mem_read(obj + 0x68, 4)))
    log.append((14, [w68, x(4) & 0xffffffff, 0, 0, 0], [0, 0, 0, 0]))
    uc.reg_write(UC_ARM64_REG_PC, WALK_END)
uc.hook_add(UC_HOOK_CODE, walk, begin=DEFAULT_WALK, end=DEFAULT_WALK)

RANGE = set(range(FN, FN_END, 4))
hits = set()
def block(uc, addr, size, ud):
    for a in range(addr, addr + size, 4):
        if a in RANGE: hits.add(a)
uc.hook_add(UC_HOOK_BLOCK, block, begin=FN, end=FN_END - 1)

def fill(seed):
    with np.errstate(over='ignore'):
        n = (SIZE + 7) // 8
        z = np.uint64(seed) + (np.arange(1, n + 1, dtype=np.uint64) * np.uint64(0x9e3779b97f4a7c15))
        z = (z ^ (z >> np.uint64(30))) * np.uint64(0xbf58476d1ce4e5b9)
        z = (z ^ (z >> np.uint64(27))) * np.uint64(0x94d049bb133111eb)
        z = z ^ (z >> np.uint64(31))
    return bytearray(z.astype('<u8').tobytes()[:SIZE])

def case(rng):
    P = []
    def put(name, off, data): P.append((REG[name][0] - A0 + off, bytes(data)))
    def u8(n, o, v): put(n, o, [v & 0xff])
    def u16(n, o, v): put(n, o, struct.pack('<H', v & 0xffff))
    def u32(n, o, v): put(n, o, struct.pack('<I', v & 0xffffffff))
    def u64(n, o, v): put(n, o, struct.pack('<Q', v & 0xffffffffffffffff))
    def ptr(n, o, to, p_null=0.0, off=0): u64(n, o, 0 if rng.random() < p_null else REG[to][0] + off)
    def opt(): return rng.choice([0, 1, 1, 1, 2])
    u32('L', 0x130, rng.choice([0, 1, 2, 3, 3]))
    ptr('L', 0x138, 'E')
    ptr('L', 0x168, 'settings')
    ptr('L', 0x1aa0, 'isettings')
    ptr('L', 0x1af0, 'items', 0.2)
    ptr('L', 0x1b70, 'config')
    ptr('L', 0x2f08, 'psettings')
    ptr('L', 0x30f0, 'probes', 0.2)
    u64('L', 0x3100, 0 if rng.random() < 0.3 else rng.getrandbits(64))
    u64('L', 0x3108, 0 if rng.random() < 0.3 else rng.getrandbits(64))
    u64('L', 0x3b70, 0 if rng.random() < 0.3 else rng.getrandbits(64))
    u32('L', 0x3b14, rng.getrandbits(32))
    ptr('L', 0x3b60, 'listener', 0.3)
    u32('L', 0x3278, rng.choice([0, 1, 2]))
    ptr('L', 0x3280, 'views')
    u32('L', 0x3c40, rng.choice([0, 1, 2, 4, 5]))
    ptr('L', 0x3c48, 'claims')
    for k in range(5):
        u32('claims', 8 * k, rng.choice([0, 0, 0, 1, 10, 11, 0x29, 0x2a, 0x2b, 0x100, 0xfffffffe, 0xffffffd0]))
    for k in range(3):
        b = 0x5548 * k
        u8('E', b + 8, rng.choice([0, 1, 2, 3, 4, 0xff]))
        ptr('E', b + 0x18, 'cameras', off=0x480 * rng.randrange(2))
        u16('E', b + 0x54dc, rng.getrandbits(16) | (1 if rng.random() < 0.8 else 0))
        u8('E', b + 0x54df, rng.choice([-1, 0, 1, 2]))
        u8('E', b + 0x54e0, rng.choice([0, 1, 2]))
    u32('config', 8, rng.choice([0, 1, 2]))
    ptr('config', 0x10, 'entries')
    for s_ in range(2):
        u8('views', 0x830 * s_ + 0x1e0, rng.getrandbits(8))
    u8('isettings', 0x900, opt())
    u32('items', 0x2468, rng.choice([0, 1, rng.getrandbits(32)]))
    u32('items', 0x246c, rng.choice([0, 1, 2, 3, 4, 7, rng.getrandbits(32)]))
    u32('items', 0xbd8, rng.choice([0, 1, 2, 4]))
    ptr('items', 0xbe0, 'itemlist')
    u8('settings', 0x680, opt())
    for o in (0x480, 0x540, 0x5e0):
        u8('psettings', o, opt())
    u32('probes', 0x12a8, rng.choice([0, 1, 3]))
    u64('probes', 0x12b0, rng.getrandbits(64))
    lst = REG['listener'][0]
    u64('listener', 0, lst + 0x80)
    u64('listener', 0x80 + 0x38, DEFAULT_LISTENER if rng.random() < 0.5 else LSTUB)
    u8('listener', 0x70, rng.getrandbits(8))
    return P

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 3000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out.write(struct.pack('<II', n, len(REG)))
    for name, (base, size) in REG.items():
        out.write(struct.pack('<QI', base, size))
    for c in range(n):
        seed = rng.getrandbits(64)
        P = case(rng)
        mem = fill(seed)
        for off, data in P:
            mem[off:off + len(data)] = data
        uc.mem_write(A0, bytes(mem))
        del log[:]
        for i in range(29): uc.reg_write(UC_ARM64_REG_X0 + i, 0)
        for i in range(32): uc.reg_write(UC_ARM64_REG_Q0 + i, 0)
        uc.reg_write(UC_ARM64_REG_X0, REG['L'][0])
        uc.reg_write(UC_ARM64_REG_SP, SP0)
        uc.reg_write(UC_ARM64_REG_X30, END)
        uc.ctl_flush_tb()
        pc, runs = FN, 0
        while pc != END:                         # (the walk hook's pc write ends a run: resume where it stopped)
            runs += 1
            assert runs < 1000, 'case %d: no end' % c
            try:
                uc.emu_start(pc, END, count=2000000)
            except UcError as err:
                raise SystemExit('case %d: %s at pc %#x' % (c, err, uc.reg_read(UC_ARM64_REG_PC)))
            pc = uc.reg_read(UC_ARM64_REG_PC)
        assert uc.reg_read(UC_ARM64_REG_PC) == END, hex(uc.reg_read(UC_ARM64_REG_PC))
        after = np.frombuffer(bytes(uc.mem_read(A0, SIZE)), np.uint8)
        before = np.frombuffer(bytes(mem), np.uint8)
        idx = np.nonzero(after != before)[0]
        out.write(struct.pack('<Q', seed))
        out.write(struct.pack('<I', len(P)))
        for off, data in P:
            out.write(struct.pack('<II', off, len(data))); out.write(data)
        out.write(struct.pack('<I', len(idx)))
        for i in idx:
            out.write(struct.pack('<IB', int(i), int(after[i])))
        out.write(struct.pack('<I', len(log)))
        for id_, xs, ss in log:
            out.write(struct.pack('<I5Q4I', id_, *xs, *ss))
    miss = sorted(RANGE - hits)
    print('coverage: %d / %d' % (len(RANGE & hits), len(RANGE)), file=sys.stderr)
    print('unreached: ' + (' '.join('%x' % a for a in miss) or 'none'), file=sys.stderr)

main()
