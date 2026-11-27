// UNVERIFIED: ported from g3d_res_bind_textures 0x80380230 (399 instructions, whole) by static RE on 2026-11-27; not
// yet verified by line. Differential test: tests/res_bind_textures.
//
// g3d_res_bind_textures (mgr, arg): binds a bfres file's texture names to texture resources at load time. Its two
// callers are the delegates gfx_system_init installs (gfx system +0x330 / +0x370, published at [g_84c9e880]+0x90 /
// +0xa0): g3d_res_bind_textures_delegate_b 0x8037fec0 (arg +8 = 1, +9 = 1, +0xa = 0: every material and every
// material animation) and g3d_res_bind_textures_delegate_a 0x8037fbc0 (+8 = 0, +9 = 1, +0xa = 1: only the listed
// material animations at the listed frames). In order:
//   1. When arg.bind_materials == 1: for every model [file+0x28] (stride 0x78, count h[file+0xdc]), every material
//      [model+0x38] (stride 0xb0, count h[model+0x6c]) and every texture name [mat+0x20][k] (count b[mat+0xa2]):
//        - the name into a 0x7e-byte buffer: the resolver mgr+0x1b8's vfunc +8 says whether its vfunc +0 makes the
//          name (from the file's name and the texture name); otherwise the name is copied, cut at 0x7d bytes;
//        - texres_request (mgr, {mgr's path buffer, name, arg+0x28, 0, 0, arg+0x48}, 1); null ends the bind (step 3);
//        - texres_handle_find (f_8079b260) on {~crc32(name), name}; with arg.second_request a second texres_request
//          (mgr, {"", name, arg+0x28, 1, arg+0x40, arg+0x48}, 1), its result unused;
//        - [mat+0x18][k] = td+0x88 (the view), [mat+0x98][k] = td+0x90 (the descriptor slot); the handle released
//          (f_8079cbd0); the bound count + 1.
//   2. When arg.bind_anims == 1, h[file+0xe4] != 0 and step 1 did not fail: for every material animation [file+0x68]
//      (stride 0x70), its name looked up in arg.anim_names (strcmp, at most 0x400001 bytes):
//        - not listed: with arg.listed_only 0, mat_anim_bind_texture (f_83ad1c90) for each of its h[+0x6c]
//          textures, a false result ending the bind; with listed_only set, skipped;
//        - listed (from the first matching name k on, every later name that matches too): with listed_only 0
//          skipped; else the texture indices its pattern curves give at that name's frame arg.anim_frames[k]
//          (f_80382f90, or the constant for a curve index 0xffff), -1 dropped, duplicates dropped, then
//          mat_anim_bind_texture for each until one returns false.
//   3. On a failure: g3d_res_bind_rollback (f_806db9c0) (mgr, a copy of arg's first 0x38 bytes, the bound count);
//      returns 0. Otherwise 1.
// The texture fallback (the name in neither Tex nor UnifyTex) is texres_request's: with flag bit 0 it calls the
// manager's delegate texres_request_retry_dummy (texture/texres_retry_dummy.h), which makes the name an alias of
// DummyTextureForEvent only when the request's +0x28 (arg+0x48 here) is non-null.
//
// [arg+0x48] (the dummy switch): both delegates set it to the delegate (non-null) when their own argument's byte
// +0x1d is set, else null (C). That byte is bit 2 of the bfres resource's byte +0x628 at both delegate call sites
// (delegate_b: f_83bb5ed0 0x83bb6694..0x83bb66b0; delegate_a: f_80b3e7c0 0x80b3e944..0x80b3e984) (C). Bit 2 of
// +0x628 is written only by f_83bb56e0 (the bfres resource's vfunc, pointer at 0x84c886e0) at 0x83bb5ae8..0x83bb5af8:
// bit 2 = the byte +0x20 of its load argument (the cast of [ctx+0x20] to the class with type object 0x84c88680,
// vtable 0x84c88718), bit 0 = its byte +0x21 (C). Every construction of that class found clears +0x20: f_83bb5250
// (h[+0x20] = 0) and the static default g_84eb64c8 (f_80b5e960; its +0x20, 0x84eb64e8, has no other code reference)
// (C). A later byte store to +0x20 of that argument: U (a field search for +0x20 is too wide to settle it).
//
// Inputs: the bfres file (file data), the arg (the delegate's caller: names and frames from the animation player,
// game state), the texture manager (streaming state); every callee is a hook.
#pragma once

#include <cstdint>

