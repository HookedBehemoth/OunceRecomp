# Writes the cases for host_libs.cpp (what is tested and what is stubbed: its head comment).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/gpu_debug_view/emu.py <cases.bin> [n] [seed]
import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
import struct
from arena import Emu, main, q

FN = 0x807ce630
e = Emu([(FN, 0x807cedb0)], [(0x8351cef0, 0x8351d000), (0x80c583d0, 0x80c584e0), (0x834bbfc0, 0x834bc008), (0x835c35a0, 0x835c35b0)])
T_INVALIDATE, T_READ, T_EVENT, T_D8, T_DEFAULT = range(1, 6)
W = (1 << 32) - 1
e.uc.mem_write(0x84d67398, q(e.stub(lambda: e.log(T_INVALIDATE, e.x(0), e.x(1), e.x(2)))))
s_read = e.stub(lambda: e.log(T_READ, e.x(0), e.x(1) & W))
s_event = e.stub(lambda: e.log(T_EVENT, e.x(0), *struct.unpack('<24I', e.uc.mem_read(e.x(1), 0x60))))
e.on(0x83572370, lambda: e.log(T_D8, e.x(0)))
def default(): e.log(T_DEFAULT); return 0x10000020
e.on(0x8359e680, default)

def block(size, elements=1):
    b = e.block(size * elements)   # (the memory has room for every element)
    struct.pack_into('<Q', b, 0, e.vtable(v28=e.s_align, v40=s_read))
    return b + bytes(8)

def case(rng, out):
    e.begin(rng)
    view = e.new(e.rnd(0x5600)); e.put(view + 8, 'B', rng.choice([0, 1, 2, 5]))
    lines = rng.choice([0, 1, 5, 16, 16])
    elements = rng.choice([0, 1, 2, 3, 3])
    views = rng.choice([1, 2, 3]); records = bytearray()
    for _ in range(views):
        targets = rng.choice([1, 2, 3]); made = bytearray()
        for _ in range(targets):
            t = e.rnd(0x3a8)
            struct.pack_into('<2f', t, 0x1c8, rng.choice([.1, 1.0, rng.uniform(.1, 3)]), rng.choice([100.0, rng.uniform(50, 5000)]))
            requests = rng.choice([0, 1, 2, 5])
            struct.pack_into('<iI4xQ', t, 0x27c, rng.choice([elements, elements, -1]), requests, e.new(e.rnd(0x98 * 5)))
            b = block(0x180, 3); struct.pack_into('<IIH', b, 0x40, 0x180, 0, rng.choice([1, 3]))
            copy = rng.choice([0, 0, 1]); b[0x4a] = copy << 4 | 2
            memory = e.alloc(0x400 * 3 + 0x100, 64)
            for i in range(3):
                data = e.rnd(0x400)
                if rng.random() < .8: struct.pack_into('<4I', data, 0, rng.choice([0, 1, 3, 200, 1 << 31, W]), *(rng.choice([0, rng.randint(1, 5), rng.getrandbits(17), rng.getrandbits(32)]) for _ in range(3)))
                e.uc.mem_write(memory + 0x400 * i, bytes(data))
            struct.pack_into('<Q', b, 0x18, memory)
            t[0x318:0x3a8] = b[:0x90]
            made += t
        record = e.rnd(0xf8)
        struct.pack_into('<BB6xiIQ', record, 0, rng.getrandbits(8), rng.choice([0, 0, 1, 2, 255]), targets, 0, e.new(made))
        b = block(0x180); struct.pack_into('<IIH', b, 0x40, 0x180, 0, rng.choice([1, 2])); b[0x4a] = rng.choice([1, 2, 3, 0x12])
        e.put(e.u64(struct.unpack_from('<Q', b, 0x38)[0] + 0x10) + 0x100, 'Q', e.alloc(0x4000, 64))
        record[0x18:0xa8] = b[:0x90]
        records += record
    obj = e.rnd(0x100)
    struct.pack_into('<II', obj, 0x10, rng.getrandbits(32) if rng.random() < .8 else 0, 0)
    obj[0x21] = rng.choice([0, 1, 2, 3, 4])
    struct.pack_into('<iI', obj, 0x84, lines, views); struct.pack_into('<Q', obj, 0x90, e.new(records))
    struct.pack_into('<Q', obj, 0x98, e.vtable(v0=s_event)); struct.pack_into('<Q', obj, 0xd8, rng.choice([0, e.alloc(0x20)]))
    e.run(out, 0, FN, (e.new(obj), view))

main(case, e.report, 2000)
