// (see world_env_port.h)
#include "world_env_port.h"
#include "stand_in.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <vector>

#include "../hrhost/engine_blocks.h"
#include "foliage_ctx_port.h"
#include "gsys/gsys_EnvBaseSource.h"
#include "gsys/gsys_SceneShadingAnalyzer.h"
#include "gsys/gsys_WorldEnv.h"
#include "mirror.h"
#include "scene_inputs.h"

namespace hr {
namespace {

using Bytes = std::vector<uint8_t>;

/// A palette's values as the game's getters gave them
struct TableSource : gsys::EnvValueSource {
    we_source table{};

    void unkSlot10() override {}
    void unkSlot18() override {}
    void unkSlot20() override {}
    void unkSlot28() override {}
    static bool ok(s32 index, u32 kind) { return index >= 0 && index < WE_VALUES && kind < WE_KINDS; }
    bool GetFlag(s32 index, u32 kind) const override { return ok(index, kind) && table.flag[kind][index]; }
    f32 GetValue(s32 index, u32 kind) const override { return ok(index, kind) ? table.value[kind][index] : 0.0f; }
    nn::util::Float3 GetVector(s32 index, u32) const override {
        if (!ok(index, 0)) return {};
        const float* v = table.vector[index];
        return {v[0], v[1], v[2]};
    }
    nn::util::Float4 GetColor(s32 index, u32 kind) const override {
        if (!ok(index, kind)) return {};
        const float* c = table.color[kind][index];
        return {c[0], c[1], c[2], c[3]};
    }
};

/// W's words that are addresses or the mutexes: never carried over or compared
bool is_engine_word(size_t o) {
    static const std::vector<std::pair<size_t, size_t>> spans = [] {
        std::vector<std::pair<size_t, size_t>> v = {{0x0, 0x28}, {0x30, 0x38}, {0x60, 0xb0}, {0xb8, 0xc0}, {0x1c8, 0x1d0}, {0x1d8, 0x1e0},
                                                    {0x448, 0x460}, {0x578, 0x590}, {0x858, 0x860}, {0x8c0, 0x8c8}, {0x8d0, 0x8d8}, {0xce0, 0xcf8}};
        for (size_t i = 0; i < 3; i++) v.push_back({0x2f0 + 0x30 + 0x60 * i, 0x2f0 + 0x38 + 0x60 * i});
        for (size_t i = 0; i < 3; i++) v.push_back({0x718 + 0x68 * i + 0x20, 0x718 + 0x68 * i + 0x30});
        return v;
    }();
    for (const auto& [a, b] : spans)
        if (o >= a && o < b) return true;
    return false;
}
/// The names' buffers: what is after a name's end is not the same in hr (compared as strings)
constexpr size_t kNames[] = {0xb8, 0x1d8, 0x458, 0x588, 0x8d0};
bool is_name_word(size_t o) {
    for (size_t n : kNames)
        if (o >= n + 8 && o < n + 0x110) return true;
    return false;
}

/// A string object's pointer at p: its own buffer
void own_string(uint8_t* p) {
    const uint64_t buffer = reinterpret_cast<uint64_t>(p + 0xc);
    std::memcpy(p, &buffer, 8);
    p[0xc + 0xff] = 0;
}
const char* name_at(const uint8_t* p) { return reinterpret_cast<const char*>(p + 0xc); }

struct Run;
thread_local Run* t_run = nullptr;
const void* cast(const void* p, const agl::utl::ParameterTypeId&);

/// The state hr keeps between the frames
struct State {
    bool have = false;
    uint64_t world = 0;
    long long present = -1;
    Bytes own, engine;             // (W after hr's update and after the engine's)
    Bytes ownBase, engineBase;     // (the base source's the same)
    long long frames = 0, differed = 0;
    int told = 0;
};
State g_state;

/// What the game left of the engine's last result is hr's own; the words it changed since are taken from it
Bytes carried(const Bytes& before, const Bytes& own, const Bytes& engine, bool have) {
    Bytes w = before;
    if (!have || own.size() != before.size() || engine.size() != before.size()) return w;
    for (size_t o = 0; o + 4 <= w.size(); o += 4)
        if (std::memcmp(&before[o], &engine[o], 4) == 0) std::memcpy(&w[o], &own[o], 4);
    return w;
}

struct Run {
    std::map<std::pair<uint32_t, uint32_t>, Bytes> records;
    std::vector<std::shared_ptr<Bytes>> storage;
    std::string missing;
    std::set<const void*> objects;   // (the parameter objects: a cast to their type gives them)
    gsys::WorldEnv* pWorld = nullptr;
    gsys::WorldEnvOverride* pOverride = nullptr;
    gsys::WmGlobalParam* pGlobal = nullptr;
    gsys::WorldManager* pManager = nullptr;
    TableSource sources[3];
    bool haveSource[3] = {};

