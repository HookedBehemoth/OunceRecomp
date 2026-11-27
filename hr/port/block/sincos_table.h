// Verified against 0x814ec580 .. 0x814ec5bc (and the same heads 0x814ebbc0 .. 0x814ebbfc, 0x814ec640 .. 0x814ec680,
//   0x814ec6f0 .. 0x814ec72c) by line on 2026-11-27: 0 deviations fixed (on the literal form, hr/port/sincos_table.cpp;
//   this file is its readability pass, object code identical: work/handover/tools/port_neutral.py)
//   The 1024 words compared with work/re/oot/export/image.bin at 0x85b711b4: all equal; [g_84cb4dc8] = 0x85b711b4 in
//   the image. Entry order (cos, sin, dcos, dsin) confirmed by srt2d's use of ldp s2, s1 / ldp s4, s3.
//
// Span: static data 0x85b711b4..0x85b721b4 (no code of its own: the sampling is a head the engine inlines into each
// converter of block/param_convert, 0x814ebae0..0x814ec77c). Likely original unit (I): the engine's math library
// (a sampled sin / cos used by the material converters and by f_814f4a20, f_814f6c60, f_814f7080, f_8155e7b0,
// f_8155e840, the other xrefs of g_84cb4dc8).
//
// The engine's sampled sin / cos: 256 entries of four floats (cos, sin, cos delta, sin delta), read by index
// (u >> 24) & 0xff with u the angle times 2^32 / 2pi, the low 24 bits interpolating linearly. Owner: static data of the
// executable (C: the words are in the image; the pointer g_84cb4dc8 has no writer among its 9 code references, all
// loads). The samples are not exact sin / cos (docs/graphics/blocks-camera.md, "Recipe: a texsrt material param as a
// matrix"), so they are copied, not computed. A separate file from the converters: compiled together, the compilers
// inline the head into them and their object code would no longer be the literal form's.
#pragma once

#include <cstdint>

namespace hr::port::block {

/// The four words of entry i: cos, sin, cos delta, sin delta (float bits)
extern const uint32_t kSinCosTable[256][4];

/// sin and cos as the engine samples them (the shared head of the converters, e.g. 0x814ec580..0x814ec5bc):
/// u = fcvtzs x(angle * 0x4e22f983); i = (u >> 24) & 0xff; f = ucvtf(u & 0xffffff, #24);
/// cos = fmadd(E[2], f, E[0]), sin = fmadd(E[3], f, E[1])
void sincos_sample(float angle, float& sin_out, float& cos_out);

}  // namespace hr::port::block
