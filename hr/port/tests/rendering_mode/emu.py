# Runs the engine's scene_rendering_mode_apply 0x80ea2840 (whole, with its tail call scene_banc_shadow_setting_apply
# 0x80839fc0 and the leaves the port ports: sun_shadow_quality_reset, f_80ea2c20 / 2c60, env_cube_cull_far_set,
# f_80ea2dc0, exposure_env_set, f_80ea2cb0, f_803c8690, f_80ea2700, f_80ea2c00, f_836c2cc0, f_80ecc030 with
# math_sincosf, f_8083ad30, libc_memcpy; PAC patched in the whole image) under unicorn and writes each case with the
# engine's results for host.cpp, which runs hr/port/env/rendering_mode.cpp on the same bytes (mapped at the same
# addresses) and compares the hook calls and the region bitwise. Patched to ret and logged (the port's hooks):
# os_lock_mutex / os_unlock_mutex, the param object's vfuncs +0xe0 / +0x128 and L's +0x228 (a stub vtable), f_80ea2e30,
# f_809d7530, f_8051e9d0, f_8083aa40, f_808a5090; their results are random and replayed by the host. The 31 banc
# getters and their parent functions (f_80839480, scene_stage_param_parent_b, f_8083a750, f_831dbbc0, f_80a783a0) run
# from the image on parameter objects in the region (own bytes random, parent links in a DAG with generation
# mismatches); the objects' vfunc 0 cast is a stub answering from a per-case table (events 14, written first: object,
# type, result; type 1 the GameBancParam statics, 3 the SceneShadowSetting / ShadowBoxParam statics; unplanted casts
# fail) and logged (event 13). The globals *g_84e5e258 / *g_84eb50a8 / *g_84e41668 / *g_84eb19d0 point into the region.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/rendering_mode/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: the region DATA..+SIZE; u32 events (u32 len, words); the region after.
import random, struct, sys
import numpy as np
from unicorn import *
from unicorn.arm64_const import *

B, FN = 0x80000000, 0x80ea2840
LOCK, UNLOCK = 0x83c62460, 0x83c62470
CUBE_PARAM, ACQ, REL, RESET, ALLOC = 0x80ea2e30, 0x809d7530, 0x8051e9d0, 0x8083aa40, 0x808a5090
# the cast type statics (GOT slot -> type) and the guards of their first-time init (set, so the init is skipped)
STATIC_GOTS = {0x84c9e838: 1, 0x84ca9a58: 3, 0x84ca9b08: 3}
GUARD_GOTS = (0x84c9e840, 0x84ca9a60, 0x84ca9b10)
DATA, SIZE, STUB = 0x10000000, 0x8000, 0x20000000
STK, END = 0x400000, 0x500000
NAMES = {b'p_dynamic_exposure': 1, b'p_dynamic_cloud_ratio': 2, b'p_dynamic_depth_shadow_off': 3,
         b'p_dynamic_depth_shadow_scale': 4}
# The layout (offsets from DATA); see host.cpp, which uses the same table
S, L = 0x0000, 0x1600
CASC_F0, ITEM_F0, VREC_F0 = 0x100, 0x3800, 0x200          # record 0's field; record 1 is one stride on
VT, P0, O0, P1, O1, Q, C00F, ARR, LSF = 0x4700, 0x4a00, 0x4c00, 0x4d00, 0x4f00, 0x5000, 0x5200, 0x5300, 0x5400
BF0, BF0I, GATE, L2ED8, L19C0F, L1A70F, SHPF, CUBEF = 0x5500, 0x5560, 0x5580, 0x5590, 0x55a0, 0x55b0, 0x55c0, 0x55d0
CFAR, CFAR_NODE, C60F, SKY0F, SKY1F = 0x55e0, 0x5620, 0x5630, 0x5640, 0x5660
C28F, C08F, B88F, B00F, GSYSF, ROOTF, ROOTVAR, GFXF, OWNER, PARAMS = (0x5680, 0x5690, 0x56a0, 0x56b0, 0x56c0, 0x56d0,
                                                                     0x56d8, 0x56e0, 0x5700, 0x5710)
LISTF, H, GROUPS, ITEMS, VALS, POOL = 0x5760, 0x5800, 0x5c00, 0x5d00, 0x6000, 0x6800
# the parameter objects: three GameBancParam, three SceneShadowSetting, four ShadowBoxParam; their parent links
STAGES, SETTINGS, BOXES, LINKS = 0x6a00, 0x7600, 0x77e0, 0x7a00
VTC = STUB + 0x100            # the objects' vtable: entry 0 the cast stub (STUB + 12)

