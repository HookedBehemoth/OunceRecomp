# Runs two ranges of the engine's model_probe_point_update 0x8050d9f0 under unicorn and writes the cases with the
# engine's results for host.cpp:
#   lookup: 0x8050dc74..0x8050df24 (with 0x8050e530..0x8050e558, 0x8050e7d4, 0x8050e980..): the controller
#           parameters' float index (x20 = P: +0x120 count, +0x128 data, +0x150 slots, +0x15c capacity) for the four
#           GeneralInstanceParam words (sp+0x20..+0x2c, 1.0 before), LodMaxLevelDistScale (s8) and
#           LodStartDistCoef (s9, 1.0 before); random tables with the keys, collisions, full tables, bad indices.
#   point:  0x8050e144..0x8050e1d4: the actor box centre through its 3x4 (x8 = A) into sp+0x10..+0x18.
# Usage (repository root):
#   work/venv/bin/python -I hr/port/tests/probe_point_update/emu.py <lookup.bin> <point.bin> [n] [seed]
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

IMG = 'work/re/oot/export/image.bin'
B = 0x80000000
L0, L1 = 0x8050dc74, 0x8050df24
P0, P1 = 0x8050e144, 0x8050e1d4
img = open(IMG, 'rb').read()
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, img)
OBJ, STK = 0x100000, 0x400000
uc.mem_map(OBJ, 0x10000)
uc.mem_map(STK, 0x10000)
P, SLOTS, DATA, A = OBJ, OBJ + 0x1000, OBJ + 0x2000, OBJ + 0x3000
SP = STK + 0x8000
KEYS = [0x41135ccd, 0x54d26c4f, 0xda0c3444, 0x61ce2a57, 0x383b8778, 0xbddffe56]
MAXCAP, MAXDATA = 16, 8
ONE = 0x3f800000

def rfloat(rng):
    c = rng.random()
    if c < 0.1: return rng.choice([0x7fc00000, 0x7f800001, 0xffc12345, 0x7f800000, 0xff800000, 0, 0x80000000, 1])
    if c < 0.2: return rng.getrandbits(32)
    return struct.unpack('<I', struct.pack('<f', rng.uniform(-1e4, 1e4)))[0]

def lookup_case(rng):
    cap = rng.choice([0, 1, 2, 3, 4, 5, 7, 8, 13, 16])
    slots = [[0, 0] for _ in range(cap)]
    count = rng.randrange(0, MAXDATA + 1)
    if cap:
        keys = rng.sample(KEYS, rng.randrange(0, 7))
        keys += [rng.choice([rng.getrandbits(32) | 1, k ^ (rng.randrange(1, 4) << 28)]) for k in KEYS[:rng.randrange(0, 4)]]
        if rng.random() < 0.2: keys += [rng.getrandbits(32) | 1 for _ in range(cap)]   # often full
        for k in keys:
            i = k % cap
            for _ in range(cap):
                if slots[i][0] == 0 or slots[i][0] == k: break
                i = (i + 1) % cap
            if slots[i][0] == 0:
                slots[i] = [k, rng.choice([rng.randrange(0, max(1, count)), rng.randrange(-3, count + 3)])]
    enull = cap > 0 and rng.random() < 0.05
    dnull = rng.random() < 0.08
    data = [rfloat(rng) for _ in range(MAXDATA)]
    return cap, enull, slots, count, dnull, data

def run(start, stop):
    uc.ctl_flush_tb()
    uc.emu_start(start, stop, count=20000)
    assert uc.reg_read(UC_ARM64_REG_PC) == stop, hex(uc.reg_read(UC_ARM64_REG_PC))

def main():
    lo, po = open(sys.argv[1], 'wb'), open(sys.argv[2], 'wb')
    n = int(sys.argv[3]) if len(sys.argv) > 3 else 20000
    rng = random.Random(int(sys.argv[4]) if len(sys.argv) > 4 else 1)
    lo.write(struct.pack('<I', n)); po.write(struct.pack('<I', n))
    for _ in range(n):
        cap, enull, slots, count, dnull, data = lookup_case(rng)
        uc.mem_write(P, bytes(0x200))
        uc.mem_write(P + 0x120, struct.pack('<iIQ', count, 0, 0 if dnull else DATA))
        uc.mem_write(P + 0x150, struct.pack('<QII', 0 if enull else SLOTS, 0, cap))
        sb = b''.join(struct.pack('<Ii', k, v) for k, v in slots).ljust(MAXCAP * 8, b'\0')
        uc.mem_write(SLOTS, sb)
        uc.mem_write(DATA, struct.pack('<%dI' % MAXDATA, *data))
        uc.mem_write(SP + 0x20, struct.pack('<4I', ONE, ONE, ONE, ONE))
        uc.reg_write(UC_ARM64_REG_SP, SP)
        uc.reg_write(UC_ARM64_REG_X20, P)
        uc.reg_write(UC_ARM64_REG_X19, 0)
        uc.reg_write(UC_ARM64_REG_D8, 0x5a5a5a5a)
        uc.reg_write(UC_ARM64_REG_D9, ONE)
        run(L0, L1)
        w = struct.unpack('<4I', uc.mem_read(SP + 0x20, 16))
        s8 = uc.reg_read(UC_ARM64_REG_D8) & 0xffffffff
        s9 = uc.reg_read(UC_ARM64_REG_D9) & 0xffffffff
        lo.write(struct.pack('<IBB', cap, enull, dnull) + sb + struct.pack('<i', count) +
                 struct.pack('<%dI' % MAXDATA, *data) + struct.pack('<6I', *w, s8, s9))
        # the point
        f = [rfloat(rng) for _ in range(18)]
        uc.mem_write(A + 0x31c, struct.pack('<12I', *f[:12]))
        uc.mem_write(A + 0x3b8, struct.pack('<6I', *f[12:]))
        uc.reg_write(UC_ARM64_REG_X8, A)
        run(P0, P1)
        po.write(struct.pack('<18I', *f) + uc.mem_read(SP + 0x10, 12))

main()
