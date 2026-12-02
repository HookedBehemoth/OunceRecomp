# Runs the engine's model_mgr_shadow_lists_submit 0x8051a9a0 (whole) under unicorn on random models, local shadows and
# scene lists, with model_lds_casters_add_a / _b, model_scene_b08_shapes_add and the shape getter (model_shape_item_get)
# run as they are; model_scene_b90_update is skipped (logged, the case's sign value written as its result) and
# cull_occluder_aabb_test answered from the case (logged with the box). Writes each case's inputs as values and the
# state after the call (the managers' counters and lists, the lights' flags, the queues, the pools' records, the
# scene lists, the result and the calls), for host_libs.cpp.
# Usage (repository root):
#   work/venv/bin/python -I hr/port/tests/model_shadow_lists/emu.py <cases.bin> [n] [seed]
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

IMG = 'work/re/oot/export/image.bin'
B = 0x80000000
FN = 0x8051a9a0
SPANS = ((0x8051a9a0, 0x8051b050), (0x80521420, 0x805215b0), (0x80b96390, 0x80b96520), (0x8051a860, 0x8051a998),
         (0x80517340, 0x8051734c))
SIGN_SITE, OCCLUDER_SITE = 0x8051ac98, 0x8051ac50
G_SCENE = 0x84e5e258
SHAPE_GET = 0x80517340

img = bytearray(open(IMG, 'rb').read())
def iw(a): return struct.unpack_from('<I', img, a - B)[0]
for lo, hi in SPANS:
    for a in range(lo, hi, 4):
        w = iw(a)
        if w == 0xd503237f: struct.pack_into('<I', img, a - B, 0xd503201f)
        elif w == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)

STK, RET = 0x7000000, 0x7100000
SCENE, MODEL, VT, MATS, MATS2, OTHER, ITEMS, IDS, LODX, PAR = (0x1000000, 0x1010000, 0x1020000, 0x1030000, 0x1040000,
                                                              0x1050000, 0x1060000, 0x1070000, 0x1080000, 0x1090000)
MGR = (0x1100000, 0x1200000)           # the two local shadows, each with its objects at fixed offsets
SIGNSRC, SHAPEL, MATL, OCC = 0x1300000, 0x1310000, 0x1320000, 0x1330000
SCENE_POOLS = (0x1400000, 0x1500000)   # the shape list's and the material list's pools / queues
for base in (SCENE, MODEL, VT, MATS, MATS2, OTHER, ITEMS, IDS, LODX, PAR, SIGNSRC, SHAPEL, MATL, OCC):
    uc.mem_map(base, 0x10000)
for base in MGR + SCENE_POOLS: uc.mem_map(base, 0x100000)
uc.mem_map(STK, 0x40000); uc.mem_map(RET, 0x1000)
# within a manager's space
M_SLOTS, M_LIGHTS, M_CAM, M_LIST, M_QUEUES, M_POOL, M_RECS, M_MODELS, M_CLIGHTS, M_ENTRIES = (
    0x10000, 0x20000, 0x40000, 0x41000, 0x42000, 0x43000, 0x44000, 0x46000, 0x47000, 0x50000)
LIGHT_STRIDE, QUEUE_STRIDE, ENTRY_STRIDE = 0x1000, 0x100, 0x1000
MAX_SLOTS, MAX_LISTS, MAX_RECS = 8, 4, 64
# within a scene pool space
P_POOL, P_RECS, P_QUEUE, P_ENTRIES = 0x0, 0x1000, 0x8000, 0x9000

st = {}
def rd(a, n): return bytes(uc.mem_read(a, n))
def r64(a): return struct.unpack('<Q', rd(a, 8))[0]
def r32(a): return struct.unpack('<I', rd(a, 4))[0]
def w64(a, v): uc.mem_write(a, struct.pack('<Q', v & 0xffffffffffffffff))
def w32(a, v): uc.mem_write(a, struct.pack('<I', v & 0xffffffff))
def w16(a, v): uc.mem_write(a, struct.pack('<H', v & 0xffff))
def w8(a, v): uc.mem_write(a, bytes([v & 0xff]))
def wf(a, v): uc.mem_write(a, struct.pack('<f', v))
def f32(x): return struct.unpack('<f', struct.pack('<f', x))[0]
def sreg(r): return uc.reg_read(r) & 0xffffffff

