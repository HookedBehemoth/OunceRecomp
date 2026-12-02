# Runs the engine's tera_ground_select 0x807f75e0 whole (with the seam sort f_807fae40, tera_ground_node_test
# 0x807fb000, the height samplers and the image's logf) under unicorn on random terrains and writes the cases for
# host_libs.cpp, which maps the same addresses. Stubbed: the heap (a bump allocator), the TLS read, the buffers'
# alignment vfunc, the NVN pool calls, memset; each call is logged.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/ground_select/emu.py <cases.bin> [n] [seed]
import math, random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

IMG = 'work/re/oot/export/image.bin'
B = 0x80000000
img = bytearray(open(IMG, 'rb').read())
SPANS = [(0x807f75e0, 0x807fae38), (0x807fae40, 0x807faff8), (0x807fb000, 0x807fc11c)]
for lo, hi in SPANS + [(0x83a6ce60, 0x83a6cf80), (0x83ab6450, 0x83ab6760), (0x85750910, 0x85750ad0)]:
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        n = {0xd503233f: 0xd503201f, 0xd503237f: 0xd503201f, 0xd65f0bff: 0xd65f03c0, 0xd65f0fff: 0xd65f03c0,
             0xd50323bf: 0xd503201f, 0xd50323ff: 0xd503201f}.get(w)     # pac / aut / reta: nop, ret
        if n: struct.pack_into('<I', img, a - B, n)

DATA, DSIZE = 0x10000000, 0x200000      # the case's objects: compared
HEAP, HSIZE = 0x18000000, 0x200000      # the heap, the persistent grid's levels: scratch
GDEF, GOTS, STK, STUB, STOP = 0x1c000000, 0x1c001000, 0x20000000, 0x30000000, 0x30010000
S_RANGES28, S_ALIGN, S_ALLOC, S_FREEOBJ, S_FLAGS, S_INVAL = (STUB + 0x10 * k for k in range(6))
TLS, ALIGNED, MEMSET, LOGF_PLT, LOGF, FREE = 0x83c61cf0, 0x8005eca0, 0x83c62360, 0x83c61db0, 0x85750910, 0x805034e0
def q(a, v): struct.pack_into('<Q', img, a - B, v)
q(0x84cac5c8, GDEF)            # the default descriptor
q(0x84c9dff0, GOTS)            # -> the heap manager
q(0x84c9f1e8, GOTS + 8)        # -> [+0] -> +0x20 the override heap
q(0x84cb4890, GOTS + 0x100)    # -> the TLS slot's holder (+0x48)
PFN_FLAGS = struct.unpack_from('<Q', img, 0x84cad820 - B)[0] if 0x84cad820 - B < len(img) else 0
q(0x84cad820, GOTS + 0x200)    # -> pfn_nvnMemoryPoolGetFlags
q(0x84d67398, S_INVAL)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (max(len(img), 0x05800000) + 0xffff) & ~0xffff)
uc.mem_write(B, bytes(img))
uc.mem_map(DATA, DSIZE); uc.mem_map(HEAP, HSIZE); uc.mem_map(GDEF, 0x2000); uc.mem_map(STK, 0x100000); uc.mem_map(STUB, 0x20000)
uc.mem_write(STUB, struct.pack('<I', 0xd65f03c0) * 0x400)
uc.mem_write(STUB, struct.pack('<III', 0xf9400008, 0xf9401108, 0xd61f0100))    # vfunc +0x28: a tail call of vfunc +0x20
S_RANGES20 = STUB + 0x80
uc.mem_write(S_RANGES20, struct.pack('<II', 0x91006000, 0xd65f03c0))           # add x0, x0, #0x18; ret
VT_STAGE, VT_BUF, VT_HEAP = GOTS + 0x300, GOTS + 0x400, GOTS + 0x500
uc.mem_write(VT_STAGE + 0x20, struct.pack('<QQ', S_RANGES20, S_RANGES28))
uc.mem_write(VT_BUF + 0x28, struct.pack('<Q', S_ALIGN))
uc.mem_write(VT_HEAP + 0x30, struct.pack('<QQ', S_ALLOC, S_FREEOBJ))
uc.mem_write(GOTS + 0x200, struct.pack('<Q', S_FLAGS))
uc.mem_write(GOTS + 0x100, struct.pack('<Q', GOTS + 0x100)); uc.mem_write(GOTS + 0x148, struct.pack('<I', 7))
MGR, OVR = GOTS + 0x600, GOTS + 0x700
HEAP_A, HEAP_B, HEAP_C = GOTS + 0x800, GOTS + 0x810, GOTS + 0x820      # override, the thread's, the root's
for h in (HEAP_A, HEAP_B, HEAP_C): uc.mem_write(h, struct.pack('<Q', VT_HEAP))
uc.mem_write(GOTS + 8, struct.pack('<Q', OVR))
TLSOBJ = GOTS + 0x900
HEAP_Z = GOTS + 0x830      # (stands for a null override heap in the frees, where the engine would fault)
uc.mem_write(HEAP_Z, struct.pack('<Q', VT_HEAP))
reached = set()
st = {}
X = [UC_ARM64_REG_X0, UC_ARM64_REG_X1, UC_ARM64_REG_X2]
def bump(size, align):
    st['heap'] = (st['heap'] + 15) & ~15
    a = st['heap']; st['heap'] += size
    assert st['heap'] <= HEAP + HSIZE
    return a