img = np.frombuffer(open('work/re/oot/export/image.bin', 'rb').read(), dtype=np.uint8).copy()
w32 = img[:len(img) & ~3].view('<u4')
w32[(w32 == 0xd503237f) | (w32 == 0xd50323ff)] = 0xd503201f
w32[w32 == 0xd65f0fff] = 0xd65f03c0
for a in [LOCK, UNLOCK, CUBE_PARAM, ACQ, REL, RESET, ALLOC]: w32[(a - B) // 4] = 0xd65f03c0
img = bytearray(img.tobytes())
TYPES = {struct.unpack_from('<Q', img, g - B)[0]: t for g, t in STATIC_GOTS.items()}
for g in GUARD_GOTS: img[struct.unpack_from('<Q', img, g - B)[0] - B] = 1
for var, off in ((0x84e5e258, GFXF - 0x2e5), (0x84eb50a8, ROOTF - 0x58), (0x84e41668, GSYSF - 0xeea0), (0x84eb19d0, OWNER)):
    struct.pack_into('<Q', img, var - B, DATA + off)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff); uc.mem_write(B, bytes(img))
uc.mem_map(DATA, 0x10000); uc.mem_map(STK, 0x10000); uc.mem_map(END, 0x1000); uc.mem_map(STUB, 0x1000)
uc.mem_write(STUB, struct.pack('<4I', 0xd65f03c0, 0xd65f03c0, 0xd65f03c0, 0xd65f03c0))
uc.mem_write(VTC, struct.pack('<Q', STUB + 12))
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
st = {}
R = lambda x: uc.reg_read(x)
def rel(a): return (a - DATA) & 0xffffffff
def u64(a): return struct.unpack('<Q', uc.mem_read(a, 8))[0]
def cstr(a):
    s = bytes(uc.mem_read(a, 64)); return s[:s.index(b'\0')]
def ret(v): uc.reg_write(UC_ARM64_REG_X0, v)
def hook(uc, addr, size, ud):
    ev, rng = st['ev'], st['rng']
    x0, x1, x2 = R(UC_ARM64_REG_X0), R(UC_ARM64_REG_X1), R(UC_ARM64_REG_X2)
    if addr == LOCK: assert x0 == DATA + S + 0xcf8; ev.append((1,))
    elif addr == UNLOCK: assert x0 == DATA + S + 0xcf8; ev.append((2,))
    elif addr == STUB:          # param find
        v = rng.choice([-1, -1, 0, 5, 0x7fffffff]) & 0xffffffff
        ev.append((3, rel(x0), x1 & 0xffffffff, NAMES[cstr(u64(x2))], v)); ret(v)
    elif addr == STUB + 4:      # param set
        ev.append((4, rel(x0), x1 & 0xffffffff, x2 & 0xffffffff, R(UC_ARM64_REG_S0) & 0xffffffff))
    elif addr == STUB + 8:      # view count
        v = rng.choice([-1, 0, 1, 2, 3, 3]) & 0xffffffff
        ev.append((5, rel(x0), v)); ret(v)
    elif addr == CUBE_PARAM:
        v = DATA + VALS + 4 * rng.randrange(0x1fd); ev.append((6, x0 & 0xffffffff, x0 >> 32, rel(v))); ret(v)
    elif addr == ACQ:
        v = rng.choice([0, DATA + H, DATA + H, DATA + H])
        struct.pack_into('<Q', st['tmp'], 0, v); uc.mem_write(R(UC_ARM64_REG_X8), bytes(st['tmp'][:8]))
        ev.append((7, rel(x0), rel(v) if v else 0))
    elif addr == REL: ev.append((8, (u64(x0) - DATA) & 0xffffffff if u64(x0) else 0))
    elif addr == RESET: ev.append((9, rel(x0)))
    elif addr == STUB + 12:     # an object's cast (vfunc 0)
        t = TYPES.get(x1, 9)
        v = st['casts'].get((rel(x0), t), 0)
        ev.append((13, rel(x0), t, v)); ret(DATA + v if v else 0)
    elif addr == ALLOC:
        v = rng.choice([0, DATA + POOL, DATA + POOL + 0x70, DATA + POOL + 0xe0])
        ev.append((12, rel(x0), rel(v) if v else 0)); ret(v)
for a in [LOCK, UNLOCK, STUB, STUB + 4, STUB + 8, STUB + 12, CUBE_PARAM, ACQ, REL, RESET, ALLOC]:
    uc.hook_add(UC_HOOK_CODE, hook, begin=a, end=a)
