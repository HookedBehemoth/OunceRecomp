# Writes the engine's math_logf (0x85750910..0x85750ad0, with its error tails) and its table (g_85c7e6a0..+0x120)
# as an assembler file whose sections are linked at their image addresses, so adrp / b stay as in the game.
# Usage: python3 -I hr/port/tests/logf/gen_asm.py <out.s>   (reads work/re/oot/export/image.bin; game code stays out
# of the tree)
import sys
img = open('work/re/oot/export/image.bin', 'rb').read(); B = 0x80000000
def words(a, n):
    return [int.from_bytes(img[a - B + 4 * i: a - B + 4 * i + 4], 'little') for i in range(n)]
with open(sys.argv[1], 'w') as f:
    f.write('.section .eng_text,"ax"\n.global eng_logf\neng_logf:\n')
    for w in words(0x85750910, (0x85750ad0 - 0x85750910) // 4): f.write(f'.word 0x{w:08x}\n')
    f.write('.section .eng_data,"a"\n')
    for w in words(0x85c7e6a0, 0x120 // 4): f.write(f'.word 0x{w:08x}\n')
