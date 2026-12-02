# Runs the engine's setup functions of the effect modules under unicorn on random and edge inputs, and writes each case
# with the engine's results for host_libs.cpp (libs' vfx_ModuleSetup). Kinds: KINDS below.
# Logging stubs with random results: the functions that find values by name (the module's and the emitter's). The random
# sources and the attribute getters run.
# The image's PAC instructions are patched to nop / ret.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/vfx_module_setup/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u32 kind, u32 log entries (u32 count, u32 words), the region before and after (SIZE bytes each).
import random, struct, sys
import numpy as np
from unicorn import *
from unicorn.arm64_const import *

B, DATA, SIZE, STUB, VT, STK, END = 0x80000000, 0x10000000, 0x1400, 0x20000000, 0x21000000, 0x400000, 0x500000
img = np.frombuffer(open('work/re/oot/export/image.bin', 'rb').read(), dtype='<u4').copy()
img[(img == 0xd503237f) | (img == 0xd50323ff)] = 0xd503201f
img[img == 0xd65f0fff] = 0xd65f03c0
img = bytearray(img.tobytes())
# function, instructions, which argument is the info (1 or 2; -1: f32 step first)
KINDS = [(0x8128b410, 101), (0x8128b5b0, 112), (0x8128a330, 28), (0x8128a3a0, 148), (0x8127d750, 68), (0x8127a6d0, 152), (0x8127a930, 20),
         (0x8127dc50, 48), (0x8127dd10, 20), (0x8127e050, 10), (0x8127e430, 75), (0x8127e560, 60), (0x8127e650, 40), (0x8128a910, 4), (0x8128a5f0, 2), (0x814e6af0, 14)]
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff); uc.mem_write(B, bytes(img))
uc.mem_map(DATA, 0x10000); uc.mem_map(STUB, 0x4000); uc.mem_map(VT, 0x4000); uc.mem_map(STK, 0x20000); uc.mem_map(END, 0x1000)
uc.mem_write(STUB, struct.pack('<I', 0xd65f03c0) * 0x1000)
for t in range(3):
    for i in range(0x100): uc.mem_write(VT + 0x800 * t + 8 * i, struct.pack('<Q', STUB + 0x1000 * t + 0x10 * i))
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
st = {}
X = [UC_ARM64_REG_X0 + i for i in range(5)]
R = uc.reg_read
def rd(a, n): return bytes(uc.mem_read(a, n))
def text(p, n):
    h = n
    for c in rd(p, n): h = (h * 31 + c) & 0xffffffff
    return h
MOD, RES, EM, ESET, CTX, OWNER, INFO, VAL = 0, 0x100, 0x200, 0xa80, 0xe80, 0xf00, 0x1300, 0x1340
OWNER = 0xec0
def on_stub(u, addr, size, ud):
    t, slot = (addr - STUB) >> 12, ((addr - STUB) & 0xfff) // 2
    x, rng, log = [R(r) for r in X], st['rng'], st['log']
    ev = [t << 12 | slot, x[0] & 0xffffffff]
    if t == 0 and slot == 0x2c0: uc.reg_write(X[0], DATA + RES); return
    if t == 0 and slot in (0x248, 0xe8, 0x270):                # a value by its id
        v = rng.getrandbits(32); n = {0x248: 1, 0xe8: 6, 0x270: 4}[slot]
        uc.mem_write(x[1], struct.pack('<I', v) * n); log.append(ev + [x[1] - DATA, x[2] & 0xffffffff, x[2] >> 32, v]); return
    assert slot in (0x18, 0x28, 0x40, 0x48, 0x1a0), hex(slot)
    v = DATA + VAL + 4 * rng.randrange(8)
    if slot == 0x40 and text(x[2], x[3]) == st['type']: v = st['typeat']
    if slot == 0x1a0: v = DATA + VAL + 0x40 + 4 * rng.randrange(8)
    uc.mem_write(x[1], struct.pack('<Q', v)); log.append(ev + [text(x[2], x[3]), v & 0xffffffff])
