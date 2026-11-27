# Runs the engine's view_slots_shadow_bind 0x803594d0 up to 0x803596e4 (the end of the cascade part; every gate exit
# lands there too) under unicorn, then f_80359c80 alone with a random rotation, and writes each case with the engine's
# results for host.cpp, which runs hr/port/shadow/cascade_cameras_bind.cpp on the same bytes (mapped at the same
# addresses) and compares bitwise.
# Image code run as is (pacibsp patched to nop, retab / retaa to ret): the bind's first part and f_80359c80.
# Patched to ret and logged (the port's hooks and its direct calls ported elsewhere): f_80732900 (cascade_records_fit),
# view_camera_set 0x8035a410, the cameras' vfunc +0x20 (a stub).
# Cases: random modules, configs, sun shadows, records, camera / projection strides and counts; a quarter of the cases
# draw floats as specials half the time. Every run zeroes the registers and the stack, flushes the translation-block
# cache and must stop at its stop address (assert).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/cascade_cameras_bind/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u32 blob count, per blob (u32 address, u32 length, bytes); u32 rotation; u32 event count,
# per event (u32 length, u32 words); u32 output count, u32 outputs.
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B = 0x80000000
FN, STOP, DPS = 0x803594d0, 0x803596e4, 0x80359c80
COVER = [(0x803594d0, 133), (0x80359c80, 68)]
RECFIT, VCS = 0x80732900, 0x8035a410
UNK470 = 0x83f0e464

DATA = 0x10000000
A, CFG, F, RECS, CAMS, PROJS = 0x10000000, 0x10001000, 0x10003000, 0x10006000, 0x10008000, 0x1000e000
PIPE, VT, STUB, P2, M2 = 0x1001b000, 0x1001b100, 0x1001b200, 0x1001b400, 0x1001b500
NCAM = 200
STK, END = 0x400000, 0x500000

img0 = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
for lo, n in COVER:
    for a_ in range(lo, lo + 4 * n, 4):
        w_ = struct.unpack_from('<I', img0, a_ - B)[0]
        if w_ in (0xd503237f, 0xd503233f, 0xd50323ff, 0xd50323bf): struct.pack_into('<I', img0, a_ - B, 0xd503201f)
        elif w_ in (0xd65f0fff, 0xd65f0bff): struct.pack_into('<I', img0, a_ - B, 0xd65f03c0)
for a_ in (RECFIT, VCS):
    struct.pack_into('<I', img0, a_ - B, 0xd65f03c0)
assert struct.unpack_from('<Q', img0, 0x84ca23c0 - B)[0] == UNK470
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img0) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img0))
uc.mem_map(DATA, 0x20000)
uc.mem_map(STK, 0x10000)
uc.mem_map(END, 0x1000)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)

st = {}
def rq(r): return uc.reg_read(r)
def u32(r): return rq(r) & 0xffffffff

def hook(uc, addr, size, ud):
    ev = st['ev']
    if addr == RECFIT:
        ev.append((1, rq(UC_ARM64_REG_X0) - F))
    elif addr == STUB:
        x0 = rq(UC_ARM64_REG_X0)
        ev.append((2, x0 - DATA, rq(UC_ARM64_REG_X1) - x0))
    elif addr == VCS:
        ev.append((3, rq(UC_ARM64_REG_X0) - PIPE, u32(UC_ARM64_REG_X1), rq(UC_ARM64_REG_X2) - DATA,
                   rq(UC_ARM64_REG_X3) - DATA, rq(UC_ARM64_REG_X4) - DATA, u32(UC_ARM64_REG_X5)))
for a_ in (RECFIT, STUB, VCS):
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
                       rng.getrandbits(23), rng.getrandbits(32)])
def rf(rng): return fspecial(rng) if rng.random() < SP[0] else fb(rng.uniform(-10, 10))
def floats(rng, n): return struct.pack('<%dI' % n, *[rf(rng) for _ in range(n)])
def rbytes(rng, n): return bytearray(rng.getrandbits(8) for _ in range(n))

