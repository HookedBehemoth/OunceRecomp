# Runs the engine's tera_cell_split f_83a6ce60, tera_height_sample_bounded 0x83ab6450, tera_height_sample 0x83ab6580,
# tera_view_select 0x80a3c1e0 (with math_logf from the image: the PLT stub 0x83c61db0 is sent to 0x85750910) and
# tera_scene_view_setup 0x80a39c40 under unicorn on random / edge inputs, and writes the cases with the engine's results
# for host.cpp. pacibsp / retab / autibsp in those functions are patched to nop / ret / nop. Every call out of the two
# view functions is a logging stub: os_lock_mutex / os_unlock_mutex, the height query f_80a3c690 (writes the case's
# script value to [x0]), [view+0x128] vfunc +0x60 (returns a script value), the stages' vfunc +0x40, their vtable[0]
# cast (returns a script pointer or 0), their vfunc +0x20 (returns a script pointer), tera_view_set_size 0x80a3a2d0
# (overwrites view +0xc..+0x50 with script bytes, so the saved fields are observable) and tera_view_ranges_update
# 0x80a3a1f0.
# Usage (repository root):
#   work/venv/bin/python -I hr/port/tests/terrain_height_view/emu.py <cases.bin> [n per kind] [seed]
# File: u32 n per kind (5 kinds), then per case: u32 kind, u32 chunk count, chunks (u64 address, u32 length, bytes),
# u64 params[16], u32 script count, script (u64 tag, u64 value each), u32 log word count, log words (u64 each: an event's tag, its word
# count, then its words), u32 data length, the data region after the call (DSIZE bytes) or the result block.
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

IMG = 'work/re/oot/export/image.bin'
B = 0x80000000
img = bytearray(open(IMG, 'rb').read())
for lo, hi in ((0x83a6ce60, 0x83a6cf80), (0x83ab6450, 0x83ab6760), (0x80a3c1e0, 0x80a3c690), (0x80a39c40, 0x80a39e90),
               (0x85750910, 0x85750ad0)):
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w == 0xd503237f: struct.pack_into('<I', img, a - B, 0xd503201f)     # pacibsp -> nop
        if w == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)     # retab -> ret
        if w == 0xd50323ff: struct.pack_into('<I', img, a - B, 0xd503201f)     # autibsp -> nop
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
DATA, DSIZE = 0x10000000, 0x40000           # host.cpp maps the same addresses
STK, STOP, STUB = 0x20000000, 0x20100000, 0x30000000
uc.mem_map(DATA, DSIZE)
# The samplers' texel offsets are 32 bits, zero-extended: (row * dim_x + column) * stride - bias wraps for the first
# cells when there is a bias, and the read lands 4 GiB above. HI mirrors the data region there (host.cpp too).
HI = DATA + 0x100000000
uc.mem_map(HI, DSIZE)
uc.mem_map(STK, 0x100000)
uc.mem_map(STOP, 0x1000)
uc.mem_map(STUB, 0x1000)
SP = STK + 0x80000
LOCK, UNLOCK, LOGF_PLT, LOGF = 0x83c62460, 0x83c62470, 0x83c61db0, 0x85750910
GUARD_ACQ, GUARD_REL = 0x83c61ca0, 0x83c61cb0
QUERY, SET_SIZE, RANGES_UPDATE = 0x80a3c690, 0x80a3a2d0, 0x80a3a1f0
G_DEFAULT, G_GUARD, G_TYPEINFO = 0x84cac5c8, 0x84ca7bf8, 0x84ca7bf0
S_RES, S_SEL, S_CAST, S_RANGES = STUB, STUB + 0x10, STUB + 0x20, STUB + 0x30
uc.mem_write(STUB, struct.pack('<I', 0xd65f03c0) * 0x400)

# log tags (host.cpp uses the same)
T_LOCK, T_UNLOCK, T_QUERY, T_RES, T_SEL, T_CAST, T_SETSIZE, T_RANGES, T_UPDATE = range(1, 10)

