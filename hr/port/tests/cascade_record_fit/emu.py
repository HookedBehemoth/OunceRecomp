# Runs the engine's f_80732900 (whole) under unicorn and writes each case with the engine's results for host.cpp, which
# runs hr/port/shadow/cascade_record_fit.cpp on the same bytes (mapped at the same addresses) and compares bitwise.
# Image code run as is (pacibsp / paciasp / autibsp / autiasp patched to nop, retab / retaa to ret): f_80732900,
# f_807329e0, f_83566090, f_83566c90, f_83566d00, f_83566e20, f_83566fc0, mtx34_inverse 0x8035d5a0,
# math_mtx44_inverse 0x802a5b60, math_vec3_normalize 0x8002b0a0.
# Patched to ret and logged (the port's hooks and its direct calls ported elsewhere): f_835671e0 (shadow_body_clip),
# shadow_body_box_faces 0x80735d70, sun_shadow_lispsm_fit 0x80733be0, the records' box function (a stub at R+0x48 that
# copies the box to x1). The depth mode word [[g_84ca5858]] and the default bias pointer [g_84ca7930] come from the case.
# Cases: random sun shadows and 4 records (matrices, boxes, fit / calc types, body lists); a quarter of the cases draw
# floats as specials half the time. Every run zeroes the registers and the stack, flushes the translation-block cache
# and must stop at the return address (assert).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/cascade_record_fit/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u32 blob count, per blob (u32 address, u32 length, bytes); u32 event count, per event (u32
# length, u32 words); u32 output count, u32 outputs.
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B = 0x80000000
FN = 0x80732900
COVER = [(0x80732900, 51), (0x807329e0, 342), (0x83566090, 36), (0x83566c90, 28), (0x83566d00, 71),
         (0x83566e20, 101), (0x83566fc0, 136), (0x8035d5a0, 61)]
RUN = COVER + [(0x802a5b60, 176), (0x8002b0a0, 46)]
CLIP, FACES, LISPSM = 0x835671e0, 0x80735d70, 0x80733be0
MODE_PTR, BIAS_PTR = 0x84e9f6c0, 0x84ca7930

DATA = 0x10000000
F, RECS, MODE, BIASD, STUB = 0x10000000, 0x10001000, 0x10003000, 0x10003100, 0x10004000
STK, END = 0x400000, 0x500000

img0 = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
for lo, n in RUN:
    for a_ in range(lo, lo + 4 * n, 4):
        w_ = struct.unpack_from('<I', img0, a_ - B)[0]
        if w_ in (0xd503237f, 0xd503233f, 0xd50323ff, 0xd50323bf): struct.pack_into('<I', img0, a_ - B, 0xd503201f)
        elif w_ in (0xd65f0fff, 0xd65f0bff): struct.pack_into('<I', img0, a_ - B, 0xd65f03c0)
for a_ in (CLIP, FACES, LISPSM):
    struct.pack_into('<I', img0, a_ - B, 0xd65f03c0)
struct.pack_into('<Q', img0, BIAS_PTR - B, BIASD)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img0) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img0))
uc.mem_map(DATA, 0x10000)
uc.mem_map(STK, 0x10000)
uc.mem_map(END, 0x1000)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)

st = {}
def rq(r): return uc.reg_read(r)
def u32(r): return rq(r) & 0xffffffff

def hook(uc, addr, size, ud):
    ev = st['ev']
    if addr == STUB:
        x0, x1, x2 = rq(UC_ARM64_REG_X0), rq(UC_ARM64_REG_X1), rq(UC_ARM64_REG_X2)
        box = uc.mem_read(x2, 24)
        ev.append((3, x0 - RECS, x2 - RECS) + struct.unpack('<6I', box))
        uc.mem_write(x1, bytes(box))
    elif addr == CLIP:
        ev.append((5, rq(UC_ARM64_REG_X0) - RECS) + struct.unpack('<4I', uc.mem_read(rq(UC_ARM64_REG_X1), 16)))
    elif addr == FACES:
        ev.append((6, rq(UC_ARM64_REG_X0) - RECS))
    elif addr == LISPSM:
        x0 = rq(UC_ARM64_REG_X0)
        ev.append((7, x0 - RECS, rq(UC_ARM64_REG_X1) - x0, u32(UC_ARM64_REG_X2))
                  + struct.unpack('<2I', uc.mem_read(rq(UC_ARM64_REG_X3), 8))
                  + (u32(UC_ARM64_REG_S0), u32(UC_ARM64_REG_S1)))
for a_ in (STUB, CLIP, FACES, LISPSM):
    uc.hook_add(UC_HOOK_CODE, hook, begin=a_, end=a_)

COV = set()
for lo, n in COVER: COV.update(range(lo, lo + 4 * n, 4))
hits = set()
def block(uc, addr, size, ud):
    for a in range(addr, addr + size, 4):
        if a in COV: hits.add(a)
uc.hook_add(UC_HOOK_BLOCK, block)

SP = [0.06]
def fb(x): return struct.unpack('<I', struct.pack('<f', x))[0]
def fspecial(rng):
    return rng.choice([0x00000000, 0x80000000, 0x7f800000, 0xff800000, 0x7fc00000, 0xffc00000,
                       0x7fc00000 | rng.getrandbits(22), 0xffc00000 | rng.getrandbits(22),
                       0x7f800000 | (1 + rng.getrandbits(22)), 0xff800000 | (1 + rng.getrandbits(22)),
                       rng.getrandbits(23), 0x7f7fffff, fb(rng.uniform(-3e38, 3e38)), fb(rng.uniform(-1e-13, 1e-13)),
                       rng.getrandbits(32)])