def hook(uc, a, sz, ud):
    if a == SIGN_SITE:
        st['calls'].append((1, uc.reg_read(UC_ARM64_REG_X0) == SIGNSRC, uc.reg_read(UC_ARM64_REG_X1) == MODEL))
        uc.mem_write(PAR + 0x2c, struct.pack('<f', st['sign_answer']))
    elif a == OCCLUDER_SITE:
        box = [sreg(r) for r in (UC_ARM64_REG_S0, UC_ARM64_REG_S1, UC_ARM64_REG_S2, UC_ARM64_REG_S3,
                                 UC_ARM64_REG_S4, UC_ARM64_REG_S5)]
        st['calls'].append((2, uc.reg_read(UC_ARM64_REG_X0) == OCC, *box))
        k = st['occ_calls']; st['occ_calls'] += 1
        uc.reg_write(UC_ARM64_REG_X0, st['occ_answers'][k % len(st['occ_answers'])])
    uc.reg_write(UC_ARM64_REG_PC, a + 4)
for a in (SIGN_SITE, OCCLUDER_SITE): uc.hook_add(UC_HOOK_CODE, hook, begin=a, end=a)

def rfloat(rng, lo=-50.0, hi=50.0):
    c = rng.random()
    if c < 0.03: return float('nan')
    if c < 0.08: return 0.0
    return f32(rng.uniform(lo, hi))

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 2000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out.write(struct.pack('<I', n))
    for _ in range(n):
        for base in (SCENE, MODEL, VT, MATS, MATS2, OTHER, ITEMS, IDS, LODX, PAR, SIGNSRC, SHAPEL, MATL, OCC):
            uc.mem_write(base, bytes(0x10000))
        for base in MGR + SCENE_POOLS: uc.mem_write(base, bytes(0x100000))
        uc.mem_write(STK, bytes(0x40000))
        buf = []
        def put(fmt, *v): buf.append(struct.pack('<' + fmt, *v))
        # ---- the model: its shapes (items, some of another model with its own materials), materials, params ----
        nmat, nmat2 = rng.randrange(1, 6), rng.randrange(1, 4)
        nitem = rng.randrange(1, 7)
        nshape = rng.choice([0, 1, 2, 3, 5, 8]) if rng.random() < 0.95 else 0
        ids = [rng.randrange(nitem) for _ in range(nshape)]
        items = []
        for i in range(nitem):
            other = rng.random() < 0.2
            items.append((rng.randrange(min(nmat, nmat2) if other else nmat), rng.getrandbits(16), int(other)))
        mats = [(rng.getrandbits(16) if rng.random() < 0.3 else rng.choice([0, 2, 2, 4, 6, 6, 8, 0x20, 0x2e, 0xffff]), rng.getrandbits(8)) for _ in range(nmat)]
        # (the shapes test the model's materials by the item's index: the other model's index stays in range)
        mats2 = [(rng.getrandbits(16), rng.getrandbits(8)) for _ in range(nmat2)]
        any_flags = 0
        for p, _ in mats: any_flags |= p
        if rng.random() < 0.3: any_flags = rng.getrandbits(16)
        if rng.random() < 0.5: any_flags |= 2
        lod = rng.getrandbits(8)
        light_index = rng.choice([-1, 0, 1, 2, rng.randrange(8), rng.randrange(8), rng.randrange(8), rng.randrange(64),
                                   rng.randrange(0x30000), -rng.randrange(2, 9)])
        sign = rng.choice([0.0, 1.0, -2.0, float('nan'), -0.0, f32(rng.uniform(-3, 3))])
        sign_answer = rng.choice([0.0, 1.0, -1.0, float('nan'), f32(rng.uniform(-3, 3))])
        sub = rng.getrandbits(32)
        pflags = rng.getrandbits(32)
        if rng.random() < 0.6: pflags &= ~(1 << 30)
        casters_b = rng.getrandbits(32)
        w64(MODEL, VT); w64(VT + 0x1f0, SHAPE_GET)
        w16(MODEL + 0x24, nshape); w64(MODEL + 0x30, IDS)
        for k, v in enumerate(ids): w16(IDS + 2 * k, v)
        w64(MODEL + 0x38, MATS + 0x800); w64(MATS + 0x800 + 8, MATS); w16(MATS + 0x800 + 0x2a, any_flags)
        w64(MODEL + 0x40, LODX); w8(LODX + 0x64, lod)
        w64(MODEL + 0x78, PAR + 0x100); w64(PAR + 0x100 + 0x18, PAR)
        w32(PAR + 0x28, light_index); wf(PAR + 0x2c, sign); w32(PAR + 0x30, sub); w32(PAR + 0x88, pflags); w32(PAR + 0x8c, casters_b)
        w64(MODEL + 0x158, ITEMS + 0x800)
        w64(OTHER + 0x38, MATS2 + 0x800); w64(MATS2 + 0x800 + 8, MATS2)
        for k, (p, c) in enumerate(mats): w16(MATS + 0x14 * k + 0xe, p); w8(MATS + 0x14 * k + 0x10, c)
        for k, (p, c) in enumerate(mats2): w16(MATS2 + 0x14 * k + 0xe, p); w8(MATS2 + 0x14 * k + 0x10, c)
        for i, (mi, fl, other) in enumerate(items):
            a = ITEMS + 0x80 * i
            w64(ITEMS + 0x800 + 8 * i, a); w64(a + 8, OTHER if other else MODEL); w16(a + 0x1a, mi); w16(a + 0x1e, fl)
        put('I', nshape); put('%dH' % nshape, *ids)
        put('I', nitem)
        for mi, fl, other in items: put('HHB', mi, fl, other)
        put('I', nmat)
        for p, c in mats: put('HB', p, c)
        put('I', nmat2)
        for p, c in mats2: put('HB', p, c)
        put('HB', any_flags, lod)
        put('ifIII', light_index, sign, sub, pflags, casters_b)
        put('f', sign_answer)
        # ---- the scene ----
        has = [rng.random() < 0.5, rng.random() < 0.85, rng.random() < 0.6, rng.random() < 0.5, rng.random() < 0.5]  # sign, m1, m2, shape list, material list
        w64(G_SCENE, SCENE + 0x8000); w64(SCENE + 0x8000 + 0x1e8, SCENE)
        w64(SCENE + 0xb90, SIGNSRC if has[0] else 0)
        w64(SCENE + 0xba8, MGR[0] if has[1] else 0)
        w64(SCENE + 0xcc0, MGR[1] if has[2] else 0)
        w64(SCENE + 0xc18, SHAPEL if has[3] else 0)
        w64(SCENE + 0xb08, MATL if has[4] else 0)
        put('5B', *[int(h) for h in has])
        # ---- the two local shadows ----
        for mi in range(2):
            Mb = MGR[mi]
            nslots = rng.randrange(1, MAX_SLOTS + 1)
            w32(Mb + 0xa88, nslots); w64(Mb + 0xa90, Mb + M_SLOTS)
            put('I', nslots)
            for s in range(nslots):
                hl = rng.random() < 0.9
                L = Mb + M_LIGHTS + LIGHT_STRIDE * s
                w64(Mb + M_SLOTS + 0x20 * s + 0x10, L if hl else 0)
                fl = rng.getrandbits(32)
                if rng.random() < 0.8: fl |= 2
                if rng.random() < 0.8: fl &= ~((1 << 4) | (1 << 9))
                if rng.random() < 0.5: fl &= ~4
                box = []
                for ax in range(3):
                    lo_, hi_ = sorted((rfloat(rng, -60, 60), rfloat(rng, -60, 60)), key=lambda x: (x != x, x))
                    box.append((lo_, hi_))
                bmin = [b[0] for b in box]; bmax = [b[1] for b in box]
                inten = rng.choice([0.0, 1.0, 1.0, float('nan'), f32(rng.uniform(0, 2))])
                fade = rng.choice([0.0, 1.0, 1.0, f32(rng.uniform(0, 1)), 0.5])
                w32(L + 0x5f8, fl)
                for k in range(3): wf(L + 0x680 + 4 * k, bmin[k]); wf(L + 0x68c + 4 * k, bmax[k])
                wf(L + 0x7c0, inten); wf(L + 0x7c8, fade)
                put('BI6fff', int(hl), fl, *bmin, *bmax, inten, fade)
            # the cull camera: a box and six planes
            cam = Mb + M_CAM
            w64(Mb + 0xb00, cam); w64(Mb + 0xb08, OCC)
            cbox = [f32(rng.uniform(-100, -10)), f32(rng.uniform(-100, -10)), f32(rng.uniform(-100, -10)),
                    f32(rng.uniform(10, 100)), f32(rng.uniform(10, 100)), f32(rng.uniform(10, 100))]
            if rng.random() < 0.05: cbox[rng.randrange(6)] = float('nan')
            for k in range(6): wf(cam + 0x250 + 4 * k, cbox[k])
            planes = []
            for p in range(6):
                nx, ny, nz = (rng.choice([0.0, -1.0, 1.0, f32(rng.uniform(-1, 1))]) for _ in range(3))
                d = rng.choice([f32(rng.uniform(-150, 20)), -300.0, -300.0, -300.0, 0.0,
                                float('nan') if rng.random() < 0.03 else -200.0])
                planes += [nx, ny, nz, d]
            for k in range(24): wf(cam + 0x1f0 + 4 * k, planes[k])
            put('6f', *cbox); put('24f', *planes)
            per_idx = rng.randrange(4)
            nlists = rng.randrange(1, MAX_LISTS + 1)
            w32(Mb + 0xc60, per_idx); w32(Mb + 0xb10, nlists); w64(Mb + 0xb18, Mb + M_LIST)
            qinit = []
            for q in range(nlists + 1):   # the pass lists' queues, then the casters' queue
                Q = Mb + M_QUEUES + QUEUE_STRIDE * q
                E = Mb + M_ENTRIES + ENTRY_STRIDE * q
                c0 = rng.choice([0, 0, 1, 3])
                w64(Q + 0x20, E); w32(Q + 0x2c, c0)
                for k in range(c0): w64(E + 8 * k, 0xdead0000 + k)
                if q < nlists: w64(Mb + M_LIST + 0x10 * q, Mb + 0x60000 + q); w64(Mb + M_LIST + 0x10 * q + 8, Q)
                else: w64(Mb + 0xb28, Q)
                qinit.append(c0)
            cap = rng.choice([0, 1, 4, MAX_RECS, MAX_RECS])
            taken = rng.choice([0, 0, 0, 2, 0x1ffe, 0x2000, rng.getrandbits(32)])
            w64(Mb + 0xb40, Mb + M_POOL); w32(Mb + M_POOL + 8, cap); w64(Mb + M_POOL + 0x10, Mb + M_RECS)
            w32(Mb + 0xb48, taken)
            mcount, mcap = rng.choice([0, 0, 1, 3]), rng.choice([0, 1, 2, 8, 8])
            lcount, lcap = rng.choice([0, 0, 1, 3]), rng.choice([0, 1, 2, 8, 8])
            w32(Mb + 0xb30, mcount); w32(Mb + 0xb34, mcap); w64(Mb + 0xb38, Mb + M_MODELS)
            w32(Mb + 0xc40, lcount); w32(Mb + 0xc44, lcap); w64(Mb + 0xc48, Mb + M_CLIGHTS)
            modes = [rng.choice([0, 1, 2, 3]) if rng.random() < 0.35 else 0 for _ in range(4)]
            for k in range(4): w8(Mb + 0xbfc + k, modes[k])
            mflags = rng.getrandbits(32)
            if rng.random() < 0.85: mflags |= 1
            w32(Mb + 0xc0c, mflags)
            put('iI', per_idx, nlists); put('%dI' % (nlists + 1), *qinit)
            put('IIiiiiI', cap, taken, mcount, mcap, lcount, lcap, mflags); put('4B', *modes)
        # ---- the scene lists (shape list: counter +0x4c, pool +0x50, queue +0x58; material list: +0x8, +0x10, +0x18) ----
        for li, (obj, oc, op, oq) in enumerate(((SHAPEL, 0x4c, 0x50, 0x58), (MATL, 0x8, 0x10, 0x18))):
            P = SCENE_POOLS[li]
            cap = rng.choice([0, 1, 4, MAX_RECS, MAX_RECS])
            counter = rng.choice([0, 0, 2, 70, rng.getrandbits(32)])
            c0 = rng.choice([0, 0, 2])
            w32(obj + oc, counter); w64(obj + op, P + P_POOL); w64(obj + oq, P + P_QUEUE)
            w32(P + P_POOL + 8, cap); w64(P + P_POOL + 0x10, P + P_RECS)
            w64(P + P_QUEUE + 0x20, P + P_ENTRIES); w32(P + P_QUEUE + 0x2c, c0)
            for k in range(c0): w64(P + P_ENTRIES + 8 * k, 0xdead0000 + k)
            put('III', cap, counter, c0)
        occ = [rng.choice([0, 1, 1, 1, 2, 3, 0xfffffffe]) for _ in range(4)]
        put('4I', *occ)
        st.update(calls=[], occ_calls=0, occ_answers=occ, sign_answer=sign_answer)
        uc.reg_write(UC_ARM64_REG_SP, STK + 0x30000)
        uc.reg_write(UC_ARM64_REG_X0, 0x1340000); uc.reg_write(UC_ARM64_REG_X1, MODEL); uc.reg_write(UC_ARM64_REG_X30, RET)
        uc.ctl_flush_tb()
        uc.emu_start(FN, RET, count=1000000)
        assert uc.reg_read(UC_ARM64_REG_PC) == RET, hex(uc.reg_read(UC_ARM64_REG_PC))
        # ---- after ----
        def item_id(p):
            if p == 0: return -1
            if ITEMS <= p < ITEMS + 0x800 and (p - ITEMS) % 0x80 == 0: return (p - ITEMS) // 0x80
            return -2
        def entry_id(p, recs):
            if p >= 0xdead0000 and p < 0xdead0100: return -1000 - (p - 0xdead0000)
            if recs <= p < recs + 0x18 * MAX_RECS and (p - recs) % 0x18 == 0: return (p - recs) // 0x18
            return -2
        def records(recs):
            for k in range(MAX_RECS):
                a = recs + 0x18 * k
                put('QIHHi', r64(a), r32(a + 8), struct.unpack('<H', rd(a + 0xc, 2))[0], struct.unpack('<H', rd(a + 0xe, 2))[0], item_id(r64(a + 0x10)))
        def queue(Q, recs):
            c = struct.unpack('<i', rd(Q + 0x2c, 4))[0]
            put('i', c)
            E = r64(Q + 0x20)
            for k in range(max(0, min(c, 200))): put('i', entry_id(r64(E + 8 * k), recs))
        put('I', uc.reg_read(UC_ARM64_REG_X0) & 0xffffffff)
        put('f', struct.unpack('<f', rd(PAR + 0x2c, 4))[0])
        for mi in range(2):
            Mb = MGR[mi]
            nslots, nlists = r32(Mb + 0xa88), r32(Mb + 0xb10)
            put('iii', *struct.unpack('<iii', rd(Mb + 0xb48, 4) + rd(Mb + 0xb30, 4) + rd(Mb + 0xc40, 4)))
            for k in range(8):
                p = r64(Mb + M_MODELS + 8 * k)
                put('i', 0 if p == MODEL else (-1 if p == 0 else -2))
            for k in range(8):
                p = r64(Mb + M_CLIGHTS + 8 * k)
                put('i', (p - Mb - M_SLOTS) // 0x20 if p else -1)
            for s in range(nslots): put('I', r32(Mb + M_LIGHTS + LIGHT_STRIDE * s + 0x5f8))
            for q in range(nlists + 1): queue(Mb + M_QUEUES + QUEUE_STRIDE * q, Mb + M_RECS)
            records(Mb + M_RECS)
        for li, (obj, oc) in enumerate(((SHAPEL, 0x4c), (MATL, 0x8))):
            P = SCENE_POOLS[li]
            put('I', r32(obj + oc))
            queue(P + P_QUEUE, P + P_RECS)
            records(P + P_RECS)
        put('I', len(st['calls']))
        for c in st['calls']: put('I', len(c)); put('%dI' % len(c), *[int(v) & 0xffffffff for v in c])
        out.write(b''.join(buf))

main()