FN_END = 0x80ea2b68 + 0x88
COV = set(range(FN, 0x80ea2bf4, 4)) | set(range(0x80839fc0, 0x8083a520 + 0x44, 4)); hits = set()
GETTERS = [0x80839f60, 0x8083a5d0, 0x80839d20, 0x80839cc0, 0x8083a630, 0x80839d80, 0x8083a690, 0x80839e40,
           0x80839de0, 0x80839f00, 0x8083a800, 0x8083a8c0, 0x8083a860, 0x8083a920, 0x80839ea0, 0x8083a980,
           0x8083a570, 0x8083a6f0, 0x8083a9e0, 0x80839c60, 0x8083abe0, 0x8083aaf0, 0x80839c00, 0x80839a30,
           0x80839ba0, 0x808399d0, 0x80839970, 0x80839910, 0x808398b0, 0x8083acd0, 0x80839850]
GETTERS_COV = set(); getter_hits = set()
SIZES = {0x8083abe0: 59, 0x8083aaf0: 59, 0x80839480: 44, 0x80839a90: 43, 0x8083a750: 44, 0x831dbbc0: 40, 0x80a783a0: 12}
for g in GETTERS + [0x80839480, 0x80839a90, 0x8083a750, 0x831dbbc0, 0x80a783a0]:
    GETTERS_COV |= set(range(g, g + 4 * SIZES.get(g, 23), 4))
def block(uc, addr, size, ud):
    for a in range(addr, addr + size, 4):
        if a in COV: hits.add(a)
        if a in GETTERS_COV: getter_hits.add(a)
uc.hook_add(UC_HOOK_BLOCK, block)

def make(rng):
    d = bytearray(rng.getrandbits(8) for _ in range(SIZE))
    def q(off, v): struct.pack_into('<Q', d, off, v & 0xffffffffffffffff)
    def w(off, v): struct.pack_into('<I', d, off, v & 0xffffffff)
    def p(off, v): q(off, DATA + v)
    if rng.random() < 0.95: d[S + 0xe20] |= 2
    d[GFXF] = rng.choice([0, 1, 2, 3, 4, 5, 6, 7, rng.getrandbits(8)])
    p(ROOTF, ROOTVAR); p(ROOTVAR, L)
    p(L, VT); p(PARAMS, VT)
    p(VT + 0xe0, STUB - DATA); p(VT + 0x128, STUB + 4 - DATA); p(VT + 0x228, STUB + 8 - DATA)
    # S
    q(S + 0x968, DATA + GATE if rng.random() < 0.7 else 0)
    p(S + 0x978, PARAMS)
    w(S + 0x988, rng.choice([0, 1, 2])); p(S + 0x990, ITEM_F0 - 0x190)
    p(S + 0xb00, B00F - 8); p(S + 0xb10, CFAR); p(S + 0xb28, LSF + 0x90 - 0x10)
    w(LSF + 0x90, rng.choice([0, 1, 2])); p(LSF + 0x98, CASC_F0 - 0x7364)   # the cascade owner at LSF+0x80
    p(S + 0xb30, Q); p(S + 0xb60, LISTF - 0xe8); p(S + 0xb88, B88F - 0x11); p(S + 0xba8, LSF - 0xbac)
    p(S + 0xbf0, BF0); p(BF0, BF0I); p(S + 0xc00, C00F - 0x2fc); p(S + 0xc08, C08F - 0x318)
    q(S + 0xc28, DATA + C28F - 0x1e8 if rng.random() < 0.7 else 0)
    p(S + 0xc60, C60F - 0x290); p(S + 0xc98, SKY0F - 0xa48); p(S + 0xca0, SKY1F - 0xa48)
    # C00's arrays
    for k, off in enumerate((0x318, 0x338, 0x358)):
        w(C00F - 0x2fc + off, rng.choice([-1, 0, 1, 3, 4])); p(C00F - 0x2fc + off + 8, ARR + 0x10 * k)
    # L
    w(L + 0x130, rng.choice([0, 1, 2])); p(L + 0x138, VREC_F0 - 0x5f8)
    p(VREC_F0, P0); p(VREC_F0 + 0x5548, P1)
    q(P0 + 0x100, DATA + O0 if rng.random() < 0.8 else 0); q(P1 + 0x100, DATA + O1 if rng.random() < 0.8 else 0)
    p(L + 0x168, SHPF - 0x4e0); p(L + 0x19c0, L19C0F - 0x5c4); p(L + 0x1a70, L1A70F - 0x1d0)
    q(L + 0x2ed8, DATA + L2ED8 - 8 if rng.random() < 0.7 else 0)
    q(L + 0x30f0, DATA + CUBEF - 0x14 if rng.random() < 0.8 else 0)
    p(CFAR + 0x28, CFAR_NODE - 0x150)
    # the banc handle, the parameter objects and the shadow box groups
    stages = [STAGES + 0x400 * k for k in range(3)]
    settings = [SETTINGS + 0xa0 * k for k in range(3)]
    boxes = [BOXES + 0x80 * k for k in range(4)]
    q(H + 0x150, rng.choice([0, DATA + stages[0], DATA + stages[0], DATA + stages[1], DATA + stages[2]]))
    casts = {}
    nlink = [0]
    def links(objs, t):
        # each object: no parent, or a link (generation matching or not) to a later object of the list, an object
        # of another kind, or nothing; the casts planted (most succeed)
        for i, o in enumerate(objs):
            q(o, VTC)
            q(o + 0x10, rng.choice([0, 0, 1, 1, 1, 0x100]))
            if rng.random() < 0.1:
                q(o + 0x18, 0); continue
            l = LINKS + 0x10 * nlink[0]; nlink[0] += 1
            p(o + 0x18, l)
            gen = rng.getrandbits(32)
            w(o + 0x20, gen); w(l + 0xc, gen if rng.random() < 0.85 else gen ^ 1)
            later = objs[i + 1:]
            target = rng.choice(later + later + [settings[0], boxes[0], 0]) if later else rng.choice([0, objs[0], settings[0]])
            q(l, DATA + target if target else 0)
            if target and rng.random() < 0.9 and target in later:
                casts[(target, t)] = target
    links(stages, 1); links(settings, 3); links(boxes, 3)
    if rng.random() < 0.1: casts[(stages[0], 3)] = settings[0]          # a cast of the wrong kind succeeding
    ng = rng.choice([1, 2, 3])
    for k in range(3):
        g = GROUPS + 0x20 * k
        w(g + 8, rng.choice([-1, 0, 1, 2, 3, 3])); p(g + 0x10, ITEMS + 0x20 * k)
        q(g + 0x18, DATA + g + 0x20 if k + 1 < ng else 0)
    for k, s in enumerate(stages):
        p(s + 0x240, settings[k])
        g = s + 0x268
        w(g + 8, rng.choice([-1, 0, 1, 2, 3])); p(g + 0x10, ITEMS + 0x60 + 0x20 * k)
        q(g + 0x18, DATA + GROUPS if rng.random() < 0.6 else 0)
    for a in range(ITEMS, ITEMS + 0xc0, 8): p(a, rng.choice(boxes))
    return bytes(d), casts