    Bytes* find(uint32_t tag, uint32_t index = 0) {
        const auto it = records.find({tag, index});
        return it == records.end() ? nullptr : &it->second;
    }
    /// A record as a buffer of T (zeros after its bytes), null when there is none
    template <class T>
    T* object(uint32_t tag, uint32_t index = 0) {
        const Bytes* r = find(tag, index);
        if (!r) return nullptr;
        T* p = zeroed<T>();
        std::memcpy(static_cast<void*>(p), r->data(), std::min(r->size(), sizeof(T)));
        return p;
    }
    template <class T>
    T* zeroed() {
        auto b = std::make_shared<Bytes>(sizeof(T) + 16);
        storage.push_back(b);
        return reinterpret_cast<T*>((reinterpret_cast<uintptr_t>(b->data()) + 15) & ~uintptr_t{15});
    }
    /// A parameter object with its $parent chain
    template <class T>
    T* chain(uint32_t tag, uint32_t index, std::vector<T*>* all = nullptr) {
        T *first = nullptr, *last = nullptr;
        for (uint32_t d = 0; d < 4; d++) {
            T* p = object<T>(tag, index + d);
            if (!p) break;
            objects.insert(p);
            p->hasParent = 0, p->pParentLink = nullptr, p->linkGeneration = 1;
            if (last) {
                auto* link = zeroed<agl::utl::ParameterNodeLink>();
                link->pObject = p, link->generation = 1;
                last->hasParent = 1, last->pParentLink = link;
            }
            if (!first) first = p;
            last = p;
            if (all) all->push_back(p);
        }
        return first;
    }
    gsys::EnvValueSource* source(int i) { return haveSource[i] ? &sources[i] : nullptr; }
};

const void* cast(const void* p, const agl::utl::ParameterTypeId&) { return t_run && t_run->objects.count(p) ? p : nullptr; }

/// The last updates, for their applications (the game's thread updates, the renderer's applies)
std::mutex g_lock;
std::map<long long, std::shared_ptr<Run>> g_updates;

/// The casts and the game's parameter set while libs runs on a run's objects
void set_global_param(gsys::WmGlobalParam* p);
class Scope {
public:
    explicit Scope(Run& run) : cast_(g_foliage_ctx_cast) {
        t_run = &run;
        g_foliage_ctx_cast = cast;
        set_global_param(run.pGlobal);
    }
    ~Scope() {
        t_run = nullptr;
        g_foliage_ctx_cast = cast_;
        gsys::WmParamSet::s_pInstance = nullptr;
    }

private:
    decltype(g_foliage_ctx_cast) cast_;
};

bool parse(const uint8_t* b, size_t n, Run& run, uint64_t& world) {
    we_header h;
    if (n < sizeof h) return false;
    std::memcpy(&h, b, sizeof h);
    if (h.version != WE_VERSION) return false;
    world = h.world;
    size_t o = sizeof h;
    for (uint32_t i = 0; i < h.records; i++) {
        we_record r;
        if (o + sizeof r > n) return false;
        std::memcpy(&r, b + o, sizeof r);
        o += sizeof r;
        const size_t pad = (size_t(r.size) + 7) & ~size_t{7};
        if (o + pad > n) return false;
        run.records[{r.tag, r.index}].assign(b + o, b + o + r.size);
        o += pad;
    }
    return true;
}

/// The game's parameter set with the one object hr reads of it
void set_global_param(gsys::WmGlobalParam* p) {
    static gsys::WmParamResource root, resource;
    static gsys::WmParamSet::Item item;
    static const gsys::WmParamSet::Item* items[1] = {&item};
    static gsys::WmParamSet set;
    root.pParam = resource.pParam = p;
    item.key = gsys::WmParamSet::Key_WmGlobalParam, item.pResource = &resource;
    set.pRoot = &root, set.itemCount = 1, set.ppItems = items;
    gsys::WmParamSet::s_pInstance = &set;
}

bool near_words(uint32_t a, uint32_t b, float* pDiff) {
    float x, y;
    std::memcpy(&x, &a, 4), std::memcpy(&y, &b, 4);
    if (!std::isfinite(x) || !std::isfinite(y)) return false;
    *pDiff = std::fabs(x - y);
    return *pDiff <= 1e-4f * std::max(1.0f, std::max(std::fabs(x), std::fabs(y))) && (std::fabs(x) > 1e-30f || std::fabs(y) > 1e-30f || *pDiff == 0);
}

/// Words of own that are not the engine's: those within rounding are counted, the others named by offset
void compare(const Bytes& own, const Bytes& engine, bool (*skip)(size_t), size_t& equal, size_t& close, size_t& other, std::string& list) {
    for (size_t o = 0; o + 4 <= own.size() && o + 4 <= engine.size(); o += 4) {
        if (skip(o)) continue;
        uint32_t a, e;
        std::memcpy(&a, &own[o], 4), std::memcpy(&e, &engine[o], 4);
        float d = 0;
        if (a == e) equal++;
        else if (near_words(a, e, &d)) close++;
        else if (other++ < 12) {
            char t[64];
            std::snprintf(t, sizeof t, " +%#zx (%08x, engine %08x)", o, a, e);
            list += t;
        }
    }
}

// The base source's own state: the strings' pointers, the resources and the rest of the source are the engine's
bool skip_base(size_t o) {
    if (o < 0x10 || (o >= 0x2b18 && o < 0x2b38) || o >= 0x2ff8) return true;
    size_t c;   // (in a channel)
    if (o < 0x4d0) c = o - 0x10;
    else if (o < 0x2b10) c = (o - 0x4d0) % 0x4c8;
    else if (o >= 0x2b38) c = o - 0x2b38;
    else return false;
    if (c >= 0x4c0) return false;
    if (c < 0x20) return true;
    if (c >= 0x20 && c < 0x4a0) return (c - 0x20) % 0x120 < 0x118 || (c - 0x20) % 0x120 >= 0x11c;   // (the names; not their types)
    return c >= 0x4a0 && c < 0x4ac;   // (the hold times: the engine's frame clock's)
}
Bytes* t_base = nullptr;
int t_localIndex = 0;

}  // namespace

bool world_env_port_frame(const uint8_t* block, size_t size, long long present, MirrorEnv& env) {
    std::lock_guard<std::mutex> lock(g_lock);
    auto runP = std::make_shared<Run>();
    Run& run = *runP;
    uint64_t world = 0;
    if (!parse(block, size, run, world)) {
        std::fprintf(stderr, "hr: world env at present %lld: the block is malformed\n", present);
        return false;
    }
    const Bytes* before = run.find(WE_WORLD);
    const Bytes* after = run.find(WE_WORLD_AFTER);
    auto* input = run.object<gsys::WorldEnvInput>(WE_INPUT);
    auto* override_ = run.object<gsys::WorldEnvOverride>(WE_OVERRIDE);
    std::vector<gsys::WmGlobalParam*> globals;
    auto* global = run.chain<gsys::WmGlobalParam>(WE_GLOBAL_PARAM, 0, &globals);
    auto* param = run.chain<gsys::WorldParam>(WE_WORLD_PARAM, 0);
    if (!before || !after || !input || !override_ || !global || !param || !run.find(WE_SOURCE, 0) || !run.find(WE_EVENT) ||
        before->size() != WE_WORLD_SIZE || after->size() != WE_WORLD_SIZE) {
        if (g_state.told++ < 8)
            std::fprintf(stderr, "hr: world env at present %lld: not handed over:%s%s%s%s%s%s%s%s\n", present, before ? "" : " W", after ? "" : " W after",
                         input ? "" : " the input", override_ ? "" : " the request", global ? "" : " WmGlobalParam", param ? "" : " WorldParam",
                         run.find(WE_SOURCE, 0) ? "" : " the base palette", run.find(WE_EVENT) ? "" : " the event");
        g_state.have = false;
        return false;
    }

    // The parameters
    for (size_t d = 0; d < globals.size(); d++) {
        gsys::WmGlobalParam& g = *globals[d];
        agl::utl::ParameterCurve* curves[2] = {&g.lightningCurve, &g.lightningShadowCurve};
        for (uint32_t k = 0; k < 2; k++) {
            const Bytes* values = run.find(WE_CURVE, (uint32_t)d * 2 + k);
            curves[k]->pValues = values ? reinterpret_cast<const float*>(values->data()) : nullptr;
        }
        gsys::WmGlobalParam* parent = d + 1 < globals.size() ? globals[d + 1] : nullptr;
        g.blendTypes.pParent = g.blendTypes.pParent && parent ? &parent->blendTypes : nullptr;
        g.settingsBlendTypes.pParent = g.settingsBlendTypes.pParent && parent ? &parent->settingsBlendTypes : nullptr;
    }
    run.pGlobal = global, run.pOverride = override_;
    auto scope = std::make_unique<Scope>(run);
    auto* paramResource = run.zeroed<gsys::ParamResource<gsys::WorldParam>>();
    paramResource->pParam = param;

    // The frame's input, request and event (their strings are in place)
    auto* event = run.object<gsys::WorldEnvEvent>(WE_EVENT);
    const auto strings = [](void* p, std::initializer_list<size_t> at) {
        for (size_t o : at) own_string(static_cast<uint8_t*>(p) + o);
    };
    strings(event, {0x78, 0x188, 0x378, 0x490, 0x5b0, 0x6d0});
    strings(input, {0x80});
    strings(override_, {0x90, 0x1c0, 0x2e8, 0x418, 0x548, 0x678, 0x7b0, 0x8d0, 0xa20, 0xb40, 0xc68, 0xd88, 0xe98, 0xfc0});
    input->state.pEvent = event;

    // The scene's part
    auto* scene = run.zeroed<gsys::RmScene>();
    if (const Bytes* f = run.find(WE_RENDER_FLAGS)) std::memcpy(&scene->renderFlags, f->data(), 8);
    scene->pShadingAnalyzer = run.object<gsys::SceneShadingAnalyzer>(WE_ANALYZER);
    if (!scene->pShadingAnalyzer) scene->renderFlags &= ~gsys::RmScene::RenderFlag_ApplyRenderingMode;
    if (auto* view = run.object<gsys::DofSettings::View>(WE_DOF_VIEW)) {
        auto* dof = run.zeroed<gsys::DofSettings>();
        dof->viewCount = 1, dof->pViews = view;
        scene->pDofSettings = dof;
    }
    auto* player = run.zeroed<gsys::EnvPlayer>();
    player->pScene = scene;
    auto* manager = run.zeroed<gsys::WorldManager>();
    if (const Bytes* r = run.find(WE_RANDOM)) std::memcpy(static_cast<void*>(&manager->random), r->data(), sizeof manager->random);
    if (const Bytes* r = run.find(WE_MANAGER_PALETTE)) std::memcpy(static_cast<void*>(&manager->palette), r->data(), sizeof manager->palette);
    strings(&manager->palette, {0x10});
    if (auto* lens = run.chain<gsys::DofLensParam>(WE_LENS_PARAM, 0)) {
        auto* res = run.zeroed<gsys::ParamResource<gsys::DofLensParam>>();
        res->pParam = lens;
        manager->pLensParam = res;
    }

    // The palettes
    for (uint32_t i = 0; i < 3; i++)
        if (const Bytes* r = run.find(WE_SOURCE, i); r && r->size() == sizeof(we_source)) {
            std::memcpy(&run.sources[i].table, r->data(), sizeof(we_source));
            run.haveSource[i] = true;
        }

    // W: hr's own, with what the game changed
    State& st = g_state;
    const bool carries = st.have && st.world == world;
    const Bytes words = carried(*before, st.own, st.engine, carries);
    auto* W = run.zeroed<gsys::WorldEnv>();
    auto* raw = reinterpret_cast<uint8_t*>(W);
    std::memcpy(raw, words.data(), words.size());
    std::memset(raw, 0, 0x28);
    std::memset(static_cast<void*>(&W->values.mutex), 0, sizeof W->values.mutex);
    for (size_t o : kNames) own_string(raw + o);
    W->pParamResource = paramResource;
    W->values.pHeap = nullptr;
    W->values.pBase = run.source(0);
    W->values.pNext = W->values.pPrevious = nullptr;   // (by their names)
    const auto source_of = [&](const gsys::EnvPaletteName& name) {
        gsys::EnvValueSource* s = name.IsSet() ? gsys::CreateEnvValueSource(name, nullptr) : nullptr;
        return s ? s : W->values.pBase;
    };
    W->values.pNext = source_of(W->values.nextName);
    W->values.pPrevious = source_of(W->values.previousName);
    for (uint32_t i = 0; i < 3; i++) {
        auto* owner = run.zeroed<gsys::CloudLayerOwner>();
        owner->pParam = run.chain<gsys::CloudLayerParam>(WE_CLOUD_PARAM, i * 4);
        if (!owner->pParam) owner->pParam = run.zeroed<gsys::CloudLayerParam>();
        W->clouds.layers[i].pOwner = owner;
    }
    for (gsys::CharaLightUpdater& light : W->charaLights) {
        if (light.pValues) light.pValues = &W->values;
        if (light.pOverrides) light.pOverrides = &W->values448;
    }
    gsys::EnvSettings* settings[2] = {&W->values448.next, &W->values448.previous};
    for (uint32_t i = 0; i < 2; i++) {
        uint64_t had[2];
        std::memcpy(had, before->data() + 0x448 + 0x130 * i, 16);
        const std::string name = settings[i]->name.cstr();
        settings[i]->pResult = nullptr, settings[i]->pResource = nullptr;
        if (had[0] || had[1]) settings[i]->Load(sead::SafeString(name.c_str()), false);
    }

    // The base source (its layers' blends: checked only, its values are the game's getters')
    Bytes base;
    const Bytes* baseBefore = run.find(WE_BASE, 0);
    const Bytes* baseAfter = run.find(WE_BASE, 1);
    if (baseBefore && baseAfter) {
        base = carried(*baseBefore, st.ownBase, st.engineBase, carries);
        t_localIndex = (*baseAfter)[0x2b10];
        t_base = &base;
    }

    gsys::WorldEnvUpdateGlobals g;
    g.pPlayer = player, g.pManager = manager;
    W->Update(g, *input, *override_);
    t_base = nullptr;

    // The check: W's words that the update left
    Bytes own(raw, raw + WE_WORLD_SIZE);
    for (size_t o = 0; o < own.size(); o += 4)
        if (is_engine_word(o)) std::memcpy(&own[o], after->data() + o, 4);
    std::memcpy(&own[0xa69], after->data() + 0xa69, 3);   // (the engine copies the weather without its padding)
    size_t equal = 0, close = 0, other = 0;
    std::string list;
    compare(own, *after, [](size_t o) { return is_engine_word(o) || is_name_word(o); }, equal, close, other, list);
    for (size_t n : kNames)
        if (std::strcmp(name_at(own.data() + n), name_at(after->data() + n))) {
            other++;
            list += std::string(" name ") + name_at(own.data() + n) + " (engine " + name_at(after->data() + n) + ")";
        }
    size_t bEqual = 0, bClose = 0, bOther = 0;
    std::string bList;
    if (!base.empty()) compare(base, *baseAfter, skip_base, bEqual, bClose, bOther, bList);

    // The frame's environment: the values, colours and fog by hr's own blend; the engine's are check values
    MirrorEnv out = env;
    size_t vEqual = 0, vOther = 0;
    std::string vList;
    const auto check = [&](const char* what, uint32_t i, float a, float e) {
        float d = 0;
        uint32_t x, y;
        std::memcpy(&x, &a, 4), std::memcpy(&y, &e, 4);
        if (x == y || near_words(x, y, &d)) vEqual++;
        else if (vOther++ < 8) {
            char t[64];
            std::snprintf(t, sizeof t, " %s %#x (%.6g, engine %.6g)", what, i, a, e);
            vList += t;
        }
    };
    for (auto& [i, v] : out.value) check("value", i, v = W->values.Get((s32)i, 0), env.value[i]);
    for (auto& [i, c] : out.color) {
        const nn::util::Float4 x = W->values.GetColor((s32)i, 0);
        c = {x.x, x.y, x.z, x.w};
        for (int k = 0; k < 4; k++) check("colour", i, c[k], env.color[i][k]);
    }
    out.hemi_link = W->values.GetFlag(0x75, 0);
    out.ev_adapted = W->adjustedExposure, out.ev = W->exposure, out.exposure_adapted = W->exposureScale;
    out.light[0] = W->sunDirection.x, out.light[1] = W->sunDirection.y, out.light[2] = W->sunDirection.z;
    out.min_elevation = W->state.frame.sunMotion.minSkyElevation, out.weight = W->values.blend, out.sky_clock = W->skyB5c;
    check("ev", 0, out.ev, env.ev), check("ev'", 0, out.ev_adapted, env.ev_adapted), check("2^-ev'", 0, out.exposure_adapted, env.exposure_adapted);
    for (uint32_t k = 0; k < 3; k++) check("light", k, out.light[k], env.light[k]);
    check("weight", 0, out.weight, env.weight), check("sky clock", 0, out.sky_clock, env.sky_clock);
    check("hemi link", 0, out.hemi_link, env.hemi_link);
    if (out.have_fog) {
        out.fog.enabled = W->values.GetFlag(0x10, 0), out.fog.disable_scatter = W->values.GetFlag(0x11, 0);
        check("fog", 0, out.fog.enabled, env.fog.enabled), check("fog", 1, out.fog.disable_scatter, env.fog.disable_scatter);
        for (int i = 0; i < 2; i++) {
            out.fog.fog_on[i] = W->values.GetFlag(0x18 + i, 0);
            check("fog on", i, out.fog.fog_on[i], env.fog.fog_on[i]);
            static const uint8_t flags[8] = {0, 1, 1, 1, 1, 0, 0, 0};
            static const float v[27] = {7, 1, 1, 1, 1, 7, 1, 1, 1, 1, 0.4f, 7, 7, 0, 0, 0, 1, 0.5f, 100, 0, 1, 3, 4, 1, 30, 100, 1};
            alignas(16) uint8_t set[sizeof(gsys::EnvFogRecord) + 0x74] = {};
            std::memcpy(set, flags, 8), std::memcpy(set + 8, v, sizeof v);
            set[0] = out.fog.fog_on[i];
            if (set[0]) gsys::FillVolumeFogSet(reinterpret_cast<gsys::EnvFogRecord*>(set), *W, (u32)i);
            std::memcpy(out.fog.set[i].flag, set, 8), std::memcpy(out.fog.set[i].v, set + 8, sizeof out.fog.set[i].v);
            for (uint32_t k = 0; k < 8; k++) check("fog set flag", 0x10u * i + k, out.fog.set[i].flag[k], env.fog.set[i].flag[k]);
            for (uint32_t k = 0; k < sizeof out.fog.set[i].v / 4; k++) check("fog set", 0x100u * i + k, out.fog.set[i].v[k], env.fog.set[i].v[k]);
        }
    }
    scope.reset();
    run.pWorld = W, run.pManager = manager;
    g_updates[present] = runP;
    constexpr size_t kKept = 96;   // (the renderer is up to a few dozen presents behind)
    while (g_updates.size() > kKept) g_updates.erase(g_updates.begin());

    st.frames++;
    const bool differs = other || bOther || vOther || !run.missing.empty();
    st.differed += differs;
    if (st.frames <= 4 || st.frames % 120 == 0 || (differs && st.told++ < 60))
        std::fprintf(stderr,
                     "hr port check: world env at present %lld (frame %lld, %lld differed; %s): W %zu words equal, %zu within 1e-4, %zu differ:%s; "
                     "base %zu equal, %zu close, %zu differ:%s; values %zu equal, %zu differ:%s%s%s\n",
                     present, st.frames, st.differed, carries ? "carried" : "seeded", equal, close, other, list.c_str(), bEqual, bClose, bOther, bList.c_str(),
                     vEqual, vOther, vList.c_str(), run.missing.empty() ? "" : "; missing", run.missing.c_str());
    st.have = true, st.world = world, st.present = present;
    st.own = std::move(own), st.engine = *after;
    if (baseAfter) st.engineBase = *baseAfter;
    // (the resources and the strings' pointers of the engine's)
    if (!base.empty()) {
        for (size_t o = 0; o + 4 <= base.size(); o += 4)
            if (o < 0x10 || o >= 0x2ff8 || (o >= 0x2b18 && o < 0x2b38)) std::memcpy(&base[o], baseAfter->data() + o, 4);
        st.ownBase = std::move(base);
    }
    env = out;
    return true;
}

namespace {
/// Words the application changed, by object (the engine's words before are the check)
struct Words {
    const char* name;
    const uint8_t* at;
    Bytes before;
    Words(const char* n, const void* p, size_t size) : name(n), at(static_cast<const uint8_t*>(p)), before(at, at + size) {}
};
}

bool world_env_port_apply(EnvHandover& h) {
    std::lock_guard<std::mutex> lock(g_lock);
    // (the scene is handed over before its present's own application: it holds the one before)
    auto it = g_updates.lower_bound(h.present);
    if (it == g_updates.begin() || h.present - std::prev(it)->first > 2) {
        std::fprintf(stderr, "hr: world env apply at present %lld: no update of it (%zu held, %lld..%lld)\n", h.present, g_updates.size(),
                     g_updates.empty() ? -1 : g_updates.begin()->first, g_updates.empty() ? -1 : g_updates.rbegin()->first);
        return false;
    }
    --it;
    Run& run = *it->second;
    Scope scope(run);
    gsys::RmScene& scene = *h.scene;
    auto* mainScene = const_cast<gsys::RmModelScene*>(h.arg.pModelScene);

    std::vector<Words> words;
    words.emplace_back("scene", &scene, sizeof scene);
    words.emplace_back("item", scene.pItems, sizeof *scene.pItems);
    words.emplace_back("sky", scene.pSkySource, sizeof *scene.pSkySource);
    words.emplace_back("volume fog", scene.pVolumeFog, sizeof *scene.pVolumeFog);
    words.emplace_back("main light", scene.lights.pMain, sizeof *scene.lights.pMain);
    words.emplace_back("shading analyzer", scene.pShadingAnalyzer, 0x3a8);
    words.emplace_back("local shadow", scene.pLocalShadow, 0xc30);
    words.emplace_back("bloom", scene.pCa8, scene.pCa8 ? sizeof(gsys::EnvCa8) : 0);

    // The scene's objects that hr has no copy of: spares (what the sky reads of the fog is what the fog was given), or
    // none; the ones handed over in part are completed for the call
    const gsys::RmScene kept = scene;
    alignas(16) static uint8_t spareLight[sizeof(gsys::EnvSkyFog) + sizeof(gsys::EnvWhiteBalance) + 64];
    std::memset(spareLight, 0, sizeof spareLight);
    static gsys::RmParamSet noParams;
    alignas(16) static uint8_t shadow[sizeof(gsys::LocalShadowManager) + 0xc80], ca8[sizeof(gsys::WorldCa8)];
    std::memset(shadow, 0, sizeof shadow), std::memset(ca8, 0, sizeof ca8);
    std::memcpy(shadow, kept.pLocalShadow, 0xc30);
    if (kept.pCa8) std::memcpy(ca8, static_cast<const void*>(kept.pCa8), sizeof(gsys::EnvCa8));
    scene.lights = {};
    scene.lights.pMain = kept.lights.pMain;
    scene.itemCount = 1;   // (the main view's item)
    scene.pSkyFog = reinterpret_cast<gsys::EnvSkyFog*>(spareLight);
    scene.pA18 = nullptr, scene.pDofSettings = nullptr, scene.pSunOcclusion = nullptr, scene.pWhiteBalance = nullptr;
    scene.pStars = nullptr;
    scene.pParams978 = &noParams;
    scene.pLocalShadow = reinterpret_cast<gsys::LocalShadowManager*>(shadow);
    scene.pCa8 = reinterpret_cast<gsys::EnvCa8*>(ca8);
    auto* post = mainScene->pPost1a48;
    const auto* sky = mainScene->pSkyObjects;
    auto* obj19c0 = mainScene->pObj19c0;
    mainScene->pPost1a48 = nullptr, mainScene->pSkyObjects = nullptr;
    alignas(16) static uint8_t bytes19c0[0x800];
    mainScene->pObj19c0 = reinterpret_cast<decltype(mainScene->pObj19c0)>(bytes19c0);

    gsys::EnvPlayer player;
    player.pScene = &scene;
    player.renderingMode = h.globals.pPlayer->renderingMode;
    gsys::RmRoot root;
    gsys::RmModelScene* mains[1] = {mainScene};
    root.ppMainScene = mains;
    float rainRate = 1;
    gsys::WorldEnvGlobals g;
    g.pPlayer = &player, g.pRoot = &root, g.pManager = run.pManager, g.pRainRate = &rainRate;
    auto wgsys = std::make_unique<gsys::WorldGsys>();
    g.pGsys = wgsys.get();
    gsys::WorldEnv& W = *run.pWorld;
    W.Apply(g, *run.pOverride);

    std::memcpy(static_cast<void*>(kept.pLocalShadow), shadow, 0xc30);
    if (kept.pCa8) std::memcpy(static_cast<void*>(kept.pCa8), ca8, sizeof(gsys::EnvCa8));
    scene.lights = kept.lights, scene.itemCount = kept.itemCount, scene.pSkyFog = kept.pSkyFog, scene.pA18 = kept.pA18;
    scene.pDofSettings = kept.pDofSettings, scene.pSunOcclusion = kept.pSunOcclusion, scene.pWhiteBalance = kept.pWhiteBalance;
    scene.pStars = kept.pStars, scene.pParams978 = kept.pParams978, scene.pLocalShadow = kept.pLocalShadow, scene.pCa8 = kept.pCa8;
    mainScene->pPost1a48 = post, mainScene->pSkyObjects = sky, mainScene->pObj19c0 = obj19c0;

    size_t equal = 0, close = 0, other = 0;
    std::string list;
    for (const Words& w : words) {
        std::string l;
        size_t o = 0;
        const Bytes now(w.at, w.at + w.before.size());
        compare(now, w.before, [](size_t) { return false; }, equal, close, o, l);
        other += o;
        if (o) list += std::string(" ") + w.name + ":" + l;
    }
    static long long runs = 0, differed = 0;
    static int told = 0;
    runs++, differed += other != 0;
    if (runs <= 4 || runs % 120 == 0 || (other && told++ < 40))
        std::fprintf(stderr, "hr port check: world env apply at present %lld (update of %lld; run %lld, %lld differed): %zu words equal, %zu within 1e-4, %zu differ%s\n",
                     h.present, it->first, runs, differed, equal, close, other, list.c_str());
    return true;
}

/// What the engine's functions gave the frame (the definitions below)
struct WorldEnvCalls {
    static void load_settings(gsys::EnvSettings& s, const char* name) {
        s.Clear();
        s.name.copy(name);
        if (!t_run || !name[0]) return;
        Run& run = *t_run;
        for (uint32_t i = 0; i < 4; i++) {
            const Bytes* w = run.find(i < 2 ? WE_WORLD : WE_WORLD_AFTER);
            if (!w || std::strcmp(name_at(w->data() + 0x458 + 0x130 * (i & 1)), name)) continue;
            s.pResult = run.object<gsys::EnvSettingsResult>(WE_SETTINGS_RESULT, i);
            if (auto* p = run.chain<gsys::EnvSettingsParam>(WE_SETTINGS_PARAM, i * 4)) {
                auto* res = run.zeroed<gsys::EnvSettingsResource>();
                res->pParam = p;
                s.pResource = res;
            }
            if (s.IsSet()) return;
        }
        run.missing += std::string(" settings ") + name;
    }
    static gsys::EnvValueSource* source(const gsys::EnvPaletteName& name) {
        Run& run = *t_run;
        const Bytes& after = *run.find(WE_WORLD_AFTER);
        const size_t at[2] = {0xa8, 0x1c8};   // (the next one's name, the previous one's)
        for (int i = 0; i < 2; i++) {
            uint32_t type;
            std::memcpy(&type, &after[at[i] + 8], 4);
            if (type == (uint32_t)name.type && std::strcmp(name_at(&after[at[i] + 0x10]), name.name.cstr()) == 0)
                return run.source(i + 1);
        }
        run.missing += std::string(" palette ") + name.name.cstr();
        return nullptr;
    }
    static void base_update(const gsys::EnvPaletteRequest& request) {
        if (!t_base) return;
        uint8_t* b = t_base->data();
        const auto strings = [b](size_t channel) {
            for (size_t i = 0; i < 4; i++) own_string(b + channel + 0x20 + 0x120 * i + 8);
        };
        strings(0x10), strings(0x2b38);
        for (size_t i = 0; i < 8; i++) strings(0x4d0 + 0x4c8 * i);
        gsys::EnvBaseGlobals g;
        g.holdFrames = request.frames;
        reinterpret_cast<gsys::EnvBaseSource*>(b)->Update(gsys::EnvBaseRequest(request), g);
    }
    static bool game_flag(uint32_t hash) {
        const auto& s = *reinterpret_cast<const gsys::EnvBaseSource*>(t_base->data());
        return t_localIndex < 8 && s.localChannels[t_localIndex].flagHash == hash;
    }
};

}  // namespace hr

