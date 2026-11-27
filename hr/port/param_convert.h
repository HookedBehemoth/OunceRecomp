// Verified against 0x814ebbc0 .. 0x814ebc44, 0x814ebc50 .. 0x814ebe5c, 0x814ebe60 .. 0x814ebe70, 0x814ec580 .. 0x814ec638, 0x814ec640 .. 0x814ec6e4, 0x814ec6f0 .. 0x814ec77c, 0x814ec300 .. 0x814ec488 by line on 2026-11-27: 0 deviations fixed, 2 listed
//   Checked from the image: the tables 0x8489a420 (modes) / 0x8489a438 (types), the polynomials 0x85b7116c /
//   0x85b71180 ([g_84ca2be8] / [g_84ca2bf0]), the sign vectors g_83ca33e0, g_83ca3138, g_83e3ff70, g_83e412b0; the
//   srt3d lanes and zips traced register by register; fmls / fmsub / fnmadd as fma(-n, m, a) / fma(-n, m, -a) (ARM
//   FPMulAdd, zero signs included).
//   Listed: (1) texsrt mode 5 (f_814ebe60 branching to itself forever) and modes >= 6 go to the hook; (2) f_814ec300
//   (the converter install) is not ported: the record's +0 slot is an input (types > 0x1f would get the words after
//   0x8489a450: 0 for type 0x20).
// The material param converters: a param's stored value as the words its uniform block holds (nn::g3d's
// ResShaderParam convert callbacks, as installed by f_814ec300).
//
//   f_814ebbc0  0x814ebbc0..0x814ebc44  srt2d   (type 0x1c): 6 words
//   f_814ebc50  0x814ebc50..0x814ebe5c  srt3d   (type 0x1d): 12 words, a 3x4 matrix in rows
//   f_814ebe60  0x814ebe60..0x814ebe70  texsrt  (type 0x1e): dispatch on the mode word through the table 0x8489a420
//   f_814ec580  0x814ec580..0x814ec638  texsrt mode 0 (I: Maya)
//   f_814ec640  0x814ec640..0x814ec6e4  texsrt mode 1 (I: 3ds Max)
//   f_814ec6f0  0x814ec6f0..0x814ec77c  texsrt mode 2 (I: Softimage)
//
// Callers: ubo_param_dirty_write 0x814f2c80 (blr at 0x814f2da4, as cb(out, src, record, [mat+0x68])), through the
// record's +0 slot. f_814ec300 0x814ec300 fills a null slot of a record with type >= 0x1c from the table 0x8489a438
// indexed by type - 0x1c: [0] f_814ebbc0, [1] f_814ebc50, [2] f_814ebe60, [3] (type 0x1f) the word at 0x8489a450,
// which is f_814ed040, an animation curve search with another signature (U: no type 0x1f param is expected; the port
// hooks it). Each converter returns the bytes it wrote (0x18 or 0x30).
//
// Fields read (owner: the material's value store, mat+0x48 + record+0x10, i.e. the bfres param data with the game's
// later writes; C for the offsets):
//   srt2d:  +0 sx, +4 sy, +8 rotate, +0xc tx, +0x10 ty
//   srt3d:  +0 sx, +4 sy, +8 sz, +0xc rx, +0x10 ry, +0x14 rz, +0x18 tx, +0x1c ty, +0x20 tz
//   texsrt: +0 mode (u32), +4 sx, +8 sy, +0xc rotate, +0x10 tx, +0x14 ty
// Constants (static data, C for the words, I that nothing writes them): the sincos table (sincos_table.h); the srt3d
// polynomials [g_84ca2be8] = 0x85b7116c (5 floats, sin) and [g_84ca2bf0] = 0x85b71180 (5 floats, cos); the srt3d
// sign vectors g_83ca33e0 (-1, 0), g_83ca3138 (1, 0), g_83e3ff70 (-1, 1, 0, 0), g_83e412b0 (1, -1, 0, 0).
//
// Where the hr hand code differs (hr/model.cpp srt_matrix 82..90, called from material_block at 108..113):
//   - sin / cos come from std::sin / std::cos, not the sampled table (the table's samples are scaled by ~1.0000377
//     and interpolated linearly): this alone changes out[0..3] in the 5th digit for a non-axis rotation;
//   - p = 0.5 s - 0.5 is two roundings there (one fmadd here, 0x814ec5cc) and out[5] = sy (...) + 1 is two roundings
//     there (one fmadd here, 0x814ec62c);
//   - every texsrt is taken as mode 0 (modes 1, 2 differ in out[1..5]); srt2d (type 0x1c) is given the texsrt mode 0
//     formula, while f_814ebbc0 has out[1] = sx sin, out[2] = -(sy sin) and out[4], out[5] = tx, ty unchanged;
//   - srt3d (type 0x1d) keeps the archive default there.
#pragma once

