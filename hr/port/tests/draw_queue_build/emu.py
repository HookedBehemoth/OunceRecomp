# Runs the draw queue build under unicorn and writes the cases for host.cpp:
#   kind 0: f_800738e0 whole (x0 = M) with f_80073410 and f_835c3d30 run; stubs (logged): f_80279140 (the layer's
#           setup), f_80074b60 (the views' update: x0 and the three words at x1), nn::os::YieldThread,
#           os_get_tls_value (returns a random 0..4), nn::os::GetCurrentCoreNumber (a random 0..3), and the wait
#           0x8007476c..0x800747a8 (B220, B221: redirected to B75 after setting M+0x210 / +0x218 to the full mask,
#           as the other threads would; logged with those writes).
#   kind 1: f_835c3d30 whole (x0 the record pointers, w1 n) on random arrays (n -2..300, duplicate keys).
#   kind 2: f_80073410 whole (x0 = V + 0x7d8, w1 = h[V]) on one random view.
# Inputs: 0..3 layers; per layer a view limit 0..6 and count 0..5 (views gathered more than once when the limit
# clamps), sort-mode bytes 0..5 and 0xff, list capacities below and above the queues listed (the list prefilled with
# valid queues), counters at 0 or pre-claimed (completing or not), M's masks at 0 or partly set; per queue 0..24
# records (or -1, never in a group's queues), capacities below (the assert spin) and above; random flags bytes and
# item bits; sort keys with each top-bit pair and duplicates; items with random +0x10 / +0x1e / +0x28; materials whose
# group ids collide and carry random top bits; view depths and radii with ties, +-0, +-inf, quiet and signalling
# NaNs of either sign; group capacities and entry limits from 0 to above the groups. pacibsp / retab patched.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/draw_queue_build/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u32 kind, u32 tls slot word, u32 x1 (kinds 1, 2), u64 x0, u32 region length, the region
# before, the region after; u32 log count, per entry u32 id, u64 a, u64 b, u64 c, u64 result, u32 write count, per
# write u64 address, u32 value. Log ids: 1 setup (a = x0), 2 views update (a = x0, b = w[x1], c = w[x1+4] |
# b[x1+8] << 32), 3 yield, 4 tls (a = w0), 5 core number, 6 wait.
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B = 0x80000000
D, RS = 0x10000000, 0x100000
STK, STUB = 0x20000000, 0x30000000
END = STUB + 0x800
FNS = [(0x800738e0, 0x80074b4c), (0x80073410, 0x800738d4), (0x835c3d30, 0x835c3e70)]
SETUP, VIEWS_UPDATE, YIELD, TLS, CORE = 0x80279140, 0x80074b60, 0x83c62df0, 0x83c61cf0, 0x83c61f60
WAIT, B75 = 0x8007476c, 0x80073e38

img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
for lo, hi in FNS:
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w in (0xd503237f, 0xd50323ff):
            struct.pack_into('<I', img, a - B, 0xd503201f)
        elif w == 0xd65f0fff:
            struct.pack_into('<I', img, a - B, 0xd65f03c0)
TLS_SLOT_ADDR = struct.unpack_from('<Q', img, 0x84ca78d0 - B)[0]
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
uc.mem_map(D, RS)
uc.mem_map(STK, 0x100000)
uc.mem_map(STUB, 0x1000)
uc.mem_write(STUB, struct.pack('<I', 0xd65f03c0) * 0x400)

RANGE = set()
for lo, hi in FNS:
    RANGE.update(range(lo, hi, 4))
hits = set()
state = {}

def code(uc, addr, size, ud):
    hits.add(addr)

for lo, hi in FNS:
    uc.hook_add(UC_HOOK_CODE, code, begin=lo, end=hi - 4)

def ret(uc):
    uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))