SPECIAL = [0x7fc00000, 0xffc00000, 0x7f800001, 0x7fa00000, 0x7f800000, 0xff800000, 0, 0x80000000, 1, 0x80000001,
           0x007fffff, 0x00800000, 0x7f7fffff, 0xff7fffff, 0x3f800000, 0xbf800000, 0x3f000000, 0xbf000000,
           0x4f000000, 0xcf000000]
def fbits(x): return struct.unpack('<I', struct.pack('<f', x))[0]
def rf(rng, scale=100.0, special=0.05):
    r = rng.random()
    if r < special: return rng.choice(SPECIAL)
    if r < special + 0.02: return rng.getrandbits(32)
    if r < special + 0.06: return fbits(rng.choice([-1, 1]) * 2.0 ** rng.uniform(-40, 40))
    if r < special + 0.12: return fbits(rng.randint(-8, 8) * rng.choice([1, 0.5, 0.25]))
    return fbits(rng.uniform(-scale, scale))

class Mem:
    def __init__(self):
        self.chunks, self.top = [], DATA + 0x1000      # (room below for the wrapped texel reads)
    def alloc(self, n, align=16):
        self.top = (self.top + align - 1) & ~(align - 1)
        a = self.top
        self.top += n
        assert self.top <= DATA + DSIZE
        return a
    def put(self, a, b):
        b = bytes(b)
        uc.mem_write(a, b)
        self.chunks.append((a, b))
    def new(self, b, align=16):
        a = self.alloc(len(b), align)
        self.put(a, b)
        return a

# the stubs' return values, one queue per stub (tag); written to the case file as (tag, value) pairs
state = {'script': [], 'log': [], 'taken': set()}
def pop(tag):
    for i, (t, v) in enumerate(state['script']):
        if t == tag and i not in state['taken']:
            state['taken'].add(i)
            return v
    return 0
def log(tag, *words):
    state['log'].append([tag, len(words)] + [w & 0xffffffffffffffff for w in words])
def reg(r): return uc.reg_read(r)
def ret(uc):
    uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
def u32(a): return struct.unpack('<I', uc.mem_read(a, 4))[0]

def hooks():
    def at(addr, fn):
        uc.hook_add(UC_HOOK_CODE, lambda uc, a, sz, ud: fn(uc), begin=addr, end=addr)
    def lock(uc): log(T_LOCK, reg(UC_ARM64_REG_X0)); ret(uc)
    def unlock(uc): log(T_UNLOCK, reg(UC_ARM64_REG_X0)); ret(uc)
    def logf(uc): uc.reg_write(UC_ARM64_REG_PC, LOGF)
    def guard(uc): uc.reg_write(UC_ARM64_REG_X0, 0); ret(uc)
    def query(uc):
        x0, x1 = reg(UC_ARM64_REG_X0), reg(UC_ARM64_REG_X1)
        log(T_QUERY, u32(x0), u32(x1), u32(x1 + 4), reg(UC_ARM64_REG_X2), reg(UC_ARM64_REG_W3),
            reg(UC_ARM64_REG_W4), reg(UC_ARM64_REG_W5), reg(UC_ARM64_REG_W6))
        uc.mem_write(x0, struct.pack('<I', pop(T_QUERY) & 0xffffffff))
        ret(uc)
    def res(uc):
        log(T_RES, reg(UC_ARM64_REG_X0))
        uc.reg_write(UC_ARM64_REG_X0, pop(T_RES) & 0xffffffff)
        ret(uc)
    def sel(uc):
        x2 = reg(UC_ARM64_REG_X2)
        c = uc.mem_read(x2, 0x1c)
        log(T_SEL, reg(UC_ARM64_REG_X0), reg(UC_ARM64_REG_X1), *struct.unpack('<Q5I', c), reg(UC_ARM64_REG_W3),
            reg(UC_ARM64_REG_W4))
        ret(uc)
    def cast(uc):
        log(T_CAST, reg(UC_ARM64_REG_X0))
        uc.reg_write(UC_ARM64_REG_X0, pop(T_CAST))
        ret(uc)
    def ranges(uc):
        log(T_RANGES, reg(UC_ARM64_REG_X0))
        uc.reg_write(UC_ARM64_REG_X0, pop(T_RANGES))
        ret(uc)
    def set_size(uc):
        x0 = reg(UC_ARM64_REG_X0)
        log(T_SETSIZE, x0, reg(UC_ARM64_REG_X1), reg(UC_ARM64_REG_S0) & 0xffffffff)
        b = b''.join(struct.pack('<Q', pop(T_SETSIZE)) for _ in range(9))[:0x44]
        uc.mem_write(x0 + 0xc, b)
        ret(uc)
    def update(uc): log(T_UPDATE, reg(UC_ARM64_REG_X0), reg(UC_ARM64_REG_W1)); ret(uc)
    for a, f in ((LOCK, lock), (UNLOCK, unlock), (LOGF_PLT, logf), (GUARD_ACQ, guard), (GUARD_REL, guard),
                 (QUERY, query), (S_RES, res), (S_SEL, sel), (S_CAST, cast), (S_RANGES, ranges),
                 (SET_SIZE, set_size), (RANGES_UPDATE, update)):
        at(a, f)