def make(rng):
    SP[0] = 0.5 if rng.random() < 0.25 else 0.06
    blobs = []
    view = rng.choice([0, 0, 1, 1, 2, 5, 31, 33])
    cfg = rbytes(rng, 0x2000)
    cfg[0xa40] = 1 if rng.random() < 0.95 else rng.choice([0, 2])
    cfg[0x4e0] = 1 if rng.random() < 0.95 else 0
    cfg[0x19f8] = rng.getrandbits(8) & ~1 if rng.random() < 0.95 else 1
    blobs.append((CFG, cfg))
    a = rbytes(rng, 0x400)
    struct.pack_into('<Q', a, 8, CFG)
    struct.pack_into('<IIQ', a, 0x278, rng.choice([1, 2, 2]), 0, F)
    struct.pack_into('<iIQ', a, 0x288, rng.choice([0, 1, 2, 4, 8, 40]), rng.choice([0, 1, 2, 3, 6]), CAMS)
    struct.pack_into('<iIQ', a, 0x298, rng.choice([0, 1, 2, 4, 8, 40]), rng.choice([0, 1, 2, 3, 6]), PROJS)
    en = rng.getrandbits(32)
    en = en | (1 << (view & 31)) if rng.random() < 0.9 else en & ~(1 << (view & 31))
    struct.pack_into('<I', a, 0x360, en)
    blobs.append((A, a))
    fs = rbytes(rng, 2 * 0x15d0)
    for k in range(2):
        b = 0x15d0 * k
        struct.pack_into('<i', fs, b + 0x250, rng.choice([-1, 0, 1, 1, 2, 3, 4, 5]))
        struct.pack_into('<IIQ', fs, b + 0x388, rng.choice([0, 1, 2, 4, 4]), 0, RECS)
    blobs.append((F, fs))
    recs = rbytes(rng, 4 * 0x628)
    for k in range(4):
        b = 0x628 * k
        recs[b + 0x238:b + 0x268] = floats(rng, 12)
        recs[b + 0x268:b + 0x2a8] = floats(rng, 16)
        if rng.random() < 0.2: struct.pack_into('<I', recs, b + 0x268 + 4 * rng.randrange(16), 0x7fc00000 | rng.getrandbits(22))
    blobs.append((RECS, recs))
    cams = rbytes(rng, NCAM * 0x68)
    for i in range(NCAM): struct.pack_into('<Q', cams, 0x68 * i, VT)
    blobs.append((CAMS, cams))
    blobs.append((PROJS, rbytes(rng, NCAM * 0xf8)))
    p = rbytes(rng, 0x100); p[8] = view
    blobs.append((PIPE, p))
    vt = bytearray(0x40); struct.pack_into('<Q', vt, 0x20, STUB); blobs.append((VT, vt))
    blobs.append((STUB, struct.pack('<I', 0xd65f03c0)))
    blobs.append((P2, rbytes(rng, 0xf8)))
    blobs.append((M2, floats(rng, 16)))
    return blobs, rng.choice([-1, 0, 1, 2, 3, 4, 5, 6, 0x7fffffff])

def outputs():
    out = []
    for i in range(NCAM): out += list(struct.unpack('<12I', uc.mem_read(CAMS + 0x68 * i + 0x38, 0x30)))
    for i in range(NCAM):
        b = PROJS + 0xf8 * i
        out += list(struct.unpack('<16I', uc.mem_read(b + 0x98, 0x40))) + [uc.mem_read(b + 8, 1)[0], uc.mem_read(b + 0xf0, 1)[0]]
    out += list(struct.unpack('<16I', uc.mem_read(P2 + 0x98, 0x40))) + [uc.mem_read(P2 + 8, 1)[0], uc.mem_read(P2 + 0xf0, 1)[0]]
    return out

def go(fn, stop, regs, limit=200000):
    uc.mem_write(STK, bytes(0x10000))
    for i in range(29): uc.reg_write(UC_ARM64_REG_X0 + i, 0)
    for i in range(32): uc.reg_write(UC_ARM64_REG_Q0 + i, 0)
    uc.reg_write(UC_ARM64_REG_NZCV, 0)
    for r_, v in regs + ((UC_ARM64_REG_SP, STK + 0x8000), (UC_ARM64_REG_X29, 0), (UC_ARM64_REG_X30, END)):
        uc.reg_write(r_, v)
    uc.ctl_flush_tb()
    uc.emu_start(fn, stop, count=limit)
    assert uc.reg_read(UC_ARM64_REG_PC) == stop, hex(uc.reg_read(UC_ARM64_REG_PC))

def run(c):
    blobs, rot = c
    uc.mem_write(DATA, bytes(0x20000))
    for addr, b in blobs: uc.mem_write(addr, bytes(b))
    st.update(ev=[])
    go(FN, STOP, ((UC_ARM64_REG_X0, A), (UC_ARM64_REG_X1, PIPE)))
    go(DPS, END, ((UC_ARM64_REG_X0, P2), (UC_ARM64_REG_X1, M2), (UC_ARM64_REG_X2, rot & 0xffffffff)))
    return list(st['ev']), outputs()

def enc(c, res):
    blobs, rot = c
    o = struct.pack('<I', len(blobs))
    for addr, b in blobs: o += struct.pack('<II', addr, len(b)) + bytes(b)
    o += struct.pack('<I', rot & 0xffffffff)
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
