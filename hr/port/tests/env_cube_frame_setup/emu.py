# Runs the engine's env_cube_frame_setup 0x8035d6a0 (with mtx34_inverse 0x8035d5a0 and f_8035e600 as is) under unicorn and writes each
# case with the engine's results for host.cpp, which runs hr/port/env/cube_frame_setup.cpp (and math/mtx34_inverse.cpp)
# on the same bytes (mapped at the same addresses) and compares bitwise: every hook call in order with its arguments
# (the stack frustum F, the projections P1 / P2 and the face camera's view as their bytes) and a crc32 of the whole data
# region afterwards.
# Image code run as is (pacibsp / autibsp patched to nop, retab to ret): the function, f_8035e600 and mtx34_inverse.
# Patched to ret and logged (the port's hooks): os_lock_mutex / os_unlock_mutex, f_8353fd00,
# ubo_model_scene_view_write, system_texture_table_write, f_8035e920, f_8035e140, f_80365cf0, view_camera_set,
# sead_persp_proj_inline_a (returns MAT), ubo_view_pool_write, and the block alignment stub.
# The globals (rotation, z scale / offset, depth mode) and the face table g_84ea18c0 are random per case, written into
# the image's memory. Cases: 0..4 entries, 0..24 views, 0..16 records, 0..2 pending unit requests; a quarter of the
# cases draw floats as specials.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/env_cube_frame_setup/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u32 blob count, per blob (u32 address, u32 length, bytes); 4 u32 globals, 54 u32 face table;
# u32 event count, per event (u32 length, u32 words); u32 crc32 of the region.
import random, struct, sys, zlib
from unicorn import *
from unicorn.arm64_const import *

B = 0x80000000
FN = 0x8035d6a0
COVER = [(0x8035d6a0, 673), (0x8035d5a0, 61), (0x8035e600, 107)]
LOCK, SH, SVW, STT, FPROJ, FWORLD, GPU, VCS, PPA, VPW = (0x83c62460, 0x8353fd00, 0x80364ee0, 0x80667d20, 0x8035e920,
                                                        0x8035e140, 0x80365cf0, 0x8035a410, 0x8025b910, 0x80354ac0)
G_ROT, G_ZS, G_ZO, G_DM, G_FACE = 0x84e9f6b8, 0x84d61fcc, 0x84e9f6bc, 0x84e9f6c0, 0x84ea18c0
ALIGN_DEFAULT = 0x8002a580
UNLOCK = 0x83c62470
DATA, SIZE = 0x10000000, 0x40000
M, ENT, TREF, TGT, SURF, TEX = 0x10000000, 0x10002000, 0x10004000, 0x10006000, 0x10009000, 0x1000a000
UNITS = 0x10020000
VT_DEF, VT_STUB, STUB, LAYOUT, MEMB, MAT, REC = 0x1000b000, 0x1000b040, 0x1000b080, 0x1000b100, 0x1000b200, 0x1000b300, 0x1000d000
GPUREC, VIEWS, CPU = 0x1000e000, 0x10010000, 0x10017000
STK, END = 0x400000, 0x500000

img0 = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
for lo, n in COVER:
    for a_ in range(lo, lo + 4 * n, 4):
        w_ = struct.unpack_from('<I', img0, a_ - B)[0]
        if w_ in (0xd503237f, 0xd503233f, 0xd50323ff, 0xd50323bf): struct.pack_into('<I', img0, a_ - B, 0xd503201f)
        elif w_ in (0xd65f0fff, 0xd65f0bff): struct.pack_into('<I', img0, a_ - B, 0xd65f03c0)
