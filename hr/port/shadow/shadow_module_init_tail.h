// Verified against shadow_module_init 0x809ccbc0 (0x809cccd8..0x809cd41c and the whole-function wrapper) by line on 2026-11-27: 1 deviations fixed
//
// The rest of the shadow module's init shadow_module_init 0x809ccbc0 (~534 instructions): 0x809cccd8..0x809cd41c
// (the fragment 0x809ccbc0..0x809cccd4 is shadow_module_init.h; both of its exits reach 0x809cccd8), and the whole
// function as the two in order. Called once per module from the scene build (job_list_build_b), not per frame.
//
// In order, each on its config node ([A+8], ShadowModuleConfig):
//   1. "create_static_depth_shadow" == 1: registers A+0xe48 as "static_depth_shadow_parameter", its "light_name"
//      string at A+0xe80, sets up the static depth shadow A+0x608 from a 0x14-byte desc, A+0x234 |= 1, A+0xe24 /
//      +0xe28 from the config.
//   2. +0x1f38 >= 1: allocates and constructs that many projection shadows (A+0xee0 / +0xed8, only when the
//      allocation succeeds); then for each projection shadow (whether new or not) registers it as
//      "projection_shadow_%d" with its "proj_name", "density" = 1, "density_drc" = 1, "use_density_drc" = 0.
//   3. "create_ssocclusion" bit 0: the SSAO object A+0x218, registered as "ssao_parameter".
//   4. "create_masked_light" == 1 and "create_light_pre_pass" == 1: 14 masked light entries (A+0xef0 / +0xee8) with
//      their defaults; if the allocation fails, the existing entries (if any) instead; each then gets f_836224e0.
//   5. "create_shadow_mask" == 1: the shadow mask object A+0x220.
//   6. "create_shadow_pre_pass" == 1: the shadow pre-pass parameters A+0x228.
//   7. f_809cd5a0 (A).
// No allocation result is null-tested except the two arrays'.
//
// Everything here constructs or registers engine objects: the port keeps the order, the arguments, the values the
// init itself stores and the defaults; the objects stay engine memory behind the hooks.
#pragma once

#include <cstddef>
#include <cstdint>

#include "port/shadow/shadow_module_init.h"

