# Runs the engine's Vfx3 bind helpers under unicorn on random / edge inputs and writes the cases with the engine's
# results and NVN call logs for host.cpp:
#   0 vfx_ring_buffer_flush 0x812bcd00 / its thunk 0x812bcfd0 (gfx_buffer_flush_cached 0x800a9510)
#   1 vfx_ring_buffer_bind_uniform 0x812bcd10 (vfx_emitter_ubo_write 0x8002d440)   2 the storage bind 0x812bcd60
#   3 vfx_emitter_buffer_bind_uniform 0x812bcec0       4 gfx_bind_polygon_state 0x812bd8e0
#   5 gfx_bind_program 0x812bd9d0                      6 gfx_bind_storage 0x812be080
#   7 gfx_bind_blend_state 0x800381e0                  8 vfx_gsys_blend_override 0x80038110 (f_81252430 from the image)
#   9 draw_texture_handle 0x80104de0                   10 vbuf_dynamic_map 0x80105e80 (gfx_buffer_map 0x800a8df0)
#   11 gfx_bind_depth_state 0x80105ec0                 12 gfx_bind_vertex_buffer 0x802a0330
#   13 gfx_bind_vertex_state 0x802a0390               14 nvn_shader_stage_from_g3d 0x812c3480 (stages 0..8)
#   15 nvn_stage_bits_from_g3d 0x812c3490
# The image's code runs with pacibsp / retab / autibsp patched to nop / ret / nop. Every NVN entry point is reached
# through its proc slot (the GOT word's target, or the slot itself for the three raster switches and
# GetTextureHandle), which holds a logging stub: the stub logs the call's arguments (x for pointers / 64-bit values,
# the low word for 32-bit ones, the float bits of s0..s2) and returns the next value of the case's return script.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/vfx_bind/emu.py <cases.bin> [n per kind] [seed]
# Case: u32 kind, u32 chunk count, chunks (u64 address, u32 length, bytes) of the data region DATA (zero elsewhere),
# u64 params[8], u32 return count, u64 returns, u64 result, u32 log length, log. Log entry: u32 id, u32 value count,
# u64 values.
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

IMG = 'work/re/oot/export/image.bin'
B = 0x80000000
img = bytearray(open(IMG, 'rb').read())
for lo, hi in ((0x812bcce0, 0x812be100), (0x8002d440, 0x8002d4b4), (0x80038110, 0x80038298), (0x80104de0, 0x80104e60),
               (0x80105e80, 0x80105fa0), (0x802a0330, 0x802a03ec), (0x81252430, 0x81252460)):
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w in (0xd503237f, 0xd50323ff): struct.pack_into('<I', img, a - B, 0xd503201f)   # pacibsp / autibsp
        if w == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)                  # retab -> ret
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
DATA, DSIZE = 0x10000000, 0x40000           # host.cpp maps the same addresses
STUBS = 0x30000000                          # stub k at STUBS + 16k (a ret); its log id is k
STK, STOP = 0x20000000, 0x20100000
uc.mem_map(DATA, DSIZE)
uc.mem_map(STUBS, 0x10000)
uc.mem_write(STUBS, struct.pack('<I', 0xd65f03c0) * 0x4000)
uc.mem_map(STK, 0x100000)
uc.mem_map(STOP, 0x1000)
SP = STK + 0x80000
G_GSYS = 0x84e41668                         # [g_84e41668]: the gsys object

def stub(k): return STUBS + 16 * k
def img64(a): return struct.unpack_from('<Q', img, a - B)[0]

