# Runs the engine's cull_cpu_shapes region G 0x800a1c60..0x8009fa3c (the unit blocks: vfunc +0x2a8 inlined, the LOD
# mask word, the unit update with the placement members, the instance lists and ring copy refresh, the materials, the
# model event, the end's state clear) under unicorn on random models, and writes the cases with the engine's results
# for host.cpp. pacibsp / retab / autibsp patched; every callee is a logging stub: the model's vfuncs +0x2b0 / +0x2a8 /
# +0x1e8 / +0xc8 / +0x320 when not the defaults (the counts return the case's values), the event sink's +0x10 / +0,
# shape_world_write_billboard 0x8009b8a0 (with the 4x4 at x2), f_8002a5a0, shape_world_write_units 0x8009ba60,
# shape_list_build_instance 0x806002e0, ubo_material_copy_write 0x8009b7b0, gfx_buffer_map 0x800a8df0 (returns the
# slot's 0x100-byte block in the data region), gfx_buffer_flush_cached 0x800a9510, f_80021a00. The member table and the
# frame word through GOT entries 0x84cb5a08 / 0x84ca6db8 pointed at the data region.
# Entry state: x19 the model, x25 the context, w26 = [sp+0x158] the view count, [sp+0x168] the views (0x830 each).
# Usage (repository root):
#   work/venv/bin/python -I hr/port/tests/cull_shapes_blocks/emu.py <cases.bin> [n] [seed]
# File: u32 n, then per case: u32 chunk count, chunks (u64 address, u32 length, bytes), i32 params[5] (view count,
# shape vfunc count, material vfunc count, has-listeners, unused), u32 log entries (u32 id, u64 a[4], 64 bytes),
# then the chunks' bytes after the run (same order and lengths).
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

IMG = 'work/re/oot/export/image.bin'
B = 0x80000000
ENTRY, STOP_AT = 0x800a1c60, 0x8009fa3c
img = bytearray(open(IMG, 'rb').read())
for lo, hi in ((0x8009b000, 0x800a4000),):
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w == 0xd503237f: struct.pack_into('<I', img, a - B, 0xd503201f)
        if w == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)
        if w == 0xd50323ff: struct.pack_into('<I', img, a - B, 0xd503201f)
DEF_UPD, DEF_UNIT, DEF_SCNT, DEF_MCNT = (struct.unpack_from('<Q', img, a - B)[0]
                                         for a in (0x84ca3150, 0x84ca3160, 0x84ca30f8, 0x84ca30c8))
DATA, DSIZE = 0x10000000, 0x40000           # host.cpp maps the same address
MODEL, VT, CTX, VIEWS, CAMS = 0x10000000, 0x10001000, 0x10002000, 0x10006000, 0x10009000
LOD, PASSB, ITEMS, SLOTS, BUFS = 0x1000a000, 0x1000d000, 0x1000e000, 0x1000f000, 0x10012000
SHAPES, RECS, MATS, MATP, TABLE, CHAIN, SINKVT = (0x10018000, 0x10018100, 0x10019000, 0x10019800, 0x1001a000,
                                                  0x1001a400, 0x1001b000)
NS, NSLOT, NM, NV, NCAM = 6, 16, 8, 4, 4
struct.pack_into('<Q', img, 0x84cb5a08 - B, CHAIN)          # [[CHAIN]+0xa0] -> CHAIN+0x200, [CHAIN+0x200] = TABLE
struct.pack_into('<Q', img, 0x84ca6db8 - B, CHAIN + 0x300)  # [CHAIN+0x300] = CHAIN+0x380, w[+0xc] the frame half
STK, STUBS = 0x20000000, 0x20100000
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
uc.mem_map(DATA, DSIZE); uc.mem_map(STK, 0x10000); uc.mem_map(STUBS, 0x1000)
uc.mem_write(STUBS, struct.pack('<I', 0xd65f03c0) * 0x400)
SP = STK + 0x4000
S_PRE, S_UPD, S_SCNT, S_MCNT, S_UNIT, S_HAS, S_INV = (STUBS + 0x10 * i for i in range(7))
# log ids (host.cpp uses the same)
ID = {S_PRE: 1, S_UPD: 2, S_SCNT: 3, S_MCNT: 4, S_UNIT: 5, S_HAS: 6, S_INV: 7, 0x8009b8a0: 8, 0x8002a5a0: 9,
      0x8009ba60: 10, 0x806002e0: 11, 0x8009b7b0: 12, 0x800a8df0: 13, 0x800a9510: 14, 0x80021a00: 15}