// The engine's functions the update calls
namespace gsys {
void EnvSettings::Load(const sead::SafeString& settingsName, bool) {
    const std::string n = settingsName.cstr();
    hr::WorldEnvCalls::load_settings(*this, n.c_str());
}
EnvValueSource* CreateEnvValueSource(const EnvPaletteName& name, void*) { return hr::WorldEnvCalls::source(name); }
void DestroyEnvValueSource(EnvValueSource*) { HR_STAND_IN(); }   // (the tables are the frame's)
void UpdateEnvValueSources(SceneEnvValues&, const EnvPaletteRequest& request) { hr::WorldEnvCalls::base_update(request); }
// (the palettes' resources are not hr's: a name that is asked for is there)
bool LoadAreaPalette(EnvPaletteHandle*, const sead::SafeString&) { HR_STAND_IN(); return true; }
bool LoadEventPalette(EnvPaletteHandle*, const sead::SafeString&) { HR_STAND_IN(); return true; }
bool LoadLocalPalette(EnvPaletteHandle*, const sead::SafeString&) { HR_STAND_IN(); return true; }
void ReleasePalette(EnvPaletteHandle*) { HR_STAND_IN(); }
const char* GetPaletteName(const EnvPaletteHandle&) { HR_STAND_IN(); return nullptr; }
bool HasEventPaletteGroup(const EnvPaletteHandle&, s32) { HR_STAND_IN(); return false; }
bool GetGameFlag(u32 hash) { return hr::WorldEnvCalls::game_flag(hash); }
f32 GetLocalBlendSpeedScale() { HR_STAND_IN(); return 1.0f; }
f32 AdjustLocalBlend(f32, f32 after) { return after; }
void UpdateEnvBaseTime(EnvBaseSource&, const EnvBaseRequest&) { HR_STAND_IN(); }
const WmGlobalParam& GetStaticWmGlobalParam() {
    static WmGlobalParam param;
    return param;
}
const void* FindDefaultParam(const char* const&) { return &GetStaticWmGlobalParam(); }
// (WorldEnv::Apply's: what they write is the engine's own objects, which hr has no copy of)
// (exposure_env_set's scene part; the material parameter p_dynamic_exposure is the engine's)
void SetSceneExposure(RmScene& scene, f32 ev, f32 scale, f32 baseScale, bool) {
    scene.ev = ev;
    scene.exposureDac = scale;
    scene.exposureDb0 = scene.renderFlags & RmScene::RenderFlag_UseExposureScale ? scale : baseScale;
    SceneShadingAnalyzer& analyzer = *scene.pShadingAnalyzer;
    analyzer.ev = ev;
    if ((analyzer.fixedFlags & SceneShadingAnalyzer::Fixed_Ev) == 0) analyzer.fixedEv = ev;
    f32(&exposure)[4] = scene.pItems[0].exposure;
    exposure[0] = scene.exposureDb0;
    exposure[1] = scene.exposureDac;
    exposure[2] = scene.exposureDb0 / scene.exposureDac;
    exposure[3] = scene.ev;
}
void SetDiffuseAmbientIntensity(RmScene&, f32) { HR_STAND_IN(); }
void SetSpecularAmbientIntensity(RmScene&, f32) { HR_STAND_IN(); }
void SetDepthShadowWords(RmScene&, f32, f32) { HR_STAND_IN(); }
SkyObject* CastToSkyObject(void*) { HR_STAND_IN(); return nullptr; }
s32 GetEnvInt(const EnvValues448&, s32) { HR_STAND_IN(); return 0; }
nn::util::Float2 GetEnvVector2(const EnvValues448&, s32) { HR_STAND_IN(); return {}; }
void DofSettings::SetSettings(const DofVignetting&, u32, s32) { HR_STAND_IN(); }
WorldActorRef AcquireWorldActor(void*) { HR_STAND_IN(); return {}; }
void ReleaseWorldActor(WorldActorRef&) { HR_STAND_IN(); }
void* GetActorModel(void*) { HR_STAND_IN(); return nullptr; }
void FindModelParts(void*, const void*, ModelPartHandle*, s32) { HR_STAND_IN(); }
void SetModelPartTransform(const ModelPartHandle*, const void*) { HR_STAND_IN(); }
}  // namespace gsys
