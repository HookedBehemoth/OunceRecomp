# Writes the engine's math_sincosf (0x857513e0..0x85751760), its round() (the PLT stub 0x8581d6f0, the GOT slot
# 0x85e41260, math_round 0x85754d40) and its tables (g_85c7f930..0x85c7fa70, g_85b57d60) as an assembler file whose
# sections are linked at their image addresses, so adrp / bl / ldr stay as in the game.
# Usage: python3 -I hr/port/tests/sincosf/gen_asm.py <out.s>   (reads work/re/oot/export/image.bin; game code stays
# out of the tree). Link flags: see hr/port/tests/README.md.
import sys
img = open('work/re/oot/export/image.bin', 'rb').read(); B = 0x80000000
def words(a, n):
    return [int.from_bytes(img[a - B + 4 * i: a - B + 4 * i + 4], 'little') for i in range(n)]
SECTIONS = [  # (name, flags, address, bytes)
    ('.eng_text', 'ax', 0x857513e0, 0x85751760 - 0x857513e0),
    ('.eng_round', 'ax', 0x85754d40, 8),
    ('.eng_plt', 'ax', 0x8581d6f0, 16),
    ('.eng_got', 'a', 0x85e41260, 8),
    ('.eng_tab', 'a', 0x85c7f930, 0x85c7fa70 - 0x85c7f930),
    ('.eng_pi', 'a', 0x85b57d60, 8),
]
with open(sys.argv[1], 'w') as f:
    for name, flags, a, n in SECTIONS:
        f.write(f'.section {name},"{flags}"\n')
        if name == '.eng_text': f.write('.global eng_sincosf\neng_sincosf:\n')
        for w in words(a, n // 4): f.write(f'.word 0x{w:08x}\n')
    f.write('# section addresses: ' + ' '.join(f'{n}=0x{a:x}' for n, _, a, _ in SECTIONS) + '\n')
