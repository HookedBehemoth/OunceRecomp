# Runs the engine's sun shadow cascade loop, pass_sun_shadow_cascade_caller 0x8028f770 with
# sun_shadow_cascade_end 0x8028f870 (both whole), under unicorn on random shadows F (cascade and record counts,
# including 0, negative and past each other; the finishing mode; the cascade callback or none), pass holders (the
# target stack's depth including negative and INT_MIN, null, default and other targets on it; the state bytes) and
# targets (the barrier word, the layer count; the graphics word's bit 1), and writes each case with the engine's call
# log and the written words for host_libs.cpp. pacibsp / retab patched to nop / ret; the cascade setup
# (pass_sun_shadow_cascade 0x8028f980), the default target pop (pass_set_rt_b) and the VSM pass (0x835688b0) patched
# to ret and logged; the callback's slot 0, another target class's pop and nvnCommandBufferBarrier (through its pfn
# word) are logged stubs.
# Usage (repository root):
#   work/venv/bin/python -I hr/port/tests/sun_shadow_cascades/emu.py <cases.bin> [n] [seed]
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

IMG = 'work/re/oot/export/image.bin'
B = 0x80000000
CALLER, CALLER_END, END, END_END = 0x8028f770, 0x8028f86c, 0x8028f870, 0x8028f974
BEGIN, RT_B, VSM = 0x8028f980, 0x8025dae0, 0x835688b0
PFN_BARRIER, G_GRAPHICS, G_DEFAULT_POP = 0x84d67fd8, 0x84ca2d60, 0x84cb56a0

img = bytearray(open(IMG, 'rb').read())
for a in range(CALLER, END_END, 4):
    w = struct.unpack_from('<I', img, a - B)[0]
    if w == 0xd503237f: struct.pack_into('<I', img, a - B, 0xd503201f)    # pacibsp
    if w == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)    # retab
for a in (BEGIN, RT_B, VSM): struct.pack_into('<I', img, a - B, 0xd65f03c0)
DEFAULT_POP = struct.unpack_from('<Q', img, G_DEFAULT_POP - B)[0]
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
F, HOLDER, TARGETS, TOBJ, VTABLES, DEL, REC, GOBJ = (0x100000, 0x110000, 0x111000, 0x112000, 0x113000, 0x114000,
                                                    0x120000, 0x130000)
STK, RET, STUB = 0x400000, 0x500000, 0x510000
uc.mem_map(0x100000, 0x40000); uc.mem_map(STK, 0x10000); uc.mem_map(RET, 0x1000); uc.mem_map(STUB, 0x1000)
uc.mem_write(STUB, struct.pack('<I', 0xd65f03c0) * 0x400)
S_DEL, S_POP, S_BARRIER = STUB, STUB + 0x10, STUB + 0x20
SP = STK + 0x8000
NTARGETS = 8

def u32(a): return struct.unpack('<I', uc.mem_read(a, 4))[0]
def u64(a): return struct.unpack('<Q', uc.mem_read(a, 8))[0]
def w64(a, v): uc.mem_write(a, struct.pack('<Q', v & 0xffffffffffffffff))
def w32(a, v): uc.mem_write(a, struct.pack('<I', v & 0xffffffff))

st = {}
def log(*e): st['log'].append(e)
def target_index(a): return (a - TOBJ) // 0x40 if TOBJ <= a < TOBJ + 0x40 * NTARGETS else 0xff

def hook(uc, a, sz, ud):
    x = [uc.reg_read(UC_ARM64_REG_X0 + i) for i in range(6)]
    if a == BEGIN:
        assert x[0] == F + 0x398 and x[1] == HOLDER
        log('B', x[2] & 0xffffffff, x[3] - REC, x[4] - REC, x[5] & 0xffffffff)
    elif a == S_DEL:
        assert x[0] == DEL and u64(x[1] + 8) == F and u64(x[1] + 0x10) == HOLDER
        log('D', u32(x[1]))
    elif a in (RT_B, S_POP):
        assert x[1] == HOLDER
        log('P', target_index(x[0]))
    elif a == S_BARRIER:
        assert x[0] == st['cmd']
        log('Z', x[1] & 0xffffffff)
    elif a == VSM:
        assert x[0] == F + 0x398 and x[1] == HOLDER
        log('W')
