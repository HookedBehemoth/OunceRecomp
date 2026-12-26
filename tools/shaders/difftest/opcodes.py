"""Reading a shader seed's Ampere instructions, and names for their opcodes from Mesa's NAK encoder
(src/nouveau/compiler/nak/sm70_encode.rs) or a text file of "<hex opcode> <name>" lines"""
import collections
import re
import struct

HEADER = 128   # (a graphics stage's code area starts with its program header)
FORMS = {1: "", 2: ".imm2", 3: ".cb2", 4: ".imm", 5: ".cb", 6: ".ur", 7: ".ur2"}


def read_seed(path):
    data = open(path, "rb").read()
    if data[:8] != b"HKSEED02":
        raise ValueError("%s: not a seed" % path)
    _, count = struct.unpack_from("<II", data, 8)
    at = 16
    for _ in range(count):
        _, stage, cn, bn = struct.unpack_from("<QIII", data, at)
        at += 20
        yield stage, data[at:at + cn], data[at + cn:at + cn + bn]
        at += cn + bn


def instructions(stage, control, code):
    """The stage's instructions up to the program's end, as program_capture.h finds it"""
    length = struct.unpack_from("<I", control, 0x38)[0]
    start = 0 if stage == 5 else HEADER
    if stage != 5 and length <= HEADER + 16:
        return
    last_call = last_forward = 0
    main_exited = computed = False
    for i in range((min(length, len(code)) - start) // 16):
        x = int.from_bytes(code[start + 16 * i:start + 16 * i + 16], "little")
        yield x
        op, guard = x & 0xfff, (x >> 12) & 0xf
        if op in (0x944, 0x947, 0x945):
            # (words from bit 34, BSSY's to 63; 32-33 are BRA's .U/.DIV/.CONV)
            if op == 0x945:
                raw, bits = (x >> 34) & ((1 << 30) - 1), 30
            else:
                raw, bits = (x >> 34) & ((1 << 48) - 1), 48
            rel = 4 * (raw - (1 << bits) if raw >> (bits - 1) else raw)
            target = i * 16 + 16 + rel
            if op == 0x944 and not (x >> 86) & 1:
                last_call = max(last_call, target // 16)
            else:
                last_forward = max(last_forward, target // 16)
            if op == 0x947 and computed and guard == 7 and target == i * 16:
                return
        if op in (0x949, 0x958):
            computed = True
        if computed:
            continue
        if op == 0x94d and guard == 7 and i >= last_forward:
            if not last_call:
                return
            main_exited = True
        if op == 0x950 and guard == 7 and main_exited and i >= last_call and i >= last_forward:
            return


def nak_names(path):
    """Opcode -> NAK op name, from the encoder's set_opcode / encode_alu calls of each `impl SM70Op for Op...`"""
    text = open(path).read()
    parts = re.split(r"\nimpl SM70Op for (Op\w+)", text)
    names = collections.defaultdict(set)
    for name, body in zip(parts[1::2], parts[2::2]):
        body = body[body.find("fn encode("):]
        for h in re.findall(r"(?:set_opcode|encode_\w*alu\w*)\(\s*(0x[0-9a-f]+)", body):
            names[int(h, 16)].add(name[2:].upper())
    return {k: "/".join(sorted(v)) for k, v in names.items()}


def text_names(path):
    names = {}
    for line in open(path):
        f = line.split()
        if len(f) >= 2 and not line.startswith("#"):
            names[int(f[0], 16)] = f[1]
    return names


def name_of(op, names):
    if op in names:
        return names[op]
    base = op & 0x1ff
    if base in names and base < 0x200 and op >> 9 in FORMS:   # (ALU: the form in bits 9-11)
        return names[base] + FORMS[op >> 9]
    return "?"
