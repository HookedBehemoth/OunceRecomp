# Writes the cases for host_libs.cpp (what is tested and what is stubbed: its head comment).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/shape_block/emu.py <cases.bin> [n] [seed]
import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
import struct
from arena import Emu, main, q

FN, WRITE, UNIFORM = 0x8034fc80, 0x8356b440, 0x8356c200
e = Emu([(FN, 0x80350058)], [(WRITE, 0x8356b630), (UNIFORM, 0x8356c22c), (0x8002a580, 0x8002a590), (0x80365940, 0x80365950)])
T_WRITE, T_UNIFORM = 1, 2
s_write = e.stub(lambda: e.log(T_WRITE, e.x(0), e.x(1), e.x(2) & 0xffffffff))
def uniform():
    values = [e.rng.getrandbits(32) for _ in range(8)]
    e.log(T_UNIFORM, e.x(0), *values); e.put(e.x(1), '8I', *values)
s_uniform = e.stub(uniform)

def case(rng, out):
    e.begin(rng)
    count = rng.choice([0, 1, 2, 5])
    shapes = []
    kinds = [(v20, v48) for v20 in (WRITE, s_write) for v48 in (UNIFORM, s_uniform)]
    tables = [e.vtable(v20=a, v48=b) for a, b in kinds]
    own = []
    for _ in range(count):
        k = rng.choice([0, 0, 1, 2]); own.append(k)
        a = e.new(e.rnd(0xa0)); e.put(a, 'Q', tables[k]); e.put(a + 0x80, '5f', *(rng.uniform(-9, 9) for _ in range(5)))
        e.put(a + 0xe, 'BB', rng.choice([0, 1, 3, 255]), rng.choice([0, 1, 2, 254, 255])); shapes.append(a)
    s = e.new(e.rnd(0xc0)); e.put(s, 'B', rng.choice([1, 1, 1, 3, 0, 2]))
    e.put(s + 8, 'IIQ', count, 0, e.new(q(*shapes, 0)))
    b = bytearray(e.block(0x20))
    elements = max(count, 1)
    # (two members, an element for each shape, the two copies in its memory)
    struct.pack_into('<Q', b, 0x10, e.new(struct.pack('<Q', e.new(struct.pack('<6I', 1, 0, 0, 1, 0x10, 0)))))
    struct.pack_into('<H', b, 0x48, elements)
    memory = struct.unpack_from('<Q', b, 0x38)[0]
    e.put(e.u64(memory + 0x10) + 0x100, 'Q', e.alloc(0x400 * (elements * 2 + 2), 64))
    align = rng.choice([0, 1, 2])
    if align: struct.pack_into('<Q', b, 0, e.vtable(v28=0x8002a580 if align == 1 else 0x80365940))
    e.uc.mem_write(s + 0x18, bytes(b)); e.put(s + 0xa0, 'I', e.align); e.put(s + 0xb4, 'B', rng.choice([0, 1]))
    e.run(out, 0, FN, [s, align, e.new(q(*own, 0))])

main(case, e.report)
