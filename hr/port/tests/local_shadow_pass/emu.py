# Runs the engine's pass_local_shadow 0x80255be0 (whole) under unicorn with lights that draw, every call site in it
# skipped (memcpy / memcmp done, math_tanf computed, the main camera's projection getter returning the case's matrix,
# the vfx emitter queries and the observer's enabled query answered from the case), and logs the light loop's steps:
# the map target, the casters' calls (the recorded jobs' command lists, or the inline draw with its observer events),
# the map target's pop, the texture handle, and the resolve (its target, blend state, program, textures, draw and
# end; each inline span is one step, logged where it starts). The casters' queue records are installed when the
# light's key is built (a match, a checksum-only match, decoys, or none). Writes each case with the objects' bytes
# before and after (the manager, the lights, the views), the resolve blocks and the steps, for host_libs.cpp.
# Usage (repository root):
#   work/venv/bin/python -I hr/port/tests/local_shadow_pass/emu.py <cases.bin> [n] [seed]
import math, random, struct, sys, zlib
from unicorn import *
from unicorn.arm64_const import *

IMG = 'work/re/oot/export/image.bin'
B = 0x80000000
FN, FN_END = 0x80255be0, 0x8025b904
MEMCPY_SITES = {0x80255db8, 0x80255df0, 0x80255f90, 0x80255fc8, 0x802561dc, 0x802562bc, 0x80256828, 0x8025af90, 0x8025b22c}
MEMCMP_SITE = 0x8025671c
MASK_INFO_COPY = 0x802561dc   # the mask target's info words (+0x40..) to the stack
HAS_EMITTERS = 0x8027be40
G_ROTATION, G_GRAPHICS, G_VFX, G_RING = 0x84cb4c38, 0x84ca2d60, 0x84ca2bc8, 0x84ea1470
KEY_VTABLE, MASK_OBJECT, BIAS_FUNCTION, KEY_NAME = 0x84baa208, 0x84baa450, 0x831e5d50, 0x83d39695
NO_OBSERVER = 0x835c3bb0
PROJ_GETTERS = (0x8035f360, 0x8035f350, 0x8035f340, 0x8035e910)   # the a5 vtable's +0x20, +0x28, +0x30, +0x38
SETUP = (0x80255cc4, 0x802564a4)
FRAME_SIZE = 0x8025617c
VFX_GATE = (0x802591b8, 0x802591c8, 0x802591d8)
VFX_DRAW = (0x802594dc, 0x802594fc, 0x802596b8, 0x80259858)
POST = (0x8025b124, 0x8025b138, 0x8025b15c, 0x8025b170)
RELEASE = (0x80259244, 0x80259288, 0x802592e0, 0x80259320, 0x80259380, 0x802593c0, 0x80259420, 0x80259460, 0x802596f8)
SIMPLE = {0x80255cc0: 'M', 0x8025905c: 'C', 0x80259080: 'V', 0x8025909c: 'R', 0x80259170: 'P', 0x80259184: 'G',
          0x802591f0: 'O', 0x8025922c: 'Z', 0x80259468: 'U', 0x80255c90: 'T'}
# The light loop
LOOP_HEAD, LIGHT_TOP = 0x80256494, 0x802564a4
DEPTH_SITE, GATE, CALL_COMMANDS, INLINE_SITE = 0x8025654c, 0x80256628, 0x80256898, 0x80258528
OBSERVER_ENABLED, OBSERVER_NOTIFY = (0x8025ad80, 0x8025adc8), (0x8025adbc, 0x8025ae04)
BLEND_SITE, TANF_SITE, PROJ_SITE = 0x80256d6c, 0x80257468, 0x802574e8
# span starts (their marker) and ends
SPAN_START = {0x8025689c: 'p', 0x80256908: 'h', 0x8025695c: 'b', 0x80256e38: 'g', 0x80257024: 't', 0x80257a70: 'r',
              0x802583c0: 'e'}
SPAN_END = {0x802568f4, 0x80256944, 0x80256c54, 0x80256c58, 0x802573f0, LOOP_HEAD}