st = {}
def hook(uc, a, sz, ud):
    if a not in ID: return
    i = ID[a]
    x = [uc.reg_read(r) for r in (UC_ARM64_REG_X0, UC_ARM64_REG_X1, UC_ARM64_REG_X2, UC_ARM64_REG_X3)]
    extra = bytes(64)
    r = 0
    if i == 2: x[3] &= 0xffffffff
    if i in (3, 4): r = st['cnt'][i - 3] & 0xffffffffffffffff; x[1:] = [0, 0, 0]
    elif i in (1, 5): x[2:] = [0, 0] if i == 1 else [0, 0]; x[1] = x[1] if i == 1 else 0
    elif i == 6: r = st['has']; x[1:] = [0, 0, 0]
    elif i == 7: extra = bytes(uc.mem_read(x[1], 0x40)); x[2:] = [0, 0]; x[1] = 0
    elif i == 8: extra = bytes(uc.mem_read(x[2], 0x40)); x[1] &= 0xffffffff; x[3] &= 0xffffffff; x[2] = 0
    elif i in (9, 10, 11, 12): x[1] &= 0xffffffff; x[2:] = [0, 0]
    elif i == 13:
        o = x[0] - SLOTS
        assert 0 <= o < NS * NSLOT * 0x48 and o % 0x48 == 0, hex(x[0])
        r = BUFS + 0x100 * (o // 0x48); x[1:] = [0, 0, 0]
    elif i == 14: x[3] = 0
    elif i == 15: x[1:] = [0, 0, 0]
    st['log'].append(struct.pack('<I4Q', i, *x) + extra)
    uc.reg_write(UC_ARM64_REG_X0, r)
    uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
uc.hook_add(UC_HOOK_CODE, hook, begin=STUBS, end=STUBS + 0x100)
for a in ID:
    if a >= B: uc.hook_add(UC_HOOK_CODE, hook, begin=a, end=a)

COVER = {0x800a36f0: 'pre update', 0x800a276c: 'vfunc 2a8', 0x800a3858: 'billboard', 0x800a2c1c: 'lod store',
         0x800a38d0: 'vfunc 320', 0x800a2df0: 'offset', 0x800a2d94: 'build', 0x800a2130: 'refresh',
         0x800a3b1c: 'refresh next', 0x800a3954: 'mat ptrs', 0x800a1da0: 'event'}
hits = dict.fromkeys(COVER, 0)
def on(uc, a, sz, ud): hits[a] += 1
for a in COVER: uc.hook_add(UC_HOOK_CODE, on, begin=a, end=a)

def rb(rng, n): return bytes(rng.getrandbits(8) for _ in range(n))

def rfloat(rng):
    r = rng.random()
    if r < 0.1: return rng.choice([0, 0x80000000, 0x7f800000, 0x7fc00001, 0x7f800001, 1])
    return struct.unpack('<I', struct.pack('<f', rng.uniform(-4, 4)))[0]

def make_case(rng):
    ch = []
    def put(a, b): ch.append((a, bytes(b)))
    m = bytearray(rb(rng, 0x400))
    pick = lambda p: rng.random() < p
    struct.pack_into('<Q', m, 0, VT)
    struct.pack_into('<H', m, 0x12, rng.getrandbits(16))
    struct.pack_into('<H', m, 0x14, rng.getrandbits(16))
    struct.pack_into('<Q', m, 0x38, PASSB)
    struct.pack_into('<Q', m, 0x40, LOD)
    struct.pack_into('<Q', m, 0x48, 0 if pick(0.8) else 0x1234)
    struct.pack_into('<Q', m, 0x90, SINKVT)
    m[0xf1] = 1 if pick(0.6) else rng.getrandbits(8)
    struct.pack_into('<HH', m, 0xf4, rng.randrange(NS + 1), rng.randrange(NM + 1))
    struct.pack_into('<QQ', m, 0x100, ITEMS, MATS)
    struct.pack_into('<Q', m, 0x110, MATP if pick(0.3) else 0)
    struct.pack_into('<QQ', m, 0x158, SHAPES, RECS)
    for o in (0x2d0, 0x2ec): struct.pack_into('<3I', m, o, *(rfloat(rng) for _ in range(3)))
    fl = rng.getrandbits(16)
    if pick(0.3): fl &= ~0x1a00
    struct.pack_into('<H', m, 0x2fc, fl)
    put(MODEL, m)
    vt = bytearray(0x400)
    struct.pack_into('<Q', vt, 0x2a8, DEF_UPD if pick(0.9) else S_UPD)
    struct.pack_into('<Q', vt, 0x2b0, S_PRE)
    struct.pack_into('<Q', vt, 0x1e8, DEF_SCNT if pick(0.7) else S_SCNT)
    struct.pack_into('<Q', vt, 0xc8, DEF_MCNT if pick(0.7) else S_MCNT)
    struct.pack_into('<Q', vt, 0x320, DEF_UNIT if pick(0.85) else S_UNIT)
    put(VT, vt)
    put(SINKVT, struct.pack('<QQQ', S_INV, 0, S_HAS))
    put(CTX + 0x3bf8, rb(rng, 4))
    views = bytearray(NV * 0x830)
    for v in range(NV):
        idx = rng.randrange(40) if pick(0.3) else rng.randrange(8)
        struct.pack_into('<H', views, 0x830 * v, idx)
        for k in range(28): struct.pack_into('<Q', views, 0x830 * v + 0x18 + 8 * k, CAMS + 0x100 * rng.randrange(NCAM))
    put(VIEWS, views)
    cams = bytearray(NCAM * 0x100)
    for c in range(NCAM): struct.pack_into('<12I', cams, 0x100 * c + 0xa8, *(rfloat(rng) for _ in range(12)))
    put(CAMS, cams)
    put(LOD, rb(rng, 40 * 0x100))
    pb = bytearray(0x40); pb[0x22] = rng.randrange(28); put(PASSB, pb)
    items = bytearray(NS * 0x70)
    for s in range(NS):
        o = 0x70 * s
        items[o + 0xc] = rng.choice([0, 1, 2, 3, 1, 2])
        items[o + 0xd] = rng.getrandbits(8) if pick(0.4) else 0
        items[o + 0xf] = rng.randrange(5)
        struct.pack_into('<Q', items, o + 0x20, SLOTS + NSLOT * 0x48 * s)
    put(ITEMS, items)
    put(BUFS, rb(rng, NS * NSLOT * 0x100))
    put(SHAPES, b''.join(struct.pack('<Q', 0 if pick(0.2) else 0x30000000 + 0x100 * s) for s in range(NS)))
    recs = bytearray(NS * 0x10)
    for s in range(NS):
        d = rng.getrandbits(64)
        if pick(0.3): d &= rng.getrandbits(64) & rng.getrandbits(64)
        struct.pack_into('<Q', recs, 0x10 * s, d)
        recs[0x10 * s + 8] = rng.getrandbits(8)
        recs[0x10 * s + 9:0x10 * s + 0x10] = rb(rng, 7)
    put(RECS, recs)
    put(MATP, b''.join(struct.pack('<Q', 0x31000000 + 0x40 * i) for i in range(NM)))
    tab = bytearray(16 * 0xc)
    for i in range(16):
        size = 0x80 if i == 14 else (0x30 if i == 0 else 0xc)
        struct.pack_into('<I', tab, 0xc * i + 4, 4 * rng.randrange((0x100 - size) // 4 + 1))
    put(TABLE, tab)
    chain = bytearray(0x400)
    struct.pack_into('<Q', chain, 0, CHAIN + 0x100)       # [CHAIN] the object
    struct.pack_into('<Q', chain, 0x1a0, CHAIN + 0x200)   # [obj + 0xa0]
    struct.pack_into('<Q', chain, 0x200, TABLE)
    struct.pack_into('<Q', chain, 0x300, CHAIN + 0x380)
    struct.pack_into('<I', chain, 0x38c, rng.getrandbits(32))
    put(CHAIN, chain)
    count = rng.choice([0, 1, 2, 3, 4, 4, -1, rng.randrange(NV + 1)])
    cnt = [rng.choice([0, 1, NS, rng.randrange(NS + 1), -1]), rng.choice([0, 1, NM, rng.randrange(NM + 1), -2])]
    has = rng.getrandbits(32)
    return ch, count, cnt, has

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 2000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out.write(struct.pack('<I', n))
    for _ in range(n):
        ch, count, cnt, has = make_case(rng)
        uc.mem_write(DATA, bytes(DSIZE))
        for a, b in ch: uc.mem_write(a, b)
        uc.mem_write(STK, b'\xa5' * 0x10000)
        uc.mem_write(SP + 0x158, struct.pack('<i', count))
        uc.mem_write(SP + 0x168, struct.pack('<Q', VIEWS))
        st.update(cnt=cnt, has=has, log=[])
        uc.reg_write(UC_ARM64_REG_SP, SP)
        uc.reg_write(UC_ARM64_REG_X19, MODEL)
        uc.reg_write(UC_ARM64_REG_X25, CTX)
        uc.reg_write(UC_ARM64_REG_X26, count & 0xffffffff)
        uc.ctl_flush_tb()
        try: uc.emu_start(ENTRY, STOP_AT, count=2000000)
        except UcError as e:
            print("fault", hex(uc.reg_read(UC_ARM64_REG_PC)), [hex(uc.reg_read(r)) for r in (UC_ARM64_REG_X8, UC_ARM64_REG_X9, UC_ARM64_REG_X10)], file=sys.stderr); raise
        assert uc.reg_read(UC_ARM64_REG_PC) == STOP_AT, hex(uc.reg_read(UC_ARM64_REG_PC))
        out.write(struct.pack('<I', len(ch)))
        for a, b in ch: out.write(struct.pack('<QI', a, len(b)) + b)
        out.write(struct.pack('<5i', count, cnt[0], cnt[1], has - (1 << 32) if has >= 1 << 31 else has, 0))
        out.write(struct.pack('<I', len(st['log'])) + b''.join(st['log']))
        for a, b in ch: out.write(bytes(uc.mem_read(a, len(b))))
    print(' '.join(f'{v}:{hits[k]}' for k, v in COVER.items()), file=sys.stderr)

main()