# 'libs' (argv[4]): the libs/ variant's form. sead's frustum projection / world update and the projection matrix run as
# image code (libs implements them) and are not logged; the frustum's bytes (its two vtable words zeroed) go with the
# cluster frame begin and the view pool write, the matrix's 16 words with the latter, the projections' bytes with their
# vtable words zeroed.
LIBS = len(sys.argv) > 4 and sys.argv[4] == 'libs'
if LIBS:
    # the image code sead's functions call (tanf, the static guards, the corners): every pacibsp / autibsp / retab
    for pat, rep in ((0xd503237f, 0xd503201f), (0xd503233f, 0xd503201f), (0xd50323ff, 0xd503201f),
                     (0xd50323bf, 0xd503201f), (0xd65f0fff, 0xd65f03c0), (0xd65f0bff, 0xd65f03c0)):
        pb, rb_ = struct.pack('<I', pat), struct.pack('<I', rep)
        i_ = img0.find(pb)
        while i_ >= 0:
            if i_ % 4 == 0: img0[i_:i_ + 4] = rb_
            i_ = img0.find(pb, i_ + 1)
HOOKS = (LOCK, UNLOCK, SH, SVW, STT, GPU, VCS, VPW) if LIBS else (LOCK, SH, SVW, STT, FPROJ, FWORLD, GPU, VCS, PPA, VPW)
for a_ in HOOKS:
    struct.pack_into('<I', img0, a_ - B, 0xd65f03c0)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img0) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img0))
uc.mem_map(DATA, SIZE)
uc.mem_map(STK, 0x10000)
uc.mem_map(END, 0x1000)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)