img = bytearray(open(IMG, 'rb').read())
def iw(a): return struct.unpack_from('<I', img, a - B)[0]
SITES = {}
for a in range(FN, FN_END, 4):
    w = iw(a)
    if w == 0xd503237f: struct.pack_into('<I', img, a - B, 0xd503201f)
    elif w == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)
    elif (w & 0xfc000000) == 0x94000000:
        off = w & 0x3ffffff
        if off & 0x2000000: off -= 0x4000000
        SITES[a] = ('bl', a + 4 * off)
    elif (w & 0xfffffc1f) == 0xd63f0000:
        SITES[a] = ('blr', (w >> 5) & 31)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
mapped = set()
def on_unmapped(uc, access, addr, size, value, ud):
    p = addr & ~0xfff
    if len(mapped) > 4000 or p >= 0x1000000000000: return False
    uc.mem_map(p, 0x1000); mapped.add(p)
    return True
uc.hook_add(UC_HOOK_MEM_READ_UNMAPPED | UC_HOOK_MEM_WRITE_UNMAPPED | UC_HOOK_MEM_FETCH_UNMAPPED, on_unmapped)

STK, RET = 0x7000000, 0x7100000
M, HOLD, A2, A3, A4, A5, REND, VIEWS, LIGHTS, SLOTS, LIST, TINFO, MISC, QUEUES, RECS, JOBS, PROGS, RING, BLOCKS, MARKS = (
    0x1000000, 0x1100000, 0x1200000, 0x1300000, 0x1310000, 0x1320000, 0x1400000, 0x1500000, 0x1600000, 0x1700000,
    0x1710000, 0x1720000, 0x1730000, 0x1800000, 0x1810000, 0x1820000, 0x1830000, 0x1840000, 0x1850000, 0x1860000)
OBJS = (M, HOLD, A2, A3, A4, A5, REND, VIEWS, LIGHTS, SLOTS, LIST, TINFO, MISC, QUEUES, RECS, JOBS, PROGS, RING, BLOCKS,
        MARKS)
for base in OBJS: uc.mem_map(base, 0x10000)
uc.mem_map(STK, 0x40000); uc.mem_map(RET, 0x1000)
VIEW_STRIDE, LIGHT_STRIDE, QUEUE_STRIDE, REC_SET = 0x1000, 0x1000, 0x100, 0x800
STUB_ENABLED, STUB_NOTIFY = 0x1730f00, 0x1730f08
LIGHT_BYTES, VIEW_BYTES, M_BYTES = 0x870, 0x5f0, 0xc70
# the light's words the pass reads (random floats)
LIGHT_FLOATS = ((0x248, 0x288), (0x2a4, 0x2b0), (0x620, 0x650), (0x668, 0x680), (0x6a4, 0x6bc), (0x7b0, 0x7b8),
                (0x7cc, 0x7d4), (0x80c, 0x814), (0x84c, 0x860))
X13, Y = RING + 0x200, RING + 0x400

st = {}
def ev(*e): st['events'].append(e)
def rd(a, n): return bytes(uc.mem_read(a, n))
def r64(a): return struct.unpack('<Q', rd(a, 8))[0]
def r32(a): return struct.unpack('<I', rd(a, 4))[0]
def w64(a, v): uc.mem_write(a, struct.pack('<Q', v & 0xffffffffffffffff))
def w32(a, v): uc.mem_write(a, struct.pack('<I', v & 0xffffffff))
def w16(a, v): uc.mem_write(a, struct.pack('<H', v & 0xffff))
def w8(a, v): uc.mem_write(a, bytes([v & 0xff]))
def wf(a, v): uc.mem_write(a, struct.pack('<f', v))
def f32(x): return struct.unpack('<f', struct.pack('<f', x))[0]
def light_index(x): return (x - LIGHTS) // LIGHT_STRIDE

