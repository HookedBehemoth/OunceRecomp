# Runs f_80684a40 (kind 0) and f_80684b20 (kind 1) under unicorn on random / edge inputs and writes the cases with the
# engine's call log and its writes (w[S], b[Q+0x70], the mark bytes) for host.cpp. Run as the image's code: f_80684a40,
# f_80684b20, f_80684990, f_80684790, ubo_object_bind_uniform 0x8029f590, uniform_block_bind 0x8353e5d0, the storage
# bind 0x834bc160, the alignment getters (pacibsp / autibsp / retab patched). Logging stubs: f_802a2bf0 (a fixed
# pattern), draw_state_blend, shader_program_bind, f_809f0a20, f_809f0900, the objects' non-default vfuncs +0x28 (returns
# [O+0x40]), +0x30 (returns [O+0x48]), +0x38, +0x40, a virtual bind (+0x50) of two object classes, the NVN procs through
# their slots (SetPointSize, ResetCounter, ReportCounter, Barrier, BindUniformBuffer, BindStorageBuffer,
# BindVertexAttribState / StreamState, BufferGetAddress (returns gaddr(x0)), BindVertexBuffer, DrawElements).
# [[g_84ca2dd8]] is 0 (the inline command-word paths, the hooks' business, not taken). A coverage count of f_80684790 /
# f_80684990, f_80684a40 and f_80684b20 to stderr.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/occlusion_queries/emu.py <cases.bin> [n] [seed]
# File: as tests/occlusion_depth's; params {kind, Q or S, holder, view element or v, x3, S, the program set, M, G}.
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

IMG = 'work/re/oot/export/image.bin'
B = 0x80000000
img = bytearray(open(IMG, 'rb').read())
def patch(ranges):
    for lo, hi in ranges:
        for a in range(lo, hi, 4):
            w = struct.unpack_from('<I', img, a - B)[0]
            if w in (0xd503237f, 0xd50323ff): struct.pack_into('<I', img, a - B, 0xd503201f)   # pacibsp / autibsp
            if w == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)                  # retab -> ret
def img64(a): return struct.unpack_from('<Q', img, a - B)[0]
DATA, DSIZE = 0x10000000, 0x80000           # host.cpp maps the same region
STUBS = 0x30000000
STK, STOP = 0x20000000, 0x20100000
SP = STK + 0x80000
XR = [getattr(sys.modules['unicorn.arm64_const'], 'UC_ARM64_REG_X%d' % i) for i in range(31)]
def stub(k): return STUBS + 16 * k
M64 = (1 << 64) - 1
def gaddr(x): return ((x * 0x9E3779B97F4A7C15) ^ (x >> 7) ^ 0x5bd1e995) & M64   # the stub nvnBufferGetAddress
STATE_PATTERN = bytes((i * 37 + 11) & 0xff for i in range(0x70))                   # the stub f_802a2bf0's state

def make_uc():
    uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
    uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
    uc.mem_write(B, bytes(img))
    uc.mem_map(DATA, DSIZE)
    uc.mem_map(STUBS, 0x10000)
    uc.mem_write(STUBS, struct.pack('<I', 0xd65f03c0) * 0x4000)
    uc.mem_map(STK, 0x100000)
    uc.mem_map(STOP, 0x1000)
    return uc

class Mem:
    def __init__(self, uc): self.uc, self.chunks, self.top = uc, [], DATA
    def alloc(self, n, align=16):
        self.top = (self.top + align - 1) & ~(align - 1)
        a = self.top
        self.top += n
        assert self.top <= DATA + DSIZE
        return a
    def put(self, a, b):
        b = bytes(b)
        self.uc.mem_write(a, b)
        self.chunks.append((a, b))
    def new(self, b, align=16):
        a = self.alloc(len(b), align)
        self.put(a, b)
        return a

def rbytes(rng, n): return bytearray(rng.getrandbits(8) for _ in range(n))

def location(rng):
    r = rng.random()
    if r < 0.1: return 0xffffffff
    mode = rng.choice([0xff, 0xfe, 0xfb, 0xfd, 0xfc, 0xff, 0xfe, rng.getrandbits(8)])
    def sl(): return rng.choice([0xff, rng.randint(0, 15), rng.randint(0, 15), rng.getrandbits(8)])
    return sl() | sl() << 8 | sl() << 16 | mode << 24