def rf(rng, lo=-10.0, hi=10.0):
    return fspecial(rng) if rng.random() < SP[0] else fb(rng.uniform(lo, hi))
def floats(rng, n, lo=-10.0, hi=10.0): return struct.pack('<%dI' % n, *[rf(rng, lo, hi) for _ in range(n)])
def rbytes(rng, n): return bytearray(rng.getrandbits(8) for _ in range(n))

def box(rng):
    k = rng.random()
    if k < 0.15: return floats(rng, 6)                                  # any order
    if k < 0.2: return struct.pack('<6I', *([0x7f7fffff] * 3 + [0xff7fffff] * 3))   # the reset box
    lo = [rng.uniform(-10, 10) for _ in range(3)]
    hi = [x + rng.uniform(0, 5) for x in lo]
    w = [fb(x) for x in lo + hi]
    if rng.random() < SP[0]: w[rng.randrange(6)] = fspecial(rng)
    return struct.pack('<6I', *w)

def make(rng):
    SP[0] = 0.5 if rng.random() < 0.25 else 0.06
    blobs = []
    f = rbytes(rng, 0x500)
    struct.pack_into('<i', f, 0x250, rng.choice([-1, 0, 1, 1, 2, 3, 4, 5]))
    struct.pack_into('<I', f, 0x2d0, rf(rng)); struct.pack_into('<I', f, 0x2f0, rf(rng))
    def word(): return rng.choice([0, 1, -1, 2, 7, 1024, 2048, -0x80000000, rng.getrandbits(31), -rng.getrandbits(31)])
    struct.pack_into('<i', f, 0x310, rng.choice([0, 1, -1, 2, 4, word()]))
    struct.pack_into('<i', f, 0x408, word()); struct.pack_into('<i', f, 0x428, word())
    struct.pack_into('<IIQ', f, 0x388, rng.choice([0, 1, 2, 4, 4]), 0, RECS)
    blobs.append((F, f))
    recs = rbytes(rng, 4 * 0x628)
    for k in range(4):
        b = 0x628 * k
        struct.pack_into('<QQ', recs, b + 0x48, STUB, rng.choice([0, 0, 0, 2, 0x20]))
        struct.pack_into('<i', recs, b + 0x70, rng.choice([0, 1, 2, 2, 3, -1]))
        for i in range(2): struct.pack_into('<i', recs, b + 0x98 + 0x18 * i, rng.choice([-1, 0, 0, 1, 6, -0x80000000]))
        struct.pack_into('<I', recs, b + 0xc8, rng.choice([0, 1, 1, 2, 7]))
        recs[b + 0x158:b + 0x188] = floats(rng, 12)
        recs[b + 0x188:b + 0x1c8] = floats(rng, 16)
        recs[b + 0x268:b + 0x2a8] = floats(rng, 16)
        recs[b + 0x2a8:b + 0x2e8] = floats(rng, 16)
        recs[b + 0x2e8:b + 0x318] = floats(rng, 12)
        for i in range(12): recs[b + 0x358 + 0x18 * i:b + 0x370 + 0x18 * i] = box(rng)
        recs[b + 0x478:b + 0x490] = floats(rng, 6)
        recs[b + 0x614] = rng.choice([0, 1, 1, 2, 3])
    blobs.append((RECS, recs))
    blobs.append((MODE, struct.pack('<I', rng.choice([0, 1, 2]))))
    blobs.append((BIASD, floats(rng, 16)))
    return blobs

def outputs():
    out = []
    for k in range(4):
        b = RECS + 0x628 * k
        out += list(struct.unpack('<16I', uc.mem_read(b + 0x2a8, 0x40)))
        out += list(struct.unpack('<78I', uc.mem_read(b + 0x358, 0x138)))
    return out

def run(blobs, limit=400000):
    uc.mem_write(DATA, bytes(0x10000))
    for addr, b in blobs: uc.mem_write(addr, bytes(b))
    uc.mem_write(STUB, struct.pack('<I', 0xd65f03c0))
    uc.mem_write(MODE_PTR, bytes(uc.mem_read(MODE, 4)))
    uc.mem_write(STK, bytes(0x10000))
    st.update(ev=[])
    for i in range(29): uc.reg_write(UC_ARM64_REG_X0 + i, 0)
    for i in range(32): uc.reg_write(UC_ARM64_REG_Q0 + i, 0)
    uc.reg_write(UC_ARM64_REG_NZCV, 0)
    for r_, v in ((UC_ARM64_REG_X0, F), (UC_ARM64_REG_SP, STK + 0x8000), (UC_ARM64_REG_X29, 0),
                  (UC_ARM64_REG_X30, END)):
        uc.reg_write(r_, v)
    uc.ctl_flush_tb()
    uc.emu_start(FN, END, count=limit)
    assert uc.reg_read(UC_ARM64_REG_PC) == END, hex(uc.reg_read(UC_ARM64_REG_PC))
    return list(st['ev']), outputs()

def enc(blobs, res):
    o = struct.pack('<I', len(blobs))
    for addr, b in blobs: o += struct.pack('<II', addr, len(b)) + bytes(b)
    ev, outs = res
    o += struct.pack('<I', len(ev))
    for e in ev: o += struct.pack('<I%dI' % len(e), len(e), *e)
    o += struct.pack('<I%dI' % len(outs), len(outs), *outs)
    return o

def main():
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 3000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    with open(sys.argv[1], 'wb') as out:
        out.write(struct.pack('<I', n))
        for i in range(n):
            c = make(rng)
            out.write(enc(c, run(c)))
    miss = sorted(COV - hits)
    print('coverage: %d / %d' % (len(COV & hits), len(COV)), file=sys.stderr)
    print('unreached: ' + (' '.join('%x' % a for a in miss) or 'none'), file=sys.stderr)

main()
