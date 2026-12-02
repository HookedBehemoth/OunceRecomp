# Runs ubo_view_env_blocks_create 0x80c5b2b0 with ubo_object_init 0x80c5f080 under unicorn. The heap's virtual calls (a
# bump allocator over the arena's last part; some calls fail), ubo_object_pool_alloc and ubo_model_scene_view_write are
# stubs that log.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/view_blocks_create/emu.py <cases.bin> [n] [seed]
import sys, struct
sys.path.insert(0, 'hr/port/tests')
from arena import *

emu = Emu(((0x80c5b2b0, 0x80c5c448), (0x80c5f080, 0x80c5f1d8)))
G = lambda a: struct.unpack_from('<Q', emu.img, a - B)[0]
st = {}
def bump(n):
    a = (st['top'] + 15) & ~15; st['top'] = a + n; assert st['top'] <= st['end']; return a
def alloc():
    k = st['n']; st['n'] += 1
    a = 0 if k in st['fail'] else bump(emu.x(1))
    emu.log(1, emu.x(0), emu.x(1), emu.x(2) & 0xffffffff, a); return a
def pool():
    b, copies, n = emu.x(0), emu.x(2) & 0xffffffff, emu.x(3) & 0xffffffff
    size = (emu.u32(b + 0x40) + 0xff & ~0xff) * copies * n; a = bump(size)
    emu.log(2, b, emu.x(1), copies, n, a, st['block'], st['pool'])
    emu.put(b + 0x18, 'QQ', a, a - DATA); emu.put(b + 0x30, 'QQ', st['pool'], st['block']); emu.put(b + 0x48, 'HB', n, copies)
V = emu.vtable
S_ALLOC = emu.stub(alloc)
emu.on(0x805215b0, pool); emu.on(0x83c61cf0, lambda: 0)
emu.on(0x80364ee0, lambda: emu.log(3, emu.x(0), emu.x(1) & 0xffffffff))

def case(rng, out):
    emu.begin(rng); st.update(n=0)
    heap, cur = (emu.new(q(emu.vtable(v30=S_ALLOC))) for _ in range(2))
    emu.put(G(0x84c9dff0), 'Q', emu.new(q(0, cur))); emu.put(0x84e9f668, 'Q', emu.alloc(0x100)); emu.put(G(0x84cb4890), 'Q', emu.alloc(0x100))
    inner = emu.rnd(0x118); struct.pack_into('<Q', inner, 0x100, DATA); struct.pack_into('<I', inner, 0x108, rng.choice([0, 4, 0xfffffff])); inner = emu.new(inner)
    st['block'] = emu.new(q(0, 0, inner)); st['pool'] = rng.choice([0, inner])
    # the shared layout: 13 members or more
    size = 0; members = b''
    for _ in range(rng.choice([13, 16])):
        n = rng.choice([4, 16]); members += struct.pack('<IIHH', 1, size, n, 8); size += 4 * n
    layout = emu.new(struct.pack('<QHH', emu.new(members), 16, 16))
    ids = [rng.randrange(60) for _ in range(rng.choice([0, 1, 5, 16]))]
    g = emu.rnd(0x3b0); struct.pack_into('<Q', g, 0x18, layout); struct.pack_into('<I', g, 0x48, size + rng.choice([0, 2, 4, 6]))
    struct.pack_into('<IIQi', g, 0x380, len(ids), 0, emu.new(struct.pack('<%di' % len(ids), *ids) or b'\0'), rng.randrange(4)); struct.pack_into('<i', g, 0x3a0, rng.randrange(4))
    emu.put(G(0x84cb5a08), 'Q', emu.new(g))
    sys_ids = [rng.randrange(70) for _ in range(44)]; sysid = emu.new(struct.pack('<44i', *sys_ids)); emu.put(0x84ea285c, '44i', *sys_ids)
    d = emu.rnd(0x9a8); d = emu.new(d); emu.put(G(0x84ca2d60), 'Q', d)
    zero = rng.randrange(2); emu.put(G(0x84ca5858), 'B', zero)
    env, cams, tabs, copies = rng.randrange(-1, 4), rng.randrange(-1, 4), rng.randrange(0, 4), rng.choice([1, 2, 2, 3, 0])
    setup = emu.new(struct.pack('<iiiiQ', env, cams, tabs, copies, rng.choice([0, 0, 16, 0x50, rng.getrandbits(30) << 32 | 64])))
    view = emu.rnd(0x5548)
    # an older array each, used when there is no new one
    uvt = G(0x84cb56f0) + 0x10
    old = rng.randrange(3); a = bytearray(emu.rnd(0xc8 * 2))
    for i in range(2): struct.pack_into('<Q', a, 0xc8 * i, uvt)
    struct.pack_into('<IIQ', view, 0x590, old, 0, emu.new(a))
    oldc = rng.randrange(3); a = bytearray(emu.rnd(0x480 * 2))
    for i in range(2): struct.pack_into('<Q', a, 0x480 * i + 0x3e0, uvt)
    struct.pack_into('<IIQ', view, 0x10, oldc, 0, emu.new(a))
    oldt = rng.randrange(3); a = bytearray(emu.rnd(0x18 * 2))
    for i in range(2): struct.pack_into('<IIQ', a, 0x18 * i, i, 0, emu.alloc(0x10))
    struct.pack_into('<IIQ', view, 0x448, oldt, 0, emu.new(a))
    view = emu.new(view)
    arena = emu.alloc(0x8000); emu.uc.mem_write(arena, rng.randbytes(0x8000)); st['top'], st['end'] = arena, arena + 0x8000
    # (the words' allocation is the only one that must not fail)
    st['fail'] = set()
    if rng.random() < .4:
        kind = rng.randrange(3)
        if kind == 0 and env > 0: st['fail'] = {0}
        elif kind == 1: st["fail"] = set() if cams <= 0 else {(env > 0) + 2 * (env > 0 or old > 0)}
        else: st['fail'] = {k for k in [(env > 0) + 2 * (env > 0 or old > 0) + (cams > 0) + 1 + rng.randrange(4)] if tabs > 0}
    emu.run(out, 0, 0x80c5b2b0, (view, setup, rng.choice([0, heap]), cur, d, emu.u64(G(0x84cb5a08)), sysid, zero))
main(case, emu.report)
