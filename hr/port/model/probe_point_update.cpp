// Verified against model_probe_point_update 0x8050d9f0..0x8050ecf4 by line on 2026-11-27: 0 deviations fixed; see the
// header. Bitwise 2026-11-27: the box centre's fadd / fmul / fmadd (0x8050e154..0x8050e1cc) on math/a64_arith.h (NaN
// results A64's; x86 had differed on 2623 of 20000 cases).
#include "port/model/probe_point_update.h"

#include <bit>
#include <cmath>
#include <cstring>

#include "port/foliage/param_id_lookup.h"
#include "port/math/a64_arith.h"
#include "port/model/material_param_by_name.h"

namespace hr::port::model {

namespace {

/// P = [[AM+0]+0x10], the default object when it is null or -1 (add x8, x20, #1; cmp x8, #1; b.ls)
const ModelControllerParams& controller_params(const ProbeModelResource& r) {
    if (std::bit_cast<uintptr_t>(r.params) + 1 <= 1) return probe_default_controller_params();
    return *r.params;
}

/// ML: [AM+8] null -> null, else its vfunc +0xf8
ProbeModelList* model_list(ProbeActorModel* am) {
    if (!am || !am->object) return nullptr;
    return probe_model_object_list(*am->object);
}

/// A typed array's value at an index slot: present when 0 <= index < count and the data is non-null (tbnz #31;
/// cmp; b.ge; cbz)
template <class T>
const T* controller_value(const ControllerArray<T>& a, const ControllerIndexEntry* e) {
    if (!e) return nullptr;
    const int32_t i = e->index;
    if (i < 0 || i >= a.count || !a.data) return nullptr;
    return &a.data[(uint32_t)i];
}

/// The child list's entry j as the loops read it: count and entries re-read, j at or past the count reads entry 0
/// (ldr w8 [+0x20]; ldr x9 [+0x28]; cmp x22, x8; csel lo; mul 0x28)
ProbeModelList& child_at(const ProbeChildList& ch, uint64_t j) {
    const uint64_t n = (uint32_t)ch.count;
    return *ch.entries[j < n ? j : 0].list;
}

/// The child loops' gate (cmp x8, #0; ccmp w21, #1, #8, ne; b.lt): entries non-null and count >= 1; the loop bound
/// is the count read here
bool child_loop(const ProbeChildList& ch, uint64_t& n) {
    if (!ch.entries || ch.count < 1) return false;
    n = (uint32_t)ch.count;
    return true;
}

/// Shape user param 7 = the instance words on the units of a list (0x8050df64..0x8050dfb8): a null unit or a failed
/// cast skips it
void write_instance_params(ProbeModelList& ml, int32_t n, const uint32_t words[4]) {
    for (int64_t i = 0; i < n; i++) {
        ModelUnitSetup* u = ml.units[i]->setup;                                   // re-read [x20+0x28]
        if (!u) continue;
        if (ModelUnitSetup* s = probe_unit_as_shape_unit(*u)) shape_user_param_write(*s, 7, words);
    }
}

/// Q+0x40 / +0x44 / bit 6, the material set bit and the LOD table on the units of a list (0x8050dfbc..0x8050e014)
void write_unit_lod(ProbeComponent& c, ProbeModelList& ml, const ControllerFloats& f, const LodManagerParams& m) {
    const int32_t n = ml.count;                                                   // ldr w22 [x20+0x20]
    if (n < 1) return;
    for (int64_t i = 0; i < n; i++) {
        ModelUnitSetup& u = *ml.units[i]->setup;
        if (u.info_holder && u.info_holder->info) {
            UnitInfoLod& q = *u.info_holder->info;
            const uint32_t flags = q.flags;                                       // ldr w9 [x8+0x88]
            q.lod_start_dist_coef = f.lod_start_dist_coef;                        // stp s9, s8, [x8, #0x40]
            q.lod_max_level_dist_scale = f.lod_max_level_dist_scale;
            q.flags = flags | (1u << LodInfoFlag::kControllerCoefsBit);
        }
        if ((u.material_set->flags_2a >> 2) & 1u) c.flags_128 |= ProbeComponentFlag::kMaterialSetBit2;
        model_lod_table_write(m, u, *u.info_holder->info);                        // (Q read unchecked there)
    }
}

/// Shape user param 6 = {slot, 0, 0, 0} on the units of a list (0x8050e09c..0x8050e0f8)
void write_slot_param(ProbeModelList& ml, int32_t n, int32_t slot) {
    const uint32_t words[4] = {(uint32_t)slot, 0, 0, 0};
    for (int64_t i = 0; i < n; i++) {
        ModelUnitSetup* u = ml.units[i]->setup;
        if (!u) continue;
        if (ModelUnitSetup* s = probe_unit_as_shape_unit(*u)) shape_user_param_write(*s, 6, words);
    }
}

/// Q+0x94 and f_80946670 on the units of a list (0x8050ebc4..0x8050ebf4)
void write_env_value(ProbeModelList& ml, int32_t n, int32_t value, uint32_t flag) {
    for (int64_t i = 0; i < n; i++) {
        ModelUnitSetup& u = *ml.units[i]->setup;
        if (u.info_holder && u.info_holder->info) u.info_holder->info->env_lod_mode = value;
        if (flag & 1u) probe_material_set_80946670(u.material_set, 0, 0, -1);
    }
}

}  // namespace

const ControllerIndexEntry* controller_index_find(const ControllerIndex& ix, uint32_t key) {
    if (!ix.entries || ix.capacity == 0) return nullptr;
    const uint32_t cap = ix.capacity;
    int32_t i = (int32_t)(key % cap);                                             // udiv; msub
    const int32_t start = i;
    for (;;) {
        const ControllerIndexEntry& e = ix.entries[(int64_t)i];                   // sbfiz x13, x12, #3, #32
        if (e.key == 0) return nullptr;
        if (e.key == key) return &e;
        const int32_t next = (int32_t)((uint32_t)i + 1u);
        i = next >= (int32_t)cap ? 0 : next;                                      // cmp w13, w9; csinc ge
        if (i == start) return nullptr;
    }
}

ControllerFloats controller_floats(const ModelControllerParams& p) {
    ControllerFloats f;
    if (!p.float_index.entries || p.float_index.capacity == 0) return f;          // 0x8050e7d4 / 0x8050dc84
    for (int k = 0; k < 4; k++)
        if (const float* v = controller_value(p.floats, controller_index_find(p.float_index,
                                                                                ControllerKey::kGeneralInstanceParam[k])))
            f.instance_param[k] = *v;
    if (const float* v = controller_value(p.floats, controller_index_find(p.float_index,
                                                                            ControllerKey::kLodMaxLevelDistScale)))
        f.lod_max_level_dist_scale = *v;                                          // s8
    if (const float* v = controller_value(p.floats, controller_index_find(p.float_index,
                                                                            ControllerKey::kLodStartDistCoef)))
        f.lod_start_dist_coef = *v;                                               // s9
    return f;
}

void probe_box_centre_point(const ProbeActor& a, float out[3]) {
    const float cx = a64::fmul(a64::fadd(a.box_max[0], a.box_min[0]), 0.5f);     // fadd s0, s3, s0; fmul
    const float cy = a64::fmul(a64::fadd(a.box_max[1], a.box_min[1]), 0.5f);
    const float cz = a64::fmul(a64::fadd(a.box_max[2], a.box_min[2]), 0.5f);
    for (int r = 0; r < 3; r++) {
        float v = a64::fmadd(a.rows[r][0], cx, a.translation[r]);                 // fmadd s3, s3, s0, s5
        v = a64::fmadd(a.rows[r][1], cy, v);
        out[r] = a64::fmadd(a.rows[r][2], cz, v);
    }
}

void model_probe_point_update(ProbeComponent& c, const ProbeUpdateEnv& env) {
    // 1. the light time table key (0x8050d9f0..0x8050dab0)
    uint8_t key_present = 0;                                                      // sturb wzr, [x29, #-0x2c]
    uint32_t key_hash = 0;                                                        // str wzr, [sp, #0x30]
    {
        ProbeActorModel* am = c.actor->model;
        if (am && am->resource) {
            const ModelControllerParams& p = controller_params(*am->resource);
            if (const char* const* s = controller_value(
                    p.strings, controller_index_find(p.string_index, ControllerKey::kLightTimeTableParamKey))) {
                key_present = 1;
                key_hash = foliage::murmur3_32(*s, 0);
            }
        }
    }
    const LightTimeTableKey key{&c, &key_present, &key_hash};
    if (ProbeModelList* ml = model_list(c.actor->model)) probe_light_time_table_apply(key, *ml);
    if (ProbeActorModel* am = c.actor->model; am && am->children) {
        uint64_t n;
        if (child_loop(*am->children, n))
            for (uint64_t j = 0; j < n; j++) probe_light_time_table_apply(key, child_at(*am->children, j));
    }

    // 2. the water volume registrations (0x8050dab0..0x8050dac0; the flags re-read after the first)
    if ((c.flags_128 >> ProbeComponentFlag::kWaterVolume0Bit) & 1u) probe_water_volume_register(*c.actor, 0);
    if ((c.flags_128 >> ProbeComponentFlag::kWaterVolume1Bit) & 1u) probe_water_volume_register(*c.actor, 1);

    ControllerFloats f;
    uint32_t words[4];
    bool controller = c.actor->model != nullptr;                                  // cbz -> 0x8050e7c8
    // 3. the environment block (0x8050dacc.., 0x8050e5e4..0x8050e768)
    if (controller && c.actor->model->env) {
        ProbeEnvBlock& e = *c.actor->model->env;
        if (e.record_index != -1) {
            const ProbeEnvTable& t = *env.env_tables[e.record_table == 0 ? 0 : 1];
            const uint32_t idx = (uint32_t)e.record_index;
            if (ProbeEnvRecord* r = t.slots[(int32_t)(idx < t.count ? idx : 0)].record) {
                c.flags_128 |= ProbeComponentFlag::kEnvRecord;
                c.env_record_set = 1;
                c.flags_120 |= 0x10000;
                c.env_record_index = e.record_index;
                if (ProbeModelList* ml = model_list(c.actor->model); ml && ml->count >= 1) {
                    const int32_t n = ml->count;
                    for (int64_t i = 0; i < n; i++) probe_env_record_apply_unit(*r, *ml->units[i]->setup);
                }
                if (ProbeActorModel* am = c.actor->model; am && am->children) {
                    uint64_t n;
                    if (child_loop(*am->children, n))
                        for (uint64_t j = 0; j < n; j++) probe_env_record_apply_list(*r, child_at(*am->children, j));
                }
            }
        }
        const int32_t value = probe_env_node_value(e);
        const uint32_t flag = probe_env_block_flag(e);
        if (ProbeModelList* ml = model_list(c.actor->model); ml && ml->count >= 1)
            write_env_value(*ml, ml->count, value, flag);
        if (!c.actor->model) controller = false;                                  // 0x8050e758 -> 0x8050e7c8
        else if (ProbeChildList* ch = c.actor->model->children) {
            uint64_t n;
            if (child_loop(*ch, n))
                for (uint64_t j = 0; j < n; j++) {
                    ProbeModelList& l = child_at(*ch, j);
                    if (l.count >= 1) write_env_value(l, l.count, value, flag);
                }
            controller = c.actor->model != nullptr;                               // 0x8050ecc8
        }
    }

    // 4. the controller parameters (0x8050dadc..0x8050df24)
    const ProbeModelResource* res = controller ? c.actor->model->resource : nullptr;
    if (res) {
        const ModelControllerParams& p = controller_params(*res);
        if (const uint8_t* b = controller_value(p.bools, controller_index_find(p.bool_index,
                                                                                ControllerKey::kMaterialSwitch))) {
            if (ProbeModelList* ml = model_list(c.actor->model); ml && ml->count >= 1) {
                const int32_t n = ml->count;
                const float v = *b != 0 ? 1.0f : 0.0f;                            // fcsel ne
                for (int64_t i = 0; i < n; i++)
                    model_unit_material_param_set_by_name(*ml->units[i]->unit, v, env.switch_param_name);
            }
            if (ProbeActorModel* am = c.actor->model; am && am->children) {
                uint64_t n;
                if (child_loop(*am->children, n))
                    for (uint64_t j = 0; j < n; j++) probe_switch_apply_list(child_at(*am->children, j), *b);
            }
        }
        f = controller_floats(p);
    }
    for (int k = 0; k < 4; k++) words[k] = std::bit_cast<uint32_t>(f.instance_param[k]);

    // 5. param 7 and the LOD fields, the model's units then each child's (0x8050df24..0x8050e02c, 0x8050e418..)
    const LodManagerParams& m = *env.lod_manager;
    if (ProbeModelList* ml = model_list(c.actor->model); ml && ml->count >= 1) {
        write_instance_params(*ml, ml->count, words);
        write_unit_lod(c, *ml, f, m);
    }
    if (ProbeActorModel* am = c.actor->model; am && am->children) {
        uint64_t n;
        if (child_loop(*am->children, n))
            for (uint64_t j = 0; j < n; j++) {
                ProbeModelList& l = child_at(*am->children, j);
                if (l.count < 1) continue;
                write_instance_params(l, l.count, words);
                write_unit_lod(c, l, f, m);
            }
    }

    // 6. the slot and its point, on allocation only (0x8050e02c..0x8050e1ec)
    if (c.probe_slot == -1) {
        c.probe_slot = probe_points_alloc();
        if (ProbeModelList* ml = model_list(c.actor->model); ml && ml->count >= 1)
            write_slot_param(*ml, ml->count, c.probe_slot);
        if (ProbeActorModel* am = c.actor->model; am && am->children) {
            uint64_t n;
            if (child_loop(*am->children, n))
                for (uint64_t j = 0; j < n; j++) {
                    ProbeModelList& l = child_at(*am->children, j);
                    if (l.count >= 1) write_slot_param(l, l.count, c.probe_slot);
                }
        }
        const bool from_model = probe_point_from_model_global();
        ProbeActorModel& am = *c.actor->model;                                    // ldr x10 [x8+0x270], unchecked
        float point[3];
        if (from_model || am.point_from_model != 0) {
            float p[4] = {0, 0, 0, 0};                                            // stp xzr, xzr, [x29, #-0x28]
            if (ProbeModelList* ml = model_list(&am)) {
                probe_model_point_prepare(*ml);
                if (ml->point) std::memcpy(p, ml->point, 16);                     // ldp x9, x8, [x8]
                else probe_model_point_compute(*ml, p);
            }
            point[0] = p[0]; point[1] = p[1]; point[2] = p[2];
        } else
            probe_box_centre_point(*c.actor, point);
        probe_points_set(c.probe_slot, point);                                    // w1 = [x19+0xf0]
    }

    // 7. the tail on the model's list and each child's (0x8050e1f0..0x8050e360)
    if (ProbeModelList* ml = model_list(c.actor->model)) {
        probe_tail_80511d50(*ml);
        probe_tail_8050ee60(*ml, 0.0f);
        probe_tail_800a8e20(*ml, kTailBox);
    }
    if (ProbeActorModel* am = c.actor->model; am && am->children) {
        uint64_t n;
        if (child_loop(*am->children, n))
            for (uint64_t j = 0; j < n; j++) {
                ProbeModelList& l = child_at(*am->children, j);
                probe_tail_80511d50(l);
                probe_tail_8050ee60(l, 0.0f);
                probe_tail_800a8e20(l, kTailBox);
            }
    }
}

}  // namespace hr::port::model