namespace hr::port::texture {

/// A bfres string: u16 length, then the text (the engine adds 2 to the pointer)
struct ResString {
    uint16_t length;
    char text[2];
};

/// A material of a bfres model (stride 0xb0)
struct ResMaterialTex {
    uint8_t unk_00[0x18];
    uint64_t* views = nullptr;                    // +0x18: written per texture: the texture's view (td+0x88)
    const ResString* const* texture_names = nullptr;  // +0x20
    uint8_t unk_28[0x70];
    uint64_t* slots = nullptr;                    // +0x98: written per texture: the descriptor slot (td+0x90)
    uint8_t unk_a0[2];
    uint8_t texture_count = 0;                    // +0xa2
    uint8_t unk_a3[0xd];
};
static_assert(sizeof(ResMaterialTex) == 0xb0);

/// A bfres model (stride 0x78)
struct ResModelTex {
    uint8_t unk_00[0x38];
    ResMaterialTex* materials = nullptr;          // +0x38
    uint8_t unk_40[0x2c];
    uint16_t material_count = 0;                  // +0x6c
    uint8_t unk_6e[0xa];
};
static_assert(sizeof(ResModelTex) == 0x78);

/// A texture pattern curve's info (stride 0x10)
struct ResPatternInfo {
    uint8_t unk_00[8];
    uint16_t curve_index = 0;                     // +8: 0xffff: the constant
    uint16_t constant_index = 0;                  // +0xa
    uint8_t unk_0c[4];
};
static_assert(sizeof(ResPatternInfo) == 0x10);

/// A texture pattern constant (stride 8): +4 the texture index
struct ResPatternConstant {
    uint8_t unk_00[4];
    int32_t value = 0;                            // +4
};
static_assert(sizeof(ResPatternConstant) == 8);

/// An animation curve (stride 0x30): only its address is passed (to anim_curve_eval_int)
struct ResAnimCurve {
    uint8_t bytes[0x30];
};

/// A material animation's per-material entry (stride 0x40)
struct ResPerMaterialAnim {
    uint8_t unk_00[0x10];
    const ResPatternInfo* pattern_infos = nullptr;    // +0x10
    const ResAnimCurve* curves = nullptr;             // +0x18
    const ResPatternConstant* constants = nullptr;    // +0x20
    uint8_t unk_28[0xc];
    uint16_t pattern_count = 0;                   // +0x34
    uint8_t unk_36[0xa];
};
static_assert(sizeof(ResPerMaterialAnim) == 0x40);

/// A material animation (stride 0x70)
struct ResMaterialAnim {
    uint8_t unk_00[8];
    const ResString* name = nullptr;              // +8
    uint8_t unk_10[0x18];
    const ResPerMaterialAnim* per_material = nullptr;  // +0x28
    uint8_t unk_30[0x32];
    uint16_t per_material_count = 0;              // +0x62
    uint8_t unk_64[8];
    uint16_t texture_count = 0;                   // +0x6c
    uint8_t unk_6e[2];
};
static_assert(sizeof(ResMaterialAnim) == 0x70);

/// The bfres file header (the fields read)
struct ResFileTex {
    uint8_t unk_00[0x20];
    const ResString* name = nullptr;              // +0x20
    ResModelTex* models = nullptr;                // +0x28
    uint8_t unk_30[0x38];
    const ResMaterialAnim* material_anims = nullptr;  // +0x68
    uint8_t unk_70[0x6c];
    uint16_t model_count = 0;                     // +0xdc
    uint8_t unk_de[6];
    uint16_t material_anim_count = 0;             // +0xe4
};

/// The texture data texres_request returns (the fields read)
struct TexData {
    uint8_t unk_00[0x88];
    uint64_t view = 0;                            // +0x88
    uint64_t slot = 0;                            // +0x90
};

/// The texture resource manager (the fields read and written here; mgr+0x1b8 is the name resolver object, passed to
/// its hooks by the manager)
struct TexResMgr {
    uint8_t unk_00[0x10];
    char* path = nullptr;                         // +0x10: a buffer: path[path_cap - 1] = 0 before every request
    int32_t path_cap = 0;                         // +0x18
};

/// texres_request's argument (0x30 bytes, the bind's x29-0x58)
struct TexRequest {
    const char* prefix = nullptr;                 // +0x00: the manager's path buffer, or "" (g_83cfdd43)
    const char* name = nullptr;                   // +0x08
    uint64_t arg_28 = 0;                          // +0x10: arg+0x28
    uint8_t second = 0;                           // +0x18: 0 the first request, 1 the second
    uint8_t unk_19[7];                            // (not written)
    uint64_t arg_40 = 0;                          // +0x20: 0, or arg+0x40 in the second request
    uint64_t dummy_owner = 0;                     // +0x28: arg+0x48 (texres_request_retry_dummy's switch)
};
static_assert(sizeof(TexRequest) == 0x30);

/// f_80382f90's second argument: the same stack bytes as the TexRequest (x29-0x58); only +0 and +0x1c are written
/// before each call, the rest holds what the last request left (zero before any)
struct CurveCache {
    uint32_t frame_bits;                          // +0x00: 0x7f800000 (+inf)
    uint8_t unk_04[0x18];
    uint8_t valid;                                // +0x1c: 0
    uint8_t unk_1d[0x13];
};
static_assert(sizeof(CurveCache) == 0x30);

union RequestArea {
    TexRequest request;
    CurveCache cache;
    RequestArea() : request() {}
};

/// The name buffer (sp+0x58): a pointer, a capacity, and 0x7e inline bytes; the resolver may repoint it
struct NameBuffer {
    char* ptr = nullptr;                          // +0x00
    int32_t cap = 0;                              // +0x08
    char text[0x7e];                              // +0x0c
};

/// texres_handle_find's key (x29-0x28): ~crc32 of the name (0 for an empty name), the name
struct TexNameKey {
    uint32_t hash = 0;
    uint32_t unk_04 = 0;
    const char* name = nullptr;
};

/// What f_8079b260 writes through x8 (x29-0x68, 0x10 bytes), released by f_8079cbd0. Before the find, its first
/// word holds the texture name pointer the resolver gets
union TexHandle {
    const char* texture_name;
    uint64_t words[2];
    TexHandle() : words{0, 0} {}
};

/// The bind argument (the delegates' stack object; 0x50 bytes)
struct BindTexturesArg {
    const ResFileTex* file = nullptr;             // +0x00
    uint8_t bind_materials = 0;                   // +0x08: == 1: step 1
    uint8_t bind_anims = 0;                       // +0x09: == 1: step 2
    uint8_t listed_only = 0;                      // +0x0a
    uint8_t unk_0b[5];
    const char* const* anim_names = nullptr;      // +0x10: the listed animations' names (the text itself)
    const float* anim_frames = nullptr;           // +0x18
    int32_t anim_count = 0;                       // +0x20
    uint8_t unk_24[4];
    uint64_t arg_28 = 0;                          // +0x28
    uint64_t arg_30 = 0;                          // +0x30 (only copied)
    uint8_t second_request = 0;                   // +0x38
    uint8_t unk_39[7];
    uint64_t arg_40 = 0;                          // +0x40
    uint64_t dummy_owner = 0;                     // +0x48: non-null: a missing texture becomes DummyTextureForEvent
};
static_assert(sizeof(BindTexturesArg) == 0x50);

/// The rollback's argument: arg's first 0x38 bytes copied (memcpy at 0x80380830)
struct BindTexturesArgHead {
    uint8_t bytes[0x38];
};

// ---- hooks (integration-defined) --------------------------------------------------------------------------------

/// [[mgr+0x1b8]+8](mgr+0x1b8): bit 0: the resolver makes the texture name (U: the resolver's class)
uint32_t tex_name_resolver_enabled(TexResMgr& mgr);
/// [[mgr+0x1b8]+0](mgr+0x1b8, buf, &file_name, &texture_name, file): writes the name into buf (U)
void tex_name_resolve(TexResMgr& mgr, NameBuffer& buf, const char** file_name, const char** texture_name,
                      const ResFileTex* file);
/// texres_request 0x805c5ca0 (mgr, req, flags): the texture data, or null (docs/graphics/texture-fallback.md)
TexData* texres_request(TexResMgr& mgr, const TexRequest& req, uint32_t flags);
/// f_8079b260 (x8 = out, mgr, key): looks the name up under mgr+0x120's mutex and writes the handle (I)
void texres_handle_find(TexHandle& out, TexResMgr& mgr, const TexNameKey& key);
/// f_8079cbd0 (handle): releases what texres_handle_find wrote (I)
void texres_handle_release(TexHandle& handle);
/// f_80382f90 (curve, cache, s0 = frame): the curve's integer value at the frame (I: the texture index)
int32_t anim_curve_eval_int(const ResAnimCurve* curve, CurveCache& cache, float frame);
/// f_83ad1c90 (mgr, anim, texture index, file, arg+0x28, second_request, arg+0x40, arg+0x48): bit 0: bound (U)
uint32_t mat_anim_bind_texture(TexResMgr& mgr, const ResMaterialAnim* anim, int32_t index, const ResFileTex* file,
                               uint64_t arg_28, uint8_t second_request, uint64_t arg_40, uint64_t dummy_owner);
/// f_806db9c0 (mgr, head, bound): after a failed bind (I: a rollback of the `bound` textures)
void g3d_res_bind_rollback(TexResMgr& mgr, const BindTexturesArgHead& head, int32_t bound);

// ---- the port ---------------------------------------------------------------------------------------------------

/// g3d_res_bind_textures 0x80380230: 1 bound, 0 failed (after the rollback)
uint32_t g3d_res_bind_textures(TexResMgr& mgr, const BindTexturesArg& arg);

/// The A64 crc32b step (polynomial 0x04c11db7 reflected)
inline uint32_t crc32b_step(uint32_t crc, uint8_t byte) {
    crc ^= byte;
    for (int i = 0; i < 8; i++) crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
    return crc;
}
/// The engine's name hash: 0 for an empty string, else ~crc32b over the bytes from -1
inline uint32_t name_hash(const char* s) {
    uint8_t c = static_cast<uint8_t>(s[0]);
    if (c == 0) return 0;
    uint32_t crc = 0xffffffffu;
    const char* p = s + 1;
    do {
        crc = crc32b_step(crc, c);
        c = static_cast<uint8_t>(*p++);
    } while (c != 0);
    return ~crc;
}

}  // namespace hr::port::texture