#include <cstdint>

namespace hr::port {

/// The guest addresses of the converters (a record's +0 slot holds one of these, or 0, or a user's callback)
constexpr uint64_t kConvertSrt2d = 0x814ebbc0, kConvertSrt3d = 0x814ebc50, kConvertTexSrt = 0x814ebe60;
constexpr uint64_t kTexSrtMode0 = 0x814ec580, kTexSrtMode1 = 0x814ec640, kTexSrtMode2 = 0x814ec6f0;

/// f_814ec300's table 0x8489a438 (type - 0x1c), C from the image
constexpr uint64_t kConvertByType[4] = {kConvertSrt2d, kConvertSrt3d, kConvertTexSrt, 0x814ed040};

/// f_814ebe60's table 0x8489a420 (by mode), C from the image: modes 3..5 are the next entries of the same data
/// (0x8489a438.., the type table), entry 6 is f_814ed040
constexpr uint64_t kTexSrtByMode[7] = {kTexSrtMode0, kTexSrtMode1, kTexSrtMode2, kConvertSrt2d, kConvertSrt3d,
                                       kConvertTexSrt, 0x814ed040};

/// HOOK: the guest function at fn called as fn(out, src, x2, x3), returning w0: a record's converter the port does
/// not know (a user's callback, or the type 0x1f slot f_814ed040), or a texsrt mode >= 5 (mode 5 is f_814ebe60
/// itself, which branches to itself forever with the same mode; >= 6 the words after 0x8489a450). x2 is the record
/// (ubo_param_dirty_write) or fn (from the texsrt dispatch's br x2), x3 the material's +0x68. U: no data is expected
/// to reach it.
uint32_t hook_param_convert_unknown(uint64_t fn, uint8_t* out, const uint8_t* src, const void* x2, uint64_t x3);

/// f_814ebbc0: srt2d. out[0] = sx c, out[1] = sx s, out[2] = -(sy s), out[3] = c sy, out[4] = tx, out[5] = ty
uint32_t param_convert_srt2d(float out[6], const uint8_t* src);

/// f_814ebc50: srt3d as a 3x4 row matrix (scale, then the rotations x, y, z as the code combines them, translate)
uint32_t param_convert_srt3d(float out[12], const uint8_t* src);

/// f_814ec580, f_814ec640, f_814ec6f0: texsrt modes 0, 1, 2 (src at the mode word; the mode is not read)
uint32_t param_texsrt_mode0(float out[6], const uint8_t* src);
uint32_t param_texsrt_mode1(float out[6], const uint8_t* src);
uint32_t param_texsrt_mode2(float out[6], const uint8_t* src);

/// f_814ebe60: the texsrt dispatch on the mode word (u32 at src+0) through the table 0x8489a420 (x3 passed on)
uint32_t param_convert_texsrt(uint8_t* out, const uint8_t* src, uint64_t x3);

/// A converter by its guest address (one of the above), else hook_param_convert_unknown(fn, out, src, x2, x3)
uint32_t param_convert_call(uint64_t fn, uint8_t* out, const uint8_t* src, const void* x2, uint64_t x3);

}  // namespace hr::port