# (B6's default-entry paths 0x80a3c634 / 0x80a3c648 are unreachable: B3 found a kind-0 entry in the same list)
COVER = {0x80a3c608: 'round up', 0x80a3c61c: 'round down', 
         0x80a3c650: 'level down', 0x80a3c5d4: 'rect clear', 0x80a39d90: 'Ground', 0x83a6cf2c: 'split u < 0',
         0x83a6cf04: 'split u clamp', 0x83a6cf70: 'split u wrap', 0x83ab66a4: 'u16 texels', 0x83ab664c: 'float texels'}
hits = dict.fromkeys(COVER, 0)
# The ported ranges (height_sample.cpp, view_setup.cpp), for the instruction coverage count
PORTED = ((0x83a6ce60, 0x83a6cf80), (0x83ab6450, 0x83ab6578), (0x83ab6580, 0x83ab6758), (0x80a39c40, 0x80a39e8c),
          (0x80a3c1e0, 0x80a3c68c))
reached = set()
def cover():
    def on(uc, a, sz, ud): hits[a] += 1
    for a in COVER: uc.hook_add(UC_HOOK_CODE, on, begin=a, end=a)
    def step(uc, a, sz, ud): reached.add(a)
    for lo, hi in PORTED: uc.hook_add(UC_HOOK_CODE, step, begin=lo, end=hi - 4)

def mirror(m):
    uc.mem_write(HI, bytes(uc.mem_read(DATA, m.top - DATA)))

def run(pc, regs, sregs=()):
    for r, v in regs: uc.reg_write(r, v)
    for r, v in sregs: uc.reg_write(r, v)
    uc.reg_write(UC_ARM64_REG_SP, SP)
    uc.reg_write(UC_ARM64_REG_X30, STOP)
    uc.ctl_flush_tb()
    uc.emu_start(pc, STOP, count=5000000)
    assert uc.reg_read(UC_ARM64_REG_PC) == STOP, hex(uc.reg_read(UC_ARM64_REG_PC))

def case_split(rng, m):
    sc = rng.choice([1.0, 10.0, 100.0])
    u, v = rf(rng, 3 * sc), rf(rng, 3 * sc)
    su, sv = [rf(rng, sc, 0.08) if rng.random() < 0.2 else fbits(rng.choice([1, 2, 4, 16, 64, sc]) * 1.0)
              for _ in range(2)]
    clamp = rng.choice([0, 1, 2, 3, 0xfe, 0xffffffff])
    out = m.alloc(16)
    run(0x83a6ce60, [(UC_ARM64_REG_X0, out), (UC_ARM64_REG_X1, clamp)],
        [(UC_ARM64_REG_S0, u), (UC_ARM64_REG_S1, v), (UC_ARM64_REG_S2, su), (UC_ARM64_REG_S3, sv)])
    return [out, clamp, u, v, su, sv], bytes(uc.mem_read(out, 16))