def vtables(m, vbind):
    """agl::UniformBlock's slots, ShaderStorageBlock's, and two with a virtual bind (+0x50 the stub vbind)"""
    out = []
    for align, bind in ((0x8002a580, 0x8353e5d0), (0x80365940, 0x834bc160), (0x8002a580, vbind), (0x80365940, vbind)):
        v = bytearray(0x60)
        struct.pack_into('<Q', v, 0x28, align)
        struct.pack_into('<Q', v, 0x50, bind)
        out.append(m.new(v))
    return out

def uobj(rng, vt):
    o = rbytes(rng, 0x90)
    struct.pack_into('<Q', o, 0, rng.choice(vt))
    struct.pack_into('<I', o, 0x40, rng.choice([0x40, 0x100, 0x3970, 0x5b40, 0x3c0, rng.getrandbits(32), rng.getrandbits(12)]))
    struct.pack_into('<H', o, 0x48, rng.choice([1, 1, 2, 3, rng.getrandbits(16)]))
    o[0x4a] = rng.choice([0x12, 0x02, 0x23, 0x01, rng.getrandbits(8)])
    struct.pack_into('<Q', o, 0x80, rng.choice([rng.getrandbits(40), rng.getrandbits(64)]))
    struct.pack_into('<I', o, 0x88, rng.choice([0x100, 0x40, 0x10, rng.getrandbits(8) + 1]))
    return o

def program(m, rng):
    """An agl program object's fields (0x170 bytes): +0x14 the lock word 0, +0x48 / +0x50 the uniform entries,
    +0x58 / +0x60 the storage entries (16 bytes apart, the location word first)"""
    p = rbytes(rng, 0x170)
    struct.pack_into('<I', p, 0x14, 0)
    def words():
        w = bytearray()
        for i in range(6): w += struct.pack('<IIII', location(rng), *[rng.getrandbits(32) for _ in range(3)])
        return m.new(w)
    struct.pack_into('<IIQ', p, 0x48, rng.choice([0, 1, 2, 3, 4, 5, rng.getrandbits(32)]), 0, words())
    struct.pack_into('<IIQ', p, 0x58, rng.choice([0, 1, 2, 3, rng.getrandbits(32)]), 0, words())
    struct.pack_into('<I', p, 0x14, 0)
    return p

class Cov:
    def __init__(self, uc, ranges):
        self.ranges, self.seen = ranges, set()
        for lo, hi in ranges: uc.hook_add(UC_HOOK_BLOCK, self.on_block, begin=lo, end=hi - 1)
    def on_block(self, uc, a, size, ud):
        for x in range(a, a + size, 4): self.seen.add(x)
    def report(self):
        allx = [a for lo, hi in self.ranges for a in range(lo, hi, 4)]
        miss = [a for a in allx if a not in self.seen]
        print('coverage: %d / %d' % (len(allx) - len(miss), len(allx)), file=sys.stderr)
        runs, start, prev = [], None, None
        for a in miss:
            if start is None: start = prev = a
            elif a == prev + 4: prev = a
            else: runs.append((start, prev)); start = prev = a
        if start is not None: runs.append((start, prev))
        print('unreached: ' + ' '.join('%x..%x' % r if r[0] != r[1] else '%x' % r[0] for r in runs), file=sys.stderr)

def write_case(out, m, params, log):
    out.write(struct.pack('<I', len(m.chunks)))
    for a, b in m.chunks: out.write(struct.pack('<QI', a, len(b))); out.write(b)
    out.write(struct.pack('<I', len(params)) + b''.join(struct.pack('<Q', p & M64) for p in params))
    lg = b''
    for k, vals in log: lg += struct.pack('<II', k, len(vals)) + b''.join(struct.pack('<Q', v & M64) for v in vals)
    out.write(struct.pack('<I', len(lg)) + lg)

RANGES = [(0x80684790, 0x806849c4), (0x80684a40, 0x80684b1c), (0x80684b20, 0x80685a20)]
patch(RANGES + [(0x8029f590, 0x8029ff00), (0x8353e5d0, 0x8353e6d0), (0x834bc160, 0x834bc1a0), (0x8002a580, 0x8002a590),
                (0x80365940, 0x80365950)])
