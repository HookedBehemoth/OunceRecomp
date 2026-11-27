// Verified against 0x814ebae0 .. 0x814ebbb8, 0x814ebbc0 .. 0x814ebc44, 0x814ebc50 .. 0x814ebe5c, 0x814ebe60 .. 0x814ebe70,
//   0x814ec300 .. 0x814ec488, 0x814ec580 .. 0x814ec638, 0x814ec640 .. 0x814ec6e4, 0x814ec6f0 .. 0x814ec77c by line on
//   2026-11-27: 0 deviations fixed, 2 listed (on the literal form, hr/port/param_copy_plain.cpp, param_convert.cpp;
//   this file is its readability pass, object code identical: work/handover/tools/port_neutral.py)
//   Checked from the image: the tables 0x8489a420 (modes) / 0x8489a438 (types), the polynomials 0x85b7116c /
//   0x85b71180 ([g_84ca2be8] / [g_84ca2bf0]), the sign vectors g_83ca33e0, g_83ca3138, g_83e3ff70, g_83e412b0, the
//   1024 sincos words at 0x85b711b4 ([g_84cb4dc8]); the srt3d lanes and zips traced register by register; fmls /
//   fmsub / fnmadd as fma(-n, m, a) / fma(-n, m, -a) (ARM FPMulAdd, zero signs included).
//   Listed: (1) texsrt mode 5 (ubo_param_convert_texsrt branching to itself forever) and modes >= 6 go to the
//   integration; (2) ubo_param_converters_install 0x814ec300 is not ported: the record's converter slot is an input
//   (types > 0x1f would get the words after 0x8489a450: 0 for type 0x20).
//
// Translation unit: 0x814ebae0..0x814ec77c (ubo_param_copy_plain, the srt2d / srt3d / texsrt converters, 5 functions
// on the converter install, 1 on the three texsrt modes). Likely original unit (I): nn::g3d's ResShaderParam convert
// callbacks (the param types' block writers). The sampled sin / cos table they share (block/sincos_table.h) is
// static data with readers outside the unit too; its sampling head, which the engine inlines into each converter, is
// a function of its own here (kept in that file so the converters compile as they did: in one file the compilers
// inline it).
//
// A material parameter's stored value as the words its uniform block (c5) holds. A parameter without a converter is
// copied (vectors packed, matrix rows at a 16-byte stride); srt2d, srt3d and texsrt parameters are converted into
// matrix rows by the callback in their record's converter slot. The texsrt converter dispatches once more on the
// value's mode word (I: the DCC tool's texture SRT convention: Maya, 3ds Max, Softimage).
//
// Caller: ubo_param_dirty_write 0x814f2c80 (block/param_dirty.h): the plain copy at 0x814f2d4c as (record, dst,
// src), a converter through the slot (blr at 0x814f2da4, as cb(out, src, record, [mat+0x68])). Each converter
// returns the bytes it wrote (0x18 or 0x30). Values read (owner: the material's value store, mat+0x48 +
// record+0x10, i.e. the bfres param data with the game's later writes; C for the offsets): SrtValue2d, SrtValue3d,
// the value layouts below. Constants (static data, C for the words, I that nothing writes them): the sincos
// table, the srt3d polynomials and sign vectors.
//
// Where the hr hand code differs (hr/model.cpp srt_matrix 82..90, called from material_block at 108..113): sin / cos
// come from std::sin / std::cos, not the sampled table (scaled by ~1.0000377 and interpolated linearly), which alone
// changes out[0..3] in the 5th digit for a non-axis rotation; 0.5 s - 0.5 and sy (...) + 1 are two roundings there
// (one fmadd here); every texsrt is taken as mode 0 and srt2d is given the texsrt mode 0 formula; srt3d keeps the
// archive default there.
#pragma once

#include <cstdint>

