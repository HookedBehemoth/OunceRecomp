// The model mirror (mirror.h)
#include "mirror.h"

#include <algorithm>
#include <cstdio>
#include <set>

namespace hr {

void Mirror::model_created(uint64_t model) {
    std::lock_guard<std::mutex> l(lock_);
    models_[model] = Model{};   // (a reused handle starts over)
    counts_.created++;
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
            if (m.instanced)
                k += std::snprintf(s + k, sizeof s - k, " instanced %zu live of %u", m.instances.size(), m.instance_slots);
            else if (m.placed_by_group)
                k += std::snprintf(s + k, sizeof s - k, " world %g %g %g %g | %g %g %g %g | %g %g %g %g", m.world.world[0], m.world.world[1],
                                   m.world.world[2], m.world.world[3], m.world.world[4], m.world.world[5], m.world.world[6], m.world.world[7],
                                   m.world.world[8], m.world.world[9], m.world.world[10], m.world.world[11]);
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
}

}  // namespace hr
