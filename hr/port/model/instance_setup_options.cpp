// Verified against 0x80513984..0x80513a50, 0x8051404c..0x80514ce4 by line on 2026-11-27: 1 deviation fixed
#include "port/model/instance_setup_options.h"

#include <cfloat>
#include <cstring>

#include "port/model/variant_flag.h"

namespace hr::port::model {
namespace {

/// The engine's inlined bounded strcmp: pointer-equal is equal; otherwise equal when both reach the same NUL
/// within 0x400001 bytes (running out of the count is unequal)
bool name_equal(const char* a, const char* b) {
    if (a == b) return true;
    for (uint64_t i = 0; i < 0x400001; ++i) {
        if (a[i] != b[i]) return false;
        if (a[i] == 0) return true;
    }
    return false;
}

/// Mark a material of a set changed: set +0x21 bit 0, the entry's flags bit 1
void mark(PassMaterialSet& set, uint64_t k) {
    set.flags |= kMaterialSetRebuild;
    set.materials[k].flags |= MaterialFlag::kRebuild;
}

/// Write bit `bit` of a word to `value` (bit 0), marking the material when it changed
void write_bit(PassMaterialSet& set, uint64_t k, uint32_t& word, int bit, uint32_t value) {
    if (((word >> bit) & 1u) == (value & 1u)) return;
    word = (word & ~(1u << bit)) | ((value & 1u) << bit);
    mark(set, k);
}

void write_state(PassMaterialSet& set, uint64_t k, int bit, uint32_t value) {
    write_bit(set, k, set.materials[k].state, bit, value);
}

void write_flag(PassMaterialSet& set, uint64_t k, int bit, uint32_t value) {
    write_bit(set, k, set.materials[k].flags, bit, value);
}

/// Set MaterialSetEntry::pass_flags (+0xe) bit `bit` if clear, marking the material
void set_pass_flag(PassMaterialSet& set, uint64_t k, int bit) {
    uint16_t& w = set.materials[k].pass_flags;
    if ((w >> bit) & 1u) return;
    w = uint16_t(w | (1u << bit));
    mark(set, k);
}

/// The option's text, or "" ([g_84c9dad0]) when the material has none
const char* option_text_or_empty(const MaterialResource* src, const OptionName& name) {
    const char* s = material_option_string(src, &name);
    return s != nullptr ? s : "";
}

/// The render info's first value's first character is '1' (0 when there is no value)
uint32_t render_info_is_1(const MaterialResource& src, const OptionName& name) {
    const uint8_t* value = material_render_info(src, name);
    return (value != nullptr && value[2] == '1') ? 1u : 0u;
}

/// The inlined lookup. check_count: the value count is tested (r_cube_map_force, r_indirect_*, r_polygon_offset_force);
/// the r_nbake_cast_ao copy (0x805148e8) reads the first value's pointer without it
const uint8_t* render_info_lookup(const MaterialResource& material, const OptionName& name, bool check_count) {
    const RenderInfoSet* res = material.render_info;
    if (res->owner == nullptr || *res->owner == nullptr) return nullptr;
    const ResDic* dic = (*res->owner)->dic;
    if (dic == nullptr) return nullptr;
    const ResDicEntry* e = dic->entries;
    const uint32_t len = uint32_t(name.length);
    const uint8_t* key = reinterpret_cast<const uint8_t*>(name.text);

    uint16_t idx = e[0].children[0];
    int32_t ref = e[idx].ref_bit;
    if (e[0].ref_bit < ref) {                                   // b.ge: the root's bit at or past the first
        for (;;) {
            const int64_t byte = int64_t(ref) >> 3;            // sbfx #3, #0x1d
            uint32_t bit = 0;
            if (uint64_t(len) > uint64_t(byte))                // b.ls: past the key's start reads bit 0
                bit = (key[int64_t(len) - 1 - byte] >> (ref & 7)) & 1u;
            idx = e[idx].children[bit];
            const int32_t next = e[idx].ref_bit;
            const bool down = ref < next;
            ref = next;
            if (!down) break;
        }
    }
    const uint8_t* entry_name = e[idx].key;
    uint16_t entry_len;
    std::memcpy(&entry_len, entry_name, 2);
    if (entry_len != len) return nullptr;
    const int cmp = std::memcmp(entry_name + 2, key, len);
    if (idx == 0 || cmp != 0) return nullptr;
    const uint32_t i = uint32_t(idx) - 1;
    if (check_count && res->value_counts[i] == 0) return nullptr;
    const uint8_t* value;
    std::memcpy(&value, res->values + res->value_offsets[i], sizeof value);
    return value;
}

}  // namespace

const uint8_t* material_render_info(const MaterialResource& material, const OptionName& name) {
    return render_info_lookup(material, name, true);
}

uint32_t instance_setup_extent_flag(const InstanceSetupOptionContext& setup, ModelUnitSetup& model,
                                    uint8_t* info_bytes, uint32_t& info_flags) {
    // -- 0x80513984..0x805139bc: the bounding box (min xyz, max xyz), empty when no shape is visible
    float box[6] = {FLT_MAX, FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX, -FLT_MAX};
    float dx = 0, dz = 0, dy = 0;
    if (model.visible_count != 0) {
        model_bounds_get(model, box, 0);
        dx = box[3] - box[0];
        dz = box[5] - box[2];
        dy = box[4] - box[1];
    }
    // -- 0x805139d8..0x80513a50: the longest side (fcsel gt: a NaN takes the second) against far_extent
    float e = (dx > dz) ? dx : dz;
    e = (e > dy) ? e : dy;
    const float minus_one = -1.0f;
    for (uint64_t off = 0x48; off <= 0x80; off += 4) std::memcpy(info_bytes + off, &minus_one, 4);
    uint32_t far = (model.query_flags & 8u) == 0 ? 1u : 0u;
    if (!(e < setup.far_extent)) far = 1;                      // csinc mi: NaN is far
    far |= (info_flags & InfoFlag::kFarSource) >> 7;
    info_flags = far != 0 ? (info_flags | InfoFlag::kFar) : (info_flags & 0xffdfff7fu);
    return far;
}

MaterialLoopResult instance_setup_material_options(const InstanceSetupOptionContext& setup,
                                                   const GfxConfigOptions& config, ModelUnitSetup& model,
                                                   PassMaterialSet& model_set, ModelUnitSetup& unit,
                                                   PassMaterialSet& unit_set, ModelInfo& info,
                                                   uint32_t& info_flags, uint32_t far) {
    MaterialLoopResult out;
    // -- 0x8051404c..0x8051409c: the info flags as they were before the loop
    const uint32_t snapshot = info_flags;
    const uint32_t forced = snapshot & InfoFlag::kForceOccluder;
    const int32_t count = model_material_count(unit);
    uint32_t water_behave_any = 0, water_volume_any = 0, behave7_any = 0;
    if (count < 1) {
        // 0x80515ffc
        info_flags = (info_flags & ~InfoFlag::kWaterBehaveOnly) & 0x7ffbffffu;
        return out;
    }

    for (uint64_t k = 0; k < uint64_t(uint32_t(count)); ++k) {
        // -- 0x805140a0..0x80514144: the record, the material, its shading
        ModelInfoRecord& rec = info.records[k < info.record_count ? k : 0];
        rec.flags = 0;
        const UnitMaterial* m = unit.material_pointers != nullptr ? unit.material_pointers[k] : &unit.materials[k];
        const MaterialResource* src = m->resource->option_source;
        const int32_t ki = int32_t(k);

        bool is_model = src->shading_hash == kShadingModel.hash && name_equal(src->shading_name, kShadingModel.text);
        bool is_terrain = !is_model && src->shading_hash == kShadingTerrainGround.hash &&
                          name_equal(src->shading_name, kShadingTerrainGround.text);

        if (is_terrain) {
            // -- terrain (0x805156fc..): the soft edge blend into state bit 5
            const uint32_t soft = material_option_bool(src, &kOptionSoftedgeBlend);
            write_state(model_set, k, 5, soft);
        } else if (is_model) {
            // -- 0x80514148..0x805142dc: the options read by bool, in the engine's order
            rec.flags = RecordFlag::kModelShading;
            const char* attribute = material_option_string(src, &kOptionMaterialAttribute);
            const uint32_t attribute_set = (attribute == nullptr || !name_equal(attribute, "0")) ? 1u : 0u;
            const uint32_t inner = material_option_bool(src, &kOptionInnerMaterial);
            const uint32_t water_volume = material_option_bool(src, &kOptionWaterVolume);
            const uint32_t water_surface = material_option_bool(src, &kOptionWaterVolumeSurface);
            const uint32_t after_opa = material_option_bool(src, &kOptionIndirectAfterOpa);
            const uint32_t probe = material_option_bool(src, &kOptionInnerMaterialProbe);
            const uint32_t far_material = material_option_bool(src, &kOptionFarMaterial);
            const uint32_t softedge = material_option_bool(src, &kOptionSoftedgeBlend);
            rec.flags = uint16_t((rec.flags & ~RecordFlag::kFarMaterial) |
                                 ((far_material & 1u) ? RecordFlag::kFarMaterial : 0u));

            // -- 0x805142e0..0x80514418: state bit 2 kept only for far attribute materials or r_cube_map_force
            if (model_set.materials[k].state & 4u) {
                const uint32_t cube = render_info_is_1(*src, kRenderCubeMapForce);
                if ((((far & attribute_set) | cube) & 1u) == 0) {
                    model_set.materials[k].state &= ~4u;
                    mark(model_set, k);
                }
            }

            // -- 0x8051441c..: vertex deformation
            const uint32_t deform = material_option_bool(src, &kOptionVertexDeformation);
            uint32_t type3 = 0;
            if (deform & 1u) {
                const char* type = material_option_string(src, &kOptionVertexDeformationType);
                if (type != nullptr) {
                    if (name_equal(type, "0")) out.deform_type0 = 1;
                    else if (name_equal(type, "1")) out.deform_type1 = 1;
                    else type3 = name_equal(type, "3") ? 1u : 0u;
                }
            }
            const uint32_t shadow_only = material_option_bool(src, &kOptionVertexDeformationShadowOnly);
            if (type3 && (shadow_only & 1u)) rec.flags = uint16_t(rec.flags | RecordFlag::kDeformShadowOnly);

            // -- inner / water materials: no view flags 4, 0; no state bits 2, 0, 1; flags bits 6, 7, 8, 10
            if ((inner | water_volume | water_surface | probe) & 1u) {
                model_variant_flag_set(model_set, ki, 4, 0, kAllViews);
                model_variant_flag_set(model_set, ki, 0, 0, kAllViews);
                write_state(model_set, k, 2, 0);
                write_state(model_set, k, 0, 0);
                write_state(model_set, k, 1, 0);
                write_flag(model_set, k, 6, inner);
                write_flag(model_set, k, 7, water_volume);
                write_flag(model_set, k, 8, water_surface);
                write_flag(model_set, k, 10, probe);
                water_volume_any |= water_volume;
                if ((water_volume | water_surface) & 1u) set_pass_flag(unit_set, k, 4);
            }

            // -- the indirect copies and o_indirect_after_opa
            write_flag(model_set, k, 11, render_info_is_1(*src, kRenderIndirectWaterCopyFull));
            write_flag(model_set, k, 12, render_info_is_1(*src, kRenderIndirectXluCopyFull));
            if (after_opa & 1u) {
                model_variant_flag_set(unit_set, ki, 4, 0, kAllViews);
                if (((model_set.materials[k].flags >> 9) & 1u) == 0) {
                    model_set.materials[k].flags |= 1u << 9;
                    mark(model_set, k);
                }
            }

            // -- o_special_material_behave
            const uint32_t polygon_offset = render_info_is_1(*src, kRenderPolygonOffsetForce);
            const char* special = option_text_or_empty(src, kOptionSpecialBehave);
            if (!polygon_offset) {
                const char* water_type = option_text_or_empty(src, kOptionWaterType);
                if (name_equal(special, "2") && name_equal(water_type, "1")) {
                    rec.flags = uint16_t(rec.flags | RecordFlag::kWaterBehave);
                    water_behave_any = 1;
                }
            }
            if (name_equal(special, "5")) {
                rec.flags = uint16_t(rec.flags | RecordFlag::kSpecialBehave5);
                uint32_t& f = model_set.materials[k].flags;
                if ((model_set.materials[k].state & (1u << 20)) == 0 && (f & 0x8000u) == 0) {
                    f |= 0x8000u;
                    mark(model_set, k);
                }
            }
            if (name_equal(special, "4")) {
                const int bit = (softedge & 1u) ? 14 : 13;
                if (((model_set.materials[k].flags >> bit) & 1u) == 0) {
                    model_set.materials[k].flags |= 1u << bit;
                    mark(model_set, k);
                }
            }
            if (name_equal(special, "7")) {
                rec.flags = uint16_t(rec.flags | RecordFlag::kSpecialBehave7);
                behave7_any = 1;
            }

            // -- 0x805148f0..0x80514ba4: occluder materials (r_nbake_cast_ao with IsBakeCaster, state bit 1, the
            //    actor's forced bits)
            const uint8_t* ao = render_info_lookup(*src, kRenderNbakeCastAo, false);   // no value count test
            const uint32_t nbake = (ao != nullptr && name_equal(reinterpret_cast<const char*>(ao + 2), "true")) ? 1u : 0u;
            if (((nbake & (snapshot >> InfoFlag::kBakeCasterBit)) & 1u) || (model_set.materials[k].state & 2u) ||
                forced != 0) {
                rec.flags = uint16_t(rec.flags | RecordFlag::kOccluderAllowed);
                if (config.unk_e30 & 3u) {
                    model_variant_flag_set(model_set, ki, 0, 0, kAllViews);
                    model_variant_flag_set(model_set, ki, 1, 0, kAllViews);
                    if (src->unk_160 & 0xcu) set_pass_flag(unit_set, k, 2);   // 0x8051673c
                    if (src->unk_160 & 1u) {
                        write_state(model_set, k, 0, 1);
                        set_pass_flag(unit_set, k, 2);
                    }
                    if (src->unk_160 & 2u) {
                        write_state(model_set, k, 1, 1);
                        set_pass_flag(unit_set, k, 2);
                    }
                }
                out.occluder_allowed = 1;                       // 0x80514ba0
            }
            if (((snapshot >> InfoFlag::kFarActorBit) & 1u) || src->unk_15b == 3) {
                rec.flags = uint16_t(rec.flags | RecordFlag::kOccluderAllowed);
                out.occluder_allowed = 1;                       // 0x8051528c
            }
            if (src->unk_160 & 0x2au) set_pass_flag(unit_set, k, 6);

            // -- 0x80514990..0x80514c8c (hooked), then the actor's force indoor / outdoor parameters
            instance_setup_view_param_sync(config, unit);
            if (info_flags & InfoFlag::kForceIndoor) {
                const int32_t n = model_material_count(model);
                for (int32_t i = 0; i < n; ++i) {
                    const int32_t p = model_material_param_index(model, i, &kParamForceIndoor);
                    if (p != -1) model_material_param_bool_set(model, i, p, 1);
                }
            } else if (info_flags & InfoFlag::kForceOutdoor) {
                const int32_t n = model_material_count(model);
                for (int32_t i = 0; i < n; ++i) {
                    const int32_t p = model_material_param_index(model, i, &kParamForceOutdoor);
                    if (p != -1) model_material_param_bool_set(model, i, p, 1);
                }
            }
            // -- 0x805149c0: the soft edge blend into state bit 5
            write_state(model_set, k, 5, softedge);
        }

        // -- 0x805149f0..0x80514a48: p_bake_develop
        float bake = 0.0f;
        if (setup.bake_develop == 1) bake = (material_option_bool(src, &kOptionBakeTexture) & 1u) ? 1.0f : 0.0f;
        const int32_t p = model_material_param_index(model, ki, &kParamBakeDevelop);
        if (p != -1) model_material_param_float_set(model, ki, p, bake);
    }

    // -- 0x80514c9c..0x80514ce4: the summary bits
    const uint32_t behave_only = ((water_volume_any | ~water_behave_any) & 1u) == 0;
    const uint32_t base = behave_only ? (info_flags | InfoFlag::kWaterBehaveOnly)
                                      : (info_flags & ~InfoFlag::kWaterBehaveOnly);
    info_flags = ((behave7_any & 1u) ? InfoFlag::kSpecialBehave7 : 0u) |
                 ((water_volume_any & 1u) ? InfoFlag::kWaterVolume : 0u) | (base & 0x7ffbffffu);
    return out;
}

}  // namespace hr::port::model