uc = make_uc()
# log ids (host.cpp's): 1, 2, 3, 4, 5, 6, 7, 9, 15, 16, 17 as tests/occlusion_depth's; 21 SetPointSize (cmd, s0 bits),
# 22 ResetCounter (cmd, type), 23 ReportCounter (cmd, type, address), 24 Barrier (cmd, bits), 25 vfunc +0x28 (O, x1),
# 26 vfunc +0x30 (O), 27 vfunc +0x38 (O, holder, x2), 28 vfunc +0x40 (O, holder, x2, w3), 29 f_809f0a20 (x0, x1),
# 30 f_809f0900 (x0, x1, w2, w3), 99 the written bytes after the call (address, length, bytes as u64s)
PROCS = {1: 0x84cadb38, 2: 0x84cadb40, 3: 0x84cad9b0, 4: 0x84cad9b8, 5: 0x84ca9c40, 6: 0x84cad9d8, 7: 0x84ca9c50,
         21: 0x84cae818, 22: 0x84cadad0, 23: 0x84cadad8, 24: 0x84cadaa8}
for k, slot in PROCS.items(): uc.mem_write(img64(slot), struct.pack('<Q', stub(k)))
uc.mem_write(0x84d67c78, struct.pack('<Q', stub(1)))
uc.mem_write(0x84d67ca0, struct.pack('<Q', stub(2)))
G_INLINE = img64(0x84ca2dd8)
G_SYS = img64(0x84caa4a8)        # 0x84ea1dc0 (f_80684990's g_84ea1dc0)
assert G_SYS == 0x84ea1dc0
G_QUAD = img64(0x84ca9c38)
G_MESH = img64(0x84ca9c30)
FUNCS = {0x802a2bf0: 15, 0x802a2fc0: 16, 0x802a1760: 17, 0x809f0a20: 29, 0x809f0900: 30, 0x80654d70: 40, 0x80e5a5c0: 40}
DEFAULTS = (0x8356b630, 0x80684990, 0x80684790, 0x8356b640)

class Case:
    log = []

def rd(a, n): return bytes(uc.mem_read(a, n))
def q(a): return struct.unpack('<Q', rd(a, 8))[0]
def X(i): return uc.reg_read(XR[i])

def on_code(uc, a, sz, ud):
    k = FUNCS.get(a)
    if k is None: k = (a - STUBS) // 16
    ret = None
    if k in (1, 2): vals = [X(0), X(1) & 0xffffffff, X(2) & 0xffffffff, X(3), X(4)]
    elif k in (3, 4): vals = [X(0), X(1) & 0xffffffff, X(2)]
    elif k == 5: vals = [X(0)]; ret = gaddr(X(0))
    elif k == 6: vals = [X(0), X(1) & 0xffffffff, X(2), X(3)]
    elif k == 7: vals = [X(0)] + [X(i) & 0xffffffff for i in (1, 2, 3)] + [X(4)]
    elif k == 9: vals = [X(0), X(1), X(2) & 0xffffffff, X(3) & 0xffffffff, X(4), X(5)]
    elif k == 15: vals = []; uc.mem_write(X(0), STATE_PATTERN)
    elif k == 16: vals = [X(1)] + list(struct.unpack('<14Q', rd(X(0), 0x70)))
    elif k == 17: vals = [X(0), X(1)]
    elif k == 21: vals = [X(0), uc.reg_read(UC_ARM64_REG_Q0) & 0xffffffff]
    elif k == 22: vals = [X(0), X(1) & 0xffffffff]
    elif k == 23: vals = [X(0), X(1) & 0xffffffff, X(2)]
    elif k == 24: vals = [X(0), X(1) & 0xffffffff]
    elif k == 25: vals = [X(0), X(1)]; ret = q(X(0) + 0x40)
    elif k == 26: vals = [X(0)]; ret = q(X(0) + 0x48)
    elif k == 27: vals = [X(0), X(1), X(2)]
    elif k == 28: vals = [X(0), X(1), X(2), X(3) & 0xffffffff]
    elif k == 29: vals = [X(0), X(1)]
    elif k == 30: vals = [X(0), X(1), X(2) & 0xffffffff, X(3) & 0xffffffff]
    else: raise Exception('unexpected call %x' % a)
    Case.log.append((k, vals))
    if ret is not None: uc.reg_write(XR[0], ret)
    uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