def stub(uc, addr, size, ud):
    rng = state['rng']
    x0 = uc.reg_read(UC_ARM64_REG_X0)
    if addr == SETUP:
        state['log'].append((1, x0, 0, 0, 0, []))
    elif addr == VIEWS_UPDATE:
        x1 = uc.reg_read(UC_ARM64_REG_X1)
        w0, w1 = struct.unpack('<II', uc.mem_read(x1, 8))
        b8 = uc.mem_read(x1 + 8, 1)[0]
        state['log'].append((2, x0, w0, w1 | (b8 << 32), 0, []))
    elif addr == YIELD:
        state['log'].append((3, 0, 0, 0, 0, []))
    elif addr == TLS:
        r = rng.choice((0, 0, 1, 2, 3, 4, rng.getrandbits(64)))
        state['log'].append((4, x0 & 0xffffffff, 0, 0, r, []))
        uc.reg_write(UC_ARM64_REG_X0, r)
    elif addr == CORE:
        r = rng.randrange(4) | (rng.getrandbits(32) << 32 if rng.random() < 0.2 else 0)
        state['log'].append((5, 0, 0, 0, r, []))
        uc.reg_write(UC_ARM64_REG_X0, r)
    if addr == WAIT:
        n = state['nlayers']
        full = (~(0xffffffff << (n & 31))) & 0xffffffff
        writes = [(state['M'] + 0x210, full), (state['M'] + 0x218, full)]
        for a, v in writes:
            uc.mem_write(a, struct.pack('<I', v))
        state['log'].append((6, 0, 0, 0, 0, writes))
        state['waits'] += 1
        assert state['waits'] < 4
        uc.reg_write(UC_ARM64_REG_PC, B75)
        return
    ret(uc)

for a in (SETUP, VIEWS_UPDATE, YIELD, TLS, CORE, WAIT):
    uc.hook_add(UC_HOOK_CODE, stub, begin=a, end=a)

def run(pc, regs):
    for r, v in regs:
        uc.reg_write(r, v)
    uc.reg_write(UC_ARM64_REG_SP, STK + 0xf0000)
    uc.reg_write(UC_ARM64_REG_X30, END)
    uc.ctl_flush_tb()
    try:
        uc.emu_start(pc, END)
    except UcError:
        print('emulation fault at pc %x (entry %x, x0 %x)' % (uc.reg_read(UC_ARM64_REG_PC), pc, regs[0][1]),
              file=sys.stderr)
        raise
    assert uc.reg_read(UC_ARM64_REG_PC) == END, hex(uc.reg_read(UC_ARM64_REG_PC))

# ---- the region: a bump allocator over random bytes ----

class Mem:
    def __init__(self, rng):
        self.rng = rng
        self.b = bytearray(rng.randbytes(RS))
        self.top = 0
    def alloc(self, n, align=16):
        self.top = (self.top + align - 1) & ~(align - 1)
        a = D + self.top
        self.top += n
        assert self.top <= RS
        return a
    def put(self, a, fmt, *v):
        struct.pack_into('<' + fmt, self.b, a - D, *v)

def fbits(rng, ties):
    r = rng.random()
    if r < 0.35: return struct.unpack('<I', struct.pack('<f', float(rng.choice(ties))))[0]
    if r < 0.6: return struct.unpack('<I', struct.pack('<f', rng.uniform(-50, 50)))[0]
    if r < 0.66: return rng.choice((0, 0x80000000))
    if r < 0.72: return rng.choice((0x7f800000, 0xff800000))
    if r < 0.8:    # NaN: quiet or signalling, either sign, random payload
        q = rng.choice((0x400000, 0))
        p = rng.getrandbits(22) | (0 if q else 1)
        return (rng.getrandbits(1) << 31) | 0x7f800000 | q | p
    return struct.unpack('<I', struct.pack('<f', rng.uniform(-1e6, 1e6)))[0]

def sort_key(rng, pool):
    if pool and rng.random() < 0.25:
        return rng.choice(pool)
    k = rng.getrandbits(64)
    if rng.random() < 0.5:   # few distinct high parts
        k = (rng.choice((0, 1, 2, 3)) << 62) | (rng.choice((0, 0x1234, 0x0fff)) << 48) | rng.getrandbits(8)
    pool.append(k)
    return k