def bounds(rng, m, levels, floats):
    """the bounds block S (levels at S + 0x20 i) with each level's texels; returns S"""
    s = bytearray(0x20 * levels + 0x28)
    s[0] = rng.choice([0, 0, 1, 0xff])
    bias = rng.choice([0, 0, rng.randint(0, 64), 4 * rng.randint(0, 16)])
    struct.pack_into('<I', s, 0x10, bias)
    for i in range(levels):
        dx, dz = rng.choice([1, 2, rng.randint(1, 40)]), rng.choice([1, 2, rng.randint(1, 40)])
        stride = rng.choice([2, 4, 4, 8, rng.randint(0, 8)])
        size = dx * dz * max(stride, 1) + 16
        t = bytearray(bias + size)
        for k in range(0, len(t) - 3, 4):
            if floats and rng.random() < 0.7: struct.pack_into('<I', t, k, rf(rng, 2.0, 0.03))
            else: struct.pack_into('<I', t, k, rng.getrandbits(32))
        at = m.new(t)
        b = 0x20 * i
        eff_bias = bias if s[0] == 0 else 0      # the texel offsets are (row * dim_x + column) * stride - eff_bias
        struct.pack_into('<Q', s, b + 8, at + rng.choice([0, eff_bias]))
        s[b + 0x16] = stride
        struct.pack_into('<HHHH', s, b + 0x18, dx, dz, rng.choice([1, 1, 2, 8, rng.randint(0, 0xffff)]),
                         rng.choice([1, 1, 2, 8, rng.randint(0, 0xffff)]))
        struct.pack_into('<II', s, b + 0x20, rf(rng, 10.0), rf(rng, 10.0))
    # level 0's +0x10 is the bias word (it overlaps the header): keep it
    struct.pack_into('<I', s, 0x10, bias)
    return m.new(s)

def view_params(rng, m):
    v = bytearray(rng.getrandbits(8) for _ in range(0x30))
    struct.pack_into('<II', v, 0x20, rf(rng, 500.0), rf(rng, 500.0))
    return m.new(v)

def uv(rng):
    if rng.random() < 0.7: return fbits(rng.uniform(-2, 50)), fbits(rng.uniform(-2, 50))
    return rf(rng, 50.0), rf(rng, 50.0)

def case_bounded(rng, m):
    s = bounds(rng, m, 4, False)
    smp = m.new(struct.pack('<QBBB', s, 0, 1, rng.getrandbits(8)) + b'\0' * 5)
    lvl = m.new(struct.pack('<I', rng.randint(0, 3)))
    vw = view_params(rng, m)
    et = m.new(struct.pack('<I', rf(rng, 2.0, 0.08) if rng.random() < 0.5 else fbits(rng.uniform(0, 1))))
    args = m.new(struct.pack('<4Q', smp, lvl, vw, et))
    u, v = uv(rng)
    mirror(m)
    run(0x83ab6450, [(UC_ARM64_REG_X0, args)], [(UC_ARM64_REG_S0, u), (UC_ARM64_REG_S1, v)])
    return [args, u, v], struct.pack('<I', reg(UC_ARM64_REG_S0) & 0xffffffff)

def case_sample(rng, m):
    info = rng.getrandbits(8)
    s = bounds(rng, m, 1, info & 1)
    smp = m.new(struct.pack('<QBBB', s, 0, 1, info) + b'\0' * 5)
    vw = view_params(rng, m)
    u, v = uv(rng)
    mirror(m)
    run(0x83ab6580, [(UC_ARM64_REG_X0, vw), (UC_ARM64_REG_X1, smp)], [(UC_ARM64_REG_S0, u), (UC_ARM64_REG_S1, v)])
    return [vw, smp, u, v], struct.pack('<I', reg(UC_ARM64_REG_S0) & 0xffffffff)

def drawer_s(rng, m, size):
    d = bytearray(size)
    d[7] = rng.choice([0, 1, 4, 8, 12, 31, rng.getrandbits(8)])
    root = rng.choice([fbits(2.0 ** rng.randint(0, 14)), fbits(rng.uniform(1, 20000)), rf(rng, 5000.0, 0.1),
                     fbits(2.0 ** rng.uniform(-30, 40))])
    struct.pack_into('<II', d, 0x20, root, rng.choice([fbits(1.0), fbits(rng.uniform(0.1, 4)), rf(rng, 4.0, 0.1)]))
    return d

