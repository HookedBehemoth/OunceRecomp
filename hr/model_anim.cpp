#include "model_anim.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <set>
#include <utility>

#include "nn/g3d/g3d_AnimObj.h"
#include "nn/g3d/g3d_ModelObj.h"

namespace hr {

namespace {

/// Memory for an engine object, 16 byte aligned
struct Memory {
    std::vector<uint64_t> words;
    void* make(size_t size) {
        words.assign(size / 8 + 3, 0);
        const uintptr_t p = reinterpret_cast<uintptr_t>(words.data());
        return reinterpret_cast<void*>((p + 15) & ~uintptr_t{15});
    }
};

constexpr uint64_t kModelInUnit = 0xd8;
const nn::g3d::ModelObj& model_of(uint64_t unit) { return *reinterpret_cast<const nn::g3d::ModelObj*>(unit + kModelInUnit); }

/// Where a parameter's values end in the material's: at the next one's
size_t param_end(const nn::g3d::ResMaterial& res, uint32_t param, size_t end) {
    const auto params = res.GetParamTable()->GetParams();
    for (uint32_t p = 0; p < res.GetParamCount(); p++)
        if (params[p].GetOffset() > params[param].GetOffset()) end = std::min<size_t>(end, params[p].GetOffset());
    return end;
}

void set_bit(uint32_t* bits, uint32_t i, bool on) { bits[i / 32] = (bits[i / 32] & ~(1u << i % 32)) | uint32_t(on) << i % 32; }

/// The parts of the model as the game bound them (by the file's numbers, the names, or mirrored)
void take_bind(nn::g3d::AnimBindTable& own, const nn::g3d::AnimBindTable& game) {
    for (uint32_t i = 0; i < own.animCount; i++)
        if (own.GetTarget(i) != game.GetTarget(i)) {
            if (own.GetTarget(i) != nn::g3d::AnimBindTable::NoTarget) own.Unbind(i);
            if (game.GetTarget(i) < own.targetCount) own.Bind(i, game.GetTarget(i));
        }
    for (uint32_t i = 0; i < own.animCount; i++) own.SetHeld(i, game.IsCalculated(i), game.IsApplied(i));
}

}  // namespace

struct ModelAnims::MaterialAnim {
    nn::g3d::MaterialAnimObj anim;
    const nn::g3d::ResMaterialAnim* file = nullptr;
    Memory memory;

    MaterialAnim(const nn::g3d::ResMaterialAnim& f, nn::g3d::ModelObj& model) : file(&f) {
        nn::g3d::MaterialAnimObj::InitializeArgument arg;
        arg.materialCount = static_cast<int>(model.GetMaterialCount());
        arg.materialAnimCount = f.materialAnimCount;
        arg.subBindCount = f.paramAnimCount + f.patternAnimCount;
        arg.textureCount = f.textureCount;
        arg.curveCount = f.curveCount;
        arg.contextAllowed = true;
        arg.CalculateMemorySize();
        anim.Initialize(arg, memory.make(arg.layout.size));
        anim.SetResource(f);
        anim.BindModel(model);
    }
};

struct ModelAnims::BoneAnim {
    nn::g3d::BoneVisibilityAnimObj anim;
    const nn::g3d::ResBoneVisibilityAnim* file = nullptr;
    Memory memory;

    BoneAnim(const nn::g3d::ResBoneVisibilityAnim& f, nn::g3d::ModelObj& model) : file(&f) {
        nn::g3d::BoneVisibilityAnimObj::InitializeArgument arg;
        arg.boneCount = model.GetSkeleton()->GetResource()->boneCount;
        arg.animCount = f.animCount;
        arg.curveCount = f.curveCount;
        arg.contextAllowed = true;
        arg.CalculateMemorySize();
        anim.Initialize(arg, memory.make(arg.layout.size));
        anim.SetResource(f);
        anim.BindModel(model);
    }
};

struct ModelAnims::Unit {
    const nn::g3d::ResModel* resource = nullptr;
    nn::g3d::ModelObj model;
    Memory memory;
    std::map<const void*, std::unique_ptr<MaterialAnim>> material_anims;   // (by the game's object)
    std::map<const void*, std::unique_ptr<BoneAnim>> bone_anims;
    /// The parameters (material, parameter) whose last write was an animation's
    std::set<std::pair<uint32_t, uint32_t>> params;
    /// The materials and bones an animation showed or hid, and in which frame
    std::map<uint32_t, uint64_t> materials, bones;
    /// By (material, sampler) the name of the texture an animation put there
    std::map<std::pair<uint32_t, uint32_t>, std::string> textures;