class World:
    """Shared items, models, materials of a case"""
    def __init__(self, m, rng):
        self.m, self.rng = m, rng
        self.keys = []
        ties = [0, 1, 2, 3, -1]
        ids = [rng.getrandbits(13) for _ in range(rng.choice((1, 2, 3, 6)))]
        models = []
        for _ in range(rng.randrange(1, 5)):
            md = m.alloc(0x68)
            params = m.alloc(0x10)
            mats = m.alloc(8 * 0x14)
            m.put(params + 8, 'Q', mats)
            for k in range(8):
                m.put(mats + 0x14 * k + 0xc, 'H', rng.choice(ids) | (rng.getrandbits(3) << 13))
            vb = m.alloc(0x400)
            for v in range(4):
                m.put(vb + 0x100 * v + 0x60, 'I', fbits(rng, ties))
            sph = m.alloc(0x10)
            m.put(sph + 0xc, 'I', fbits(rng, ties))
            m.put(md + 0x38, 'Q', params)
            m.put(md + 0x40, 'Q', vb)
            m.put(md + 0x60, 'Q', sph)
            models.append(md)
        self.items = []
        for _ in range(rng.randrange(1, 7)):
            it = m.alloc(0x30)
            m.put(it + 8, 'Q', rng.choice(models))
            m.put(it + 0x1a, 'H', rng.randrange(8))
            m.put(it + 0x1e, 'H', rng.getrandbits(16))
            self.items.append(it)
    def record(self):
        m, rng = self.m, self.rng
        r = m.alloc(0x18, 8)
        m.put(r, 'Q', sort_key(rng, self.keys))
        m.put(r + 0xe, 'H', rng.getrandbits(16))
        m.put(r + 0x10, 'Q', rng.choice(self.items))
        return r
    def records(self, n):
        arr = self.m.alloc(max(n, 1) * 8, 8)
        for i in range(n):
            self.m.put(arr + 8 * i, 'Q', self.record())
        return arr

def fill_view(m, w, rng, V):
    m.put(V, 'H', rng.randrange(4))
    qs = [V + 0x1d8 + 0x100 * q for q in range(6)]
    g1, g2 = rng.choice(qs), rng.choice(qs)
    for Q in qs:
        n = rng.choice((0, 0, 1, 2, 3, 5, rng.randrange(6, 25)))
        if Q not in (g1, g2) and rng.random() < 0.08:
            n = -1
        cap = rng.choice((n, n, n + 3, max(n - 1, 0)))
        m.put(Q + 0x20, 'Q', w.records(max(n, 0)))
        m.put(Q + 0x28, 'ii', cap, n)
    G = V + 0x7d8
    cap = rng.choice((0, 1, 2, 3, 6, 14))
    lim = rng.choice((0, 1, 2, 4, 12))
    m.put(G + 8, 'QQ', g1, g2)
    m.put(G + 0x1c, 'i', cap)
    m.put(G + 0x20, 'Q', m.alloc(max(cap, 1) * 8, 8))
    m.put(G + 0x28, 'I', lim)
    m.put(G + 0x30, 'Q', m.alloc(max(lim, 1) * 8, 8))
    return qs