def run(d, casts, rng):
    uc.mem_write(DATA, d); uc.mem_write(STK, bytes(0x10000))
    st.update(ev=[(14, o, t, r) for (o, t), r in sorted(casts.items())], rng=rng, tmp=bytearray(8), casts=casts)
    for i in range(29): uc.reg_write(UC_ARM64_REG_X0 + i, 0)
    for i in range(32): uc.reg_write(UC_ARM64_REG_Q0 + i, 0)
    uc.reg_write(UC_ARM64_REG_NZCV, 0)
    for r_, v in ((UC_ARM64_REG_X0, DATA + S), (UC_ARM64_REG_SP, STK + 0x8000), (UC_ARM64_REG_X30, END)):
        uc.reg_write(r_, v)
    uc.ctl_flush_tb()
    uc.emu_start(FN, END, count=200000)
    assert uc.reg_read(UC_ARM64_REG_PC) == END, hex(uc.reg_read(UC_ARM64_REG_PC))
    return st['ev'], bytes(uc.mem_read(DATA, SIZE))

n = int(sys.argv[2]) if len(sys.argv) > 2 else 2000
rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
with open(sys.argv[1], 'wb') as out:
    out.write(struct.pack('<I', n))
    for i in range(n):
        d, casts = make(rng)
        ev, after = run(d, casts, rng)
        out.write(d + struct.pack('<I', len(ev)))
        for e in ev: out.write(struct.pack('<I%dI' % len(e), len(e), *e))
        out.write(after)
print('coverage: %d / %d' % (len(COV & hits), len(COV)), file=sys.stderr)
print('unreached: ' + (' '.join('%x' % a for a in sorted(COV - hits)) or 'none'), file=sys.stderr)
print('getters and parent functions: %d / %d instructions reached' % (len(GETTERS_COV & getter_hits), len(GETTERS_COV)),
      file=sys.stderr)