def case_select(rng, m):
    script = []
    s = drawer_s(rng, m, 0x100)
    n = rng.choice([0, 1, 3, rng.randint(0, 6)])
    ents = []
    for i in range(n):
        e = bytearray(8)
        e[0] = rng.choice([0, 1, 8, 2]) if rng.random() < 0.6 else rng.getrandbits(8)
        struct.pack_into('<H', e, 2, rng.choice([0, 1, 256, 1024, rng.randint(0, 0xffff)]))
        ents.append(m.new(e))
    struct.pack_into('<iIQ', s, 0x80, n, 0, m.new(b''.join(struct.pack('<Q', a) for a in ents) or b'\0' * 8))
    sa = m.new(s)
    de = bytearray(8)
    de[0] = rng.getrandbits(8)
    struct.pack_into('<H', de, 2, rng.choice([1, 256, rng.randint(0, 0xffff)]))
    dflt = m.new(de)
    uc.mem_write(G_DEFAULT, struct.pack('<Q', dflt))
    guard = m.new(b'\1' + b'\0' * 7)
    uc.mem_write(G_GUARD, struct.pack('<Q', guard))
    uc.mem_write(G_TYPEINFO, struct.pack('<Q', m.new(b'\0' * 16)))
    # the view
    v = bytearray(rng.getrandbits(8) for _ in range(0x600))
    vt_res = m.new(b'\0' * 0x60 + struct.pack('<Q', S_RES))
    obj = m.new(struct.pack('<Q', vt_res))
    struct.pack_into('<Q', v, 0x128, obj)
    struct.pack_into('<I', v, 0x560, rng.choice([0, 1, 2, 2, 3, rng.getrandbits(32)]))
    struct.pack_into('<II', v, 0x564, rng.choice([fbits(2.5), rf(rng, 10.0)]), rng.choice([fbits(25.0), rf(rng, 100.0)]))
    for k in range(4): struct.pack_into('<I', v, 0x56c + 4 * k, rf(rng, 100.0))
    struct.pack_into('<H', v, 0x5a0, rng.getrandbits(16))
    ns = rng.choice([0, 1, 2, rng.randint(0, 4)])
    vt_stage = m.new(struct.pack('<Q', S_CAST) + b'\0' * 0x38 + struct.pack('<Q', S_SEL))
    stages = []
    for i in range(ns):
        stages.append(m.new(struct.pack('<Q', vt_stage) + b'\0' * 8))     # (the selection loop has no null test)
    struct.pack_into('<iIQ', v, 0xf0, ns, 0, 0)
    struct.pack_into('<Q', v, 0xf8, m.new(b''.join(struct.pack('<Q', a) for a in stages) or b'\0' * 8))
    va = m.new(v)
    eye = m.new(struct.pack('<3I', rf(rng, 100.0), rf(rng, 3000.0, 0.08) if rng.random() < 0.3 else
                            fbits(rng.uniform(-100, 40000)), rf(rng, 100.0)))
    for k in range(5): script.append((T_QUERY, rf(rng, 3000.0, 0.08) if rng.random() < 0.3 else fbits(rng.uniform(-200, 2000))))
    script.append((T_RES, rng.getrandbits(32)))
    for st in stages:
        if not st: continue
        if rng.random() < 0.3: script.append((T_CAST, 0)); continue
        nr = rng.choice([0, 1, 4, rng.randint(0, 10)])
        recs = []
        for j in range(nr):
            r = bytearray(rng.getrandbits(8) for _ in range(0x18))
            struct.pack_into('<3I', r, 8, rf(rng, 100.0), rf(rng, 100.0), rf(rng, 30.0))
            recs.append(m.new(r))
        c = bytearray(0xb0)
        struct.pack_into('<iIQ', c, 0xa0, nr, 0, m.new(b''.join(struct.pack('<Q', a) for a in recs) or b'\0' * 8))
        script.append((T_CAST, m.new(c)))
    state['script'] = script
    run(0x80a3c1e0, [(UC_ARM64_REG_X0, va), (UC_ARM64_REG_X1, sa), (UC_ARM64_REG_X2, eye)])
    return [va, sa, eye, dflt], None