def manager_case(rng):
    m = Mem(rng)
    w = World(m, rng)
    M = m.alloc(0x220)
    nl = rng.choice((0, 1, 1, 2, 2, 3))
    layers_arr = m.alloc(max(nl, 1) * 8, 8)
    m.put(M + 0x30, 'i', nl)
    m.put(M + 0x38, 'Q', layers_arr)
    started = done = views = 0
    layers = []
    allq = []
    for i in range(nl):
        L = m.alloc(0x3c90)
        m.put(layers_arr + 8 * i, 'Q', L)
        cfg, slot = m.alloc(0x20), m.alloc(8, 8)
        m.put(L + 0x3270, 'Q', slot - 0x1b70)         # [[L+0x3270]+0x1b70] = cfg
        m.put(slot, 'Q', cfg)
        lim = rng.choice((0, 1, 2, 3, 5, 6))
        cnt = rng.choice((0, 1, 2, 3, 4, 5))
        nv = max(lim, 1)
        Vs = m.alloc(0x830 * nv)
        for v in range(nv):
            allq += fill_view(m, w, rng, Vs + 0x830 * v)
        m.put(L + 0x3278, 'I', lim)
        m.put(L + 0x3280, 'Q', Vs)
        m.put(L + 0x32a2, 'B', cnt)
        for q in range(6):
            m.put(L + 0x32a6 + q, 'B', rng.choice((0, 1, 2, 3, 4, 5, 0xff)))
        lst = m.alloc(40 * 8, 8)
        m.put(L + 0x32b0, 'i', rng.choice((0, 0, 0, 2, 5)))
        m.put(L + 0x32b4, 'i', rng.choice((0, 1, 3, 8, 40)))
        m.put(L + 0x32b8, 'Q', lst)
        c = [0, 0, 0, 0]
        bit = 1 << i
        r = rng.random()
        if r < 0.12 and cnt > 0:
            k = rng.randrange(1, cnt + 1)
            c[0] = c[1] = k                       # another thread gathered k views (this one completes)
        elif r < 0.2:
            c[0] = rng.randrange(0, cnt + 1)
            c[1] = rng.choice((c[0] + 1, 7, 100))  # the counts do not meet
        elif r < 0.25:
            c[0] = cnt + rng.randrange(0, 3)
            views |= bit if rng.random() < 0.5 else 0
        if rng.random() < 0.1:
            c[2] = rng.randrange(0, 6)
        if rng.random() < 0.1:
            c[3] = rng.getrandbits(31)
        m.put(L + 0x32e0, 'iiii', *c)
        r = rng.random()
        if r < 0.1:
            started |= bit
        elif r < 0.2:
            started |= bit
            done |= bit
        if rng.random() < 0.08:
            views |= bit
        layers.append(L)
    for L in layers:
        lst = struct.unpack_from('<Q', m.b, L + 0x32b8 - D)[0]
        for k in range(40):
            m.put(lst + 8 * k, 'Q', rng.choice(allq) if allq else 0)
    if rng.random() < 0.2:   # bits above the layers
        started |= (rng.getrandbits(32) << nl) & 0xffffffff
    m.put(M + 0x20c, 'I', started)
    m.put(M + 0x210, 'I', done)
    m.put(M + 0x218, 'I', views)
    state['M'], state['nlayers'] = M, nl
    return m, M, 0

def sort_case(rng):
    m = Mem(rng)
    w = World(m, rng)
    n = rng.choice((-2, 0, 1, 2, 3, 4, 5, 8, rng.randrange(9, 64), rng.randrange(64, 301)))
    arr = w.records(max(n, 0))
    return m, arr, n & 0xffffffff

def groups_case(rng):
    m = Mem(rng)
    w = World(m, rng)
    V = m.alloc(0x830)
    fill_view(m, w, rng, V)
    return m, V + 0x7d8, struct.unpack_from('<H', m.b, V - D)[0]

def main():
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 300
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    state['rng'] = rng
    out = open(sys.argv[1], 'wb')
    out.write(struct.pack('<I', n))
    for k in range(n):
        kind = (0, 0, 1, 2)[k % 4]
        state['log'] = []
        state['waits'] = 0
        slot = rng.getrandbits(32)
        uc.mem_write(TLS_SLOT_ADDR, struct.pack('<I', slot))
        if kind == 0:
            m, x0, x1 = manager_case(rng)
            uc.mem_write(D, bytes(m.b[:m.top]))
            run(0x800738e0, [(UC_ARM64_REG_X0, x0)])
        elif kind == 1:
            m, x0, x1 = sort_case(rng)
            uc.mem_write(D, bytes(m.b[:m.top]))
            run(0x835c3d30, [(UC_ARM64_REG_X0, x0), (UC_ARM64_REG_X1, x1)])
        else:
            m, x0, x1 = groups_case(rng)
            uc.mem_write(D, bytes(m.b[:m.top]))
            run(0x80073410, [(UC_ARM64_REG_X0, x0), (UC_ARM64_REG_X1, x1)])
        after = bytes(uc.mem_read(D, m.top))
        out.write(struct.pack('<IIIQI', kind, slot, x1, x0, m.top))
        out.write(bytes(m.b[:m.top]))
        out.write(after)
        out.write(struct.pack('<I', len(state['log'])))
        for e in state['log']:
            out.write(struct.pack('<IQQQQI', *e[:5], len(e[5])))
            for a, v in e[5]:
                out.write(struct.pack('<QI', a, v))
    miss = sorted(RANGE - hits)
    print('coverage: %d / %d' % (len(RANGE & hits), len(RANGE)), file=sys.stderr)
    print('unreached: ' + (' '.join('%x' % a for a in miss) or 'none'), file=sys.stderr)

main()
