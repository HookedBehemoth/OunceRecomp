# Runs two engine functions under unicorn (kinds): 0 the local depth shadow's light allocation 0x80dee3a0, 1 the lookup of
# an environment object's name 0x80277050. Their virtual calls and the mutex are stubs that log.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/env_object_light/emu.py <cases.bin> [n] [seed]
import sys, struct
sys.path.insert(0, 'hr/port/tests')
from arena import *

emu = Emu(((0x80dee3a0, 0x80dee554), (0x80277050, 0x802771dc)))
G = lambda a: struct.unpack_from('<Q', emu.img, a - B)[0]
st = {}
def setup():
    s, a = emu.x(0), emu.x(1)
    emu.log(1, s, *[emu.u64(a + 8 * i) for i in range(4)], st['flags'])
    emu.put(s + 0x18, 'B', st['flags'])
emu.on(0x83c62460, lambda: emu.log(2, emu.x(0))); emu.on(0x83c62470, lambda: emu.log(3, emu.x(0)))
emu.on(0x83c61ca0, lambda: 1); emu.on(0x83c61cb0, lambda: None)
def cast(): emu.log(4, emu.x(0), st['cast']); return st['cast']
def count(): emu.log(5, emu.x(0), st['count']); return st['count']
def name(): emu.log(6, emu.x(0), emu.x(1) & 0xffffffff, st['names'][emu.x(1) & 0xffffffff]); return st['names'][emu.x(1) & 0xffffffff]
V_SETUP, V_CAST, V_COUNT, V_NAME = (emu.stub(f) for f in (setup, cast, count, name))
V_TOLD = emu.stub(lambda: emu.log(7, emu.x(0), emu.x(1), emu.u32(emu.x(1) + 0x48)))

def light(rng, out):
    emu.begin(rng)
    n = rng.choice([1, 2, 5]); slotvt, objvt = emu.vtable(v10=V_SETUP), emu.vtable(v58=V_CAST)
    set_ = emu.rnd(0x2d8); st.update(flags=rng.choice([0, 2, 0x80, 1]))
    types = rng.choice([1, 2, 4]); typ = rng.choice([0, 1, 3, -1])
    r = [(rng.randrange(3), rng.choice([1, 2, 4, 6])) for _ in range(types)]
    objs = []
    for _ in range(9):
        o = emu.rnd(0x68); struct.pack_into('<Q', o, 0, objvt); objs.append(emu.new(o))
    cast_ = emu.rnd(0x68); cast_[0x60] = rng.choice([0, 0, 1, 2, 3]); setp = emu.alloc(0x2d8); struct.pack_into('<Q', cast_, 0x40, setp)
    st['cast'] = emu.new(cast_)
    struct.pack_into('<I', set_, 0x18, types); struct.pack_into('<Q', set_, 0x20, emu.new(b''.join(struct.pack('<HH', *x) for x in r)))
    struct.pack_into('<Q', set_, 0x30, emu.new(q(*objs))); emu.uc.mem_write(setp, bytes(set_))
    cnt = r[typ if 0 <= typ < types else 0][1]
    slots = []
    for _ in range(n):
        s = emu.rnd(0x20); struct.pack_into('<Q', s, 0, slotvt); struct.pack_into('<i', s, 8, rng.randrange(cnt)); slots.append(emu.new(s))
    m = emu.rnd(0xac0); cap = rng.choice([0, 1, 4])
    struct.pack_into('<Q', m, 0xa60, setp)
    struct.pack_into('<i', m, 0xa98, rng.choice([0, -1, n, n, n])); struct.pack_into('<Q', m, 0xaa0, emu.new(q(*[0 if rng.random() < .1 else s for s in slots])))
    struct.pack_into('<ii', m, 0xaa8, rng.randrange(3), cap); struct.pack_into('<Q', m, 0xab0, emu.alloc(0x30))
    m = emu.new(m); emu.put(G(0x84ca9d78), 'Q', DATA + 8); emu.put(G(0x84ca9d60), 'B', rng.randrange(2)); emu.put(DATA + 8, 'h', typ)
    emu.run(out, 0, 0x80dee3a0, (m, rng.getrandbits(40), rng.getrandbits(32), rng.getrandbits(31), rng.getrandbits(40)))

def lookup(rng, out):
    emu.begin(rng)
    alpha = b'ab'
    word = lambda: bytes(rng.choice(alpha) for _ in range(rng.choice([1, 2, 3, 7])))
    size = rng.choice([4, 8]); mine = word()[:size] if rng.random() < .85 else b''
    buf = bytearray(emu.rnd(size)); buf[:len(mine)] = mine
    if len(mine) < size: buf[len(mine)] = 0
    b = G(0x84c9dad0) if rng.random() < .03 else emu.new(buf)
    n = rng.choice([-1, 0, 1, 3, 6]); st['count'] = n
    st['names'] = []
    for _ in range(max(n, 0)):
        s = b if rng.random() < .05 and b < B else emu.new((bytes(buf[:size - 1]).split(b'\0')[0] if rng.random() < .2 else word()) + b'\0')
        st['names'].append(emu.new(q(s)))
    o = emu.rnd(0x70); struct.pack_into('<Q', o, 0, emu.vtable(v90=V_NAME, v98=V_COUNT)); struct.pack_into('<Qi', o, 0x18, b, 1 if b >= B else size)
    struct.pack_into('<QQ', o, 0x60, rng.choice([0, emu.new(q(emu.vtable(v0=V_TOLD)))]), rng.choice([0, 1, 1, 1, 1]))
    emu.run(out, 1, 0x80277050, (emu.new(o),))

n = int(sys.argv[2]) if len(sys.argv) > 2 else 1000
rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
with open(sys.argv[1], 'wb') as out:
    out.write(struct.pack('<I', n))
    for i in range(n): (light if i & 1 else lookup)(rng, out)
emu.report()