# NVN procs: id -> (name, slot, argument forms); the slot is [GOT] unless marked direct
NVN = [
    ('BindProgram', 0x84cad9c8, 'xxw'), ('BindUniformBuffer', 0x84cadb38, 'xwwxx'),
    ('BindStorageBuffer', 0x84cadb40, 'xwwxx'), ('BindBlendState', 0x84cad970, 'xx'),
    ('BindChannelMaskState', 0x84cad1c0, 'xx'), ('BindColorState', 0x84cad978, 'xx'),
    ('SetBlendColor', 0x84cad980, 'xx'), ('BindDepthStencilState', 0x84cad988, 'xx'),
    ('SetStencilValueMask', 0x84cad990, 'xww'), ('SetStencilMask', 0x84cad998, 'xww'),
    ('SetStencilRef', 0x84cad9a0, 'xww'), ('SetDepthBounds', 0x84cad9a8, 'xwss'),
    ('BindPolygonState', 0x84cad1e8, 'xx'), ('SetPolygonOffsetClamp', 0x84cad1f0, 'xsss'),
    ('BindMultisampleState', 0x84cad950, 'xx'), ('SetSampleMask', 0x84cad958, 'xw'),
    ('SetDepthClamp', -0x84d67ed8, 'xw'), ('SetRasterizerDiscard', -0x84d67ed0, 'xw'),
    ('SetConservativeRasterEnable', -0x84d67ee0, 'xw'), ('GetTextureHandle', -0x84d66f50, 'xww'),
    ('BindTexture', 0x84cadb50, 'xwwx'), ('BindVertexAttribState', 0x84cad9b0, 'xwx'),
    ('BindVertexStreamState', 0x84cad9b8, 'xwx'), ('BindVertexBuffer', 0x84cad9d8, 'xwxx'),
    ('BufferMap', 0x84cad830, 'x'), ('BufferFlushMappedRange', 0x84cad838, 'xxx'),
]
ID_BASE = 0x700
for i, (name, slot, forms) in enumerate(NVN):
    pfn = -slot if slot < 0 else img64(slot)
    uc.mem_write(pfn, struct.pack('<Q', stub(ID_BASE + i)))

SPECIAL = [0x7fc00000, 0xffc00000, 0x7f800001, 0x7f800000, 0xff800000, 0, 0x80000000, 1, 0x80000001, 0x007fffff,
           0x3f800000, 0xbf800000]
def rf(rng):
    r = rng.random()
    if r < 0.1: return rng.choice(SPECIAL)
    return struct.unpack('<I', struct.pack('<f', rng.uniform(-100, 100)))[0]

class Mem:
    """The data region: a bump allocator; every chunk goes to unicorn and into the case."""
    def __init__(self):
        self.chunks, self.top = [], DATA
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
    def rand(self, rng, n):
        return self.new(bytes(rng.getrandbits(8) for _ in range(n)))

class Case:
    rng = None
    rets, log = [], []

XR = [getattr(sys.modules['unicorn.arm64_const'], 'UC_ARM64_REG_X%d' % i) for i in range(8)]
SR = [getattr(sys.modules['unicorn.arm64_const'], 'UC_ARM64_REG_S%d' % i) for i in range(3)]

def on_stub(k):
    name, slot, forms = NVN[k - ID_BASE]
    vals, xi, si = [], 0, 0
    for f in forms:
        if f == 's':
            vals.append(uc.reg_read(SR[si]) & 0xffffffff)
            si += 1
        else:
            v = uc.reg_read(XR[xi])
            vals.append(v & 0xffffffff if f == 'w' else v)
            xi += 1
    Case.log.append((k, vals))
    rng = Case.rng
    v = rng.choice([0, rng.getrandbits(64), rng.getrandbits(64), DATA + 0x1000]) if name == 'BufferMap' else \
        rng.getrandbits(64)
    Case.rets.append(v)
    uc.reg_write(UC_ARM64_REG_X0, v)

