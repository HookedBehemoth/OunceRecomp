# The bake file's choice: bake_entry_bind 0x80431560, bake_entry_bind_check 0x80430d00, bake_entry_resolve 0x80431960 and
# bake_entry_resource_take 0x804313a0 under unicorn; the files' and elements' virtual calls are stubs.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/bake_bind/emu.py <cases.bin> [n] [seed]
import sys, struct
sys.path.insert(0, 'hr/port/tests')
from arena import *

BIND, CHECK, RESOLVE, TAKE = 0x80431560, 0x80430d00, 0x80431960, 0x804313a0
emu = Emu(((BIND, BIND + 255 * 4), (CHECK, CHECK + 226 * 4), (RESOLVE, RESOLVE + 92 * 4), (TAKE, TAKE + 98 * 4)))
imgq = lambda a: struct.unpack_from('<Q', emu.img, a - B)[0]
emu.on(0x83c62460, lambda: emu.log(1, emu.x(0)))
emu.on(0x83c62470, lambda: emu.log(2, emu.x(0)))
def check():
    v = emu.rng.random() < .6; emu.log(3, emu.x(0), emu.x(1), emu.u32(emu.x(2)), v); return int(v)
emu.on(0x80431090, check)
# a file: +8 elements' count, +0xc level, +0x10 loaded, +0x18 the elements; an element: +8 type, +0xc group
file_word = lambda o: emu.stub(lambda: emu.u32(emu.x(0) + o))
S_LOADED, S_COUNT, S_LEVEL = file_word(0x10), file_word(8), file_word(0xc)
S_ELEMENT = emu.stub(lambda: emu.u64(emu.x(0) + 0x18 + 8 * emu.x(1)))
S_TYPE, S_GROUP = file_word(8), file_word(0xc)
def bykey():
    v = int(emu.rng.random() < .7) * (DATA + 0x80); emu.log(4, emu.x(0), emu.u64(emu.x(1)), v); return v
def index():
    v = emu.rng.choice((-1, 0, 5, 0xfffff, 0x100003)); emu.log(5, emu.x(0), emu.u64(emu.x(1)), v & 0xffffffff); return v
def find():
    v = int(emu.rng.random() < .8) * (DATA + 0x90); emu.log(6, emu.x(0), emu.x(1) & 0xffffffff, v); return v
def record():
    v, place, first = int(emu.rng.random() < .8), emu.rng.randrange(256), emu.rng.getrandbits(32)
    emu.put(emu.x(1) + 8, 'I', first); emu.put(emu.x(1) + 0xd, 'B', place)
    emu.log(7, emu.x(0), emu.x(1), emu.x(2), v, first, place); return v
S_BYKEY, S_INDEX, S_FIND, S_RECORD = (emu.stub(f) for f in (bykey, index, find, record))
S_ADD, S_REMOVE = emu.stub(lambda: emu.log(8, emu.x(0))), emu.stub(lambda: emu.log(9, emu.x(0)))

def case(rng, out):
    emu.begin(rng)
    rows = emu.new(emu.rnd(0x68 * 12))
    for i in range(12): emu.put(rows + 0x68 * i + 0x60, 'I', rng.choice([1, 1, 5, 0]))
    options = emu.new(struct.pack('<iIQ', rng.choice([12, 12, 4]), 0, rows))
    emu.put(imgq(0x84cd9270), 'Q', options)
    fv = emu.vtable(v0=S_LOADED, v20=S_COUNT, v28=S_ELEMENT, v30=S_LEVEL, v58=S_ADD, v60=S_REMOVE)
    ev = emu.vtable(v0=S_TYPE, v38=S_GROUP, v40=S_BYKEY, v48=S_INDEX, v50=S_FIND, v68=S_RECORD)
    def element(): return emu.new(struct.pack('<QII', ev, rng.choice([1, 2, 3, 5, 0, 6]), rng.randrange(2)))
    def file():
        n = rng.choice([0, 1, 2, 2, 2, 3])
        return emu.new(struct.pack('<QIIII', fv, n, rng.randrange(4), int(rng.random() < .85), 0)
                       + q(*(element() if rng.random() < .85 else 0 for _ in range(3))))
    files = [file() for _ in range(rng.randrange(5))]
    places = [f if rng.random() < .85 else 0 for f in files]
    e = emu.rnd(0x40)
    own = rng.choice([0, 0] + files + [file()])
    struct.pack_into('<QQI', e, 0, own, rng.choice([0, 77, 77, 77, 77, 77]), rng.choice([0, 9, 9, 9, 9, 9]))
    entry = emu.new(e)
    lst = emu.rnd(0x50)
    struct.pack_into('<i', lst, 0x14, rng.choice([0, len(files), len(files), len(files), -1]))
    struct.pack_into('<iIQ', lst, 0x40, len(places), 0, emu.new(q(*places) if places else bytes(8)))
    lst = emu.new(lst)
    obj = emu.new(bytes(16))
    flag = rng.randrange(2)
    emu.put(0x84eb1958, 'I', flag)
    k = rng.randrange(3)
    if k == 0: emu.run(out, 0, BIND, (lst, entry, obj, options, flag))
    elif k == 1: emu.run(out, 1, CHECK, (lst, entry, obj, options, flag))
    else: emu.run(out, 2, RESOLVE, (entry, rng.choice(files + [own, 0]), 0, options, flag))

main(case, emu.report, 4000)