def hook(uc, a, sz, ud):
    x = [uc.reg_read(r) for r in X]
    log = st['log']
    if a == S_ALIGN: r = st['align']
    elif a == S_ALLOC: r = bump(x[1], x[2]); log += [1, x[0], x[1], x[2]]
    elif a == ALIGNED: r = bump(x[1], x[0]); log += [2, 0, x[1], x[0]]
    elif a == S_FREEOBJ: r = 0; log += [3, x[0] if x[0] != HEAP_Z else 0, x[1], 0]
    elif a == FREE: r = 0; log += [4, x[1] if x[1] != HEAP_Z else 0, x[0], 0]
    elif a == S_FLAGS: r = st['poolflags'][x[0]]
    elif a == S_INVAL: r = 0; log += [5, x[0], x[1], x[2]]
    elif a == TLS: r = st['tls']
    elif a == MEMSET: uc.mem_write(x[0], bytes([x[1] & 255]) * (x[2] & 0xffffffff)); r = x[0]
    elif a == LOGF_PLT: uc.reg_write(UC_ARM64_REG_PC, LOGF); return
    else: return
    uc.reg_write(UC_ARM64_REG_X0, r)
    uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
uc.hook_add(UC_HOOK_CODE, hook, begin=STUB + 0x10, end=STUB + 0x7f)
for a in (TLS, ALIGNED, MEMSET, LOGF_PLT, FREE): uc.hook_add(UC_HOOK_CODE, hook, begin=a, end=a)
def null_heap(uc, a, sz, ud):
    if uc.reg_read(UC_ARM64_REG_X21) == 0: uc.reg_write(UC_ARM64_REG_X21, HEAP_Z)
for a in (0x807f899c, 0x807f9a70): uc.hook_add(UC_HOOK_CODE, null_heap, begin=a, end=a)
for lo, hi in SPANS:
    uc.hook_add(UC_HOOK_BLOCK, lambda uc, a, sz, ud: reached.update(range(a, a + sz, 4)), begin=lo, end=hi - 1)

def fb(x): return struct.pack('<f', x)
f32 = lambda x: struct.unpack('<f', struct.pack('<f', x))[0]

class Mem:
    def __init__(self): self.chunks, self.top = [], DATA
    def new(self, b, align=16):
        self.top = (self.top + align - 1) & ~(align - 1)
        a = self.top; self.top += len(b)
        assert self.top <= DATA + DSIZE
        if any(b): self.chunks.append((a, bytes(b)))
        return a

