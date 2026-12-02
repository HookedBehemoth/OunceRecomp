# Runs gpu_mem_block_new 0x805221a0 under unicorn. The heap's allocation and ubo_object_block_alloc (which gives the block
# its memory and pool, or none) are stubs that log.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/gpu_mem_block/emu.py <cases.bin> [n] [seed]
import sys, struct
sys.path.insert(0, 'hr/port/tests')
from arena import *

emu = Emu(((0x805221a0, 0x80522328),))
G = lambda a: struct.unpack_from('<Q', emu.img, a - B)[0]
st = {}
def alloc():
    emu.log(1, emu.x(0), emu.x(1), emu.x(2), st['block']); return st['block']
def block():
    emu.log(2, emu.x(0), emu.x(1), emu.x(2) & 0xffffffff, st['mem'], st['pool'])
    emu.put(emu.x(0) + 8, 'QQ', st['mem'], st['pool']); return st['ok']
V = emu.stub(alloc)
emu.on(0x80522050, block); emu.on(0x83c61cf0, lambda: 0)

def case(rng, out):
    emu.begin(rng)
    heap, cur = (emu.new(q(emu.vtable(v30=V))) for _ in range(2))
    emu.put(G(0x84c9dff0), 'Q', emu.new(q(0, cur))); emu.put(0x84e9f668, 'Q', emu.alloc(0x100)); emu.put(G(0x84cb4890), 'Q', emu.alloc(0x100))
    owner = emu.rnd(0x180); struct.pack_into('<Q', owner, 0x18, DATA + rng.randrange(0x1000)); owner = emu.new(owner)
    pool = emu.rnd(0x118); struct.pack_into('<Q', pool, 0x110, rng.choice([0, owner, owner])); pool = emu.new(pool)
    st.update(block=emu.new(emu.rnd(0x40)), mem=DATA + rng.randrange(0x2000, 0x8000), pool=rng.choice([0, pool, pool]), ok=rng.randrange(2))
    h = rng.choice([0, heap])
    desc = emu.new(struct.pack('<QQIIQQQ', rng.getrandbits(34), h, 256, rng.getrandbits(32), rng.getrandbits(64), emu.alloc(16), rng.getrandbits(64)))
    ret = emu.new(emu.rnd(0x20))
    emu.put(DATA + 0x40, 'QQQ', ret, cur, h)
    emu.uc.reg_write(UC_ARM64_REG_X8, ret)
    emu.run(out, 0, 0x805221a0, (desc, desc))
main(case, emu.report, 2000)
