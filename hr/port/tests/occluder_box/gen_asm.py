# Transplants engine code ranges from image.bin into an assembler file: every instruction gets a label L_<addr>;
# branches to addresses outside the ranges or in STOPS go to X_<addr> labels (exit stubs written by hand).
import capstone, re, sys
img = open('work/re/oot/export/image.bin', 'rb').read(); B = 0x80000000
ranges = [(0x800a0940, 0x800a1780), (0x800a2784, 0x800a27a0), (0x800a34a8, 0x800a3508), (0x800a1c14, 0x800a1c2c),
          (0x800a7f00, 0x800a7ff8)]
stops = {0x800a0a30, 0x800a16e8, 0x800a0a40, 0x800a10e8}
md = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_ARM)
have = set()
code = []
for s, e in ranges:
    for a, sz, mn, op in md.disasm_lite(img[s - B:e - B], s):
        have.add(a); code.append((a, mn, op))
exits = set()
out = ['.text', '.p2align 2']
for a, mn, op in code:
    out.append('L_%08x:' % a)
    if a in stops:
        out.append('  b X_%08x' % a); exits.add(a); continue
    m = re.search(r'#0x([0-9a-f]+)$', op)
    br = mn in ('b', 'bl', 'cbz', 'cbnz', 'tbz', 'tbnz') or mn.startswith('b.')
    if br and m:
        t = int(m.group(1), 16)
        lab = ('L_%08x' % t) if (t in have and t not in stops) else ('X_%08x' % t)
        if lab.startswith('X'): exits.add(t)
        op = op[:m.start()] + lab
    if mn in ('adrp', 'adr'): raise SystemExit('adr at %x' % a)
    if mn == 'nop': out.append('  nop'); continue
    out.append('  %s %s' % (mn, op))
open(sys.argv[1], 'w').write('\n'.join(out) + '\n')
print(' '.join('%08x' % x for x in sorted(exits)))
