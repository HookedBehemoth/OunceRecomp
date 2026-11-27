# Runs the env cube capture's control layer (render/env_cube_capture.h) under unicorn on random object graphs and
# writes the cases with the engine's call log and memory writes for host.cpp. The image's code:
# pass_env_cube_capture_gate 0x80288be0, pass_env_cube_capture 0x80288d10, pass_env_cube_capture_face 0x80288e50,
# f_80289240, pass_env_cube_face_end 0x802b7f70, pass_env_cube_camera 0x8025e740, sead_persp_proj_inline_a 0x8025b910,
# f_8025d0c0 (pacibsp / autibsp / retab patched); one of the first six is the entry (random). Every other callee is a
# logging stub (libc_memcpy copies; f_802a2bf0 writes a fixed pattern; the vcalls return a random value, the listener
# writes random flags). The GOT entries the code reads are pointed at cells in the data region (image chunks), the
# face basis table and the projection globals are random. The stack is random below sp.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/env_cube_capture/emu.py <cases.bin> [n] [seed]
# File: u32 n, then per case: u32 chunk count, chunks (u64 address, u32 length, bytes), u64 data top, u32 kind,
# u64 params[6], u32 log length, log (u32 id, u32 value count, u64 values, u64 return), u32 run count, runs of the
# data region's changed bytes (u64 address, u32 length, bytes after).
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

IMG = 'work/re/oot/export/image.bin'
B = 0x80000000
img = bytearray(open(IMG, 'rb').read())
OWN = [(0x80288be0, 0x80288d10), (0x80288d10, 0x80288e50), (0x80288e50, 0x80289240), (0x80289240, 0x80289590),
       (0x802b7f70, 0x802b80d0), (0x8025e740, 0x8025eb40)]
for lo, hi in OWN + [(0x8025b910, 0x8025bcc0), (0x8025d0c0, 0x8025d260)]:
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w in (0xd503237f, 0xd50323ff): struct.pack_into('<I', img, a - B, 0xd503201f)
        if w == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)
def img64(a): return struct.unpack_from('<Q', img, a - B)[0]
DATA, DSIZE = 0x10000000, 0x80000
STUBS, STK, STOP = 0x30000000, 0x20000000, 0x20100000
SP = STK + 0x80000
XR = [getattr(sys.modules['unicorn.arm64_const'], 'UC_ARM64_REG_X%d' % i) for i in range(31)]
M32, M64 = 0xffffffff, (1 << 64) - 1
STATE_PATTERN = bytes((i * 37 + 11) & 0xff for i in range(0x74))
S_QUERY, S_LISTEN, S_ENDL, S_TVCALL, S_CAMUPD, S_BARRIER = (STUBS + 0x10 * k for k in range(1, 7))

uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff); uc.mem_write(B, bytes(img))
uc.mem_map(DATA, DSIZE); uc.mem_map(STUBS, 0x1000); uc.mem_map(STK, 0x100000); uc.mem_map(STOP, 0x1000)
uc.mem_write(STUBS, struct.pack('<I', 0xd65f03c0) * 0x400)
uc.mem_write(img64(0x84c9e7f0), b'\x01')     # the gate's static guard: done

