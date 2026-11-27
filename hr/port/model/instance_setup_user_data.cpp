// Verified against model_instance_setup 0x80513a54..0x80514048 (with its out-of-line blocks) and 0x80514ce8..0x80514db8 by line on 2026-11-27: 0 deviations fixed
// model_instance_setup's user data look-ups and the material state bit 24; the spans are in
// model/instance_setup_user_data.h. Exactness: the trie walk's byte index is signed (asr, sxtw) and compared unsigned
// with the length (b.ls: past the key reads bit 0); the skin count maximum is a signed csel gt over bytes; the
// deviation count is tested signed (b.lt #1) then clamped unsigned (csel lo #0xf); the values are copied as words.
#include "port/model/instance_setup_user_data.h"

#include <cstring>

#include "port/model/setup_hooks.h"

namespace hr::port::model {

uint32_t user_data_find(const ResDic& dic, const UserDataName& name) {
    const ResDicEntry* e = dic.entries;                                   // x21 = dic + 8
    const uint64_t len = name.length;                                     // ldr w2 (zero-extended)
    const uint8_t* key = reinterpret_cast<const uint8_t*>(name.text);
    uint32_t idx = e[0].children[0];                                      // ldrh [x23 = x21 + 4]
    int32_t ref = e[idx].ref_bit;
    if (e[0].ref_bit < ref) {                                             // cmp w26, w28; b.ge
        for (;;) {
            const int64_t byte = int64_t(ref >> 3);                       // asr w, #3; sxtw
            uint32_t bit = 0;                                             // the out-of-line mov x11, xzr
            if (len > uint64_t(byte))                                     // cmp x2, w11, sxtw; b.ls
                bit = (key[int64_t(len) + ~int64_t(ref >> 3)] >> (uint32_t(ref) & 7)) & 1u;   // sbfx; mvn; lsr
            idx = e[idx].children[bit];
            const int32_t next = e[idx].ref_bit;
            const bool down = ref < next;                                 // cmp; b.lt
            ref = next;
            if (!down) break;
        }
    }
    const uint8_t* entry_name = e[idx].key;
    uint16_t entry_len;
    std::memcpy(&entry_len, entry_name, 2);
    if (uint32_t(len) != entry_len) return 0;                             // cmp w2, w9; b.ne
    const int cmp = std::memcmp(entry_name + 2, key, len);
    if (idx == 0 || cmp != 0) return 0;                                   // cbz w22; cbnz w0
    return idx;
}

ModelUnitSetup* instance_setup_user_data(ModelUnitSetup& model, UnitInfoLod& info) {
    // -- 0x80513a54..0x80513a7c: the ModelUnit cast (the guard's init not ported)
    ModelUnitSetup* unit = model_unit_type_cast(&model);
    if (unit == nullptr) return nullptr;                                  // cbz x0 -> the setup's return

    // -- 0x80513a80..0x80513b08: the deviation mode from the largest vertex skin count
    if (info.deviation_mode != DeviationMode::kDisabled) {
        if (model_shape_item_count(*unit) >= 1) {                         // blr +0x1e8; b.lt
            int32_t most = 0;
            int64_t k = 0;
            do {
                const int32_t skin = unit->shape_entries[k].shape->resource->fshp->vertex->skin_count;
                most = skin > most ? skin : most;                         // csel gt
                k++;
            } while (k < int64_t(model_shape_item_count(*unit)));         // cmp x22, w0, sxtw; b.lt
            if (uint32_t(most) > kSkinHighAbove) info.deviation_mode = DeviationMode::kSkinHigh;   // b.hi
            else if (uint32_t(most) >= kSkinLowFrom && info.deviation_mode == DeviationMode::kNone)
                info.deviation_mode = DeviationMode::kSkinLow;            // ccmp hs; b.eq
        }
    }

    // -- 0x80513b0c..0x80513b28: the user data dictionary ([[[unit+0xd8]+0x60]+0x10]+0x58)
    const ModelResFile* res = unit->model_file->info->res;
    const ResDic* dic = res->user_data_dic;
    if (dic == nullptr) return unit;                                      // cbz x21 -> 0x8051404c
    auto first_value = [&](uint32_t idx) { return res->user_data[idx - 1].values[0]; };   // [[x20+0x50]+0x40(i-1)+8]

    // has_only_cube_map_lod (0x80513b2c..0x80513bcc, 0x805157e4)
    if (user_data_find(*dic, kUserHasOnlyCubeMapLod) != 0) info.flags |= 1u << LodInfoFlag::kOnlyCubeMapLodBit;

    // disable_deviation (0x80513bd0..0x80513c74, 0x805156c0..0x805156dc)
    if (const uint32_t i = user_data_find(*dic, kUserDisableDeviation); i != 0) {
        if (first_value(i) != 0) info.deviation_mode = DeviationMode::kDisabled;               // cbnz w8
        else if (info.deviation_mode == DeviationMode::kSkinHigh && model.lod_count <= kDisableMaxLodCount)
            info.deviation_mode = DeviationMode::kDisabled;               // ldrb [x19+0x17]; cmp #3; b.hi
    }

    // lod_max_deviation (0x80513c78..0x80513d40)
    if (const uint32_t i = user_data_find(*dic, kUserLodMaxDeviation); i != 0) {
        const ModelUserData& ud = res->user_data[i - 1];
        const int32_t count = ud.count;                                   // ldr w10 [+0x10]
        if (count >= 1) {                                                 // cmp #1; b.lt
            const uint32_t n = uint32_t(count) < 0xf ? uint32_t(count) : 0xf;   // csel lo
            for (uint64_t j = 0; j != n; j++)                             // ldr s0; str s0 (bits)
                std::memcpy(&info.max_deviation[j], &ud.values[j], 4);
        }
    }

    // the cube map level: the LOD count - 1, or lod_cube_map_level (0x80513d44..0x80513e14)
    info.cube_map_level = uint8_t(model.lod_count - 1);                   // ldrb [x19+0x17]; sub; strb
    if (const uint32_t i = user_data_find(*dic, kUserLodCubeMapLevel); i != 0)
        info.cube_map_level = uint8_t(first_value(i));                    // strb w8

    // lod_force_skinning_low_scale (0x80513e18..0x80513ea4, 0x805166f8..0x80516790)
    if (const uint32_t i = user_data_find(*dic, kUserLodForceSkinningLowScale); i != 0)
        if (first_value(i) != 0 && info.deviation_mode == DeviationMode::kNone)
            info.deviation_mode = DeviationMode::kSkinLow;

    // lod_ignore_low_resolutions_for_handheld (0x80513ea8..0x80513f34, 0x80515350..0x8051538c)
    if (const uint32_t i = user_data_find(*dic, kUserLodIgnoreLowResHandheld); i != 0) {
        const uint32_t bit = 1u << LodInfoFlag::kIgnoreLowResHandheldBit;
        info.flags = first_value(i) == 0 ? (info.flags & ~bit) : (info.flags | bit);   // csel eq
    }

    // lod_force_level_ride (0x80513f38..0x80513fc4, 0x805159e8..0x80515a10)
    if (const uint32_t i = user_data_find(*dic, kUserLodForceLevelRide); i != 0)
        info.force_level_ride = uint8_t(first_value(i));

    // lod_ignore_fovy_scale_timeline (0x80513fc8..0x80514048, 0x805157b0..0x805157d4)
    if (const uint32_t i = user_data_find(*dic, kUserLodIgnoreFovyTimeline); i != 0)
        if (first_value(i) != 0) info.flags |= 1u << LodInfoFlag::kIgnoreFovyTimelineBit;
    return unit;
}

void instance_setup_material_state(ModelUnitSetup& model, PassMaterialSet& unit_set, uint32_t info_flags) {
    // -- 0x80514ce8..0x80514d20: the cast (its result x20 not null-tested), the material count on the model
    ModelUnitSetup* unit = model_unit_type_cast(&model);
    const int32_t count = model_material_count(model);                    // blr [[x19]+0xc8]
    if (count < 1) return;                                                // b.lt
    const uint64_t n = uint32_t(count);                                   // mov w10, w0
    if (((info_flags >> kInfoMaterialStateBit) & 1u) == 0) {              // tbnz w21, #0x10
        // 0x80514d30..0x80514d54, 0x80515218..0x80515240: clear bit 24 everywhere
        for (uint64_t k = 0; k != n; k++) {
            MaterialSetEntry& m = unit_set.materials[k];
            if ((m.state & kMaterialStateBit24) == 0) continue;           // tbnz #0x18
            m.state &= ~kMaterialStateBit24;
            unit_set.flags |= kMaterialSetRebuild;                        // +0x21 bit 0
            unit_set.materials[k].flags |= MaterialFlag::kRebuild;       // +4 bit 1
        }
        return;
    }
    // 0x80514d58..0x80514db8, 0x80515244..0x80515274, 0x80516270: bit 24 = the resource's +0x208 bit 12 clear
    for (uint64_t k = 0; k != n; k++) {
        const UnitMaterial* material = unit->material_pointers != nullptr ? unit->material_pointers[k]   // [x20+0x110]
                                                                          : &unit->materials[k];         // +0x108
        const uint32_t w = material->resource->option_source->unk_208;    // [[[mat]]+0x88]+0x208
        MaterialSetEntry& m = unit_set.materials[k];
        const uint32_t want = (w & kResource208Bit12) == 0 ? 1u : 0u;     // cset eq
        if (want == ((m.state & kMaterialStateBit24) >> 24)) continue;    // cmp w17, w18, lsr #24
        m.state = (m.state & ~kMaterialStateBit24) | ((w & kResource208Bit12) == 0 ? kMaterialStateBit24 : 0u);
        unit_set.flags |= kMaterialSetRebuild;
        unit_set.materials[k].flags |= MaterialFlag::kRebuild;
    }
}

}  // namespace hr::port::model
