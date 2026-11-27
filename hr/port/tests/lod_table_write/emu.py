# Runs the engine's model_lod_table_write 0x80516d50 under unicorn on random / edge inputs and writes the cases with
# the engine's results for host.cpp. pacibsp / retab patched to nop / ret; the unit's vfunc +0x228 (the view count)
# is a stub returning the case's count. Usage (repository root):
#   work/venv/bin/python -I hr/port/tests/lod_table_write/emu.py <cases.bin> [n] [seed]
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

IMG = 'work/re/oot/export/image.bin'
B = 0x80000000
img = bytearray(open(IMG, 'rb').read())
struct.pack_into('<I', img, 0x80516d50 - B, 0xd503201f)   # pacibsp -> nop
struct.pack_into('<I', img, 0x80516ea8 - B, 0xd65f03c0)   # retab -> ret
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
DATA, STK, STUB = 0x100000, 0x400000, 0x300000
for a in (DATA, STK, STUB):
    uc.mem_map(a, 0x10000)
M, U, VT, HOLD, Q, T = DATA, DATA + 0x400, DATA + 0x800, DATA + 0xa00, DATA + 0xc00, DATA + 0x2000
VIEWS = STUB              # +0x228: ldr w0, [x0, #0x100]; ret (the count at unit+0x100: the stub is not rewritten,
                          # unicorn caches translated code)
END = STUB + 0x100        # the return address
SP = STK + 0x8000
NT = 5                    # tables (views) kept per case
LO, HI = 0x80516d50, 0x80516f00   # the ported range (model_lod_table_write), for the coverage count

SPECIAL = [0x7fc00000, 0xffc00000, 0x7f800001, 0x7fa00000, 0x7f800000, 0xff800000, 0, 0x80000000, 1, 0x80000001,
           0x007fffff, 0x7f7fffff, 0xff7fffff, 0x3f800000, 0xbf800000, 0x3f800001, 0x3f7fffff]
def fbits(x): return struct.unpack('<I', struct.pack('<f', x))[0]
def rf(rng, lo, hi, special=0.08):
    r = rng.random()
    if r < special: return rng.choice(SPECIAL)
    if r < special + 0.03: return rng.getrandbits(32)
    if r < special + 0.06: return fbits(rng.choice([-1, 1]) * 2.0 ** rng.uniform(-40, 60))
    return fbits(rng.uniform(lo, hi))

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 50000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out.write(struct.pack('<I', n))
    stopped = []
    reached = set()
    def hook(uc, a, sz, ud):
        if a == END:
            stopped.append(a); uc.emu_stop()
        elif LO <= a < HI:
            reached.add(a)
    uc.hook_add(UC_HOOK_CODE, hook)
    uc.mem_write(VIEWS, struct.pack('<II', 0xb9410000, 0xd65f03c0))
    for i in range(n):
        m = bytearray(rng.getrandbits(8) for _ in range(0x20))       # M+0x168..+0x187
        defaults = [500.0, 0.1, 0.1, 0.02, 2000.0, 20.0, 0.6]
        for j, dv in enumerate(defaults):
            bits = fbits(dv) if rng.random() < 0.5 else rf(rng, -dv * 3, dv * 3)
            struct.pack_into('<I', m, 4 * j, bits)
        m[0x1c] = rng.choice([0, 1, 1, 2, 0xff])
        q = bytearray(rng.getrandbits(8) for _ in range(0xa0))
        struct.pack_into('<I', q, 0x20, rf(rng, -1, 1000) if rng.random() < 0.8 else fbits(-1.0))
        struct.pack_into('<I', q, 0x24, rf(rng, 0, 50))
        fl = rng.getrandbits(32)
        if rng.random() < 0.8: fl = (fl | 1) & ~(1 << 29)
        struct.pack_into('<I', q, 0x88, fl)
        struct.pack_into('<i', q, 0x94, rng.choice([0, 1, 2, 3, -1, 1, 2]))
        lod = rng.choice([0, 1, 2, 3, 3, 4, 5, 9, 12, 255])
        views = rng.choice([0, 1, 1, 2, 3, 4, NT, -1, -0x80000000])
        tables = bytes(rng.getrandbits(8) for _ in range(NT * 0x100))
        unit = bytearray(0x108)
        struct.pack_into('<Q', unit, 0, VT)
        unit[0x17] = lod
        struct.pack_into('<Q', unit, 0x40, T)
        struct.pack_into('<Q', unit, 0x78, HOLD)
        uc.mem_write(VT + 0x228, struct.pack('<Q', VIEWS))
        uc.mem_write(HOLD + 0x18, struct.pack('<Q', Q))
        struct.pack_into('<i', unit, 0x100, views)
        uc.mem_write(M + 0x168, bytes(m)); uc.mem_write(U, bytes(unit)); uc.mem_write(Q, bytes(q))
        uc.mem_write(T, tables)
        for reg, v in ((UC_ARM64_REG_X0, M), (UC_ARM64_REG_X1, U), (UC_ARM64_REG_SP, SP), (UC_ARM64_REG_X30, END)):
            uc.reg_write(reg, v)
        stopped.clear()
        uc.ctl_flush_tb()
        uc.emu_start(0x80516d50, END + 4, count=10000)
        assert stopped == [END], (i, hex(uc.reg_read(UC_ARM64_REG_PC)))
        assert uc.reg_read(UC_ARM64_REG_PC) == END, (i, hex(uc.reg_read(UC_ARM64_REG_PC)))
        out.write(bytes(m)); out.write(bytes(q)); out.write(struct.pack('<Bi', lod, views)); out.write(tables)
        out.write(bytes(uc.mem_read(Q, 0xa0))); out.write(bytes(uc.mem_read(T, NT * 0x100)))
    out.close()
    # Instruction coverage of the ported range (stderr; run.sh reads the "coverage:" line)
    missed = [hex(x) for x in range(LO, HI, 4) if x not in reached]
    print(f'coverage: {(HI - LO) // 4 - len(missed)} / {(HI - LO) // 4}', file=sys.stderr)
    if missed: print('unreached: ' + ' '.join(missed), file=sys.stderr)

main()