uc.hook_add(UC_HOOK_CODE, on_stub, begin=STUB, end=STUB + 0x3fff)
hits = set()
def block(u, addr, size, ud): hits.update(range(addr, addr + size, 4))
for a, c in KINDS: uc.hook_add(UC_HOOK_BLOCK, block, begin=a, end=a + 4 * c - 1)
def th(s):
    h = len(s)
    for c in s: h = (h * 31 + c) & 0xffffffff
    return h

def make(rng, kind):
    d = bytearray(rng.randbytes(SIZE))
    def Q(o, v): struct.pack_into('<Q', d, o, v & (2**64 - 1))
    def w(o, v): struct.pack_into('<I', d, o, v & 0xffffffff)
    Q(MOD, VT); Q(EM, VT + 0x800); Q(CTX + 8, 0x8489a3d8)
    for i in range(8): w(VAL + 4 * i, rng.choice([0, 1, -3, 60, rng.randrange(1000), rng.getrandbits(31)]))
    for o in range(0x20, 0x80, 8):
        if (kind, o) not in ((0, 0x78), (4, 0x58)): Q(RES + o, DATA + VAL + 4 * rng.randrange(8) if rng.random() < 0.5 else 0)
    Q(EM + 0x88, DATA + OWNER); Q(OWNER + 0x2b8, DATA + VAL + 4 * rng.randrange(8) if rng.random() < 0.5 else 0)
    st['type'], st['typeat'] = th(b'RandomType'), DATA + VAL + 0x20
    w(VAL + 0x20, rng.choice([0, 1, 2, 2]))
    if kind == 10: Q(RES + 0x20, DATA + VAL + 0x20 if rng.random() < 0.5 else 0)
    if kind == 11: d[MOD + 0x58] = 1
    ptrs = {0x18: EM}
    if kind in (9,): ptrs = {0x10: EM}
    if kind == 10: ptrs = {0: CTX, 0x18: ESET, 0x20: EM}
    for o, v in ptrs.items(): Q(INFO + o, DATA + v)
    if kind == 15: w(VAL, rng.choice([0, 1, 2, 3, 7, 100, 0x80000000, 0xffffffff]))
    if kind == 1: d[INFO + 0x30] = rng.choice([0, 0, 1])
    return d

n = int(sys.argv[2]) if len(sys.argv) > 2 else 4000
rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
with open(sys.argv[1], 'wb') as out:
    out.write(struct.pack('<I', n))
    for i in range(n):
        kind = rng.choices(range(16), [4, 6, 2, 8, 4, 9, 1, 3, 1, 1, 6, 2, 1, 1, 1, 3])[0]
        d = make(rng, kind)
        uc.mem_write(DATA, bytes(d)); st.update(log=[], rng=rng)
        for k in range(29): uc.reg_write(UC_ARM64_REG_X0 + k, 0)
        uc.reg_write(X[0], DATA + MOD); uc.reg_write(X[1], DATA + INFO); uc.reg_write(X[2], DATA + INFO)
        if kind == 15: uc.reg_write(X[0], DATA + CTX + 8); uc.reg_write(X[1], struct.unpack_from('<I', d, VAL)[0])
        uc.reg_write(UC_ARM64_REG_SP, STK + 0x18000); uc.reg_write(UC_ARM64_REG_X30, END); uc.ctl_flush_tb()
        uc.emu_start(KINDS[kind][0], END, count=100000)
        assert R(UC_ARM64_REG_PC) == END, hex(R(UC_ARM64_REG_PC))
        if kind not in (6, 8, 9, 12, 13): st['log'].append([0x9000, R(X[0]) & 0xffffffff])
        out.write(struct.pack('<II', kind, len(st['log'])))
        for e in st['log']: out.write(struct.pack('<I%dI' % len(e), len(e), *e))
        out.write(bytes(d) + rd(DATA, SIZE))
NOP = struct.pack('<I', 0xd503201f)
want = set()
for a, c in KINDS:
    for i in range(c):
        if img[a - B + 4 * i:a - B + 4 * i + 4] == bytes(4): break
        if img[a - B + 4 * i:a - B + 4 * i + 4] != NOP: want.add(a + 4 * i)
print('coverage: %d / %d' % (len(want & hits), len(want)), file=sys.stderr)
print('unreached: ' + ' '.join('%x' % a for a in sorted(want - hits)), file=sys.stderr)
