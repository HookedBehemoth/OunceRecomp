# Runs the engine's sun_shadow_view_update 0x80731040 (whole) under unicorn and writes each case with the engine's
# results for host.cpp, which runs hr/port/shadow/sun_shadow_view_update.cpp on the same bytes (mapped at the same
# addresses) and compares bitwise.
# Image code run as is (pacibsp / paciasp / autibsp / autiasp patched to nop, retab / retaa to ret): the update,
# f_80730cc0, sun_shadow_light_look_at 0x80730ec0 with sead_look_at_camera_update 0x807339c0 and libc_memcpy,
# sun_shadow_cascade_ranges 0x80732f40, sun_shadow_record_refit 0x807318b0 (the records' fit byte is never 1, so it
# returns at once), f_83566020, f_83566660, math_vec3_normalize 0x8002b0a0, sead_persp_proj_inline_a 0x8025b910 (the
# projection objects' +8 / +9 never 1: it returns +0xc).
# Patched to ret and logged (the port's hooks): f_807319e0, pass_sun_shadow_alloc 0x80669460, f_835671e0,
# sun_shadow_cascade_setup 0x80733120 (the ranges' hook), the light source's vfunc +0x58 (returns L) and L's vfunc
# +0x88 (logs its 0xa0-byte argument); std_cxa_guard_acquire (returns 0 or 1 at random) / release.
# Cases: random modules, configs, sun shadows, view elements, camera holders, matrices and lights; a quarter of the
# cases draw floats as specials (±0, ±inf, NaN with payloads, denormals, huge values for an infinite length) half
# the time. Every run zeroes the registers and the stack, flushes the translation-block cache and must stop at the
# return address (assert).
# Coverage: the distinct instructions executed in the update, f_80730cc0, f_83566020 and f_83566660.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/sun_shadow_view_update/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u32 blob count, per blob (u32 address, u32 length, bytes); u32 view element address;
# u32 event count, per event (u32 length, u32 words); u32 output count, u32 outputs.
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B = 0x80000000
FN = 0x80731040
COVER = [(0x80731040, 538), (0x80730cc0, 127), (0x83566020, 28), (0x83566660, 18)]
RUN = COVER + [(0x80730ec0, 95), (0x807339c0, 130), (0x80732f40, 114), (0x807318b0, 74), (0x8002b0a0, 46),
               (0x8025b910, 236)]
SYNC, ALLOC, CLIP, SETUP, ACQ, REL = 0x807319e0, 0x80669460, 0x835671e0, 0x80733120, 0x83c61ca0, 0x83c61cb0
STATIC_OBJ, GUARD = 0x84e5ec40, 0x84e5ec48
DCAM, DPROJ = 0x84ea1c80, 0x84ea1bd0

DATA = 0x10000000
A, CFG, P, PREC = 0x10000000, 0x10002000, 0x10004000, 0x10005000
SRC, VT_SRC, L, VT_L, DIRS = 0x10008000, 0x10008100, 0x10009000, 0x10009400, 0x10009800
CP, SPLR, MAR, RECS, F = 0x1000a000, 0x1000b000, 0x1000b200, 0x1000c000, 0x1000e000
SPL = SPLR + 0x40
V, O, CAM, PROJ, ATT, PROJ2 = 0x10011000, 0x10012000, 0x10013000, 0x10013100, 0x10013200, 0x10013400
STUB_Q, STUB_LV = 0x10014000, 0x10014010
STK, END = 0x400000, 0x500000

img0 = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
for lo, n in RUN:
    for a_ in range(lo, lo + 4 * n, 4):
        w_ = struct.unpack_from('<I', img0, a_ - B)[0]
        if w_ in (0xd503237f, 0xd503233f, 0xd50323ff, 0xd50323bf): struct.pack_into('<I', img0, a_ - B, 0xd503201f)
        elif w_ in (0xd65f0fff, 0xd65f0bff): struct.pack_into('<I', img0, a_ - B, 0xd65f03c0)
for a_ in (SYNC, ALLOC, CLIP, SETUP, ACQ, REL):
    struct.pack_into('<I', img0, a_ - B, 0xd65f03c0)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img0) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img0))
uc.mem_map(DATA, 0x20000)
uc.mem_map(STK, 0x10000)
uc.mem_map(END, 0x1000)
uc.mem_write(STUB_Q, struct.pack('<I', 0xd65f03c0) * 8)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)

st = {}
def rq(r): return uc.reg_read(r)
def f_of(x):
    k, rem = divmod(x - F, 0x15d0)
    return k, rem
def rec_of(x):
    k, rem = divmod(x - RECS, 0x628)
    assert rem == 0 and 0 <= k < 4, hex(x)
    return k