uc.hook_add(UC_HOOK_CODE, on_code, begin=STUBS, end=STUBS + 0xffff)
for a in FUNCS: uc.hook_add(UC_HOOK_CODE, on_code, begin=a, end=a)
cov = Cov(uc, RANGES)

def make(rng, m, kind):
    vt = vtables(m, stub(9))
    # the program set 134: [[[[g_84caa4a8]+0x10]+0x430]+8]: +0x18 count, +0x20 the variations 0x170 apart
    arr = m.alloc(0x170 * 3)
    for k in range(3): m.put(arr + 0x170 * k, program(m, rng))
    s = bytearray(0x28)
    struct.pack_into('<I', s, 0x18, rng.choice([0, 1, 2, 3, 4, 1, 2, rng.getrandbits(32)]))
    struct.pack_into('<Q', s, 0x20, arr)
    sa = m.new(s)
    x = bytearray(0x10); struct.pack_into('<Q', x, 8, sa); xa = m.new(x)
    t = bytearray(0x438); struct.pack_into('<Q', t, 0x430, xa); ta = m.new(t)
    g = bytearray(0x18); struct.pack_into('<Q', g, 0x10, ta); ga = m.new(g)
    uc.mem_write(G_SYS, struct.pack('<Q', ga))
    others = [m.new(program(m, rng)) for _ in range(2)]
    # the quad geometry G and the meshes M
    gq = bytearray(0xb10)
    nb = rng.choice([0, 1, 2, 3])
    bufs = []
    for i in range(nb):
        if rng.random() < 0.2: bufs.append(0); continue
        b = bytearray(0x128); struct.pack_into('<I', b, 0x120, rng.getrandbits(32)); bufs.append(m.new(b))
    arrb = m.new(b''.join(struct.pack('<Q', b) for b in bufs) or bytes(8))
    struct.pack_into('<iiQ', gq, 0x6b0, nb, 0, arrb)
    gqa = m.new(gq)
    uc.mem_write(G_QUAD, struct.pack('<Q', gqa))
    mesh = bytearray(0x2500)
    for k in range(3):
        u = 0x23c0 + 0x68 * k
        struct.pack_into('<II', mesh, u + 8, rng.getrandbits(32), rng.getrandbits(32))
        struct.pack_into('<I', mesh, u + 0x30, rng.choice([0, 36, 36, 60, rng.getrandbits(32)]))
    ma = m.new(mesh)
    uc.mem_write(G_MESH, struct.pack('<Q', ma))
    uc.mem_write(G_INLINE, bytes(4))
    # the holder
    cmd = m.new(rbytes(rng, 0x20))
    hold = rbytes(rng, 0xe0); struct.pack_into('<Q', hold, 0xd8, cmd); ha = m.new(hold)
    # the query set S
    count = rng.choice([0, 1, 2, 3, 5, 8, rng.randint(0, 12)])
    views = rng.choice([0, 1, 2, 3, 4, rng.getrandbits(8), rng.getrandbits(32)])
    if kind == 0: v = rng.choice([0, 1, 2, 3, 15, 16, 31, 32, 33, rng.getrandbits(8)])
    else: v = rng.choice([0, 1, 2, 3, 15, 16, 31, 32, 33, rng.getrandbits(8), rng.getrandbits(32)])
    if v >= 256 and v < views: views = v       # (a view element past 256 would not fit the region)
    idx = v if v < views else 0
    vb = m.alloc(0xa0 * (idx + 1) + 0x10)      # (the block's +0x88 past the element: not S's flags, which change)
    m.put(vb + 0xa0 * idx + 0x18, uobj(rng, vt))
    S = m.alloc(0xb8)
    head = rbytes(rng, 0x18)
    f = struct.unpack_from('<I', head, 0)[0]
    if rng.random() < 0.75: f |= 3
    struct.pack_into('<I', head, 0, f)
    struct.pack_into('<i', head, 8, count)
    objs = []
    marks_watch = []
    for i in range(count):
        o = rbytes(rng, 0x58)
        vtab = bytearray(0x48)
        nd = [rng.random() < 0.3 for _ in range(4)]
        for j in range(4): struct.pack_into('<Q', vtab, 0x28 + 8 * j, stub(25 + j) if nd[j] else DEFAULTS[j])
        struct.pack_into('<Q', o, 0, m.new(vtab))
        c = rng.choice([0, 1, 2, 5, rng.getrandbits(4), rng.getrandbits(16)])
        ff = rng.choice([0, 1, 2, 3, rng.getrandbits(8)])
        struct.pack_into('<H', o, 0xc, c); o[0xf] = ff
        o[0x10] = rng.choice([0, 1, 2, 3, 4, rng.getrandbits(8)])
        mask = rng.getrandbits(16)
        if rng.random() < 0.6: mask |= 1 << (v & 31) & 0xffff
        struct.pack_into('<H', o, 0x12, mask)
        kk = c * ff
        mk = rng.choice([0, kk, kk + 1, kk + 2, max(kk - 1, 0), rng.getrandbits(6), rng.getrandbits(32)])
        if kk >= 0x2000: mk = min(mk, kk)
        used = kk if kk < mk else 0
        ln = used + 1
        mb = m.new(rbytes(rng, ln))
        marks_watch.append((mb, ln))
        struct.pack_into('<IIQ', o, 0x18, mk, 0, mb)
        struct.pack_into('<Q', o, 0x40, rng.getrandbits(64))
        if nd[2] and nd[3] and rng.random() < 0.2: pr = 0
        else: pr = rng.choice([arr, arr + 0x170, arr + 0x2e0, others[0], others[1]])
        struct.pack_into('<Q', o, 0x48, pr)
        objs.append(m.new(o))
    pa = m.new(b''.join(struct.pack('<Q', o) for o in objs) or bytes(8))
    struct.pack_into('<Q', head, 0x10, pa)
    m.put(S, head)
    m.put(S + 0x18, uobj(rng, vt))
    tail = bytearray(0x18)
    struct.pack_into('<IIQ', tail, 0, views, 0, vb)
    struct.pack_into('<I', tail, 0x10, rng.choice([0x3f800000, 0x40800000, 0, 0x7fc00000, 0xffc00001, 0x7f800000, rng.getrandbits(32)]))
    m.put(S + 0xa0, tail)
    watch = [(S, 4)] + marks_watch
    if kind == 0:
        Q = m.new(rbytes(rng, 0x78))
        m.put(Q + 0x48, struct.pack('<Q', S if rng.random() < 0.9 else 0))
        ve = m.new(rbytes(rng, 0x10)); uc.mem_write(ve + 8, bytes([v & 0xff])); m.chunks.append((ve + 8, bytes([v & 0xff])))
        watch.append((Q + 0x70, 1))
        params = [0, Q, ha, ve, rng.getrandbits(64), S, sa, ma, gqa]
    else:
        params = [1, S, ha, v, rng.getrandbits(64), S, sa, ma, gqa]
    return params, watch

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 20000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    zero = bytes(DSIZE)
    out.write(struct.pack('<I', n))
    for i in range(n):
        uc.mem_write(DATA, zero)
        m = Mem(uc)
        Case.log = []
        kind = 0 if rng.random() < 0.6 else 1
        params, watch = make(rng, m, kind)
        for r in range(8): uc.reg_write(XR[r], rng.getrandbits(64))
        for r in range(4): uc.reg_write(XR[r], params[1 + r])
        uc.reg_write(UC_ARM64_REG_SP, SP)
        uc.reg_write(UC_ARM64_REG_X30, STOP)
        uc.emu_start(0x80684a40 if kind == 0 else 0x80684b20, STOP, count=2000000)
        assert uc.reg_read(UC_ARM64_REG_PC) == STOP, hex(uc.reg_read(UC_ARM64_REG_PC))
        if kind == 1: Case.log.append((98, [X(0) & 1]))   # f_80684b20's result (w0 bit 0)
        for a, ln in watch:
            b = rd(a, ln) + bytes(-ln % 8)
            Case.log.append((99, [a, ln] + list(struct.unpack('<%dQ' % (len(b) // 8), b))))
        write_case(out, m, params, Case.log)
    out.close()
    cov.report()

main()