namespace hr::port::shadow {

/// The static depth shadow's desc (x29-0x30, 0x14 bytes; f_809ccba0 fills it with {0x200, 1, 0x5a, 0x15, 0}, then
/// the init overwrites every field)
struct StaticDepthShadowDesc {
    uint32_t unk_0 = 0;          // +0x00: cfg +0x18e8
    uint32_t unk_4 = 0;          // +0x04: cfg +0x1908
    uint32_t unk_8 = 0;          // +0x08: f_809cd420 (cfg): cfg +0xfe8
    uint32_t unk_c = 0;          // +0x0c: f_809cd430 (cfg): cfg +0xfec
    uint32_t unk_10 = 0;         // +0x10: f_809cd440 (cfg): cfg +0x18c8 == 2 ? 2 : cfg +0x18c8 == 1
};

/// A masked light entry (A+0xef0, 0x68 bytes, engine memory: the layout is the engine's; the same object as types.h
/// ShadowEntry, read there as +0x00 count, +0x08 shadows, +0x30 object). The init stores the defaults of a new array
/// field by field (0x809cd0b4..0x809cd3e8); the pad_ bytes are not written.
struct MaskedLightEntry {
    uint32_t unk_0 = 0;          // +0x00
    uint32_t pad_4 = 0;          // +0x04: not written
    uint64_t unk_8 = 0;          // +0x08
    uint32_t unk_10 = 0;         // +0x10
    uint32_t pad_14 = 0;         // +0x14: not written
    uint64_t unk_18 = 0;         // +0x18
    uint32_t unk_20 = 0;         // +0x20
    uint32_t pad_24 = 0;         // +0x24: not written
    uint64_t unk_28 = 0;         // +0x28
    uint64_t unk_30 = 0;         // +0x30
    uint8_t unk_38 = 0;          // +0x38
    uint8_t pad_39[3] = {};      // +0x39..+0x3b: not written
    uint8_t unk_3c[0x18] = {};   // +0x3c..+0x53 (three x stores)
    uint8_t unk_54 = 0;          // +0x54
    uint8_t pad_55[3] = {};      // +0x55..+0x57: not written
    float unk_58[2] = {};        // +0x58: {1.0, 100.0}
    float unk_60[2] = {};        // +0x60: {1.0, 0.7 (0x3f333333)}
};
static_assert(sizeof(MaskedLightEntry) == 0x68);
static_assert(offsetof(MaskedLightEntry, unk_3c) == 0x3c && offsetof(MaskedLightEntry, unk_54) == 0x54);
static_assert(offsetof(MaskedLightEntry, unk_58) == 0x58 && offsetof(MaskedLightEntry, unk_60) == 0x60);
constexpr int32_t kMaskedLightCount = 14;   // 0x5b0 / 0x68
constexpr uint64_t kMaskedLightBytes = 0x5b0;

/// The defaults of a new entry: the fields the init stores (the pad_ bytes keep the allocation's contents)
void masked_light_entry_store_defaults(MaskedLightEntry& e);

/// f_809cd440 (cfg): cfg +0x18c8 == 2 ? 2 : (cfg +0x18c8 == 1)
uint32_t static_depth_shadow_mode(const ShadowModuleConfig& config);

// ---- hooks ----------------------------------------------------------------------------------------------------

/// The engine address of A + offset (a sub-object of the module the port does not model)
void* shadow_module_member(ShadowModuleSetup& module, uint64_t offset);
constexpr uint64_t kStaticDepthParamObject = 0xe48;   // registered as "static_depth_shadow_parameter"
constexpr uint64_t kStaticDepthLightName = 0xe80;     // its "light_name" string parameter
/// f_8005ea70 (allocator, size, align, 0): allocate from allocator (null: the thread's default; the heap root
/// unset: aligned_alloc)
void* shadow_heap_alloc_array(void* heap, uint64_t size, uint64_t align);
/// f_8005ebe0 (size, allocator, align)
void* shadow_heap_alloc(uint64_t size, void* heap, uint64_t align);
/// f_80723d70 (A+0x18, object, &name): registers a parameter object under name
void shadow_module_register_object(ShadowModuleSetup& module, void* object, const char* name);
/// f_809ccb40 (owner, node): unlinks node (next at +0x20) from owner's list (head +8, tail +0x10)
void shadow_param_list_unlink(void* owner, void* node);
/// f_809cda70 (param, &empty 0x20-byte fixed string, &name, &name, owner): a string parameter, default ""
void shadow_string_param_init(void* param, const char* name, void* owner);
/// f_80cfcd20 (param, &name, &label, &"" (g_83cfdd43), owner): a value parameter (its value at param + 0x18)
void shadow_value_param_init(void* param, const char* name, const char* label, void* owner);
/// f_809eb1c0 (A+0x608, &desc, heap): the static depth shadow
void static_depth_shadow_init(ShadowModuleSetup& module, const StaticDepthShadowDesc& desc, void* heap);
/// f_80cfa390 (P): a projection shadow's constructor (ProjectionShadowOffset::kSize bytes)
void projection_shadow_construct(uint8_t* shadow);
/// f_80cfd9c0 (o) and f_809e8e10 (o, view count, heap): the SSAO object's constructor and init
void ssao_construct(void* ssao);
void ssao_init(void* ssao, uint32_t view_count, void* heap);
constexpr uint64_t kSsaoBytes = 0x7f0;
constexpr uint64_t kSsaoParamObject = 0x470;    // the object registered as "ssao_parameter"
/// f_836224e0 (entry, view count, A, heap): a masked light entry's init
void masked_light_entry_init(MaskedLightEntry* entry, uint32_t view_count, ShadowModuleSetup& module, void* heap);
/// f_83625760 (o) and f_83625940 (o, view count, 0x80, heap): the shadow mask object
void shadow_mask_construct(void* mask);
void shadow_mask_init(void* mask, uint32_t view_count, uint32_t arg, void* heap);
constexpr uint64_t kShadowMaskBytes = 0x600;
constexpr uint32_t kShadowMaskArg = 0x80;
/// agl_shpp_params_ctor 0x80cfaed0 (o) and f_809cd720 (o, view count, heap): the shadow pre-pass parameters
void shadow_pre_pass_construct(void* params);
void shadow_pre_pass_init(void* params, uint32_t view_count, void* heap);
constexpr uint64_t kShadowPrePassBytes = 0x5f8;
/// f_809cd5a0 (A): the init's last call (meaning U)
void shadow_module_init_finish(ShadowModuleSetup& module);

// ---- the functions --------------------------------------------------------------------------------------------

/// shadow_module_init 0x809cccd8..0x809cd41c (A, view count, heap = [x4+8])
void shadow_module_init_tail(ShadowModuleSetup& module, uint32_t view_count, void* heap);

/// shadow_module_init 0x809ccbc0 whole (A = x0, view count = w1, x2, x3, heap = [x4+8])
void shadow_module_init(ShadowModuleSetup& module, uint32_t view_count, const void* arg2, const void* arg3,
                        void* heap);

}  // namespace hr::port::shadow