def view_id(x):
    return {CAM + 8: 0, ATT + 0x10: 1, DCAM + 8: 2, A + 0x430: 3}.get(x, 0xff)
def proj_id(x):
    return {PROJ + 0xc: 0, PROJ2 + 0xc: 1, DPROJ + 0xc: 2, A + 0x4d0: 3}.get(x, 0xff)
def u32(r): return rq(r) & 0xffffffff

def hook(uc, addr, size, ud):
    ev = st['ev']
    if addr == SYNC:
        k, rem = f_of(rq(UC_ARM64_REG_X0)); assert rem == 0x398
        ev.append((1, k, u32(UC_ARM64_REG_X1)))
    elif addr == ALLOC:
        k, rem = f_of(rq(UC_ARM64_REG_X0)); assert rem == 0x398
        ev.append((2, k, rq(UC_ARM64_REG_X1) & 0xffffffff, u32(UC_ARM64_REG_X2), u32(UC_ARM64_REG_X3)))
    elif addr == STUB_Q:
        assert rq(UC_ARM64_REG_X0) == SRC and rq(UC_ARM64_REG_X1) == STATIC_OBJ
        ev.append((3,))
        uc.reg_write(UC_ARM64_REG_X0, L)
    elif addr == STUB_LV:
        assert rq(UC_ARM64_REG_X0) == L
        ev.append((4, u32(UC_ARM64_REG_X2)) + struct.unpack('<40I', uc.mem_read(rq(UC_ARM64_REG_X1), 0xa0)))
    elif addr == CLIP:
        ev.append((5, rec_of(rq(UC_ARM64_REG_X0) - 0x80)) + struct.unpack('<4I', uc.mem_read(rq(UC_ARM64_REG_X1), 16)))
    elif addr == SETUP:
        k, rem = f_of(rq(UC_ARM64_REG_X1))
        ev.append((6, u32(UC_ARM64_REG_S0), u32(UC_ARM64_REG_S1), u32(UC_ARM64_REG_S2), rec_of(rq(UC_ARM64_REG_X0)),
                   k if rem == 0x152c else 0xff, view_id(rq(UC_ARM64_REG_X2)), proj_id(rq(UC_ARM64_REG_X3))))
    elif addr == ACQ:
        uc.reg_write(UC_ARM64_REG_X0, st['acq'])
for a_ in (SYNC, ALLOC, STUB_Q, STUB_LV, CLIP, SETUP, ACQ):
    uc.hook_add(UC_HOOK_CODE, hook, begin=a_, end=a_)

COV = set()
for lo, n in COVER: COV.update(range(lo, lo + 4 * n, 4))
hits = set()
def block(uc, addr, size, ud):
    for a in range(addr, addr + size, 4):
        if a in COV: hits.add(a)
hook_cov = uc.hook_add(UC_HOOK_BLOCK, block)

SP = [0.06]
def fb(x): return struct.unpack('<I', struct.pack('<f', x))[0]
def fspecial(rng):
    return rng.choice([0x00000000, 0x80000000, 0x7f800000, 0xff800000, 0x7fc00000, 0xffc00000,
                       0x7fc00000 | rng.getrandbits(22), 0xffc00000 | rng.getrandbits(22),
                       0x7f800000 | (1 + rng.getrandbits(22)), 0xff800000 | (1 + rng.getrandbits(22)),
                       rng.getrandbits(23), 0x7f7fffff, fb(rng.uniform(-3e38, 3e38)), fb(rng.uniform(-1e20, 1e20)),
                       fb(rng.uniform(-1e-13, 1e-13)), rng.getrandbits(32)])
def rf(rng, lo=-10.0, hi=10.0):
    return fspecial(rng) if rng.random() < SP[0] else fb(rng.uniform(lo, hi))
def floats(rng, n, lo=-10.0, hi=10.0): return struct.pack('<%dI' % n, *[rf(rng, lo, hi) for _ in range(n)])
def rbytes(rng, n): return bytearray(rng.getrandbits(8) for _ in range(n))

def vec(rng):
    k = rng.random()
    if k < 0.06: return struct.pack('<3I', 0, 0, 0)
    if k < 0.12: return struct.pack('<3f', *[rng.uniform(-1e-14, 1e-14) for _ in range(3)])
    if k < 0.18: return struct.pack('<3f', *[rng.uniform(-3e38, 3e38) for _ in range(3)])
    if k < 0.24:                                       # along an axis (the up fallbacks)
        v = [0.0, 0.0, 0.0]; v[rng.randrange(3)] = rng.choice([-1.0, 1.0, 5.0]); return struct.pack('<3f', *v)
    return floats(rng, 3)

