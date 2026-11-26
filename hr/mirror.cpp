// The model mirror (mirror.h)
#include "mirror.h"

#include <algorithm>
#include <cstdio>
#include <set>

namespace hr {

static bool same(const float* a, const float* b, int n) {
    for (int i = 0; i < n; i++)
        if (a[i] != b[i]) return false;
    return true;
}

void Mirror::model_created(uint64_t model) {
    std::lock_guard<std::mutex> l(lock_);
    models_[model] = Model{};   // (a reused handle starts over)
    counts_.created++;
    drop_calls(model);
}

void Mirror::model_destroyed(uint64_t model) {
    std::lock_guard<std::mutex> l(lock_);
    auto it = models_.find(model);
    if (it == models_.end()) return;
    if (auto g = groups_.find(it->second.group); g != groups_.end()) {
        auto& v = g->second.models;
        v.erase(std::remove(v.begin(), v.end(), model), v.end());
    }
    models_.erase(it);
    counts_.destroyed++;
    drop_calls(model);
}

void Mirror::drop_calls(uint64_t model) {
    Shard& s = shard(model);
    std::lock_guard<std::mutex> l(s.lock);
    s.models.erase(model);
}

void Mirror::model_call(uint64_t model, const MirrorCall& c) {
    Shard& s = shard(model);
    std::lock_guard<std::mutex> l(s.lock);
    MirrorCallState& m = s.models[model];
    m.calls[c.slot]++;
    const float* v = c.values;
    switch (c.slot) {
    case kWorld:
        if (c.nvalues < 15) break;
        m.has_world = true;
        std::copy(v, v + 12, m.world);
        std::copy(v + 12, v + 15, m.world_scale);
        break;
    case kBoneLocal:
    case kBoneLocalMatrix:
    case kBoneLocalScale: {
        MirrorCallState::Bone& b = m.bones[c.a];
        if (c.slot != kBoneLocalScale && c.nvalues >= 12) b.has_matrix = true, std::copy(v, v + 12, b.matrix);
        if (c.slot == kBoneLocal && c.nvalues >= 15) b.has_scale = true, std::copy(v + 12, v + 15, b.scale);
        if (c.slot == kBoneLocalScale && c.nvalues >= 3) b.has_scale = true, std::copy(v, v + 3, b.scale);
        break;
    }
    case kBoneWorld: {
        MirrorCallState::Bone& b = m.bones[c.a];
        if (c.nvalues >= 12) b.has_world = true, std::copy(v, v + 12, b.world);
        break;
    }
    case kBoneWorldWrite: m.bones[c.a].world_writes++; break;
    case kBoneReset: {
        MirrorCallState::Bone& b = m.bones[c.a];
        b.has_matrix = b.has_scale = false;   // (the bind pose: the resource's, which the calls do not carry)
        b.resets++;
        break;
    }
    case kBoneVisible: m.bone_visible[c.a] = c.b & 1; break;
    case kShapeVisible: m.shape_visible[c.a] = c.b & 1; break;
    case kMaterialVisible: m.material_visible[(uint64_t)c.a << 32 | c.b] = c.nvalues && c.values[0] != 0; break;
    case kMaterialReset:
        for (auto it = m.params.begin(); it != m.params.end();)
            it = (it->first >> 24 & 0xffffff) == c.a ? m.params.erase(it) : std::next(it);
        break;
    case kMaterialCopy: break;   // (the source's parameters: known from its own calls; counted only for now)
    default:
        if (c.slot >= kParamU32 && c.slot <= kParamFloatAt)
            m.params[(uint64_t)c.slot << 48 | (uint64_t)(c.a & 0xffffff) << 24 | (c.b & 0xffffff)].assign(v, v + c.nvalues);
        break;
    }
}

void Mirror::check_note(std::string s) {
    if (check_.first.size() < 40) check_.first.push_back(std::move(s));
}

void Mirror::check_begin() {
    std::lock_guard<std::mutex> l(lock_);
    check_ = Check{};
}

void Mirror::check_bone(uint64_t model, uint32_t bone, const float rows[12], const float scale[3]) {
    MirrorCallState::Bone b;
    bool known = false;
    {
        const Shard& s = shard(model);
        std::lock_guard<std::mutex> l(s.lock);
        if (auto it = s.models.find(model); it != s.models.end())
            if (auto bi = it->second.bones.find(bone); bi != it->second.bones.end()) b = bi->second, known = true;
    }
    std::lock_guard<std::mutex> l(lock_);
    if (!known || (!b.has_matrix && !b.has_scale)) {
        (known && b.resets ? check_.bones_reset : check_.bones_no_call)++;
        return;
    }
    const bool ok = (!b.has_matrix || same(b.matrix, rows, 12)) && (!b.has_scale || same(b.scale, scale, 3));
    (ok ? check_.bones_same : check_.bones_differ)++;
    if (!ok) {
        char s[256];
        std::snprintf(s, sizeof s, "bone local of %#llx bone %u: calls t %g %g %g s %g %g %g, fields t %g %g %g s %g %g %g",
                      (unsigned long long)model, bone, b.matrix[3], b.matrix[7], b.matrix[11], b.scale[0], b.scale[1], b.scale[2],
                      rows[3], rows[7], rows[11], scale[0], scale[1], scale[2]);
        check_note(s);
    }
}

void Mirror::check_visibility(uint64_t model, const uint32_t* bone_bits, uint32_t nbone_words, const uint32_t* shape_bits,
                              uint32_t nshape_words) {
    std::map<uint32_t, bool> bones, shapes;
    {
        const Shard& s = shard(model);
        std::lock_guard<std::mutex> l(s.lock);
        auto it = s.models.find(model);
        if (it == s.models.end()) return;
        bones = it->second.bone_visible, shapes = it->second.shape_visible;
    }
    std::lock_guard<std::mutex> l(lock_);
    auto cmp = [&](const std::map<uint32_t, bool>& calls, const uint32_t* bits, uint32_t nwords, const char* what) {
        for (const auto& [i, on] : calls) {
            if (i / 32 >= nwords) continue;
            const bool field = bits[i / 32] >> (i % 32) & 1;
            (field == on ? check_.vis_same : check_.vis_differ)++;
            if (field != on) {
                char s[160];
                std::snprintf(s, sizeof s, "%s %u of %#llx: calls %d, fields %d", what, i, (unsigned long long)model, on, field);
                check_note(s);
            }
        }
    };
    cmp(bones, bone_bits, nbone_words, "bone visibility");
    cmp(shapes, shape_bits, nshape_words, "shape visibility");
}

void Mirror::model_grouped(uint64_t group, uint64_t model, bool owned, const char* name, uint64_t impl) {
    std::lock_guard<std::mutex> l(lock_);
    Model& m = models_[model];
    m.group = group, m.owned = owned, m.impl = impl;
    m.name = name ? name : "";
    auto& v = groups_[group].models;
    if (std::find(v.begin(), v.end(), model) == v.end()) v.push_back(model);
    counts_.grouped++;
}

void Mirror::group_shown(uint64_t group, uint64_t scene) {
    std::lock_guard<std::mutex> l(lock_);
    groups_[group].scene = scene;
    (scene ? counts_.shown : counts_.hidden)++;
}

void Mirror::group_destroyed(uint64_t group) {
    std::lock_guard<std::mutex> l(lock_);
    auto g = groups_.find(group);
    if (g == groups_.end()) return;
    for (uint64_t m : g->second.models)
        if (auto it = models_.find(m); it != models_.end() && it->second.group == group) it->second.group = 0;
    groups_.erase(g);
    counts_.groups_destroyed++;
}

std::vector<uint64_t> Mirror::shown_groups() const {
    std::lock_guard<std::mutex> l(lock_);
    std::vector<uint64_t> out;
    for (const auto& [id, g] : groups_)
        if (g.scene) out.push_back(id);
    return out;
}

void Mirror::frame_begin(int64_t frame) {
    std::lock_guard<std::mutex> l(lock_);
    frame_ = frame;
    building_.clear();
}

void Mirror::group_state(MirrorGroupState&& g) {
    std::lock_guard<std::mutex> l(lock_);
    // (the cross-check of the world matrix: a model the group places got it through kWorld, as the group's matrix
    // times its scale; an instanced one draws at its instances and is not compared)
    for (const MirrorModel& m : g.models) {
        if (!m.placed_by_group || m.instanced) continue;
        MirrorCallState c;
        bool known = false;
        {
            const Shard& s = shard(m.id);
            std::lock_guard<std::mutex> sl(s.lock);
            if (auto it = s.models.find(m.id); it != s.models.end() && it->second.has_world) c = it->second, known = true;
        }
        if (!known) {
            check_.world_no_call++;
            continue;
        }
        float w[12];
        for (int i = 0; i < 3; i++)
            for (int j = 0; j < 4; j++) w[i * 4 + j] = c.world[i * 4 + j] * (j < 3 ? c.world_scale[j] : 1.0f);
        const bool ok = same(w, m.world.world, 12);
        (ok ? check_.world_same : check_.world_differ)++;
        if (!ok) {
            char s[256];
            std::snprintf(s, sizeof s, "world of %#llx %s: calls t %g %g %g s %g %g %g, fields t %g %g %g", (unsigned long long)m.id,
                          m.name.c_str(), w[3], w[7], w[11], c.world_scale[0], c.world_scale[1], c.world_scale[2], m.world.world[3],
                          m.world.world[7], m.world.world[11]);
            check_note(s);
        }
    }
    building_.push_back(std::move(g));
}

void Mirror::frame_end() {
    std::lock_guard<std::mutex> l(lock_);
    last_.swap(building_);
    building_.clear();
    last_frame_ = frame_;
}

Mirror::Counts Mirror::counts() const {
    std::lock_guard<std::mutex> l(lock_);
    Counts c = counts_;
    c.live_models = models_.size(), c.live_groups = groups_.size();
    for (const auto& [id, g] : groups_) c.shown_groups += g.scene != 0;
    return c;
}

void Mirror::dump(void (*line)(const char*)) const {
    std::lock_guard<std::mutex> l(lock_);
    char s[768];
    size_t models = 0, instances = 0, unnamed = 0, repeats = 0;
    std::set<std::string> names;
    std::set<uint64_t> seen;   // (a model two shown groups hold, as the pre-actor manager's two groups do: once)
    for (const MirrorGroupState& g : last_) {
        std::snprintf(s, sizeof s, "mirror: frame %lld group %#llx scene %#llx%s t %g %g %g scale %g %g %g nodes %zu",
                      (long long)last_frame_, (unsigned long long)g.id, (unsigned long long)g.scene,
                      g.custom_placement ? " (places its nodes itself)" : "", g.world[3], g.world[7], g.world[11], g.scale[0],
                      g.scale[1], g.scale[2], g.models.size());
        line(s);
        for (const MirrorModel& m : g.models) {
            if (!seen.insert(m.id).second) {
                repeats++;
                continue;
            }
            models++;
            unnamed += m.name.empty();
            names.insert(m.name);
            int k = std::snprintf(s, sizeof s,
                                  "mirror:   model %#llx %s impl %#llx node %u parent %u bone %u flags %#x scene id %d shapes %08x %08x %08x %08x bones %08x%s",
                                  (unsigned long long)m.id, m.name.empty() ? "?" : m.name.c_str(), (unsigned long long)m.impl, m.node, m.parent,
                                  m.parent_bone, m.node_flags, m.scene_id, m.shape_bits[0], m.shape_bits[1], m.shape_bits[2], m.shape_bits[3],
                                  m.bone_bits, m.placed_by_group ? " placed" : "");
            {
                // (the calls' state: the world matrix as the last kWorld call left it, times its scale)
                const Shard& sh = shard(m.id);
                std::lock_guard<std::mutex> sl(sh.lock);
                auto it = sh.models.find(m.id);
                if (it != sh.models.end()) {
                    const MirrorCallState& c = it->second;
                    k += std::snprintf(s + k, sizeof s - k, " calls");
                    for (const auto& [slot, n] : c.calls)
                        if (k < (int)sizeof s - 32) k += std::snprintf(s + k, sizeof s - k, " +%#x:%llu", slot, (unsigned long long)n);
                } else
                    k += std::snprintf(s + k, sizeof s - k, " no calls");
                if (m.instanced)
                    k += std::snprintf(s + k, sizeof s - k, " instanced %zu live of %u", m.instances.size(), m.instance_slots);
                else if (it != sh.models.end() && it->second.has_world) {
                    const MirrorCallState& c = it->second;
                    float w[12];
                    for (int i = 0; i < 3; i++)
                        for (int j = 0; j < 4; j++) w[i * 4 + j] = c.world[i * 4 + j] * (j < 3 ? c.world_scale[j] : 1.0f);
                    k += std::snprintf(s + k, sizeof s - k, " world %g %g %g %g | %g %g %g %g | %g %g %g %g", w[0], w[1], w[2], w[3], w[4],
                                       w[5], w[6], w[7], w[8], w[9], w[10], w[11]);
                } else if (m.placed_by_group)
                    k += std::snprintf(s + k, sizeof s - k, " group world %g %g %g %g | %g %g %g %g | %g %g %g %g", m.world.world[0],
                                       m.world.world[1], m.world.world[2], m.world.world[3], m.world.world[4], m.world.world[5],
                                       m.world.world[6], m.world.world[7], m.world.world[8], m.world.world[9], m.world.world[10],
                                       m.world.world[11]);
            }
            line(s);
            for (size_t i = 0; i < m.instances.size(); i++, instances++) {
                const float* w = m.instances[i].world;
                std::snprintf(s, sizeof s, "mirror:     instance %#llx %s %zu world %g %g %g %g | %g %g %g %g | %g %g %g %g",
                              (unsigned long long)m.id, m.name.empty() ? "?" : m.name.c_str(), i, w[0], w[1], w[2], w[3], w[4], w[5], w[6],
                              w[7], w[8], w[9], w[10], w[11]);
                line(s);
            }
        }
    }
    std::snprintf(s, sizeof s,
                  "mirror: frame %lld: %zu shown groups, %zu models (%zu names, %zu unnamed; %zu held by a second group), %zu live instances; lifetime: %llu created, "
                  "%llu destroyed, %llu grouped, %llu shown, %llu hidden, %llu groups destroyed; live %zu models, %zu groups",
                  (long long)last_frame_, last_.size(), models, names.size(), unnamed, repeats, instances, (unsigned long long)counts_.created,
                  (unsigned long long)counts_.destroyed, (unsigned long long)counts_.grouped, (unsigned long long)counts_.shown,
                  (unsigned long long)counts_.hidden, (unsigned long long)counts_.groups_destroyed, models_.size(), groups_.size());
    line(s);
    std::snprintf(s, sizeof s,
                  "mirror: cross-check at frame %lld (the calls' state against the engine's fields): world against the group matrix x scale rule of f_802d0a70 %llu same, %llu differ, "
                  "%llu placed without a call; bone local %llu same, %llu differ, %llu without a call, %llu reset; visibility %llu same, %llu differ",
                  (long long)last_frame_, (unsigned long long)check_.world_same, (unsigned long long)check_.world_differ,
                  (unsigned long long)check_.world_no_call, (unsigned long long)check_.bones_same, (unsigned long long)check_.bones_differ,
                  (unsigned long long)check_.bones_no_call, (unsigned long long)check_.bones_reset, (unsigned long long)check_.vis_same,
                  (unsigned long long)check_.vis_differ);
    line(s);
    for (const std::string& d : check_.first) {
        std::snprintf(s, sizeof s, "mirror:   differs: %s", d.c_str());
        line(s);
    }
}

}  // namespace hr
