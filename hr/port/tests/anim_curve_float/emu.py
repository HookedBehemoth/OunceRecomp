# Runs the engine's float curve evaluation 0x814ee4a0 (cubic, linear and baked readers of three key types, 0x814efd20 with
# the value-cached readers) under unicorn on random curves, several frames a cache. No stubs. The key searches are counted
# by test anim_curve_int.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/anim_curve_float/emu.py <cases.bin> [n] [seed]
import sys, struct
sys.path.insert(0, 'hr/port/tests'); sys.path.insert(0, 'hr/port/tests/anim_curve_float')
from arena import *
import curves

def fn(a, n): return (a, a + 4 * n)
emu = Emu((fn(0x814ee4a0, 72), (0x814ed4c0, 0x814ed9b0), fn(0x814efd20, 70), fn(0x814efe40, 108), (0x814ef870, 0x814efd18)),
          code=((0x814ed040, 0x814ed4b4), (0x814ef080, 0x814ef868)))
state = {'left': 0}
def case(rng, out):
    """one frame of a curve; its cache keeps on for a few cases"""
    if state['left'] == 0:
        emu.begin(rng)
        b, state['start'], state['end'] = curves.make(emu, rng, False)
        state['args'] = emu.new(b), emu.new(struct.pack('<f', float('inf')) + bytes(0x1c))
        state['left'], state['at'] = rng.randrange(1, 9), rng.uniform(state['start'], state['end'])
    state['left'] -= 1
    start, end, k = state['start'], state['end'], rng.random()
    if k < 0.35: at = rng.uniform(start - 2 * (end - start), end + 2 * (end - start))
    elif k < 0.55: at = float(rng.choice([start, end, start + 1, end - 1]))
    else: at = state['at'] + rng.uniform(-6, 6)
    state['at'] = f32(at)
    emu.run(out, 0, 0x814ee4a0, state['args'], (fb(state['at']),), float_result=True)
main(case, emu.report, 12000)