def make(rng):
    SP[0] = 0.5 if rng.random() < 0.25 else 0.06
    blobs = []
    view = rng.choice([0, 0, 1, 1, 2, 5, 31, 33])
    cfg = rbytes(rng, 0x2000)
    cfg[0xa40] = 1 if rng.random() < 0.95 else rng.choice([0, 2])
    cfg[0x4e0] = 1 if rng.random() < 0.95 else 0
    cfg[0x19f8] = rng.getrandbits(8) & ~1 if rng.random() < 0.95 else 1
    struct.pack_into('<I', cfg, 0x1a58, rng.getrandbits(4) if rng.random() < 0.7 else 0)
    for k in range(4):
        cfg[0x1a98 + 0x28 * k:0x1a98 + 0x28 * k + 12] = vec(rng)
        struct.pack_into('<I', cfg, 0x1a98 + 0x28 * k + 12, rf(rng))
    cfg[0x1b98] = rng.choice([0, 1, 1, 2])
    for off in (0x1db8, 0x1dd8, 0x1df8, 0x1e18, 0x1e38, 0x1e58, 0x1e78): struct.pack_into('<I', cfg, off, rf(rng, 0, 100))
    cfg[0x600] = 1 if rng.random() < 0.7 else rng.choice([0, 2])
    blobs.append((CFG, cfg))
    a = rbytes(rng, 0x1000)
    struct.pack_into('<Q', a, 8, CFG)
    struct.pack_into('<Q', a, 0x228, P if rng.random() < 0.85 else 0)
    struct.pack_into('<H', a, 0x234, rng.getrandbits(16))
    struct.pack_into('<IQ', a, 0x278, rng.choice([1, 2, 2]), 0)
    struct.pack_into('<Q', a, 0x280, F)
    struct.pack_into('<Q', a, 0x358, SRC if rng.random() < 0.85 else 0)
    en = rng.getrandbits(32)
    en = en | (1 << (view & 31)) if rng.random() < 0.9 else en & ~(1 << (view & 31))
    struct.pack_into('<I', a, 0x360, en)
    a[0x370] = rng.getrandbits(8) | 1 if rng.random() < 0.5 else rng.getrandbits(8) & ~1
    others = [view, view, view ^ 1, 0xff, 0x80]
    a[0x371] = rng.choice(others) & 0xff; a[0x372] = rng.choice(others) & 0xff
    struct.pack_into('<QQ', a, 0x378, rng.choice([0, 1, 0x1234, 0x1234, 0x1234]), rng.choice([0, 1, 0x5678, 0x5678]))
    a[0x430:0x460] = floats(rng, 12); a[0x4d0:0x510] = floats(rng, 16)
    struct.pack_into('<i', a, 0xef8, rng.choice([-1, 0, 0, 1, 2, 3]))
    struct.pack_into('<Q', a, 0xf00, CP)
    blobs.append((A, a))
    cp = rbytes(rng, 0x50)
    for k in range(4): cp[0x14 * k:0x14 * k + 16] = floats(rng, 4)
    blobs.append((CP, cp))
    p = rbytes(rng, 0x300)
    struct.pack_into('<IIQ', p, 0x1c0, rng.choice([0, 1, 2, 3]), 0, PREC)
    p[0x248] = rng.getrandbits(8)
    blobs.append((P, p))
    blobs.append((PREC, rbytes(rng, 2 * 0x14d0)))
    blobs.append((SRC, struct.pack('<Q', VT_SRC)))
    vt = bytearray(0x100); struct.pack_into('<Q', vt, 0x58, STUB_Q); blobs.append((VT_SRC, vt))
    lb = rbytes(rng, 0x200)
    struct.pack_into('<Q', lb, 0, VT_L)
    struct.pack_into('<IIQ', lb, 0x1d8, rng.choice([0, 1, 2, 4, 4]), 0, DIRS)
    blobs.append((L, lb))
    vt = bytearray(0x100); struct.pack_into('<Q', vt, 0x88, STUB_LV); blobs.append((VT_L, vt))
    blobs.append((DIRS, b''.join(vec(rng) for _ in range(4))))
    blobs.append((SPLR, floats(rng, 64, 0, 100)))
    blobs.append((MAR, floats(rng, 16, 0, 5)))
    recs = rbytes(rng, 4 * 0x628)
    for k in range(4): recs[0x628 * k + 0x614] = rng.choice([0, 2, 3, 0xff])
    blobs.append((RECS, recs))
    fs = rbytes(rng, 2 * 0x15d0)
    for k in range(2):
        b = 0x15d0 * k
        struct.pack_into('<i', fs, b + 0x250, rng.choice([-1, 0, 1, 1, 2, 3, 4, 4, 5, 6]))
        struct.pack_into('<i', fs, b + 0x2b0, rng.choice([0, 1, 1, 2, 3]))
        struct.pack_into('<Q', fs, b + 0x330, SPL)
        struct.pack_into('<I', fs, b + 0x358, rf(rng, 0, 1))
        struct.pack_into('<Q', fs, b + 0x378, MAR)
        struct.pack_into('<IIQ', fs, b + 0x388, rng.choice([0, 1, 2, 3, 4, 4]), 0, RECS)
        fs[b + 0x1528] = rng.choice([0, 1, 2])
        fs[b + 0x152c:b + 0x152c + 0x70] = floats(rng, 28)
    blobs.append((F, fs))
    v = rbytes(rng, 0x600)
    v[8] = view & 0xff
    struct.pack_into('<Q', v, 0x5f0, O)
    blobs.append((V, v))
    o = rbytes(rng, 0x900)
    struct.pack_into('<QQ', o, 0x78, CAM if rng.random() < 0.85 else 0, PROJ if rng.random() < 0.85 else 0)
    struct.pack_into('<H', o, 0x8a, rng.choice([0, 1, 2, 3, 0x20, 0x22, 0x21, rng.getrandbits(16)]))
    struct.pack_into('<Q', o, 0x1f0, ATT if rng.random() < 0.7 else 0)
    blobs.append((O, o))
    def cam(): c = rbytes(rng, 0x38); c[8:0x38] = floats(rng, 12); return c
    def proj():
        q = rbytes(rng, 0x50); q[8] = rng.choice([0, 2, 0xff]); q[9] = rng.choice([0, 3]); q[0xc:0x4c] = floats(rng, 16)
        return q
    blobs.append((CAM, cam())); blobs.append((PROJ, proj())); blobs.append((PROJ2, proj()))
    att = rbytes(rng, 0x168); att[0x10:0x40] = floats(rng, 12); struct.pack_into('<Q', att, 0x160, PROJ2)
    blobs.append((ATT, att))
    blobs.append((DCAM, cam())); blobs.append((DPROJ, proj()))
    return blobs, rng.getrandbits(1), rng.getrandbits(1)