def rx(i): return uc.reg_read(XR[i])
def rw(i): return uc.reg_read(XR[i]) & M32
def s0(): return uc.reg_read(UC_ARM64_REG_D0) & M32
def mem(a, n): return bytes(uc.mem_read(a, n))
def q(a): return struct.unpack('<Q', mem(a, 8))[0]
def w32(a): return struct.unpack('<I', mem(a, 4))[0]
def b2q(b):
    b = bytes(b) + b'\0' * (-len(b) % 8)
    return list(struct.unpack('<%dQ' % (len(b) // 8), b))

log, rng = [], None
def ret_to(v=None):
    if v is not None: uc.reg_write(XR[0], v)
    uc.reg_write(UC_ARM64_REG_PC, rx(30))
def L(i, vals, ret=0): log.append((i, [v & M64 for v in vals], ret & M64))

def h_memcpy(): uc.mem_write(rx(0), mem(rx(1), rx(2)))
def h_state(): uc.mem_write(rx(0), STATE_PATTERN)
def h_query():
    r = rng.choice(QRETS); L(1, [S_QUERY, rx(0), rx(1)], r); return r
def h_listen():
    p = q(rx(2) + 0x20); new = rng.choice([0, 1, 2, 3, 3, rng.getrandbits(32)])
    rec = mem(rx(2), 0x38)
    mgr, tgt, ko, ent = struct.unpack_from('<4Q', rec, 0); face, idx, ph = struct.unpack_from('<3I', rec, 0x28)
    L(6, [rx(0), S_LISTEN, mgr, tgt, ko, ent, w32(p), face, idx, ph], new); uc.mem_write(p, struct.pack('<I', new))
def h_key():
    a = bytearray(mem(rx(2), 0xdc)); a[0xac:0xb0] = b'\0' * 4; L(7, [rx(0)] + b2q(a))
def h_clear():
    L(5, [rx(0), rw(2), rw(3), rx(4), rw(5), rw(7), s0()] + b2q(mem(rx(6), 0x24)))
def h_ca():
    L(14, [rx(0), rx(2), rw(3), rw(4), rw(5), rw(6), rw(7), w32(uc.reg_read(UC_ARM64_REG_SP))])
STUB = {
    0x83c62370: h_memcpy, 0x802a2bf0: h_state,
    S_QUERY: h_query, S_LISTEN: h_listen, 0x8028a2a0: h_key, 0x80263b60: h_clear,
    0x8086e790: lambda: L(2, [rx(0)]), 0x808a9970: lambda: L(3, [rx(0), rw(1)]), 0x80295f30: lambda: L(4, [rx(0)]),
    S_ENDL: lambda: L(8, [rx(0), S_ENDL, q(rx(2)), w32(rx(2) + 8)]),
    0x802b80d0: lambda: L(9, [rx(0), rw(2)]), S_BARRIER: lambda: L(10, [rw(1)]),
    0x802737a0: lambda: L(11, [rx(0), rx(1)]), S_TVCALL: lambda: L(12, [rx(0), S_TVCALL, rx(1)]),
    0x8353fd20: lambda: L(13, [rx(0), rw(2)] + b2q(mem(rx(3), 0x34))), 0x8353c990: h_ca,
    0x8353ed30: lambda: L(15, [rx(0), rw(2)] + b2q(mem(rx(3), 0x10))),
    S_CAMUPD: lambda: L(16, [rx(0), S_CAMUPD, rx(1)]), 0x8025eb40: lambda: L(17, [rx(0), rw(2), rw(3)]),
    0x8353e930: lambda: L(18, [rx(0), rw(2), rw(3), rw(4)]), 0x802631a0: lambda: L(19, [rx(0), rw(2), rw(3)]),
    0x802a46e0: lambda: L(20, [rx(0), rx(2)]), 0x802a2fc0: lambda: L(21, b2q(mem(rx(0), 0x74))),
    0x802a1760: lambda: L(22, [rx(0)]), 0x831e2d10: lambda: L(23, [rx(0), rw(2)] + b2q(mem(rx(3), 0x40))),
    0x834c3b40: lambda: L(24, [rx(0), rw(2)] + b2q(mem(rx(3), 0x30))), 0x831e2b50: lambda: L(25, [rx(0), rw(2), s0()]),
    0x809f1180: lambda: L(26, [rx(0)]), 0x809f0a20: lambda: L(27, [rx(0)]),
    0x809f11e0: lambda: L(28, [rx(0), rw(2)] + b2q(mem(rx(3), 0x10))), 0x831f4600: lambda: L(29, [rx(0), rw(2), rx(3)]),
    0x83540a00: lambda: L(30, [rx(0), rw(2), rw(3)]), 0x80654cc0: lambda: L(31, [rx(0), rx(1)]),
    0x834c1070: lambda: L(32, [rx(0), rx(1)]), 0x80298a70: lambda: L(33, [rw(1), rx(2), rx(3)]),
    0x809f1170: lambda: L(34, [rx(0)]), 0x809f0900: lambda: L(35, [rx(0), rw(2), rw(3)]),
}
def on_stub(uc_, a, sz, ud):
    r = STUB[a]()
    ret_to(r)
for a in STUB: uc.hook_add(UC_HOOK_CODE, on_stub, begin=a, end=a)
seen = set()
def on_block(uc_, a, size, ud):
    for x in range(a, a + size, 4): seen.add(x)
for lo, hi in OWN: uc.hook_add(UC_HOOK_BLOCK, on_block, begin=lo, end=hi - 1)

class Mem:
    def __init__(self): self.chunks, self.top = [], DATA
    def alloc(self, n, align=16):
        self.top = (self.top + align - 1) & ~(align - 1); a = self.top; self.top += n
        assert self.top <= DATA + DSIZE
        return a
    def put(self, a, b):
        b = bytes(b); uc.mem_write(a, b); self.chunks.append((a, b))
    def new(self, b, align=16):
        a = self.alloc(len(b), align); self.put(a, b); return a
    def q(self, a, v): self.put(a, struct.pack('<Q', v & M64))
    def w(self, a, v): self.put(a, struct.pack('<I', v & M32))
    def h(self, a, v): self.put(a, struct.pack('<H', v & 0xffff))
    def b(self, a, v): self.put(a, bytes([v & 0xff]))

def fword():
    r = rng.random()
    if r < 0.04: return rng.choice([0x7fc00000, 0xffc00001, 0x7f800001, 0x7f800000, 0xff800000, 0, 0x80000000])
    if r < 0.08: return rng.getrandbits(32)
    return struct.unpack('<I', struct.pack('<f', rng.choice([rng.uniform(-10, 10), rng.uniform(0.01, 3000), rng.uniform(-1, 1), 1.0, 0.0, -0.75])))[0]
def floats(n): return b''.join(struct.pack('<I', fword()) for _ in range(n))
def maybe(p, v): return v if rng.random() < p else 0
def obj_vt(m, slot, fn, size=0x20):
    vt = bytearray(0x40); struct.pack_into('<Q', vt, slot, fn); vta = m.new(vt)
    o = bytearray(rng.randbytes(size)); struct.pack_into('<Q', o, 0, vta); return m.new(o)

QRETS = [0]
def world(m):
    global QRETS
    holder = m.new(rng.randbytes(0xe0))
    def cell(b): return m.new(b)
    def got(slot, var): m.q(slot, var)
    got(0x84cb4c38, cell(struct.pack('<i', rng.choice([0, 0, 1, 2, 3, 4, 5, 6, -1, rng.getrandbits(31)]))))
    got(0x84cb4c40, cell(floats(1))); got(0x84cb4c48, cell(floats(1)))
    gfx = m.alloc(0x9d0); m.w(gfx + 0x9cc, rng.getrandbits(32)); got(0x84ca2d60, cell(struct.pack('<Q', gfx)))
    got(0x84ca9c68, cell(struct.pack('<Q', rng.getrandbits(48))))
    ps = m.alloc(0x200); m.w(ps + 0x1fc, rng.getrandbits(32)); got(0x84ca9c30, cell(struct.pack('<Q', ps)))
    va = m.alloc(0xd30); got(0x84ca9c38, cell(struct.pack('<Q', va)))
    progs = []
    for _ in range(2):
        p = m.alloc(0x80); m.q(p + 0x70, cell(struct.pack('<i', rng.choice([-1, 0, 1, 5, rng.getrandbits(31)])))); progs.append(p)
    st = m.alloc(0x28); m.q(st + 0x10, progs[0]); m.q(st + 0x20, progs[rng.choice([0, 1, 1])])
    c3 = m.alloc(0x10); m.q(c3 + 8, st); c2 = m.alloc(0x3b8); m.q(c2 + 0x3b0, c3); c1 = m.alloc(0x18); m.q(c1 + 0x10, c2)
    got(0x84caa4a8, cell(struct.pack('<Q', c1)))
    ca = m.alloc(0x20); m.q(ca + 0x18, rng.getrandbits(48)); got(0x84ca2d50, cell(struct.pack('<Q', ca)))
    got(0x84ca5858, cell(struct.pack('<i', rng.choice([0, 1, 2, 3, -1, rng.getrandbits(31)]))))
    ld = m.alloc(0x48); m.q(ld + 0x40, rng.getrandbits(48)); m.q(0x84ea1ba8, ld)
    m.w(0x84e9f6b8, rng.choice([0, 1, 2, 3, rng.getrandbits(32)])); m.w(0x84d61fcc, fword()); m.w(0x84e9f6bc, fword())
    m.put(0x84ea18c0, floats(9 * 6))
    m.q(0x84d67fd8, S_BARRIER)
    qvt = m.new(struct.pack('<Q', S_QUERY))
    m.q(img64(0x84cb5840), qvt)
    QRETS = [0, m.new(rng.randbytes(0x50)), m.new(rng.randbytes(0x50))]
    return holder, qvt

def source(m):
    s = m.alloc(0x2d80)
    tex = m.alloc(0xc0); m.h(tex + 0x40, rng.choice([0, 1, 2, 64, rng.getrandbits(16)])); m.b(tex + 0x49, rng.getrandbits(8))
    m.b(tex + 0xb8, rng.choice([rng.getrandbits(8), rng.randint(0, 0x40)]))
    m.q(s + 0x10, tex); m.w(s + 0x130, rng.choice([0, 1, 2, rng.getrandbits(32)]))
    m.q(s + 0x180, maybe(0.6, rng.getrandbits(64))); m.q(s + 0x188, maybe(0.3, rng.getrandbits(64)))
    m.w(s + 0x2998, maybe(0.3, rng.getrandbits(32)))
    a = rng.choice([0, 1, rng.getrandbits(32)]); m.w(s + 0x29c0, a); m.w(s + 0x29c8, a if rng.random() < 0.7 else rng.getrandbits(32))
    m.b(s + 0x2d78, rng.getrandbits(8))
    for k in range(8):
        sl = s + 0x2af0 + 0x50 * k
        m.b(sl, rng.choice([1, 1, 1, 0, rng.getrandbits(8)]))
        if rng.random() < 0.85: lo = m.alloc(0x10); m.q(lo + 8, m.new(floats(3))); m.q(sl + 0x10, lo)
        if rng.random() < 0.4:
            d = m.alloc(0xf8); m.b(d + 0xf0, rng.getrandbits(8)); v = m.alloc(0x10); m.q(v + 8, d); m.q(sl + 0x20, v)
        m.put(sl + 0x28, floats(2)); m.q(sl + 0x30, rng.getrandbits(64)); m.put(sl + 0x40, floats(1))
        m.q(sl + 0x48, rng.choice([0, 0, 1, 1, 2, rng.getrandbits(64), rng.getrandbits(32) << 32]))
    return s

def entry(m, e):
    m.put(e, rng.randbytes(0x1c0))
    to = obj_vt(m, 0x28, S_TVCALL, 0x20)
    t = m.alloc(0x800)
    m.q(t + 0x108, maybe(0.5, rng.getrandbits(48))); m.q(t + 0x1f8, maybe(0.5, rng.getrandbits(48)))
    m.q(t + 0x2c0, maybe(0.5, rng.getrandbits(48))); m.put(t + 0x2c8, rng.randbytes(0x20)); m.put(t + 0x3c0, floats(2))
    m.b(t + 0x7a8, rng.getrandbits(8))
    m.q(to + 0x10, t); m.q(e + 0x150, to)
    m.q(e + 0x160, source(m) if rng.random() < 0.9 else 0)
    m.w(e + 0x168, rng.randint(0, 7)); m.q(e + 0x170, maybe(0.5, rng.getrandbits(48)))
    m.put(e + 0x178, floats(5))
    f = rng.choice([0, 0, 1, 2, 3, 4, 5, 6, rng.randint(0, 40)])
    m.w(e + 0x18c, f); m.w(e + 0x190, rng.choice([f, f, (f + 1) & M32, rng.getrandbits(32)]))
    m.b(e + 0x198, rng.getrandbits(8)); m.w(e + 0x19c, rng.choice([0, 1, -1, rng.getrandbits(32)]))
    m.b(e + 0x1a0, rng.choice([0, 1, 1, rng.getrandbits(8)]))
    p = m.alloc(0x480)
    m.q(p + 0x460, obj_vt(m, 0, S_ENDL) if rng.random() < 0.5 else 0)
    m.w(p + 0x470, rng.getrandbits(32)); m.b(p + 0x472, rng.getrandbits(8)); m.b(p + 0x473, rng.getrandbits(8)); m.w(p + 0x2dc, rng.getrandbits(32))
    m.q(e + 0x1a8, p)
    b8 = rng.choice([0, 0, 1, 3, 5, 6, 7, -1, rng.randint(-128, 127)]); b9 = rng.choice([b8 + 1, 6, 6, 7, 3, b8, rng.randint(-128, 127)])
    m.b(e + 0x1b8, b8); m.b(e + 0x1b9, max(-128, min(127, b9)))
    m.w(e + 0x140, rng.choice([0, 1, 2, 3, 4, 5, 6, rng.getrandbits(32)]))
    vt = bytearray(0x40); struct.pack_into('<Q', vt, 0x20, S_CAMUPD); m.q(e + 0xc0, m.new(vt))   # the camera inline at E+0xc0

def manager(m):
    g = m.alloc(0x12b8)
    m.put(g, rng.randbytes(0x40))
    m.h(g + 8, rng.getrandbits(16) | (4 if rng.random() < 0.9 else 0)); m.b(g + 0xb, rng.choice([1, 0, rng.getrandbits(8)]))
    m.w(g + 0x248, rng.choice([0, 1, 2, 5, 12, 36, rng.getrandbits(32)]))
    m.q(g + 0x250, m.new(rng.randbytes(36 * 0xc0)))
    cams = m.alloc(21 * 0x480)
    for k in range(21): m.put(cams + 0x480 * k, floats(12)); m.put(cams + 0x480 * k + 0x1a8, floats(16))
    m.q(g + 0x270, cams)
    m.w(g + 0xcb8, rng.getrandbits(32))
    n = rng.choice([0, 1, 1, 2, 3])
    es = m.alloc(0x1c0 * max(n, 1))
    for k in range(n): entry(m, es + 0x1c0 * k)
    m.w(g + 0xee8, n); m.q(g + 0xef0, es)
    m.q(g + 0x1140, obj_vt(m, 0, S_LISTEN) if rng.random() < 0.8 else 0)
    m.w(g + 0x12a8, rng.choice([0, 1, 4, 20, rng.getrandbits(32)])); m.q(g + 0x12b0, rng.getrandbits(48))
    return g, es, n

def main():
    global rng
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 4000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out.write(struct.pack('<I', n))
    prev_top = DATA + DSIZE
    for c in range(n):
        uc.mem_write(DATA, b'\0' * (prev_top - DATA))
        uc.mem_write(SP - 0x4000, rng.randbytes(0x4000))
        m = Mem()
        holder, qvt = world(m)
        kind = rng.choice([0, 1, 1, 2, 2, 3, 4, 5])
        g, es, ne = manager(m)
        params = [0] * 6
        regs = {}
        if kind == 0:
            v = m.alloc(0x5600); o = m.alloc(0x200)
            m.h(v + 0x54dc, rng.getrandbits(16) | (4 if rng.random() < 0.9 else 0)); m.b(v + 8, rng.getrandbits(8)); m.q(v + 0x5f0, o)
            m.h(o + 0x8a, rng.choice([0, 2, 0x21, 0x23, 0x22, rng.getrandbits(16)]))
            q2 = m.alloc(0x20); m.q(q2 + 8, qvt); m.q(o + 0x1f0, maybe(0.6, q2))
            q3 = m.new(struct.pack('<Q', qvt)); m.q(o + 0x78, maybe(0.6, q3))
            s = m.alloc(0x200); m.q(s + 0x1f0, maybe(0.9, g)); so = m.alloc(0x548); m.b(so + 0x540, rng.choice([1, 1, 0, 2])); m.q(s + 8, so)
            params[:2] = [s, v]; regs = {0: s, 1: holder, 2: v}; ent = 0x80288be0
        elif kind == 1:
            a3 = rng.choice(QRETS); params[:2] = [g, a3]; regs = {0: g, 1: holder, 2: rng.getrandbits(8), 3: a3}; ent = 0x80288d10
        else:
            e = es if ne else m.alloc(0x1c0)
            if not ne: entry(m, e)
            if q(e + 0x160) == 0: m.q(e + 0x160, source(m))   # (capture skips entries without a source; the callees assume one)
            if kind == 2:
                i, f = rng.choice([0, 1, 3, 9, 20, rng.randint(0, 20)]), rng.randint(0, 5)
                params[:4] = [g, e, i, f]; regs = {0: g, 1: holder, 2: e, 3: i, 4: f}; ent = 0x80288e50
            elif kind == 3:
                params[0] = e; regs = {0: e, 1: holder}; ent = 0x802b7f70
            elif kind == 4:
                a2 = rng.choice([0, 1, rng.getrandbits(32)]); params[:2] = [e, a2]; regs = {0: e, 1: holder, 2: a2}; ent = 0x8025e740
            else:
                src = source(m); mp = m.new(floats(16)); vp = m.new(floats(12))
                cp = m.new(struct.pack('<i', rng.choice([-1, 0, 1, rng.getrandbits(31)])))
                r = fword(); params[:5] = [r, src, mp, vp, cp]
                regs = {0: src, 1: holder, 2: mp, 3: vp, 4: cp}; ent = 0x80289240
                uc.reg_write(UC_ARM64_REG_D0, r)
        before = mem(DATA, m.top - DATA)
        del log[:]
        for k in range(31): uc.reg_write(XR[k], 0)
        for k, v in regs.items(): uc.reg_write(XR[k], v)
        uc.reg_write(UC_ARM64_REG_SP, SP); uc.reg_write(UC_ARM64_REG_X30, STOP)
        try:
            uc.emu_start(ent, STOP, count=2000000)
        except UcError as ex:
            print('case %d kind %d: %s pc %x lr %x last %s regs %s' % (c, kind, ex, uc.reg_read(UC_ARM64_REG_PC), rx(30), log[-1:], ' '.join('x%d=%x' % (k, rx(k)) for k in range(29))), file=sys.stderr)
            raise
        after = mem(DATA, m.top - DATA)
        runs, k = [], 0
        while k < len(after):
            if after[k] != before[k]:
                j = k
                while j < len(after) and after[j] != before[j]: j += 1
                runs.append((DATA + k, after[k:j])); k = j
            else: k += 1
        out.write(struct.pack('<I', len(m.chunks)))
        for a, b in m.chunks: out.write(struct.pack('<QI', a, len(b)) + b)
        out.write(struct.pack('<QI', m.top, kind) + struct.pack('<6Q', *[p & M64 for p in params]))
        out.write(struct.pack('<I', len(log)))
        for i, vals, r in log: out.write(struct.pack('<II', i, len(vals)) + struct.pack('<%dQ' % len(vals), *vals) + struct.pack('<Q', r))
        out.write(struct.pack('<I', len(runs)))
        for a, b in runs: out.write(struct.pack('<QI', a, len(b)) + b)
        prev_top = m.top
    out.close()
    allx = [a for lo, hi in OWN for a in range(lo, hi, 4)]
    miss = [a for a in allx if a not in seen]
    print('coverage: %d / %d' % (len(allx) - len(miss), len(allx)), file=sys.stderr)
    rs, st, pv = [], None, None
    for a in miss:
        if st is None: st = pv = a
        elif a == pv + 4: pv = a
        else: rs.append((st, pv)); st = pv = a
    if st is not None: rs.append((st, pv))
    print('unreached: ' + ' '.join('%x..%x' % r if r[0] != r[1] else '%x' % r[0] for r in rs), file=sys.stderr)

main()
