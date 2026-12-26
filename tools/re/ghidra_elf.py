"""One AArch64 ELF of a game's linked image for Ghidra: rtld, main, subsdk*, sdk at the addresses the lift uses
(image.EdenImage, ASLR offset 0: rtld at 0x80000000), relocated and with every GOT bound, so calls into the SDK land on
their targets. Sections per module (<module>.text r-x, .rodata r--, .data rw-, .bss), symbols: each module's defined
exports (mangled; Ghidra demangles them) and the game's labels (games/<game>/labels.txt).

  python -I tools/re/ghidra_elf.py --game games/oot <exefs> <out.elf>

Ghidra: File > Import File, format "Executable and Linking Format (ELF)", no base override.
"""
import argparse
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import kit  # noqa: F401,E402  (sys.path)
import image
import labels as labels_mod

SHT_PROGBITS, SHT_SYMTAB, SHT_STRTAB, SHT_NOBITS = 1, 2, 3, 8
SHF_WRITE, SHF_ALLOC, SHF_EXEC = 1, 2, 4
PF_X, PF_W, PF_R = 1, 2, 4


class Strtab:
    def __init__(self):
        self.data, self.at = bytearray(b"\0"), {"": 0}

    def add(self, s):
        if s not in self.at:
            self.at[s] = len(self.data)
            self.data += s.encode() + b"\0"
        return self.at[s]


def build(exefs, label_map):
    im = image.EdenImage(exefs)
    # (name, addr, file bytes or None for bss, size, flags)
    secs = []
    for m in im.modules:
        perms = {".text": SHF_ALLOC | SHF_EXEC, ".rodata": SHF_ALLOC, ".data": SHF_ALLOC | SHF_WRITE}
        for moff, size, kind in m.segments:
            a = m.base + moff
            secs.append((m.name + kind, a, bytes(im.mem[a - im.modules[0].base:a - im.modules[0].base + size]),
                         size, perms[kind]))
        doff, dsize, _ = m.segments[2]
        bss_lo, bss_hi = m.base + doff + dsize, m.base + image.eden_size(m)
        if bss_hi > bss_lo:
            secs.append((m.name + ".bss", bss_lo, None, bss_hi - bss_lo, SHF_ALLOC | SHF_WRITE))

    def sec_of(addr):
        for i, (_, a, _, size, _) in enumerate(secs):
            if a <= addr < a + size:
                return i + 1
        return 0xfff1  # SHN_ABS

    strtab, syms = Strtab(), [bytes(24)]
    for m in im.modules:
        for s in m.symbols:
            if s["defined"] and s["name"] and s["type"] in ("func", "object"):
                a = m.base + s["value"]
                info = (1 << 4) | (2 if s["type"] == "func" else 1)
                syms.append(struct.pack("<IBBHQQ", strtab.add(s["name"]), info, 0, sec_of(a), a, s["size"]))
    for a, name in sorted(label_map.items()):
        syms.append(struct.pack("<IBBHQQ", strtab.add(name), (1 << 4) | 2, 0, sec_of(a), a, 0))

    shstr = Strtab()
    out = bytearray(64)
    phdrs, shdrs = [], [bytes(64)]
    for name, a, data, size, flags in secs:
        off = 0
        if data is not None:
            out += bytes(-len(out) % 0x1000)
            off = len(out)
            out += data
        pf = PF_R | (PF_W if flags & SHF_WRITE else 0) | (PF_X if flags & SHF_EXEC else 0)
        phdrs.append(struct.pack("<IIQQQQQQ", 1, pf, off, a, a, len(data or b""), size, 0x1000))
        shdrs.append(struct.pack("<IIQQQQIIQQ", shstr.add(name), SHT_NOBITS if data is None else SHT_PROGBITS,
                                 flags, a, off, size, 0, 0, 0x10, 0))
    nsec = len(shdrs)
    out += bytes(-len(out) % 8)
    sym_off = len(out)
    out += b"".join(syms)
    str_off = len(out)
    out += strtab.data
    shdrs.append(struct.pack("<IIQQQQIIQQ", shstr.add(".symtab"), SHT_SYMTAB, 0, 0, sym_off, len(syms) * 24,
                             nsec + 1, 1, 8, 24))
    shdrs.append(struct.pack("<IIQQQQIIQQ", shstr.add(".strtab"), SHT_STRTAB, 0, 0, str_off, len(strtab.data),
                             0, 0, 1, 0))
    shstr_name = shstr.add(".shstrtab")
    shstr_off = len(out)
    out += shstr.data
    shdrs.append(struct.pack("<IIQQQQIIQQ", shstr_name, SHT_STRTAB, 0, 0, shstr_off, len(shstr.data), 0, 0, 1, 0))
    out += bytes(-len(out) % 8)
    ph_off = len(out)
    out += b"".join(phdrs)
    sh_off = len(out)
    out += b"".join(shdrs)
    entry = im.modules[1].base if len(im.modules) > 1 else im.modules[0].base
    out[0:64] = (b"\x7fELF\x02\x01\x01" + bytes(9)
                 + struct.pack("<HHIQQQIHHHHHH", 2, 183, 1, entry, ph_off, sh_off, 0, 64, 56, len(phdrs), 64,
                               len(shdrs), len(shdrs) - 1))
    return im, out, len(syms) - 1


def main():
    p = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    p.add_argument("--game", required=True)
    p.add_argument("exefs")
    p.add_argument("out")
    a = p.parse_args()
    im, data, nsyms = build(a.exefs, labels_mod.read(labels_mod.labels_of(a.game))[0])
    with open(a.out, "wb") as f:
        f.write(data)
    for m in im.modules:
        print("%-8s 0x%x" % (m.name, m.base))
    print("%s: %d symbols, %.1f MB" % (a.out, nsyms, len(data) / 1e6))


if __name__ == "__main__":
    sys.exit(main())