for a in (BEGIN, RT_B, VSM, S_DEL, S_POP, S_BARRIER):
    uc.hook_add(UC_HOOK_CODE, hook, begin=a, end=a)

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 20000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out.write(struct.pack('<I', n))
    w64(PFN_BARRIER, S_BARRIER)
    w64(G_GRAPHICS, GOBJ); w64(GOBJ, GOBJ + 0x100)
    w64(VTABLES + 0x20, DEFAULT_POP); w64(VTABLES + 0x120, S_POP)
    w64(DEL, VTABLES + 0x200); w64(VTABLES + 0x200, S_DEL)
    for _ in range(n):
        uc.ctl_flush_tb()
        uc.mem_write(F, bytes(rng.getrandbits(8) for _ in range(0x1600)))
        cascades = rng.choice([0, 1, 2, 3, 4, rng.randint(-5, 8), -0x80000000, 0x7fffffff])
        records = rng.choice([1, 2, 3, 4, 4, 0, rng.randint(1, 8), 0xffffffff, 0x80000000])
        if records != 0 and records < 0x80000000 and records > 8: records = 8
        finish = rng.choice([0, 0, 1, 1, 2, rng.getrandbits(32)])
        has_del = rng.random() < 0.8
        w32(F + 0x250, cascades); w32(F + 0x388, records); w64(F + 0x390, REC)
        w32(F + 0x398 + 0x50, finish)
        w64(F + 0x15a0, DEL if has_del else 0)
        barrier = rng.choice([0, 0, 1, rng.getrandbits(64)])
        w64(F + 0x398 + 0x5f8, barrier)
        layers = rng.choice([0, 1, 2, 3, 4, rng.getrandbits(8)])
        uc.mem_write(F + 0x398 + 0x751, bytes([layers]))
        sampled = rng.getrandbits(64)
        w64(F + 0x398 + 0x1d8, sampled)
        gword = rng.getrandbits(32)
        w32(GOBJ + 0x100 + 0x9cc, gword)
        # the holder
        uc.mem_write(HOLDER, bytes(rng.getrandbits(8) for _ in range(0x200)))
        depth = rng.choice([0, 1, 2, 3, 4, 5, 6, 7, 8, -1, -0x80000000])
        w32(HOLDER + 0x118, depth)
        w64(HOLDER + 0x120, TARGETS)
        cmd = rng.getrandbits(64)
        w64(HOLDER + 0xd8, cmd)
        kinds = [rng.choice([0, 1, 1, 2]) for _ in range(NTARGETS)]   # 0: null, 1: the default pop, 2: another class
        for i, k in enumerate(kinds):
            w64(TARGETS + 8 * i, 0 if k == 0 else TOBJ + 0x40 * i)
            w64(TOBJ + 0x40 * i, VTABLES + (0 if k == 1 else 0x100))
        b9, b168, w110 = uc.mem_read(HOLDER + 9, 1)[0], uc.mem_read(HOLDER + 0x168, 1)[0], u64(HOLDER + 0x110)
        st.update(log=[], cmd=cmd)
        for r_, val in ((UC_ARM64_REG_X0, F), (UC_ARM64_REG_X1, HOLDER), (UC_ARM64_REG_SP, SP),
                        (UC_ARM64_REG_X30, RET)):
            uc.reg_write(r_, val)
        uc.emu_start(CALLER, RET, count=200000)
        assert uc.reg_read(UC_ARM64_REG_PC) == RET, hex(uc.reg_read(UC_ARM64_REG_PC))
        out.write(struct.pack('<iIIBQBIQiQBBQ', cascades, records, finish, has_del, barrier, layers, gword, sampled,
                              depth, cmd, b9, b168, w110))
        out.write(bytes(kinds))
        s = u64(F + 0x398 + 0x1d8)
        out.write(struct.pack('<QBBQi', s - F if F <= s < F + 0x1600 else s, uc.mem_read(HOLDER + 9, 1)[0],
                              uc.mem_read(HOLDER + 0x168, 1)[0], u64(HOLDER + 0x110), u32(HOLDER + 0x118) - (1 << 32 if u32(HOLDER + 0x118) >> 31 else 0)))
        out.write(struct.pack('<I', len(st['log'])))
        for e in st['log']:
            vals = [ord(e[0])] + [v & 0xffffffffffffffff for v in e[1:]]
            out.write(struct.pack('<I', len(vals)) + struct.pack('<%dQ' % len(vals), *vals))

main()
