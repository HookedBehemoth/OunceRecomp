// Verified against shadow_module_init 0x809ccbc0 (0x809cccd8..0x809cd41c and the whole-function wrapper) by line on 2026-11-27: 1 deviations fixed
// shadow_module_init's rest and the whole function; the overview is in shadow/shadow_module_init_tail.h. Exactness:
// the projection count is tested signed (b.lt #1) and multiplied unsigned (umull); the two loops over existing
// arrays take their counts with ldrsw, form the end with smaddl and run do-while until the pointer reaches the end;
// the config pointer [A+8] is re-read where the engine re-reads it (no port effect).
#include "port/shadow/shadow_module_init_tail.h"

#include <bit>
#include <cstdio>
#include <cstring>

namespace hr::port::shadow {

void masked_light_entry_store_defaults(MaskedLightEntry& e) {
    e.unk_0 = 0; e.unk_8 = 0; e.unk_10 = 0; e.unk_18 = 0; e.unk_20 = 0;       // str w / x per field
    e.unk_28 = 0; e.unk_30 = 0;                                               // stp xzr, xzr [+0x28]
    e.unk_38 = 0;                                                             // strb
    std::memset(e.unk_3c, 0, sizeof e.unk_3c);                                // stur xzr +0x3c, +0x44, +0x4c
    e.unk_54 = 0;                                                             // strb
    e.unk_58[0] = 1.0f; e.unk_58[1] = 100.0f;                                // x 0x42c800003f800000
    e.unk_60[0] = 1.0f; e.unk_60[1] = std::bit_cast<float>(0x3f333333u);     // x 0x3f3333333f800000
}

uint32_t static_depth_shadow_mode(const ShadowModuleConfig& config) {
    const uint32_t w = config.unk_18c8;
    return w == 2 ? w : (w == 1 ? 1u : 0u);                                   // cset eq; csel eq
}

static void store_f32(uint8_t* p, float v) { std::memcpy(p, &v, 4); }

void shadow_module_init_tail(ShadowModuleSetup& module, uint32_t view_count, void* heap) {
    const ShadowModuleConfig* cfg = module.config;

    // -- 0x809cccd8..0x809ccda8: the static depth shadow
    if (cfg->create_static_depth_shadow == 1) {
        void* param = shadow_module_member(module, kStaticDepthParamObject);
        shadow_module_register_object(module, param, "static_depth_shadow_parameter");
        shadow_string_param_init(shadow_module_member(module, kStaticDepthLightName), "light_name", param);
        StaticDepthShadowDesc desc;                                           // f_809ccba0, then every field
        desc.unk_10 = static_depth_shadow_mode(*cfg);
        desc.unk_0 = cfg->unk_18e8;
        desc.unk_4 = cfg->unk_1908;
        desc.unk_8 = cfg->unk_fe8;
        desc.unk_c = cfg->unk_fec;
        static_depth_shadow_init(module, desc, heap);
        cfg = module.config;
        module.unk_e24 = cfg->unk_19b8;
        module.flags_234 = uint16_t(module.flags_234 | 1u);
        module.unk_e28 = cfg->unk_19d8;
    }

    // -- 0x809ccdac..0x809ccdf8: the projection shadows' array
    const int32_t num = cfg->projection_shadow_num;                           // ldr w24 [+0x1f38]
    if (num >= 1) {                                                           // cmp #1; b.lt
        uint8_t* array = static_cast<uint8_t*>(
            shadow_heap_alloc_array(heap, uint64_t(uint32_t(num)) * ProjectionShadowOffset::kSize, 8));   // umull
        if (array != nullptr) {
            uint8_t* p = array;
            uint64_t left = uint32_t(num);
            do {
                projection_shadow_construct(p);
                p += ProjectionShadowOffset::kSize;
            } while (--left != 0);
            module.projection_shadow_count = num;
            module.projection_shadows = array;
        }
    }

    // -- 0x809ccdfc..0x809ccf58: each projection shadow's parameters
    if (const int64_t count = module.projection_shadow_count; int32_t(count) != 0) {   // ldrsw; cbz w8
        using namespace ProjectionShadowOffset;
        uint8_t* p = module.projection_shadows;
        uint8_t* const end = p + count * int64_t(kSize);                     // smaddl
        int32_t i = 0;
        do {
            char name[0x20];                                                  // f_8022a4b0: a 0x20-byte fixed string
            std::snprintf(name, sizeof name, "projection_shadow_%d", i);
            shadow_param_list_unlink(p, p + kParamObject);
            name[sizeof name - 1] = 0;                                        // strb wzr [buf + cap - 1]
            shadow_module_register_object(module, p + kParamObject, name);
            shadow_string_param_init(p + kName, "proj_name", p + kParamObject);
            shadow_value_param_init(p + kDensity, "density", "濃さ", p + kParamObject);
            store_f32(p + kDensity + kParamValue, 1.0f);                     // str w28 [+0x500]
            shadow_value_param_init(p + kDensityDrc, "density_drc", "濃さ（DRC）", p + kParamObject);
            store_f32(p + kDensityDrc + kParamValue, 1.0f);                  // [+0x520]
            shadow_value_param_init(p + kUseDensityDrc, "use_density_drc", "濃さとTVとDRCでわける", p + kParamObject);
            p[kUseDensityDrc + kParamValue] = 0;                              // strb wzr [+0x540]
            i++;
            p += kSize;
        } while (p != end);
    }

    // -- 0x809ccf5c..0x809ccfc0: the SSAO object
    cfg = module.config;
    if ((cfg->create_ssocclusion & 1u) != 0) {                                // tbz #0
        void* o = shadow_heap_alloc(kSsaoBytes, heap, 8);
        ssao_construct(o);
        module.ssao = o;
        ssao_init(o, view_count, heap);
        uint8_t* s = static_cast<uint8_t*>(module.ssao);
        shadow_param_list_unlink(s, s + kSsaoParamObject);
        shadow_module_register_object(module, static_cast<uint8_t*>(module.ssao) + kSsaoParamObject, "ssao_parameter");
        cfg = module.config;
    }

    // -- 0x809ccfc4..0x809ccfcc, 0x809cd03c..0x809cd078, 0x809cd0b4..0x809cd410: the masked light entries
    if (cfg->create_masked_light == 1 && cfg->create_light_pre_pass == 1) {
        auto* entries = static_cast<MaskedLightEntry*>(shadow_heap_alloc_array(heap, kMaskedLightBytes, 8));
        MaskedLightEntry* end;
        bool run = true;
        if (entries == nullptr) {                                             // cbnz x0
            const int64_t count = module.masked_light_count;                  // ldrsw
            if (int32_t(count) == 0) run = false;                             // cbz w8
            entries = module.masked_lights;
            end = entries + count;                                            // smaddl x23, w8, #0x68
        } else {
            for (int32_t k = 0; k < kMaskedLightCount; k++) masked_light_entry_store_defaults(entries[k]);
            end = entries + kMaskedLightCount;
            module.masked_light_count = kMaskedLightCount;
            module.masked_lights = entries;
        }
        if (run) {
            MaskedLightEntry* e = entries;
            do {
                masked_light_entry_init(e, view_count, module, heap);
                e++;
            } while (e != end);
        }
    }

    // -- 0x809ccfd0..0x809ccfdc, 0x809cd07c..0x809cd0b0: the shadow mask
    cfg = module.config;
    if (cfg->create_shadow_mask == 1) {
        void* o = shadow_heap_alloc(kShadowMaskBytes, heap, 8);
        shadow_mask_construct(o);
        module.shadow_mask = o;
        shadow_mask_init(o, view_count, kShadowMaskArg, heap);
        cfg = module.config;
    }

    // -- 0x809ccfe0..0x809cd014: the shadow pre-pass parameters
    if (cfg->create_shadow_pre_pass == 1) {
        void* o = shadow_heap_alloc(kShadowPrePassBytes, heap, 8);
        shadow_pre_pass_construct(o);
        module.shadow_pre_pass = o;
        shadow_pre_pass_init(o, view_count, heap);
    }

    // -- 0x809cd018..0x809cd01c
    shadow_module_init_finish(module);
}

void shadow_module_init(ShadowModuleSetup& module, uint32_t view_count, const void* arg2, const void* arg3,
                        void* heap) {
    shadow_module_init_views(module, view_count, arg2, arg3, heap);          // both exits reach 0x809cccd8
    shadow_module_init_tail(module, view_count, heap);
}

}  // namespace hr::port::shadow