namespace hr::port::block {

/// The guest addresses of the converters (a record's converter slot holds one of these, 0, or a user's callback)
namespace ConverterAddress {
constexpr uint64_t kSrt2d = 0x814ebbc0, kSrt3d = 0x814ebc50, kTexSrt = 0x814ebe60;
constexpr uint64_t kTexSrtMode0 = 0x814ec580, kTexSrtMode1 = 0x814ec640, kTexSrtMode2 = 0x814ec6f0;
constexpr uint64_t kCurveSearch = 0x814ed040;   // the word at 0x8489a450: an animation curve search, another signature
}  // namespace ConverterAddress

/// ubo_param_converters_install's table 0x8489a438 (type - ParamType::kSrt2d), C from the image
constexpr uint64_t kConverterByType[4] = {ConverterAddress::kSrt2d, ConverterAddress::kSrt3d,
                                          ConverterAddress::kTexSrt, ConverterAddress::kCurveSearch};

/// ubo_param_convert_texsrt's table 0x8489a420 (by mode), C from the image: modes 3..5 are the next entries of the
/// same data (0x8489a438.., the type table), entry 6 is the curve search
constexpr uint64_t kTexSrtConverterByMode[7] = {
    ConverterAddress::kTexSrtMode0, ConverterAddress::kTexSrtMode1, ConverterAddress::kTexSrtMode2,
    ConverterAddress::kSrt2d,       ConverterAddress::kSrt3d,       ConverterAddress::kTexSrt,
    ConverterAddress::kCurveSearch};

/// The texsrt modes the table's own converters handle (the mode word at TexSrtValue +0)
namespace TexSrtMode {
constexpr uint32_t kMaya = 0;          // (I)
constexpr uint32_t k3dsMax = 1;        // (I)
constexpr uint32_t kSoftimage = 2;     // (I)
constexpr uint32_t kLastInTable = 4;   // modes 3, 4 run the srt2d / srt3d converters on the texsrt data
constexpr uint32_t kSelf = 5;          // the texsrt converter itself: the guest spins
constexpr uint32_t kTableSize = 7;
}  // namespace TexSrtMode

/// The value layouts (byte offsets into the value store; the converters read them as floats at these offsets)
///   srt2d:  +0 sx, +4 sy, +8 rotate, +0xc tx, +0x10 ty
///   srt3d:  +0 sx, +4 sy, +8 sz, +0xc rx, +0x10 ry, +0x14 rz, +0x18 tx, +0x1c ty, +0x20 tz
///   texsrt: +0 mode (u32), +4 sx, +8 sy, +0xc rotate, +0x10 tx, +0x14 ty

/// The integration: the guest function at fn called as fn(out, src, x2, x3), returning w0: a record's converter the
/// port does not know (a user's callback, or the type 0x1f slot), or a texsrt mode >= TexSrtMode::kSelf. x2 is the
/// record (ubo_param_dirty_write) or fn (from the texsrt dispatch's br x2), x3 the material's +0x68. No data is
/// expected to reach it (U).
uint32_t call_unknown_param_converter(uint64_t fn, uint8_t* out, const uint8_t* src, const void* x2, uint64_t x3);

/// ubo_param_copy_plain 0x814ebae0: a parameter without a converter (type <= ParamType::kLastMatrix) into its block
/// words: a vector of (type & 3) * 4 + 4 bytes, or a matrix's 2..4 rows of that size, packed in src, at a 0x10
/// stride in dst (a 3rd row when type - 0x10 >= 4, a 4th when (type - 0x10) & ~3 != 4 as well). Nothing for a
/// larger type. (The guest takes the record and reads its +0x12 itself; the port takes that byte.)
void ubo_param_copy_plain(uint8_t type, uint8_t* dst, const uint8_t* src);

/// ubo_param_convert_srt2d 0x814ebbc0: out = (sx c, sx s, -(sy s), c sy, tx, ty)
uint32_t ubo_param_convert_srt2d(float out[6], const uint8_t* src);

/// ubo_param_convert_srt3d 0x814ebc50: a 3x4 row matrix (scale, then the rotations x, y, z as the code combines
/// them, translate), sin / cos from range reduction and two polynomials
uint32_t ubo_param_convert_srt3d(float out[12], const uint8_t* src);

/// ubo_param_convert_texsrt 0x814ebe60: the dispatch on the mode word through the table 0x8489a420 (x3 passed on)
uint32_t ubo_param_convert_texsrt(uint8_t* out, const uint8_t* src, uint64_t x3);

/// ubo_param_texsrt_mode0 / 1 / 2 0x814ec580 / 0x814ec640 / 0x814ec6f0 (src at the mode word; the mode is not read)
uint32_t ubo_param_texsrt_mode0(float out[6], const uint8_t* src);
uint32_t ubo_param_texsrt_mode1(float out[6], const uint8_t* src);
uint32_t ubo_param_texsrt_mode2(float out[6], const uint8_t* src);

/// The blr through a converter slot: a converter by its guest address (one of the above), else
/// call_unknown_param_converter(fn, out, src, x2, x3)
uint32_t call_param_converter(uint64_t fn, uint8_t* out, const uint8_t* src, const void* x2, uint64_t x3);

}  // namespace hr::port::block