st = {}
def rq(r): return uc.reg_read(r)
def u32(r): return rq(r) & 0xffffffff
def words(a, n): return list(struct.unpack('<%dI' % n, uc.mem_read(a, 4 * n)))
def fbytes(a): return words(a, 0x268 // 4) + list(uc.mem_read(a + 0x268, 2))
def pbytes(a): return words(a, 0xbc // 4)
def rel(a): return (a - DATA) & 0xffffffff
def lfbytes(a): return [0, 0] + fbytes(a)[2:]
def lpbytes(a): return [0, 0] + pbytes(a)[2:]

def hook(uc, addr, size, ud):
    ev = st['ev']
    x = [rq(UC_ARM64_REG_X0 + i) for i in range(7)]
    if LIBS:
        if addr == LOCK: ev.append((1, rel(x[0])))
        elif addr == UNLOCK: ev.append((12, rel(x[0])))
        elif addr == SH: ev.append((2, rel(x[0])))
        elif addr == SVW: ev.append((3, rel(x[0])))
        elif addr == STT: ev.append((4, rel(x[0]), x[1] & 0xffffffff))
        elif addr == GPU: ev.append(tuple([7, rel(x[0])] + lfbytes(x[1])))
        elif addr == VCS:
            ev.append(tuple([8, rel(x[0]), x[1] & 0xffffffff, int(x[2] == x[4]), x[5] & 0xffffffff] + words(x[2], 12) +
                            lpbytes(x[3])))
        elif addr == STUB: ev.append((9, rel(x[0])))
        elif addr == VPW:
            ev.append(tuple([11, rel(x[0]), x[1] & 0xffffffff, rel(x[2])] + words(x[3], 16) + lfbytes(x[4]) +
                            [x[5] & 0xffffffff, x[6] & 0xffffffff]))
        return
    if addr == LOCK: ev.append((1, rel(x[0])))
    elif addr == UNLOCK: ev.append((12, rel(x[0])))
    elif addr == SH: ev.append((2, rel(x[0])))
    elif addr == SVW: ev.append((3, rel(x[0])))
    elif addr == STT: ev.append((4, rel(x[0]), x[1] & 0xffffffff))
    elif addr == FPROJ:
        st['F'] = x[0]
        ev.append(tuple([5] + fbytes(x[0]) + pbytes(x[1])))
    elif addr == FWORLD: ev.append(tuple([6, int(x[0] == st['F'])] + fbytes(x[0])))
    elif addr == GPU: ev.append((7, rel(x[0]), int(x[1] == st['F'])))
    elif addr == VCS:
        ev.append(tuple([8, rel(x[0]), x[1] & 0xffffffff, int(x[2] == x[4]), x[5] & 0xffffffff] + words(x[2], 12) +
                        pbytes(x[3])))
    elif addr == STUB: ev.append((9, rel(x[0])))
    elif addr == PPA:
        ev.append(tuple([10] + pbytes(x[0])))
        uc.reg_write(UC_ARM64_REG_X0, MAT)
    elif addr == VPW:
        ev.append((11, rel(x[0]), x[1] & 0xffffffff, rel(x[2]), rel(x[3]), int(x[4] == st['F']), x[5] & 0xffffffff,
                   x[6] & 0xffffffff))
for a_ in HOOKS + (STUB,):
    uc.hook_add(UC_HOOK_CODE, hook, begin=a_, end=a_)
GUARD_ACQ, GUARD_REL = 0x857ec268, 0x857ec2f0
def guard(uc, addr, size, ud):
    g_ = uc.reg_read(UC_ARM64_REG_X0)
    if addr == GUARD_ACQ: uc.reg_write(UC_ARM64_REG_X0, 1 if uc.mem_read(g_, 1)[0] == 0 else 0)
    else: uc.mem_write(g_, b'\x01')
    uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
if LIBS:
    for a_ in (GUARD_ACQ, GUARD_REL): uc.hook_add(UC_HOOK_CODE, guard, begin=a_, end=a_)

COV = set()
for lo, n in COVER: COV.update(range(lo, lo + 4 * n, 4))
hits = set()
def block(uc, addr, size, ud):
    for a in range(addr, addr + size, 4):
        if a in COV: hits.add(a)
uc.hook_add(UC_HOOK_BLOCK, block)

def fb(x): return struct.unpack('<I', struct.pack('<f', x))[0]
SP = [0.02]
def rf(rng, lo=-4.0, hi=4.0):
    if rng.random() < SP[0]:
        return rng.choice([0, 0x80000000, 0x7f800000, 0xff800000, 0x7fc00000, 0xffc00000, 0x7f800001,
                           0xff812345, rng.getrandbits(32)])
    return fb(rng.uniform(lo, hi))
def rbytes(rng, n): return bytearray(rng.getrandbits(8) for _ in range(n))

def make(rng):
    SP[0] = 0.3 if rng.random() < 0.25 else 0.02
    blobs = []
    nv = rng.choice([0, 1, 2, 3, 6, 8, 12, 24])
    ne = rng.choice([0, 1, 1, 2, 3, 4])
    nrec = rng.choice([0, 1, 2, 5, 16])
    m = rbytes(rng, 0x12b8)
    struct.pack_into('<H', m, 8, rng.getrandbits(16))
    m[0xa] = rng.getrandbits(8)
    m[0xb] = rng.choice([0, 1, 2, 3, 6, 255])
    struct.pack_into('<2I', m, 0x10, rng.choice([rf(rng, 0, 1), 0, 0x80000000, rf(rng)]),
                     rng.choice([rf(rng, 0, 200), 0, rf(rng)]))
    struct.pack_into('<IIQ', m, 0x248, nrec, 0, REC)
    m[0x262] = rng.getrandbits(8)
    struct.pack_into('<IIQ', m, 0x268, nv, 0, VIEWS)
    mode = rng.getrandbits(32)
    struct.pack_into('<I', m, 0xcb8, mode)
    struct.pack_into('<iIQQ', m, 0xee8, ne, 0, ENT, rng.getrandbits(64))
    for s_ in range(44):
        struct.pack_into('<Q', m, 0x1148 + 8 * s_, 0 if rng.random() < 0.5 else rng.getrandbits(64))
    struct.pack_into('<IIQ', m, 0x12a8, rng.choice([0, 1, 4, 100]), 0, GPUREC)
    units = [UNITS + 0x3000 * i for i in range(6)]
    roff = rng.choice([0x40, 0x2100])
    P = 0x848
    pend = units[4:4 + rng.choice([0, 1, 1, 2])]
    sent = M + P + 0x240
    ring = [sent] + [u + roff for u in pend]
    struct.pack_into('<QQ', m, P + 0x240, ring[-1], ring[1 % len(ring)])
    for i in range(1, len(ring)):
        blobs.append((ring[i], struct.pack('<QQ', ring[i - 1], ring[(i + 1) % len(ring)])))
    cnt = len(pend) if rng.random() < 0.85 else 0
    struct.pack_into('<ii', m, P + 0x250, cnt, roff)
    struct.pack_into('<IIQIIQ', m, P + 0x258, 4, 0, TREF, rng.choice([0, 1, 4]), 0, rng.getrandbits(64))
    struct.pack_into('<I', m, P + 0x440, rng.getrandbits(32))
    struct.pack_into('<I5I', m, P + 0x444, rng.getrandbits(32), *[rf(rng, -100, 100) for _ in range(5)])
    blobs.insert(0, (M, m))
    ents = bytearray(ne * 0x1c0)
    for i in range(ne):
        b = 0x1c0 * i
        ents[b:b + 0x1c0] = rbytes(rng, 0x1c0)
        struct.pack_into('<Q', ents, b + 0x150, TREF + 0x420 * i)
        struct.pack_into('<Q', ents, b + 0x160, units[i] if rng.random() < 0.6 else 0)
        struct.pack_into('<i', ents, b + 0x18c, rng.choice([-1, 0, 3, 5]))
        struct.pack_into('<i', ents, b + 0x19c, rng.choice([-1, 0, 1, 5]))
        ents[b + 0x1b8] = rng.choice([0, 0, 0, 1, 2, 3, 5, 6, 7])
        ents[b + 0x1b9] = rng.getrandbits(8)
    blobs.append((ENT, ents))
    for i in range(6):
        u = units[i]
        blobs.append((u + 0x10, struct.pack('<Q', TEX + 0x100 * i)))
        blobs.append((TEX + 0x100 * i + 0x40, struct.pack('<H', rng.choice([0, 1, 2, 8, 0xffff]))))
        f = bytearray(0x4c)
        struct.pack_into('<3I', f, 0, *[rf(rng, -100, 100) for _ in range(3)])
        struct.pack_into('<I', f, 0x28, rf(rng, 0, 1))
        struct.pack_into('<I', f, 0x48, rf(rng, 1, 20000))
        blobs.append((u + 0x278, f))
        a = rng.choice([0, 0, 3, 7])
        blobs.append((u + 0x29c0, struct.pack('<IIII', a, 0, a if rng.random() < 0.6 else rng.choice([0, 9]), 0)))
        blobs.append((u + 0x2d78, struct.pack('<I', rng.getrandbits(32))))
    for i in range(4):
        tr = bytearray(0x20)
        struct.pack_into('<Q', tr, 0x10, TGT + 0x500 * i)
        blobs.append((TREF + 0x420 * i, tr))
        t = bytearray(0x418)
        struct.pack_into('<4I', t, 0x3c8, *[rf(rng, -10, 300) for _ in range(4)])
        for j in range(8):
            struct.pack_into('<Q', t, 0x3d8 + 8 * j, 0 if rng.random() < 0.3 else SURF + 0x100 * j)
        blobs.append((TGT + 0x500 * i, t))
    for j in range(8):
        blobs.append((SURF + 0x100 * j + 0xc0, bytes([rng.getrandbits(8)])))
    vt = bytearray(0x80)
    struct.pack_into('<Q', vt, 0x28, ALIGN_DEFAULT)
    struct.pack_into('<Q', vt, 0x40 + 0x28, STUB)
    blobs.append((VT_DEF, vt))
    blobs.append((STUB, struct.pack('<I', 0xd65f03c0)))
    blobs.append((LAYOUT, struct.pack('<Q', MEMB)))
    memb = rbytes(rng, 0x24)
    struct.pack_into('<I', memb, 0x1c, 4 * rng.randrange(0x10))
    blobs.append((MEMB, memb))
    for i in range(nv):
        v = bytearray(0x20)
        struct.pack_into('<QQQQ', v, 0, VT_DEF if rng.random() < 0.7 else VT_STUB, 0, LAYOUT, CPU + 0x100 * i)
        blobs.append((VIEWS + 0x480 * i + 0x3e0, v))
    blobs.append((REC, rbytes(rng, 16 * 0xc0)))
    g = [rng.getrandbits(32) if rng.random() < 0.5 else rng.choice([0, 1, 2, 5]), rf(rng), rf(rng),
         rng.getrandbits(32) if rng.random() < 0.5 else rng.choice([0, 1, 2])]
    if LIBS:
        # (libs form) the faces' rows are rotations, as the engine's table: signed axis permutations, or random rotations
        face = []
        for _ in range(6):
            if rng.random() < 0.7:
                perm = rng.sample(range(3), 3)
                rows = [[0.0] * 3 for _ in range(3)]
                for r_ in range(3): rows[r_][perm[r_]] = rng.choice([-1.0, 1.0])
            else:
                import math
                a_, b_, c_ = [rng.uniform(-math.pi, math.pi) for _ in range(3)]
                ca, sa, cb, sb, cc, sc = math.cos(a_), math.sin(a_), math.cos(b_), math.sin(b_), math.cos(c_), math.sin(c_)
                rows = [[cb * cc, -cb * sc, sb], [sa * sb * cc + ca * sc, -sa * sb * sc + ca * cc, -sa * cb],
                        [-ca * sb * cc + sa * sc, ca * sb * sc + sa * cc, ca * cb]]
            face += [fb(v) for r_ in rows for v in r_]
    else:
        face = [rf(rng, -1, 1) for _ in range(54)]
    return blobs, g, face

def run(c):
    blobs, g, face = c
    uc.mem_write(DATA, bytes(SIZE))
    for addr, b in blobs: uc.mem_write(addr, bytes(b))
    for a_, v in zip((G_ROT, G_ZS, G_ZO, G_DM), g): uc.mem_write(a_, struct.pack('<I', v))
    uc.mem_write(G_FACE, struct.pack('<54I', *face))
    st.update(ev=[], F=0)
    uc.mem_write(STK, bytes(0x10000))
    for i in range(29): uc.reg_write(UC_ARM64_REG_X0 + i, 0)
    for i in range(32): uc.reg_write(UC_ARM64_REG_Q0 + i, 0)
    uc.reg_write(UC_ARM64_REG_NZCV, 0)
    uc.reg_write(UC_ARM64_REG_X0, M)
    uc.reg_write(UC_ARM64_REG_SP, STK + 0x8000)
    uc.reg_write(UC_ARM64_REG_X30, END)
    uc.ctl_flush_tb()
    try:
        uc.emu_start(FN, END, count=2000000)
    except UcError as err:
        raise Exception('%s at pc %x lr %x' % (err, uc.reg_read(UC_ARM64_REG_PC), uc.reg_read(UC_ARM64_REG_X30)))
    assert uc.reg_read(UC_ARM64_REG_PC) == END
    region = bytes(uc.mem_read(DATA, SIZE))
    if LIBS:
        # (libs form) every NaN word read as 0x7fc00000: the payload a NaN carries depends on the operand order
        w_ = list(struct.unpack('<%dI' % (SIZE // 4), region))
        w_ = [0x7fc00000 if (x & 0x7f800000) == 0x7f800000 and (x & 0x7fffff) else x for x in w_]
        region = struct.pack('<%dI' % (SIZE // 4), *w_)
    return st['ev'], zlib.crc32(region)

def main():
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 3000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    nev = 0
    with open(sys.argv[1], 'wb') as out:
        out.write(struct.pack('<I', n))
        for ci_ in range(n):
            st['case'] = ci_
            c = make(rng)
            ev, crc = run(c)
            nev += sum(1 for e in ev if e[0] == 8)
            blobs, g, face = c
            o = struct.pack('<I', len(blobs))
            for addr, b in blobs: o += struct.pack('<II', addr, len(b)) + bytes(b)
            o += struct.pack('<4I', *g) + struct.pack('<54I', *face)
            o += struct.pack('<I', len(ev))
            for e in ev: o += struct.pack('<I%dI' % len(e), len(e), *e)
            o += struct.pack('<I', crc)
            out.write(o)
    miss = sorted(COV - hits)
    print('faces: %d' % nev, file=sys.stderr)
    print('coverage: %d / %d' % (len(COV & hits), len(COV)), file=sys.stderr)
    print('unreached: ' + (' '.join('%x' % a for a in miss) or 'none'), file=sys.stderr)

main()