def hooks():
    def on_stubs(uc, a, sz, ud):
        on_stub((a - STUBS) // 16)
        uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
    uc.hook_add(UC_HOOK_CODE, on_stubs, begin=STUBS, end=STUBS + 0xffff)

def run(pc, regs, fregs=()):
    for i in range(8): uc.reg_write(XR[i], rng_garbage())
    for i, v in enumerate(regs): uc.reg_write(XR[i], v)
    for i in range(3): uc.reg_write(SR[i], Case.rng.getrandbits(32))
    uc.reg_write(UC_ARM64_REG_SP, SP)
    uc.mem_write(SP - 0x4000, bytes([0xa5]) * 0x4000)
    uc.reg_write(UC_ARM64_REG_X30, STOP)
    uc.ctl_flush_tb()
    uc.emu_start(pc, STOP, count=100000)
    assert uc.reg_read(UC_ARM64_REG_PC) == STOP, hex(uc.reg_read(UC_ARM64_REG_PC))
    return uc.reg_read(UC_ARM64_REG_X0)

def rng_garbage(): return Case.rng.getrandbits(64)

def w32s(rng, v):
    """A 32-bit argument with garbage in the upper half of the register"""
    return (v & 0xffffffff) | (rng.getrandbits(32) << 32 if rng.random() < 0.5 else 0)

# ---- the objects ----

def cmd8(m, rng):
    """The command buffer holder (gfx + 8): +0x08 the device holder ([[cmd+8]] = the device), +0xd0 the NVN cmd"""
    c = bytearray(rng.getrandbits(8) for _ in range(0xe0))
    struct.pack_into('<Q', c, 8, m.rand(rng, 8))
    return m.new(c)

def slot(rng): return rng.choice([0, 1, 2, 13, 14, 15, 0x7f, -1, 0x7fffffff, -0x80000000, rng.getrandbits(32)])
def stage(rng): return rng.choice([0, 4, 0, 4, 1, 2, 3, 5, 6, 7, 8])
def copy(rng): return rng.choice([0, 1, 2, 3, -1, -2, 0x7fffffff, -0x80000000, rng.getrandbits(32)])

def ring_buffer(m, rng):
    b = bytearray(rng.getrandbits(8) for _ in range(0x90))
    b[0x21] = rng.getrandbits(8)
    if rng.random() < 0.3: struct.pack_into('<Q', b, 8, rng.choice([0, 0x100, 0x210, 0x8000000000000000]))
    return m.new(b)

# ---- the kinds (each returns params, result) ----

def k_flush(rng, m):
    buf = ring_buffer(m, rng)
    pc = rng.choice([0x812bcd00, 0x812bcfd0])
    run(pc, [buf])
    return [buf, pc], 0

def k_ring(pc):
    def f(rng, m):
        buf, c = ring_buffer(m, rng), cmd8(m, rng)
        s, st, cp = slot(rng), stage(rng), copy(rng)
        run(pc, [buf, c, w32s(rng, s), w32s(rng, st), w32s(rng, cp)])
        return [buf, c, s & 0xffffffff, st, cp & 0xffffffff], 0
    return f

def k_polygon(rng, m):
    c = cmd8(m, rng)
    o = bytearray(rng.getrandbits(8) for _ in range(0x30))
    for off in (0x20, 0x24, 0x28): struct.pack_into('<I', o, off, rf(rng))
    s = m.new(o)
    run(0x812bd8e0, [c, s])
    return [c, s], 0

def k_program(rng, m):
    c = cmd8(m, rng)
    sh = 0 if rng.random() < 0.2 else m.rand(rng, 0x10)
    bits = rng.choice([0, 1, 0x10, 0x11, 0x1ff, rng.getrandbits(32), rng.getrandbits(9)])
    run(0x812bd9d0, [c, sh, w32s(rng, bits)])
    return [c, sh, bits], 0

def k_storage(rng, m):
    c, rg = cmd8(m, rng), m.rand(rng, 16)
    s, st, size = slot(rng), stage(rng), rng.getrandbits(64)
    run(0x812be080, [c, w32s(rng, s), w32s(rng, st), rg, size])
    return [c, s & 0xffffffff, st, rg, size], 0

def blend_object(m, rng, a=None):
    o = bytearray(rng.getrandbits(8) for _ in range(0x28))
    o[0x25] = rng.choice([0, 1, 2, 8, rng.getrandbits(8)])
    struct.pack_into('<Q', o, 0, m.rand(rng, 8))       # the blend states (their addresses are what is logged)
    if a is None: return m.new(o)
    m.put(a, o)
    return a

def k_blend(rng, m):
    c, s = cmd8(m, rng), blend_object(m, rng)
    run(0x800381e0, [c, s])
    return [c, s], 0

def k_gsys(rng, m):
    g = m.alloc(0xef90)
    for off in (0xef18, 0xef40, 0xef68): blend_object(m, rng, g + off)
    uc.mem_write(G_GSYS, struct.pack('<Q', g))
    vt = bytearray(0x300)
    struct.pack_into('<Q', vt, 0x2e0, 0x81252430)
    r = bytearray(rng.getrandbits(8) for _ in range(0x40))
    struct.pack_into('<Q', r, 0, m.new(vt))
    r = m.new(r)
    gfx = cmd8(m, rng) - 8                             # [CB+0xb0]: the context; its + 8 is the cmd
    grp = m.new(struct.pack('<Q', rng.choice([0, 0, 1, rng.getrandbits(64)])))
    cb = bytearray(rng.getrandbits(8) for _ in range(0xf8))
    struct.pack_into('<Q', cb, 0xb0, gfx)
    struct.pack_into('<Q', cb, 0xe0, grp)
    args = bytearray(rng.getrandbits(8) for _ in range(0x90))
    struct.pack_into('<Q', args, 0x48, m.new(cb))
    a = m.new(args)
    bit = rng.choice([1 << rng.randint(0, 63), 1 << rng.choice([3, 5, 8, 22, 23, 31]), 1 << 5, rng.getrandbits(64),
                      0])
    run(0x80038110, [rng.getrandbits(64), rng.getrandbits(64), r, rng.getrandbits(32), bit, a])
    return [r, bit, a, g], 0

def k_texture(rng, m):
    c, t, s = cmd8(m, rng), m.rand(rng, 8), m.rand(rng, 8)
    sl, st = slot(rng), stage(rng)
    run(0x80104de0, [c, w32s(rng, sl), w32s(rng, st), t, s])
    return [c, sl & 0xffffffff, st, t, s], 0

def k_map(rng, m):
    buf, cp = ring_buffer(m, rng), copy(rng)
    res = run(0x80105e80, [buf, w32s(rng, cp)])
    return [buf, cp & 0xffffffff], res

def k_depth(rng, m):
    c, s = cmd8(m, rng), m.rand(rng, 0x1c)
    run(0x80105ec0, [c, s])
    return [c, s], 0

def k_vbuf(rng, m):
    c, rg = cmd8(m, rng), m.rand(rng, 16)
    i, size = slot(rng), rng.getrandbits(64)
    run(0x802a0330, [c, w32s(rng, i), rg, rng.getrandbits(64), size])
    return [c, i & 0xffffffff, rg, size], 0

def k_vstate(rng, m):
    c, s = cmd8(m, rng), m.rand(rng, 0x20)
    run(0x802a0390, [c, s])
    return [c, s], 0

def k_stage(rng, m):
    st = rng.randint(0, 8)
    res = run(0x812c3480, [w32s(rng, st)])
    return [st], res & 0xffffffff

def k_bits(rng, m):
    b = rng.choice([rng.getrandbits(32), rng.getrandbits(9), rng.getrandbits(12), 1 << rng.randint(0, 31)])
    res = run(0x812c3490, [w32s(rng, b)])
    return [b], res & 0xffffffff

KINDS = [k_flush, k_ring(0x812bcd10), k_ring(0x812bcd60), k_ring(0x812bcec0), k_polygon, k_program, k_storage, k_blend,
         k_gsys, k_texture, k_map, k_depth, k_vbuf, k_vstate, k_stage, k_bits]

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 5000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    Case.rng = rng
    hooks()
    zero = bytes(DSIZE)
    out.write(struct.pack('<II', len(KINDS), n))
    for kind, fn in enumerate(KINDS):
        for i in range(n):
            uc.mem_write(DATA, zero)
            uc.mem_write(G_GSYS, bytes(8))
            m = Mem()
            Case.rets, Case.log = [], []
            params, res = fn(rng, m)
            out.write(struct.pack('<II', kind, len(m.chunks)))
            for a, b in m.chunks: out.write(struct.pack('<QI', a, len(b))); out.write(b)
            out.write(struct.pack('<8Q', *(params + [0] * (8 - len(params)))))
            out.write(struct.pack('<I', len(Case.rets)) + b''.join(struct.pack('<Q', v) for v in Case.rets))
            out.write(struct.pack('<Q', res))
            lg = b''
            for k, vals in Case.log:
                lg += struct.pack('<II', k, len(vals)) + b''.join(struct.pack('<Q', v) for v in vals)
            out.write(struct.pack('<I', len(lg)) + lg)
    out.close()

main()