def install_records(uc):
    """At the gate: the queue's key records for this light (from its plan) around the key just built"""
    sp = uc.reg_read(UC_ARM64_REG_SP)
    key = rd(sp + 0x508, 0x70)
    q = r64(uc.reg_read(UC_ARM64_REG_X20) + 8)
    plan = st['plans'][st['light_calls']]
    st['light_calls'] += 1
    plan['key'] = key
    qi = (q - QUEUES) // QUEUE_STRIDE
    w32(q + 0x2c, plan['record_count']); w32(q + 0x14, plan['present'])
    recs = RECS + REC_SET * qi
    w64(q + 0x38, recs); w32(q + 0x40, len(plan['records'])); w32(q + 0x30, plan['capacity'])
    crc = zlib.crc32(key)
    for r, kind in enumerate(plan['records']):
        a = recs + 0xe0 * r
        uc.mem_write(a, bytes(0xe0))
        k = bytearray(key)
        if kind == 'crc': k[plan['flip']] ^= 0x40
        if kind == 'decoy':
            k[plan['flip']] ^= 0x40
            uc.mem_write(a, bytes(k)); w32(a + 0xc0, plan['decoy_crc'])
        else:
            uc.mem_write(a, bytes(k)); w32(a + 0xc0, crc)
        if kind == 'match':
            jobs = JOBS + 0x800 * qi
            w32(a + 0xc8, len(plan['jobs'])); w64(a + 0xd0, jobs); w32(a + 0xd8, plan['out'])
            for j, (order, flags, handle) in enumerate(plan['jobs']):
                ja = jobs + 0x100 + 0x70 * j
                w64(jobs + 8 * j, ja); w64(ja + 0x50, handle); w8(ja + 0x58, flags); w32(ja + 0x68, order)
    obs = st['observer'][(q - QUEUES) // QUEUE_STRIDE]

def hook(uc, a, sz, ud):
    if a in SPAN_START:
        st['span'] = SPAN_START[a]
        k = st['span']
        x25 = uc.reg_read(UC_ARM64_REG_X25)
        if k in 'ph': ev(k, light_index(x25))
        elif k in 'gt':
            p = uc.reg_read(UC_ARM64_REG_X24)
            ev(k, st['prog_id'](p), *( [light_index(x25)] if k == 't' else []))
        elif k == 'r':
            p = uc.reg_read(UC_ARM64_REG_X24)
            ev('r', st['prog_id'](p))
        elif k == 'e': ev('e')
        elif k == 'b': ev('b')
        if a not in SITES: return
    if a in SPAN_END and a not in SITES:
        if a == 0x80256c54:
            sp = uc.reg_read(UC_ARM64_REG_SP)
            st['events'][-1] = ('b', struct.unpack('<H', rd(sp + 0x1d8, 2))[0], struct.unpack('<H', rd(sp + 0x1da, 2))[0],
                                struct.unpack('<H', rd(sp + 0x1e2, 2))[0])
        st['span'] = None
        return
    if a == GATE:
        install_records(uc)
        return
    if a == LIGHT_TOP:
        st['span'] = None
        return
    if a not in SITES: return
    kind, t = SITES[a]
    if kind == 'blr': t = uc.reg_read(UC_ARM64_REG_X0 + t) if t < 29 else 0
    x = [uc.reg_read(UC_ARM64_REG_X0 + i) for i in range(8)]
    r = None
    if a in MEMCPY_SITES and x[2] < 0x10000: uc.mem_write(x[0], rd(x[1], x[2]))
    if a == MASK_INFO_COPY:   # the mask target's info: the case's size words
        w16(x[0], st['mask'][0]); w16(x[0] + 2, st['mask'][1]); w16(x[0] + 0xa, st['mask'][2])
    if a == MEMCMP_SITE:
        p, q = rd(x[0], x[2]), rd(x[1], x[2])
        r = 0 if p == q else (1 if p > q else 0xffffffff)
    if t == HAS_EMITTERS:
        r = st['emitters'][st['gate_calls']]; st['gate_calls'] += 1
    if a in SIMPLE:
        k = SIMPLE[a]
        if k == 'T': ev('T', (x[0] - VIEWS) // VIEW_STRIDE, x[1])
        elif k in 'MU': ev(k, x[0] - M)
        elif k in 'CV': ev(k, *[v & 0xffffffff for v in x[1:5]])
        elif k == 'R': ev('R', uc.reg_read(UC_ARM64_REG_S0), uc.reg_read(UC_ARM64_REG_S1))
        elif k in 'PG': ev(k)
        elif k == 'O': ev('O', x[1] == HOLD)
        elif k == 'Z': ev('Z', x[0], x[1] & 0xffffffff)
    elif SETUP[0] <= a < SETUP[1]:
        if a == FRAME_SIZE: ev('F', uc.reg_read(UC_ARM64_REG_S0), uc.reg_read(UC_ARM64_REG_S1))
        elif a == DEPTH_SITE:
            ev('D', light_index(x[0] - 0x100), (x[0] - LIGHTS) % LIGHT_STRIDE, x[1] == HOLD, x[2])
        elif a == MEMCMP_SITE or a in MEMCPY_SITES: pass
        elif not st['events'] or st['events'][-1][0] not in 'SF': ev('S')
    elif a in VFX_GATE or a in RELEASE: pass
    elif a in VFX_DRAW:
        if st['events'][-1][0] != 'X': ev('X')
    elif a in POST:
        if st['events'][-1][0] != 'Q': ev('Q')
    elif a == MEMCMP_SITE or a in MEMCPY_SITES:
        pass
    elif a == DEPTH_SITE:
        ev('D', light_index(x[0] - 0x100), (x[0] - LIGHTS) % LIGHT_STRIDE, x[1] == HOLD, x[2])
    elif a == CALL_COMMANDS:
        n = x[1] & 0xffffffff
        ev('K', x[0], n, *[r64(x[2] + 8 * i) for i in range(n)])
    elif a == INLINE_SITE:
        ev('I', x[1] == HOLD, (x[3] - VIEWS) // VIEW_STRIDE, r64(x[4]), x[5], x[6], x[7],
           *struct.unpack('<28Q', rd(x[2], 0xe0)))
    elif a in OBSERVER_ENABLED:
        r = st['observer_on']
    elif a in OBSERVER_NOTIFY:
        e = rd(x[1], 0x30)
        h, kind_, pk, u10, u18, o1, o2 = struct.unpack('<QiiQQQQ', e)
        ev('N', h == HOLD, kind_, pk & 0xffffffff, u10, u18, (o1 - VIEWS) // VIEW_STRIDE, (o2 - VIEWS) // VIEW_STRIDE)
    elif a == BLEND_SITE:
        s = bytearray(rd(x[0], 0x74)); s[0x6f] = 0
        ev('s', x[1] == HOLD, uc.reg_read(UC_ARM64_REG_S0) & 0xffffffff, *struct.unpack('<29I', bytes(s)))
    elif a == TANF_SITE:
        s0 = struct.unpack('<f', struct.pack('<I', uc.reg_read(UC_ARM64_REG_S0) & 0xffffffff))[0]
        try: v = f32(math.tan(s0))
        except (OverflowError, ValueError): v = float('nan')
        uc.reg_write(UC_ARM64_REG_S0, struct.unpack('<I', struct.pack('<f', v))[0])
        uc.reg_write(UC_ARM64_REG_PC, a + 4)
        return
    elif a == PROJ_SITE:
        r = A5 + 0x400
    elif st['span'] is not None:
        pass
    else:
        ev('L', a)
    if r is not None: uc.reg_write(UC_ARM64_REG_X0, r)
    uc.reg_write(UC_ARM64_REG_PC, a + 4)
HOOKED = set(SITES) | set(SPAN_START) | SPAN_END | {GATE, LIGHT_TOP}
for a in HOOKED: uc.hook_add(UC_HOOK_CODE, hook, begin=a, end=a)

def rfloat(rng):
    c = rng.random()
    if c < 0.1: return 0.0
    if c < 0.15: return rng.choice([1.0, -1.0, 0.5])
    return f32(rng.uniform(-4.0, 4.0))

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 2000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out.write(struct.pack('<I', n))
    for _ in range(n):
        for p in mapped: uc.mem_write(p, bytes(0x1000))
        for base in OBJS: uc.mem_write(base, bytes(0x10000))
        uc.mem_write(STK, bytes(0x40000))
        # ---- the entry (as local_shadow_entry, always running) ----
        mflags = rng.getrandbits(32) & ~(1 << 17)
        call_flags = rng.getrandbits(32)
        views = rng.choice([1, 2, 3])
        width, height = rng.choice([1, 2, rng.randrange(1, 4096)]), rng.choice([1, 2, rng.randrange(1, 4096)])
        kind = rng.choice([1, 3, 4])
        rotation = rng.choice([0, 1, 2, 3, 4, 5])
        gflags = rng.getrandbits(32)
        vfx_byte = rng.getrandbits(8)
        emitters = [rng.getrandbits(1), rng.getrandbits(1)]
        cmd = MISC + 0x5000 + 0x40 * rng.randrange(16)   # (the call commands write its +0x10 byte)
        w64(A3 + 0xd08, REND); w8(REND + 0x248, 1)
        pass_word = rng.getrandbits(64)
        w64(A2 + 0xe8, pass_word); w64(A2 + 0x48, TINFO)
        w16(TINFO + 0x40, width); w16(TINFO + 0x42, height); w16(TINFO + 0x4a, kind)
        w64(G_ROTATION, MISC + 0x800); w32(MISC + 0x800, rotation)
        w64(G_GRAPHICS, MISC + 0x900); w64(MISC + 0x900, MISC + 0xa00); w32(MISC + 0xa00 + 0x9cc, gflags)
        w64(G_VFX, MISC + 0x1000); w64(MISC + 0x1000, MISC + 0x2000); w8(MISC + 0x2000 + 0x13ed, vfx_byte)
        w64(HOLD + 0xd8, cmd)
        # ---- the manager ----
        w32(M + 0xc0c, mflags)
        w32(M + 0xc08, rng.choice([0, 1, 2, 2, rng.getrandbits(32)]))
        w8(M + 0xbc8, rng.choice([0, 1, 1, 2])); w8(M + 0xad4, rng.getrandbits(8))
        wf(M + 0xad8, rfloat(rng)); wf(M + 0xadc, rfloat(rng)); wf(M + 0xb4c, rfloat(rng)); wf(M + 0xb50, rfloat(rng))
        w32(M + 0xc60, rng.randrange(4))
        w32(M + 0xb10, views); w64(M + 0xb18, MISC)
        # the program set
        nvar, nopt = rng.choice([0, 1, 5, 40]), rng.choice([0, 1, 3, 6, 6])
        w64(M + 0xa50, PROGS); w64(PROGS + 8, PROGS + 0x40)
        S = PROGS + 0x40
        w64(S + 0x10, PROGS + 0x1000); w32(S + 0x18, nvar); w64(S + 0x20, PROGS + 0x2000)
        w32(S + 0x28, nopt); w64(S + 0x30, PROGS + 0x100)
        strides = [rng.choice([0, 1, 2, 3, 4, 8, 16]) for _ in range(max(nopt, 1))]
        for i, s_ in enumerate(strides): w16(PROGS + 0x100 + 0x28 * i + 0x20, s_)
        def prog_id(p):
            if p == PROGS + 0x1000: return 0
            if PROGS + 0x2000 <= p and (p - PROGS - 0x2000) % 0x170 == 0: return 1 + (p - PROGS - 0x2000) // 0x170
            return 0xffffffff
        st['prog_id'] = prog_id
        # the views and their queues
        observer = []
        for i in range(views):
            v = VIEWS + VIEW_STRIDE * i
            w64(MISC + 0x10 * i, v); w64(MISC + 0x10 * i + 8, QUEUES + QUEUE_STRIDE * i)
            w8(v + 0xa, rng.getrandbits(8)); w64(v + 0xe8, rng.getrandbits(64)); w8(v + 0x318, rng.getrandbits(8))
            w64(v + 0x4d0, rng.getrandbits(64)); w64(v + 0x5e8, rng.getrandbits(64))
            w16(v + 0xc, rng.getrandbits(16) if rng.random() < 0.2 else rng.getrandbits(16) & ~1)
            w64(v + 0x568, MISC + 0x3000 + 0x20 * i)
            w64(MISC + 0x3000 + 0x20 * i + 0x10, NO_OBSERVER if rng.random() < 0.4 else STUB_ENABLED)
            w64(MISC + 0x3000 + 0x20 * i, STUB_NOTIFY)
            observer.append(r64(MISC + 0x3000 + 0x20 * i + 0x10) != NO_OBSERVER)
        st['observer'] = observer
        # the lights
        lights = rng.choice([1, 2, 3, 4])
        w32(M + 0xaa8, lights); w64(M + 0xab0, LIST)
        plans = []
        for i in range(lights):
            L = LIGHTS + LIGHT_STRIDE * i
            w64(LIST + 8 * i, SLOTS + 0x20 * i); w64(SLOTS + 0x20 * i + 0x10, L)
            w32(SLOTS + 0x20 * i + 8, rng.choice([i, rng.randrange(0, 40), rng.randrange(0, 0x12000), -rng.randrange(1, 9)]))
            for lo, hi in LIGHT_FLOATS:
                for off in range(lo, hi, 4): wf(L + off, rfloat(rng))
            fl = rng.getrandbits(32)
            if rng.random() < 0.85: fl |= 4
            w32(L + 0x5f8, fl); w8(L + 0x5f0, rng.getrandbits(8))
            w32(L + 0x2b0, 0); w32(L + 0x2b4, 0)
            w64(L + 0x6d0, MARKS + 0x10 * i); w32(L + 0x6d8, rng.randrange(1, 9))
            uc.mem_write(MARKS + 0x10 * i, bytes(rng.getrandbits(8) | 1 for _ in range(0x10)))
            w64(L + 0x5e0, MISC + 0x4000 + 8 * i if rng.random() < 0.6 else 0)
            w32(L + 0x5d4, rng.choice([0, 0, 1]))
            w32(L + 0x7e8, rng.choice([0, 2, 8, 8, 0xb, 0xc]))
            w32(L + 0x844, rng.randrange(4)); w32(L + 0x860, rng.randrange(3))
            for off in (0x854, 0x85c):
                if rng.random() < 0.3: wf(L + off, 0.0)
            plan = {'record_count': rng.choice([0, 1, 5, 5, 5]), 'present': rng.choice([0, 1, 0xff, 0xff]),
                    'capacity': rng.choice([0, 2, 8, 8]), 'flip': rng.randrange(0x70), 'out': rng.getrandbits(32),
                    'decoy_crc': rng.getrandbits(32)}
            nrec = rng.choice([0, 1, 2, 3])
            recs = [rng.choice(['decoy', 'crc']) for _ in range(nrec)]
            if nrec and rng.random() < 0.6: recs[rng.randrange(nrec)] = 'match'
            plan['records'] = recs
            plan['jobs'] = [(rng.randrange(-3, 4), rng.getrandbits(8), rng.getrandbits(64))
                            for _ in range(rng.choice([0, 1, 2, 3, 5]))]
            plans.append(plan)
        st['plans'] = plans
        st['observer_on'] = rng.getrandbits(1)
        st['mask'] = (rng.choice([0, 1, 2, rng.randrange(1, 4096)]), rng.choice([0, 1, 2, rng.randrange(1, 4096)]),
                      rng.choice([1, 3, 3, 4]))
        # the main camera: a2's camera (+0x18, its world matrix at +0x30), a4's view (+0x8), a5's projection
        w64(A2 + 0x18, A2 + 0x1000)
        cam = [rfloat(rng) for _ in range(12 + 12 + 16)] + [f32(rng.uniform(0.05, 2)), f32(rng.uniform(5, 500)),
                                                             f32(rng.uniform(0.2, 2.5)), f32(rng.uniform(0.5, 2.5))]
        for k in range(12): wf(A2 + 0x1000 + 0x30 + 4 * k, cam[k])
        for k in range(12): wf(A4 + 0x8 + 4 * k, cam[12 + k])
        for k in range(16): wf(A5 + 0x400 + 4 * k, cam[24 + k])
        w64(A5, A5 + 0x800)
        for k, g in enumerate(PROJ_GETTERS): w64(A5 + 0x800 + 0x20 + 8 * k, g)
        wf(A5 + 0x98, cam[40]); wf(A5 + 0x9c, cam[41]); wf(A5 + 0xa0, cam[42]); wf(A5 + 0xb0, cam[43])
        # the block ring
        w64(G_RING, RING)
        w64(RING + 0x38, 0x10000); w32(RING + 0x6c, 0); w32(RING + 0x48, 16); w32(RING + 0x68, 0)
        w64(RING + 0x18, X13); w64(X13 + 0x110, Y); w64(Y + 0x18, 0); w64(RING + 0x10, 0); w64(X13 + 0x100, BLOCKS)
        before = (rd(M, M_BYTES), [rd(LIGHTS + LIGHT_STRIDE * i, LIGHT_BYTES) for i in range(lights)],
                  [rd(VIEWS + VIEW_STRIDE * i, VIEW_BYTES) for i in range(views)], rd(MARKS, 0x10 * lights))
        st.update(events=[], emitters=emitters, gate_calls=0, span=None, light_calls=0)
        uc.reg_write(UC_ARM64_REG_SP, STK + 0x30000)
        for r_, v in ((UC_ARM64_REG_X0, M), (UC_ARM64_REG_X1, HOLD), (UC_ARM64_REG_X2, A2), (UC_ARM64_REG_X3, A3),
                      (UC_ARM64_REG_X4, A4), (UC_ARM64_REG_X5, A5), (UC_ARM64_REG_X6, call_flags),
                      (UC_ARM64_REG_X30, RET)):
            uc.reg_write(r_, v)
        uc.ctl_flush_tb()
        try:
            uc.emu_start(FN, RET, count=3000000)
        except UcError as e:
            print('fault', e, hex(uc.reg_read(UC_ARM64_REG_PC)), st['events'][-3:], file=sys.stderr)
            raise
        assert uc.reg_read(UC_ARM64_REG_PC) == RET, hex(uc.reg_read(UC_ARM64_REG_PC))
        pending = 1 if (vfx_byte >> 6 & 1) and (emitters[0] & 1 or (st['gate_calls'] > 1 and emitters[1] & 1)) else 0
        # ---- the case ----
        out.write(struct.pack('<IIQIHHHIIBQ', views, lights, cmd, call_flags, width, height, kind, rotation, gflags,
                              pending, st['observer_on']))
        out.write(struct.pack('<5Q', KEY_VTABLE, MASK_OBJECT, BIAS_FUNCTION, KEY_NAME, pass_word))
        out.write(struct.pack('<44f', *cam))
        out.write(struct.pack('<II', nvar, nopt) + struct.pack('<%dH' % len(strides), *strides))
        out.write(before[0])
        for b_ in before[1]: out.write(b_)
        for b_ in before[2]: out.write(b_)
        out.write(before[3])
        out.write(struct.pack('<%dB' % views, *observer))
        for i in range(lights): out.write(struct.pack('<i', struct.unpack('<i', rd(SLOTS + 0x20 * i + 8, 4))[0]))
        # the plans as installed (the engine's key; absent when the light never reached the gate)
        out.write(struct.pack('<I', st['light_calls']))
        for plan in plans[:st['light_calls']]:
            out.write(plan['key'])
            out.write(struct.pack('<IIIBIII', plan['record_count'], plan['present'], plan['capacity'], plan['flip'],
                                  plan['out'], plan['decoy_crc'], len(plan['records'])))
            out.write(bytes({'match': 0, 'crc': 1, 'decoy': 2}[k] for k in plan['records']))
            out.write(struct.pack('<I', len(plan['jobs'])))
            for order, fl, handle in plan['jobs']: out.write(struct.pack('<iBQ', order, fl, handle))
        # after: the lights, the views, the marks, the blocks
        for i in range(lights): out.write(rd(LIGHTS + LIGHT_STRIDE * i, LIGHT_BYTES))
        for i in range(views): out.write(rd(VIEWS + VIEW_STRIDE * i, VIEW_BYTES))
        out.write(rd(MARKS, 0x10 * lights))
        nblocks = sum(1 for e in st['events'] if e[0] == 'r')
        out.write(struct.pack('<I', nblocks))
        for k in range(nblocks): out.write(rd(BLOCKS + 0x200 * k, 0x180))
        out.write(struct.pack('<I', len(st['events'])))
        for e in st['events']:
            vals = [ord(e[0])] + [int(v) & 0xffffffffffffffff for v in e[1:]]
            out.write(struct.pack('<I', len(vals)) + struct.pack('<%dQ' % len(vals), *vals))

main()