def case_setup(rng, m):
    script = []
    s = drawer_s(rng, m, 0x3440)
    if rng.random() < 0.3: struct.pack_into('<I', s, 0x24, fbits(rng.choice([1.0, 16.0, 31.25, 62.5, 499.0 / 16])))
    nv = rng.choice([0, 1, 2, rng.randint(0, 4)])
    struct.pack_into('<I', s, 0x1e28, nv)
    dobj = m.new(bytes(0x24) + struct.pack('<I', rf(rng, 4.0)))
    struct.pack_into('<Q', s, 0x3438, dobj)
    vt_stage = m.new(b'\0' * 0x20 + struct.pack('<Q', S_RANGES))
    names = [m.new(n + b'\0') for n in (b'Ground', b'Groun', b'GroundX', b'Water', b'', b'ground')]
    entries = bytearray(0xf8 * max(nv, 1))
    for i in range(nv):
        v = bytearray(rng.getrandbits(8) for _ in range(0x600))
        ns = rng.choice([0, 1, 2, rng.randint(0, 4)])
        stages = []
        for k in range(ns):
            stages.append(m.new(struct.pack('<QQ', vt_stage, rng.choice(names[:1] * 3 + names))))
        struct.pack_into('<iIQ', v, 0xf0, ns, 0, m.new(b''.join(struct.pack('<Q', a) for a in stages) or b'\0' * 8))
        va = m.new(v)
        struct.pack_into('<Q', entries, 0xf8 * i + 8, va)
        for k in range(9): script.append((T_SETSIZE, rng.getrandbits(64)))
        for k in range(ns): script.append((T_RANGES, m.new(struct.pack('<2I', rf(rng, 1000.0), rf(rng, 1000.0)))))
    struct.pack_into('<Q', s, 0x1e30, m.new(entries))
    sa = m.new(s)
    mode = rng.choice([0, 1, 1, 2, 0xffffffff, rng.getrandbits(32)])
    state['script'] = script
    run(0x80a39c40, [(UC_ARM64_REG_X0, 0xdead), (UC_ARM64_REG_X1, sa), (UC_ARM64_REG_X2, mode)])
    return [sa, mode], None

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 20000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    hooks()
    cover()
    zero = bytes(DSIZE)
    kinds = (case_split, case_bounded, case_sample, case_select, case_setup)
    out.write(struct.pack('<5I', *([n] * 5)))
    for kind, fn in enumerate(kinds):
        for i in range(n):
            uc.mem_write(DATA, zero)
            state.update(script=[], log=[], taken=set())
            m = Mem()
            params, res = fn(rng, m)
            out.write(struct.pack('<II', kind, len(m.chunks)))
            for a, b in m.chunks: out.write(struct.pack('<QI', a, len(b))); out.write(b)
            out.write(struct.pack('<16Q', *(params + [0] * (16 - len(params)))))
            out.write(struct.pack('<I', len(state['script'])))
            out.write(b''.join(struct.pack('<QQ', t, x) for t, x in state['script']))
            words = [w for ev in state['log'] for w in ev]
            out.write(struct.pack('<I', len(words)))
            out.write(b''.join(struct.pack('<Q', w) for w in words))
            if res is None: res = bytes(uc.mem_read(DATA, m.top - DATA))
            out.write(struct.pack('<I', len(res))); out.write(res)
    out.close()
    for a, name in COVER.items(): print('%-16s %8d' % (name, hits[a]), file=sys.stderr)
    total = [x for lo, hi in PORTED for x in range(lo, hi, 4)]
    missed = [hex(x) for x in total if x not in reached]
    print(f'coverage: {len(total) - len(missed)} / {len(total)}', file=sys.stderr)
    if missed: print('unreached: ' + ' '.join(missed), file=sys.stderr)

main()