def outputs():
    out = [u32_at(A + 0x364)]
    for k in range(2):
        b = F + 0x15d0 * k
        out += list(struct.unpack('<8I', uc.mem_read(b + 0x1c0, 0x20)))
        out += [u32_at(b + 0x250), u32_at(b + 0x2d0), u32_at(b + 0x2f0), uc.mem_read(b + 0x4a8, 1)[0],
                uc.mem_read(b + 0x1528, 1)[0]]
        out += list(struct.unpack('<28I', uc.mem_read(b + 0x152c, 0x70))) + [uc.mem_read(b + 0x159c, 1)[0]]
    out += list(struct.unpack('<64I', uc.mem_read(SPLR, 0x100)))
    for k in range(2):
        out += list(struct.unpack('<4I', uc.mem_read(PREC + 0x14d0 * k + 0xfc4, 16)))
    return out
def u32_at(a): return struct.unpack('<I', uc.mem_read(a, 4))[0]

def run(c, limit=400000):
    blobs, guard, acq = c
    uc.mem_write(DATA, bytes(0x20000))
    uc.mem_write(STUB_Q, struct.pack('<I', 0xd65f03c0) * 8)
    for addr, b in blobs: uc.mem_write(addr, bytes(b))
    uc.mem_write(GUARD, bytes([guard]))
    uc.mem_write(STK, bytes(0x10000))
    st.update(ev=[], acq=acq)
    for i in range(29): uc.reg_write(UC_ARM64_REG_X0 + i, 0)
    for i in range(32): uc.reg_write(UC_ARM64_REG_Q0 + i, 0)
    uc.reg_write(UC_ARM64_REG_NZCV, 0)
    for r_, v in ((UC_ARM64_REG_X0, A), (UC_ARM64_REG_X1, V), (UC_ARM64_REG_SP, STK + 0x8000), (UC_ARM64_REG_X29, 0),
                  (UC_ARM64_REG_X30, END)):
        uc.reg_write(r_, v)
    uc.ctl_flush_tb()
    uc.emu_start(FN, END, count=limit)
    assert uc.reg_read(UC_ARM64_REG_PC) == END, hex(uc.reg_read(UC_ARM64_REG_PC))
    return list(st['ev']), outputs()

def enc(c, res):
    blobs = c[0]
    o = struct.pack('<I', len(blobs))
    for addr, b in blobs: o += struct.pack('<II', addr, len(b)) + bytes(b)
    o += struct.pack('<I', V)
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
            res = run(c)
            out.write(enc(c, res))
    miss = sorted(COV - hits)
    print('coverage: %d / %d' % (len(COV & hits), len(COV)), file=sys.stderr)
    print('unreached: ' + (' '.join('%x' % a for a in miss) or 'none'), file=sys.stderr)

main()
