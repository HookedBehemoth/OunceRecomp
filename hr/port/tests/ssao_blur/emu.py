# Writes the cases for host_libs.cpp (what is tested and what is stubbed: its head comment).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/ssao_blur/emu.py <cases.bin> [n] [seed]
import ctypes, os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
import struct
from arena import Emu, main, fb, bf

FN = 0x80350840
e = Emu([(FN, 0x80350b3c)])
# (the host's math library, which libs uses too)
expf = ctypes.CDLL('libm.so.6').expf; expf.restype = ctypes.c_float; expf.argtypes = [ctypes.c_float]
e.on(0x83c61da0, lambda: e.set_s(0, fb(expf(bf(e.s(0))))))

def case(rng, out):
    e.begin(rng)
    ssao = e.new(e.rnd(0x510))
    b = e.block(0x90); e.uc.mem_write(ssao + 0x488, bytes(b))
    e.put(ssao + 0x1e8, 'B', rng.choice([1, 1, 1, 1, 1, 1, 0, 2]))
    e.put(ssao + 0x328, 'f', rng.uniform(-5, 5)); e.put(ssao + 0x348, 'i', rng.choice([0, 1, 2, 3, 4, 5, 6, -1]))
    e.run(out, 0, FN, [ssao])

main(case, e.report)