    explicit Unit(const nn::g3d::ResModel& r) : resource(&r) {
        nn::g3d::ModelObj::InitializeArgument arg;
        arg.pRes = &r;
        arg.CalculateMemorySize();
        model.Initialize(arg, memory.make(arg.layout.size), arg.layout.size);
    }
};

namespace {

/// What the thread's last animation wrote
struct Applied {
    uint64_t unit = 0;
    std::string file;
    float frame = 0, weight = 1;
    std::vector<std::pair<uint32_t, uint32_t>> params, textures;   // (material, parameter or sampler)
    std::vector<uint32_t> materials, bones;
};
thread_local Applied t_applied;

}  // namespace

ModelAnims::ModelAnims() = default;
ModelAnims::~ModelAnims() = default;

ModelAnims::Unit* ModelAnims::find(Shard& s, uint64_t unit) {
    const auto it = s.units.find(unit);
    return it == s.units.end() ? nullptr : it->second.get();
}

ModelAnims::Unit* ModelAnims::make(Shard& s, uint64_t unit) {
    const nn::g3d::ResModel* resource = model_of(unit).GetResource();
    if (!resource || !resource->pSkeleton) return nullptr;
    std::unique_ptr<Unit>& u = s.units[unit];
    if (!u || u->resource != resource) u = std::make_unique<Unit>(*resource), models_++;
    return u.get();
}

void ModelAnims::apply(uint64_t unit, const nn::g3d::MaterialAnimObj& game, float weight) {
    Shard& s = shard(unit);
    std::lock_guard<std::mutex> l(s.lock);
    const nn::g3d::ResMaterialAnim* file = game.GetResource();
    Unit* u = file && game.pParam && game.GetBind().animCount == file->materialAnimCount ? make(s, unit) : nullptr;
    // (the game's bind is to another model's materials)
    if (!u || game.GetBind().targetCount != u->model.GetMaterialCount()) {
        refused_++;
        return;
    }
    std::unique_ptr<MaterialAnim>& a = u->material_anims[&game];
    if (!a || a->file != file) a = std::make_unique<MaterialAnim>(*file, u->model);
    take_bind(a->anim.GetBind(), game.GetBind());
    a->anim.GetFrameCtrl().value = game.pParam->value;
    a->anim.Calculate();

    for (uint32_t m = 0; m < u->model.GetMaterialCount(); m++) u->model.GetMaterial(static_cast<int>(m))->ClearDirtyFlags();
    if (weight == 1.0f)
        a->anim.ApplyTo(u->model);
    else
        a->anim.ApplyTo(u->model, weight);
    material_anims_++;
    t_applied = {};
    t_applied.unit = unit, t_applied.frame = game.pParam->value, t_applied.weight = weight;
    const nn::g3d::AnimBindTable& bind = a->anim.GetBind();
    for (uint32_t i = 0; i < bind.animCount; i++) {
        const uint32_t m = bind.GetTarget(i);
        if (!bind.IsApplied(i) || m >= u->model.GetMaterialCount()) continue;
        const nn::g3d::MaterialObj& material = *u->model.GetMaterial(static_cast<int>(m));
        for (uint32_t p = 0; p < material.GetResource()->GetParamCount(); p++)
            if (material.IsDirty(p)) u->params.insert({m, p}), t_applied.params.push_back({m, p});
        const agl::ResPerMaterialAnim& part = file->pMaterialAnims[i];
        constexpr uint16_t kNone = agl::ResPerMaterialAnim::kNone;
        if (part.visibilityCurve != kNone || part.visibilityConstant != kNone) u->materials[m] = frame_, t_applied.materials.push_back(m);
        for (uint32_t k = 0; k < part.patternCount; k++) {
            const int sampler = a->anim.GetPatternSampler(i, k);
            if (sampler < 0) continue;
            patterns_++;
            const nn::util::ResString* name = file->ppTextureNames ? file->ppTextureNames[a->anim.GetPatternTexture(i, k)] : nullptr;
            if (!name) continue;
            u->textures[{m, (uint32_t)sampler}] = std::string(name->text, name->length);
            t_applied.textures.push_back({m, (uint32_t)sampler});
        }
    }
}

void ModelAnims::apply(uint64_t unit, const nn::g3d::BoneVisibilityAnimObj& game) {
    Shard& s = shard(unit);
    std::lock_guard<std::mutex> l(s.lock);
    const nn::g3d::ResBoneVisibilityAnim* file = game.GetResource();
    Unit* u = file && game.pParam && game.GetBind().animCount == file->animCount ? make(s, unit) : nullptr;
    if (!u || game.GetBind().targetCount != u->model.GetSkeleton()->GetResource()->boneCount) {
        refused_++;
        return;
    }
    std::unique_ptr<BoneAnim>& a = u->bone_anims[&game];
    if (!a || a->file != file) a = std::make_unique<BoneAnim>(*file, u->model);
    take_bind(a->anim.GetBind(), game.GetBind());
    a->anim.GetFrameCtrl().value = game.pParam->value;
    a->anim.Calculate();
    a->anim.ApplyTo(u->model);
    bone_anims_++;
    t_applied = {};
    t_applied.unit = unit, t_applied.frame = game.pParam->value;
    const nn::g3d::AnimBindTable& bind = a->anim.GetBind();
    for (uint32_t i = 0; i < bind.animCount; i++)
        if (bind.IsApplied(i) && bind.GetTarget(i) < bind.targetCount) u->bones[bind.GetTarget(i)] = frame_, t_applied.bones.push_back(bind.GetTarget(i));
}

void ModelAnims::differ(std::atomic<uint64_t>& count, const std::string& what) {
    if (count++ < 12)
        std::fprintf(stderr, "hr model animations differ: unit %#llx frame %g weight %g: %s\n", (unsigned long long)t_applied.unit, t_applied.frame,
                     t_applied.weight, what.c_str());
}

void ModelAnims::check_applied() {
    if (!t_applied.unit) return;
    Shard& s = shard(t_applied.unit);
    std::lock_guard<std::mutex> l(s.lock);
    Unit* u = find(s, t_applied.unit);
    if (!u) return;
    auto& game = const_cast<nn::g3d::ModelObj&>(model_of(t_applied.unit));
    for (const auto& [mi, pi] : t_applied.params) {
        const nn::g3d::MaterialObj &own = *u->model.GetMaterial((int)mi), &theirs = *game.GetMaterial((int)mi);
        const nn::g3d::ResMaterial& res = *own.GetResource();
        const size_t at = res.GetParamTable()->GetParams()[pi].GetOffset();
        const size_t end = param_end(res, pi, res.GetValueSize());
        for (size_t o = at; o + 4 <= end; o += 4) {
            float a, b;
            std::memcpy(&a, own.GetParamValues() + o, 4), std::memcpy(&b, theirs.GetParamValues() + o, 4);
            if (!std::memcmp(&a, &b, 4)) param_same_++;
            else if (std::fabs(a - b) <= 1e-4f * std::fmax(1.0f, std::fmax(std::fabs(a), std::fabs(b)))) param_near_++;
            else
                differ(param_differ_, "material " + std::to_string(mi) + " parameter " + std::to_string(pi) + " word " + std::to_string((o - at) / 4) +
                                          ": hr " + std::to_string(a) + ", game " + std::to_string(b));
        }
    }
    for (const auto& [mi, si] : t_applied.textures) {
        if (u->model.GetMaterial((int)mi)->GetTexture(si) == game.GetMaterial((int)mi)->GetTexture(si)) texture_same_++;
        else differ(texture_differ_, "material " + std::to_string(mi) + " sampler " + std::to_string(si) + ": another texture than " + u->textures[{mi, si}]);
    }
    for (uint32_t i : t_applied.materials)
        if (u->model.IsMaterialVisible(i) == game.IsMaterialVisible(i)) visible_same_++;
        else differ(visible_differ_, "material " + std::to_string(i) + " visible: hr " + std::to_string(u->model.IsMaterialVisible(i)));
    for (uint32_t i : t_applied.bones)
        if (u->model.IsBoneVisible(i) == game.IsBoneVisible(i)) visible_same_++;
        else differ(visible_differ_, "bone " + std::to_string(i) + " visible: hr " + std::to_string(u->model.IsBoneVisible(i)));
    t_applied = {};
}

std::map<std::pair<uint32_t, uint32_t>, std::string> ModelAnims::textures(uint64_t unit) {
    Shard& s = shard(unit);
    std::lock_guard<std::mutex> l(s.lock);
    const Unit* u = find(s, unit);
    return u ? u->textures : decltype(u->textures){};
}

void ModelAnims::set_param(uint64_t unit, uint32_t material, uint32_t param, const uint8_t* bytes, uint32_t size) {
    Shard& s = shard(unit);
    std::lock_guard<std::mutex> l(s.lock);
    Unit* u = find(s, unit);
    if (!u || material >= u->model.GetMaterialCount()) return;
    u->params.erase({material, param});
    // (a later animation with a weight starts from it)
    nn::g3d::MaterialObj& m = *u->model.GetMaterial(static_cast<int>(material));
    const nn::g3d::ResMaterial& res = *m.GetResource();
    if (param < res.GetParamCount() && res.GetParamTable()->GetParams()[param].GetOffset() + size <= res.GetValueSize())
        std::memcpy(m.EditParam(param), bytes, size);
}

void ModelAnims::set_bone_visible(uint64_t unit, uint32_t bone, bool) {
    Shard& s = shard(unit);
    std::lock_guard<std::mutex> l(s.lock);
    if (Unit* u = find(s, unit)) u->bones.erase(bone);
}

void ModelAnims::set_material_visible(uint64_t unit, uint32_t material, bool) {
    Shard& s = shard(unit);
    std::lock_guard<std::mutex> l(s.lock);
    if (Unit* u = find(s, unit)) u->materials.erase(material);
}

void ModelAnims::reset_material(uint64_t unit, uint32_t material) {
    Shard& s = shard(unit);
    std::lock_guard<std::mutex> l(s.lock);
    if (Unit* u = find(s, unit)) u->params.erase(u->params.lower_bound({material, 0}), u->params.lower_bound({material + 1, 0}));
}

void ModelAnims::model_destroyed(uint64_t unit) {
    Shard& s = shard(unit);
    std::lock_guard<std::mutex> l(s.lock);
    s.units.erase(unit);
}

void ModelAnims::overlay_params(uint64_t unit, uint32_t material, std::vector<uint8_t>& store) {
    Shard& s = shard(unit);
    std::lock_guard<std::mutex> l(s.lock);
    Unit* u = find(s, unit);
    if (!u || material >= u->model.GetMaterialCount()) return;
    const nn::g3d::MaterialObj& m = *u->model.GetMaterial(static_cast<int>(material));
    const nn::g3d::ResMaterial& res = *m.GetResource();
    for (auto it = u->params.lower_bound({material, 0}); it != u->params.end() && it->first == material; ++it) {
        const size_t at = res.GetParamTable()->GetParams()[it->second].GetOffset();
        const size_t end = param_end(res, it->second, std::min(res.GetValueSize(), store.size()));
        if (at < end) std::memcpy(store.data() + at, m.GetParamValues() + at, end - at);
    }
}

void ModelAnims::overlay_visibility(uint64_t unit, uint32_t* bone_bits, uint32_t bone_count, uint32_t* material_bits, uint32_t material_count) {
    Shard& s = shard(unit);
    std::lock_guard<std::mutex> l(s.lock);
    Unit* u = find(s, unit);
    if (!u) return;
    const auto overlay = [&](const std::map<uint32_t, uint64_t>& parts, uint32_t* bits, uint32_t count, auto visible) {
        for (const auto& [i, frame] : parts) {
            if (i >= count || frame + 1 < frame_) continue;   // (a running animation is applied every frame)
            set_bit(bits, i, visible(i));
        }
    };
    overlay(u->bones, bone_bits, bone_count, [&](uint32_t i) { return u->model.IsBoneVisible(i); });
    overlay(u->materials, material_bits, material_count, [&](uint32_t i) { return u->model.IsMaterialVisible(i); });
}

std::string ModelAnims::report() const {
    char s[560];
    std::snprintf(s, sizeof s,
                  "hr model animations: %llu models made, %llu material and %llu visibility animations applied by libs, %llu refused; %llu texture "
                  "patterns (%llu same, %llu differ); parameter words against the game's: %llu same, %llu near, %llu differ; visibility bits: %llu same, %llu differ",
                  (unsigned long long)models_, (unsigned long long)material_anims_, (unsigned long long)bone_anims_, (unsigned long long)refused_,
                  (unsigned long long)patterns_, (unsigned long long)texture_same_, (unsigned long long)texture_differ_, (unsigned long long)param_same_, (unsigned long long)param_near_, (unsigned long long)param_differ_,
                  (unsigned long long)visible_same_, (unsigned long long)visible_differ_);
    return s;
}

}  // namespace hr
