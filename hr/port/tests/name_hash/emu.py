# Runs the engine's util_hash_murmur64a_cstr 0x80689bf0 under unicorn on random names (lengths 0..40, null, equal pairs).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/name_hash/emu.py <cases.bin> [n] [seed]
import sys
sys.path.insert(0, 'hr/port/tests')
from arena import *
emu = Emu(((0x80689bf0, 0x80689ef0),))
def case(rng, out):
    emu.begin(rng)
    def name(): return bytes(rng.randrange(1, 256) for _ in range(rng.choice([0, rng.randrange(40), rng.randrange(40)]))) + b'\0'
    a = name(); b = a if rng.random() < 0.05 else name()
    pa, pb = emu.new(a), emu.new(b)
    emu.run(out, 0, 0x80689bf0, [pa if rng.random() < 0.95 else 0, pb if rng.random() < 0.95 else 0])
main(case, emu.report, 3000)
