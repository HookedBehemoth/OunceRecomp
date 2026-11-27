// Program selection (select.h), after tools/dump/program_select.py. The game's chain (docs/graphics/program-selection.md
// "The call chain"): model_material_static_key_build 0x80451460 builds the static key and
// g3d_shading_model_find_program_range 0x80451140 its program range; per shape shape_material_list_driver 0x80443000
// walks the pass slots (the slot fallback at 0x80443810) and g3d_shading_model_find_program_in_range 0x814f25e0 picks
// the program by its dynamic key.
#include "select.h"

#include <algorithm>
#include <cstring>
#include <string>

namespace hr {

namespace {
const char* const kSlots[SLOT_COUNT] = {"material", "zonly", "zprepass", "gbuffer", "depth_silhouette", "dilate", "reflection",
                                        "cubemap", "depthshadow", "xlu_zprepass", "visualize", "user0", "user1", "user2",
                                        "user3", "dynamic0", "dynamic1", "dynamic2", "dynamic3", "dynamic4", "dynamic5",
                                        "dynamic6", "dynamic7"};
const int kFallback[SLOT_COUNT] = {23, 0, 1, 1, 1, 0, 7, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};   // (table 0x83f4ac78; slot names 0x84c2f220)

int lookup(const char* const* names, const int* values, int n, const std::string& v, int fallback) {
    for (int i = 0; i < n; i++)
        if (v == names[i]) return values[i];
    return fallback;
}

void put(std::vector<uint32_t>& key, uint32_t word, const ShaderOption& o, uint32_t c) {
    key[word] = (key[word] & ~o.mask) | ((c << o.shift) & o.mask);
}

/// The five static options gsys writes after the material's own (model_material_static_key_build 0x80451460, through
/// model_static_option_set_by_name 0x804519e0): the render-state mode map 0x83f78260, the alpha-test function names
/// 0x83e7a420, the display-face map 0x83e7a900
std::vector<std::pair<const char*, int>> gsys_static(const Material& m) {
    static const char* const mode_n[] = {"opaque", "mask", "translucent", "custom"};
    static const int mode_v[] = {0, 1, 2, 3};
    static const char* const face_n[] = {"both", "front", "back", "none"};
    static const int face_v[] = {0, 1, 2, 3};
    static const char* const func_n[] = {"never", "less", "equal", "lequal", "greater", "nequal", "gequal", "always"};
    static const int func_v[] = {0, 1, 2, 3, 4, 5, 6, 7};
    static const char* const pass_n[] = {"seal", "xlu_water", "reduced_buffer"};
    static const int pass_v[] = {1, 2, 3};
    return {{"gsys_renderstate", lookup(mode_n, mode_v, 4, m.info_string("gsys_render_state_mode"), 0)},
            {"gsys_alpha_test_func", lookup(func_n, func_v, 8, m.info_string("gsys_alpha_test_func"), 4)},
            {"gsys_alpha_test_enable", m.info_string("gsys_alpha_test_enable") == "true" ? 1 : 0},
            {"gsys_pass", lookup(pass_n, pass_v, 3, m.info_string("gsys_pass"), 0)},
            {"gsys_display_face_type", lookup(face_n, face_v, 4, m.info_string("gsys_render_state_display_face"), 1)}};
}

/// [lo, hi) of the programs whose static words equal skey (the key table is sorted; g3d_shading_model_find_program_range
/// 0x80451140)
std::pair<uint32_t, uint32_t> range(const ShadingModel& sm, const std::vector<uint32_t>& skey) {
    const uint32_t L = sm.static_len;
    auto cmp = [&](uint32_t i) {   // (program i's static words against skey: <0, 0, >0)
        const uint32_t* k = sm.key(i);
        for (uint32_t w = 0; w < L; w++)
            if (k[w] != skey[w]) return k[w] < skey[w] ? -1 : 1;
        return 0;
    };
    uint32_t lo = 0, hi = sm.n_programs;
    while (lo < hi) {
        const uint32_t mid = (lo + hi) / 2;
        if (cmp(mid) < 0) lo = mid + 1;
        else hi = mid;
    }
    uint32_t a = lo;
    hi = sm.n_programs;
    while (lo < hi) {
        const uint32_t mid = (lo + hi) / 2;
        if (cmp(mid) <= 0) lo = mid + 1;
        else hi = mid;
    }
    return {a, lo};
}

bool has_assign_type(const ShadingModel& sm, const std::string& t) {
    auto it = sm.dynamic_by_name.find("gsys_assign_type");
    return it != sm.dynamic_by_name.end() && sm.dynamic_options[it->second].choice(t) >= 0;
}
}  // namespace

std::vector<uint32_t> static_key(const ShadingModel& sm, const Material& mat) {
    std::vector<uint32_t> key(sm.static_len, 0);
    for (const ShaderOption& o : sm.static_options) put(key, o.word, o, (uint32_t)o.def);
    for (const auto& [name, val] : mat.options) {
        auto it = sm.static_by_name.find(name);
        if (it == sm.static_by_name.end()) continue;
        const ShaderOption& o = sm.static_options[it->second];
        if (const int c = o.choice(val); c >= 0) put(key, o.word, o, (uint32_t)c);
    }
    for (const auto& [name, c] : gsys_static(mat)) {
        auto it = sm.static_by_name.find(name);
        if (it != sm.static_by_name.end()) put(key, sm.static_options[it->second].word, sm.static_options[it->second], (uint32_t)c);
    }
    return key;
}

bool select_program(const Bfsha& archive, const Material& mat, uint32_t skin_count, int slot, Selection& out, bool base_only,
                    const std::vector<std::pair<std::string, std::string>>& dynamic) {
    if (!mat.assign || slot < 0 || slot >= SLOT_COUNT) return false;
    const std::string& base = mat.assign->model;
    std::vector<const ShadingModel*> sets;
    const std::string ov = mat.info_string("gsys_meshlet_override");
    const char* ov_fmt = ov == "mesh" || ov == "computemesh" ? "_meshlet_mesh_override" : ov == "taskmesh" ? "_meshlet_taskmesh_override" : nullptr;
    if (ov_fmt && !base_only)
        if (const ShadingModel* m = archive.model(base + ov_fmt)) sets.push_back(m);
    if (const ShadingModel* m = archive.model(base)) sets.push_back(m);
    if (sets.empty()) return false;

    // (the slot's assign type and first set, through the fallback chain (shape_material_list_driver 0x80443000, the set
    // fallback at 0x80443810); none: type 0 in set 0)
    int t = slot, first = -1;
    while (true) {
        for (size_t i = 0; i < sets.size() && first < 0; i++)
            if (has_assign_type(*sets[i], std::string("gsys_assign_") + kSlots[t])) first = (int)i;
        if (first >= 0 || t == 23) break;
        t = kFallback[t];
        if (t == 23) break;
    }
    if (first < 0) t = 0, first = 0;
    const std::string weight = std::to_string(skin_count), assign_type = std::string("gsys_assign_") + kSlots[t];
    for (size_t si = (size_t)first; si < sets.size(); si++) {
        const ShadingModel& sm = *sets[si];
        const auto [lo, hi] = range(sm, static_key(sm, mat));
        // (g3d_shading_model_find_program_in_range 0x814f25e0: the dynamic options a program must equal: gsys_weight and
        // gsys_assign_type as wanted (a value that is no
        // choice: the default), the others their default; gsys_meshlet_* free)
        std::vector<std::pair<const ShaderOption*, uint32_t>> fixed;
        for (const ShaderOption& o : sm.dynamic_options) {
            if (o.name.rfind("gsys_meshlet_", 0) == 0) continue;
            int c = o.name == "gsys_weight" ? o.choice(weight) : o.name == "gsys_assign_type" ? o.choice(assign_type) : -1;
            for (const auto& [dn, dv] : dynamic)
                if (o.name == dn) c = o.choice(dv);
            fixed.emplace_back(&o, c >= 0 ? (uint32_t)c : (uint32_t)o.def);
        }
        Selection s;
        s.model = &sm;
        for (uint32_t i = lo; i < hi; i++) {
            const uint32_t* k = sm.key(i);
            bool ok = true;
            for (const auto& [o, c] : fixed)
                if (((k[o->key_word(sm.static_len)] & o->mask) >> o->shift) != (c & (o->mask >> o->shift))) ok = false;
            if (ok) s.programs.push_back(i);
        }
        if (!s.programs.empty()) {
            out = std::move(s);
            return true;
        }
    }
    return false;
}

}  // namespace hr