def make(rng):
    m = Mem()
    st.update(heap=HEAP, log=[], poolflags={}, tls=0, align=rng.choice([0x100, 0x100, 0x40, 0x1000]))
    mode = rng.choice([0] * 6 + [1] * 4 + [2, 3])
    big = rng.random() < 0.02           # (a near terrain: more than 128 records in a bucket)
    main_slot = rng.randrange(0, 6)
    # descriptors
    ids = rng.sample(range(1, 250), 7)
    ND = rng.randrange(3, 7)
    descs = []
    for k in range(ND):
        slot = main_slot if k == 0 else rng.choice([0, 1, 2, 3, 4, 5, 0xff])
        descs.append(m.new(struct.pack('<BBHBBH', ids[k], slot, rng.choice([64, 128, 256, 256, 512]), rng.choice([0, 1, 2, 4]),
                                       0x14, 0) + bytes(0x18)))
    own_default = rng.random() < 0.03
    gdef = struct.pack('<BBHBBH', 7, main_slot if own_default else rng.choice([0xff, 3]), rng.choice([64, 256]), 2, 0x14, 0)
    order = list(descs); rng.shuffle(order)
    dtab = m.new(struct.pack('<%dQ' % ND, *order))
    nodesc = rng.random() < 0.02
    nscene = 0 if nodesc else ND
    desc_id = 251 if own_default else ids[0]
    if nodesc: gdef = struct.pack('<BBHBBH', 7, main_slot, 256, 2, 0x14, 0)
    nextra = rng.choice([0, 1, 3, 5, 5])
    extra = [rng.choice(ids[:ND] + [252]) for _ in range(nextra)]
    extra_ids = m.new(bytes(extra) + bytes(8))
    # the node tree
    max_nodes = rng.choice([1, 5, 20, 60, 120])
    pr = rng.uniform(0.3, 1.0)
    depth = rng.randrange(0, 5)
    nodes = [dict(parent=None, idx=0, level=0, kids=[None] * 4)]
    if rng.random() < 0.08: max_nodes, pr, depth = 11, 0.35, 10
    i = 0
    while i < len(nodes):
        n = nodes[i]; i += 1
        if n['level'] >= depth: continue
        for c in range(4):
            if len(nodes) < max_nodes and rng.random() < pr:
                k = dict(parent=n, idx=c, level=n['level'] + 1, kids=[None] * 4)
                n['kids'][c] = k; nodes.append(k)
    uids = rng.sample(range(0, 192), len(nodes))
    base = m.new(bytes(0x58 * len(nodes)))
    for k, n in enumerate(nodes): n['addr'], n['id'] = base + 0x58 * k, uids[k]
    goodroot = rng.random() < 0.95
    pready = rng.choice([1.0, 0.9, 0.6, 0.3]); pres = rng.choice([1.0, 0.9, 0.6, 0.3])
    bits = [[0] * 8, [0] * 8]
    fmts = [0x14, 0x14, 0x0a, 0x15, 0x10]
    # (the height images, shared between nodes)
    hlo, hhi = rng.uniform(-200, 0), rng.uniform(10, 1500)
    images = []
    for _ in range(3):
        fmt = rng.choice(fmts)
        n0 = rng.choice([16, 32])
        border = rng.choice([0, 2])
        isf = img[0x83f47b44 - B + 21 * fmt + 0xd] & 1
        levels = []
        nl = rng.randrange(2, 6)
        for l in range(nl):
            dim = (n0 + 2 * border) if l == 0 else max(1, n0 >> l)
            t = bytearray()
            for _ in range(dim * dim):
                a, b = rng.random(), rng.random()
                if l == 0 and isf: t += fb(rng.choice([a, a, a, 0.5]))
                else: t += struct.pack('<HH', int(65535 * max(a, b)), int(65535 * min(a, b)))
            lev = m.new(bytes(t))
            levels.append(struct.pack('<QIHBBHHHHff', lev, len(t), fmt if l == 0 else 0x15, 4, 0, dim, dim,
                                      n0 if l == 0 else dim, n0 if l == 0 else dim, (border / n0) if l == 0 else 0.0,
                                      (border / n0) if l == 0 else 0.0))
        images.append((nl, b''.join(levels)))
    pools = []
    for k in range(3):
        p = bytearray(0x118); fl = rng.choice([0, 0x10, 0x21, 0x2, 0x12, 0x8, 0x11, 0x24]) 
        struct.pack_into('<I', p, 0x108, fl | 0x80000000)
        a = m.new(p); pools.append(a); st['poolflags'][a] = fl
    for n in nodes:
        isroot = n is nodes[0]
        mask = rng.getrandbits(6)
        if rng.random() < 0.9 or (isroot and goodroot): mask |= 1 << main_slot
        ress = []
        for s in range(6):
            if not mask >> s & 1: continue
            nl, lv = rng.choice(images)
            data = 0
            if s == main_slot or rng.random() < 0.8:
                d = bytearray(0x4d8 + 8 + 0x200)
                struct.pack_into('<QQQ', d, 0x2d0, rng.randrange(0, 5000), 0, rng.choice([0] + pools))
                struct.pack_into('<QQQ', d, 0x2f0, rng.randrange(0, 5000), 0, rng.choice([0] + pools))
                struct.pack_into('<QII', d, 0x320, rng.randrange(1, 5000), 0, rng.randrange(1, 5000))
                d[0x4d8], d[0x4d9] = 1, nl
                d[0x4e0:0x4e0 + len(lv)] = lv
                data = m.new(d)
            ready = rng.random() < pready or (isroot and goodroot)
            flags = rng.choice([0, 0x10000, 1]) | (0x1000 if rng.random() < 0.3 else 0)
            state = rng.choice([1, 5, 0x3fffffff])
            if not ready: state = rng.choice([0, 0x40000000, 0x80000001, 0xc0000000])
            elif rng.random() < 0.3: flags |= 4; state = rng.choice([0, 1, 0x40000000])
            if not data and ready and not flags & 4: flags |= 4
            a, b = sorted((rng.randrange(0, 16385), rng.randrange(0, 16385)))
            if rng.random() < 0.05: a = -a
            ress.append(m.new(struct.pack('<QQIIIhh', 0, data, 0, flags, state, a, b)))
        arr = m.new(struct.pack('<%dQ' % (len(ress) + 1), *ress, 0))
        r0 = rng.random() < pres or (isroot and (goodroot or rng.random() < 0.5))
        r1 = rng.random() < pres or (isroot and (goodroot or rng.random() < 0.5))
        for w, r in ((0, r0), (1, r1)):
            if r: bits[0][(n['id'] >> 6) * 2 + w] |= 1 << (n['id'] & 63)
        hasdata = isroot or rng.random() < 0.9
        m.chunks.append((n['addr'], struct.pack('<BBHIIIQQ4Q', n['level'] | n['idx'] << 4 | hasdata << 7, 0, n['id'], 0, 0, mask,
                         arr, n['parent']['addr'] if n['parent'] else 0, *[k['addr'] if k else 0 for k in n['kids']])))
    bs = [m.new(struct.pack('<8Q', *bits[0])), m.new(struct.pack('<8Q', *[rng.getrandbits(64) for _ in range(8)]))]
    cur = rng.randrange(2)
    if cur: bs.reverse()
    res = bytearray(0x450)
    struct.pack_into('<QQ', res, 0, *bs)
    for off in (0x78, 0x108):
        lst = [rng.choice(descs) for _ in range(rng.choice([0, 1, 2, 3]))]
        lst = [d for d in lst if not goodroot or True]
        t = m.new(struct.pack('<%dQ' % len(lst), *lst) + bytes(8))
        struct.pack_into('<iiQ', res, off, len(lst), len(lst), t)
    res[0x448] = cur << 1 | rng.choice([0, 1, 4])
    residency = m.new(res)
    # the scene
    rsize = rng.choice([256.0, 512.0, 1024.0, 4096.0]); wscale = rng.choice([1.0, 1.0, 2.0, 0.5])
    scene = bytearray(0x2db8)
    sfl = rng.choice([0, 0x200, 0x200, 0xffffffff])
    has_root = rng.random() < 0.99
    struct.pack_into('<I', scene, 0, sfl); scene[7] = depth
    struct.pack_into('<Q', scene, 8, nodes[0]['addr'] if has_root else 0)
    rx, rz, ox, oz = (rng.choice([0.0, 0.0, 128.0, -512.0]) for _ in range(4))
    struct.pack_into('<ffff', scene, 0x18, rx, rz, rsize, wscale)
    struct.pack_into('<f', scene, 0x30, ox); struct.pack_into('<f', scene, 0x38, oz)
    struct.pack_into('<iiQ', scene, 0x80, nscene, nscene, dtab)
    scene_a = m.new(scene)
    S = rsize * wscale; cx, cz = wscale * rx + ox, wscale * rz + oz
    # the view
    eye = (cx + rng.uniform(-0.7, 0.7) * S, rng.uniform(hlo - 100, hhi + 100), cz + rng.uniform(-0.7, 0.7) * S)
    view = bytearray(0x30)
    cull = rng.choice([1e9, 1e9, 1e9, S * rng.uniform(0.1, 1.5)])
    struct.pack_into('<f', view, 4, cull)
    e0 = S * rng.uniform(0.02, 0.4); e1 = e0 * rng.uniform(1.1, 3)
    struct.pack_into('<6f', view, 8, 0.0, e0, e0 * rng.uniform(0.6, 1), e1, e1 * rng.uniform(0.6, 1), e1 * 10)
    struct.pack_into('<ff', view, 0x20, hlo, hhi)
    view[0x28] = rng.choice([0, 0, 1, 2, 9]); view[0x2a] = rng.choice([0, 1, 2, 10, 10, 10]); view[0x2b] = rng.choice([0, 1, 2, 10, 10])
    if big: view[0x2b] = 10
    view[0x2d] = rng.choice([0, 0, 1, 2]); view[0x2e] = mode
    view_a = m.new(view)
    resol = 8 if big else rng.choice([8, 16, 16, 32, 64, 512])
    rbase = rng.choice([0, 0, 0, 5, 100])
    ctx = m.new(struct.pack('<QfffII', view_a, *eye, resol, rbase) + bytes(8))
    # the stage
    pool_n = rng.choice([1024, 1024, 1024, 512, 200, 40])
    list_n = rng.choice([1024, 1024, 1024, 300, 30])
    seam_n = rng.choice([512, 512, 64, 8])
    stage = bytearray(0x470)
    k = 2 * S * rng.uniform(0.05, 1.5)
    if big: k, pool_n, list_n = 2 * S * 6, 2048, rng.choice([2048, 2048, 500, 100])
    struct.pack_into('<ff', stage, 0x18, 2 * S, S / 16 if big else rng.choice([16.0, 16.0, 32.0, S / 4, 0.0]))
    ends = [k * 0.5 ** (j + 1) for j in range(16)]
    for j in range(16):
        struct.pack_into('<ff', stage, 0x20 + 8 * j, (ends[j] * rng.uniform(0.5, 0.9)) if j < 15 else 0.0, ends[j])
    poolb = bytearray(0x80 * pool_n)
    for r in range(min(pool_n, 64)): poolb[0x80 * r + 5] = rng.getrandbits(8)
    pool_a = m.new(poolb); list_a = m.new(bytes(8 * list_n)); seam_a = m.new(bytes(0x20 * seam_n))
    sz, sx = rng.choice([512, 512, 4]), rng.choice([512, 512, 4])
    sz_a, sx_a = m.new(bytes(8 * sz)), m.new(bytes(8 * sx))
    struct.pack_into('<Q', stage, 0, VT_STAGE)
    struct.pack_into('<iiQ', stage, 0xa0, 0, list_n, list_a)
    struct.pack_into('<iiQ', stage, 0xb0, 0, sz, sz_a); struct.pack_into('<iiQ', stage, 0xc0, 0, sx, sx_a)
    struct.pack_into('<iiQ', stage, 0xd0, pool_n, 0, pool_a); struct.pack_into('<iiQ', stage, 0xe0, seam_n, 0, seam_a)
    heapwork = rng.random() < 0.5
    # the persistent work state
    lev = HEAP; st['heap'] = HEAP + 0x33000
    pages_n = max(((pool_n + 0x7f) >> 6) & ~1, 40)
    if not heapwork:
        bk = bytearray(0x108 * 40)
        for b in range(40): struct.pack_into('<i', bk, 0x108 * b + 0x100, -1)
        bk_a = m.new(bk); pg_a = m.new(bytes(0x400 * pages_n))
        store = m.new(struct.pack('<iiQQiiiiQQ', pages_n, 0, pg_a, 0, 0, 0, 40, 0, bk_a, 0))
        m.chunks.append((store + 0x10, struct.pack('<Q', store)))
        lists = b''
        for k2 in range(2):
            cap = rng.choice([pool_n, pool_n, 64, 9])
            ia = m.new(bytes(0x40 * cap))
            used = rng.choice([0, 0, 1, 3])     # (items left in the list by an earlier call)
            m.chunks.append((ia, b''.join(struct.pack('<Q', ia + 0x40 * (j + 1) if j + 1 < cap else 0) + bytes(0x38) for j in range(cap))))
            pa = m.new(struct.pack('<%dQ' % used, *[ia + 0x40 * j for j in range(used)]) + bytes(8 * (cap - used)))
            lists += struct.pack('<iiQQQ', used, cap, pa, ia + 0x40 * used, ia)
        work = m.new(struct.pack('<Q', store) + lists + struct.pack('<iiQ', 16, 0, lev))
        struct.pack_into('<Q', stage, 0xf0, work)
    struct.pack_into('<II', stage, 0x118, rng.getrandbits(8), rng.getrandbits(8))
    for b in range(2):
        o = 0x120 + 0x88 * b
        mem = 0
        r = rng.random()
        if r < 0.9:
            pl = 0
            if r < 0.8:
                p = bytearray(0x118); struct.pack_into('<Q', p, 0x100, rng.choice([0, 0x40000000, 0x41230000])); pl = m.new(p)
            mem = m.new(struct.pack('<QQQ', 0, 0, pl) + bytes(0x28))
        struct.pack_into('<Q', stage, o, VT_BUF); struct.pack_into('<QQ', stage, o + 0x18, 1, rng.randrange(0, 1 << 20) & ~0xff)
        struct.pack_into('<Q', stage, o + 0x38, mem); struct.pack_into('<I', stage, o + 0x40, [0xc0, 0x130][b])
        struct.pack_into('<H', stage, o + 0x48, rng.choice([1, 512, 3])); stage[o + 0x4a] = rng.getrandbits(8)
    struct.pack_into('<iiQ', stage, 0x400, nextra, nextra, extra_ids)
    struct.pack_into('<Q', stage, 0x418, residency); stage[0x420] = desc_id
    ed_a = m.new(bytes(8 * (nextra + 1)))
    struct.pack_into('<iiQ', stage, 0x430, nextra, 0, ed_a)
    stage[0x468] = (2 if rng.random() < 0.98 else 0) | (4 if heapwork else 0) | rng.choice([0, 1, 0x80])
    stage_a = m.new(stage)
    # the heaps: the manager or none, the override or the thread's / the root's
    mgr = rng.random() < 0.8; ovr = True if not mgr else rng.random() < 0.6
    tlsobj = rng.random() < 0.6
    st['tls'] = TLSOBJ if tlsobj else 0
    return dict(m=m, args=(stage_a, scene_a, ctx, rng.randrange(0, 4), rng.choice([0, 1, 2, 17])), gdef=gdef, mgr=mgr, ovr=ovr,
                pool=(pool_a, pool_n), seam=(seam_a, seam_n), mode=mode)

def run(c):
    uc.mem_write(DATA, bytes(st.get('dtop', 0))); uc.mem_write(HEAP, bytes(st.get('htop', 0)))
    for a, b in c['m'].chunks: uc.mem_write(a, b)
    uc.mem_write(GDEF, c['gdef'].ljust(0x40, b'\0'))
    uc.mem_write(GOTS, struct.pack('<Q', MGR if c['mgr'] else 0))
    uc.mem_write(MGR + 8, struct.pack('<Q', HEAP_C))
    uc.mem_write(OVR + 0x20, struct.pack('<Q', HEAP_A if c['ovr'] else 0))
    uc.mem_write(TLSOBJ + 0x88, struct.pack('<Q', HEAP_B))
    for k, v in enumerate(c['args']): uc.reg_write(UC_ARM64_REG_X0 + k, v)
    uc.reg_write(UC_ARM64_REG_SP, STK + 0x80000); uc.reg_write(UC_ARM64_REG_X30, STOP); uc.reg_write(UC_ARM64_REG_FPCR, 0)
    err = None
    try: uc.emu_start(B + 0x7f75e0, STOP, count=60000000)
    except UcError as e: err = e
    st['dtop'] = c['m'].top - DATA; st['htop'] = st['heap'] - HEAP
    if err or uc.reg_read(UC_ARM64_REG_PC) != STOP:
        st['htop'] = HSIZE; st['dtop'] = DSIZE
        return f"{err} at {uc.reg_read(UC_ARM64_REG_PC):x}"
    return None

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 1000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out.write(struct.pack('<I', n))
    done = faults = 0; why = {}
    while done < n:
        c = make(rng)
        e = run(c)
        if e:      # (a degenerate terrain on which the engine itself reads or writes out of bounds)
            faults += 1; why[e] = why.get(e, 0) + 1; continue
        # (records but no leaf among them: the engine searches past the list's end)
        lst = struct.unpack('<iiQ', uc.mem_read(c['args'][0] + 0xa0, 16))
        recs = struct.unpack('<%dQ' % lst[0], uc.mem_read(lst[2], 8 * lst[0]))
        if recs and not any(uc.mem_read(r + 5, 1)[0] & 8 for r in recs): faults += 1; why['no leaf'] = why.get('no leaf', 0) + 1; continue
        done += 1
        ch = c['m'].chunks
        out.write(struct.pack('<I', len(ch)))
        for a, b in ch: out.write(struct.pack('<QI', a, len(b)) + b)
        out.write(struct.pack('<5Q', *c['args']) + c['gdef'].ljust(0x40, b'\0'))
        out.write(struct.pack('<BBBBI', c['mgr'], c['ovr'], st['tls'] != 0, c['mode'], st['align']))
        out.write(struct.pack('<QII', HEAP + 0x33000, st['dtop'], st['htop']))
        out.write(struct.pack('<I', uc.reg_read(UC_ARM64_REG_X0) & 0xff))
        out.write(struct.pack('<I', len(st['log'])) + struct.pack('<%dQ' % len(st['log']), *st['log']))
        out.write(struct.pack('<QQ', *c['pool']) + struct.pack('<QQ', *c['seam']))
        # (the objects afterwards: the 256-byte blocks that changed)
        init = bytearray((st['dtop'] + 255) & ~255)
        for a, b in ch: init[a - DATA:a - DATA + len(b)] = b
        after = bytes(uc.mem_read(DATA, len(init)))
        diff = [o for o in range(0, len(init), 256) if init[o:o + 256] != after[o:o + 256]]
        out.write(struct.pack('<I', len(diff)))
        for o in diff: out.write(struct.pack('<I', o) + after[o:o + 256])
    out.close()
    total = [a for lo, hi in SPANS for a in range(lo, hi, 4) if struct.unpack_from('<I', img, a - B)[0] not in (0, 0xd503201f)]
    missed = [a for a in total if a not in reached]
    print(f'coverage: {len(total) - len(missed)} / {len(total)}', file=sys.stderr)
    if missed: print('unreached: ' + ' '.join(hex(x) for x in missed), file=sys.stderr)
    print(f'degenerate cases skipped: {faults} {why}', file=sys.stderr)

main()
