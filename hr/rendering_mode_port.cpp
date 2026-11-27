// scene_rendering_mode_apply on hr; see rendering_mode_port.h.
#include "rendering_mode_port.h"

#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <stdexcept>

#include "../hrhost/engine_blocks.h"
#include "port/env/rendering_mode.h"

namespace hr {

namespace pe = hr::port::env;

namespace {

struct Region {
    rm_region h;
    const uint8_t* bytes;
};
uint32_t key(uint32_t tag, uint32_t index) { return tag << 16 | index; }

/// The tail's first hook (handle_acquire): the run stops there
struct TailStop {};

struct Replay : pe::RenderingModeHooks {
    const rm_call* calls = nullptr;
    uint32_t count = 0, next = 0;
    std::string log, error;
    float cube_param = 0;
    uint32_t pop(bool (*kind)(uint32_t), const char* what) {
        if (next >= count) throw std::runtime_error(std::string("the port calls ") + what + " past the engine's calls");
        const rm_call c = calls[next++];
        if (!kind(c.site)) {
            char b[96];
            std::snprintf(b, sizeof b, "call %u: the port calls %s, the engine's site %u", next - 1, what, c.site);
            throw std::runtime_error(b);
        }
        return c.value;
    }
    static bool is_find(uint32_t s) { return s >= RM_SITE_FIND_EXPOSURE && s <= RM_SITE_FIND_DEPTH_SCALE; }
    static bool is_views(uint32_t s) { return s >= RM_SITE_VIEWS_EXPOSURE && s <= RM_SITE_VIEWS_APPLY_LOOP; }
    static bool is_cube(uint32_t s) { return s == RM_SITE_CUBE_FAR_PARAM; }
    void lock(void*) override {}
    void unlock(void*) override {}
    int32_t param_find(pe::RmParamSet*, int32_t, const char* name) override {
        const int32_t i = (int32_t)pop(is_find, "a parameter find");
        log += std::string(" ") + name + "=" + std::to_string(i);
        return i;
    }
    void param_set(pe::RmParamSet*, int32_t, int32_t index, float value) override {
        char b[48];
        std::snprintf(b, sizeof b, " set[%d]=%g", index, value);
        log += b;
    }
    int32_t view_count(pe::RmModelScene*) override { return (int32_t)pop(is_views, "the view count"); }
    const float* cube_far_param(const void*) override {
        const uint32_t v = pop(is_cube, "f_80ea2e30");
        std::memcpy(&cube_param, &v, 4);
        return &cube_param;
    }
    const uint8_t* handle_acquire(const uint8_t*) override { throw TailStop{}; }
    void handle_release(const uint8_t*) override { throw std::runtime_error("handle_release before handle_acquire"); }
    void box_list_reset(pe::RmShadowBoxList*) override { throw std::runtime_error("the tail ran"); }
    const uint8_t* stage_parent(const uint8_t*) override { throw std::runtime_error("the tail ran"); }
    const void* banc_get(pe::BancGetter, const uint8_t*) override { throw std::runtime_error("the tail ran"); }
    pe::RmShadowBox* box_alloc(pe::RmShadowBoxList*) override { throw std::runtime_error("the tail ran"); }
};

/// The rebuilt objects: host buffers holding the regions at their engine offsets, the pointers the body follows set to
/// them (the engine's values kept to put back before the check)
struct Objects {
    std::map<uint32_t, const Region*> in;
    std::vector<std::unique_ptr<uint8_t[]>> owned;
    std::map<uint32_t, uint8_t*> at;     // key -> the host copy of the region's bytes
    struct Fix { uint8_t* p; uint64_t engine; };
    std::vector<Fix> fixes;
    std::string missing;

    uint8_t* alloc(size_t n) {
        owned.emplace_back(new uint8_t[n]());
        return owned.back().get();
    }
    /// The region's object in a buffer of at least min bytes (null: no region)
    uint8_t* object(uint32_t tag, uint32_t index, size_t min) {
        const auto it = in.find(key(tag, index));
        if (it == in.end()) return nullptr;
        const rm_region& h = it->second->h;
        uint8_t* b = alloc(std::max<size_t>(min, (size_t)h.off + h.size));
        place(tag, index, b);
        return b;
    }
    /// The region's bytes copied into base at its offset
    void place(uint32_t tag, uint32_t index, uint8_t* base) {
        const auto it = in.find(key(tag, index));
        if (it == in.end()) return;
        const rm_region& h = it->second->h;
        std::memcpy(base + h.off, it->second->bytes, h.size);
        at[key(tag, index)] = base + h.off;
    }
    /// base+off (the engine's pointer) set to host; an engine pointer with no object is named
    void fix(uint8_t* base, size_t off, void* host, const char* what) {
        uint64_t e;
        std::memcpy(&e, base + off, 8);
        if (e && !host) missing += std::string(" ") + what;
        fixes.push_back({base + off, e});
        const uint64_t h = reinterpret_cast<uintptr_t>(host);
        std::memcpy(base + off, &h, 8);
    }
    void restore() {
        for (auto it = fixes.rbegin(); it != fixes.rend(); ++it) std::memcpy(it->p, &it->engine, 8);
    }
};

template <class T> T rd(const uint8_t* p, size_t off) {
    T v;
    std::memcpy(&v, p + off, sizeof v);
    return v;
}

}  // namespace

RenderingModeRun rendering_mode_run(const std::vector<uint8_t>& block) {
    RenderingModeRun out;
    const uint8_t* b = block.data();
    const size_t n = block.size();
    rm_header hd;
    const size_t calls_at = sizeof hd, regions_at = calls_at + RM_MAX_CALLS * sizeof(rm_call);
    if (n < regions_at) return out.why = "the block is short", out;
    std::memcpy(&hd, b, sizeof hd);
    if (hd.version != RM_VERSION) return out.why = "version " + std::to_string(hd.version), out;
    if (hd.calls > RM_MAX_CALLS) return out.why = "too many calls", out;
    out.mode = (int)hd.mode;
    std::vector<Region> rin, rout;
    size_t o = regions_at;
    for (int pass = 0; pass < 2; pass++)
        for (uint32_t i = 0; i < hd.regions; i++) {
            Region r;
            if (o + sizeof r.h > n) return out.why = "the regions are short", out;
            std::memcpy(&r.h, b + o, sizeof r.h);
            o += sizeof r.h;
            const size_t pad = (r.h.size + 7u) & ~size_t{7};
            if (o + pad > n) return out.why = "a region is short", out;
            r.bytes = b + o;
            o += pad;
            (pass ? rout : rin).push_back(r);
        }

    Objects ob;
    for (const Region& r : rin) ob.in[key(r.h.tag, r.h.index)] = &r;
    uint8_t* S = ob.object(RM_SCENE, 0, sizeof(pe::RmScene));
    uint8_t* L = ob.object(RM_L, 0, sizeof(pe::RmModelScene));
    if (!S || !L) return out.why = "no scene or L region", out;

    // S's objects
    ob.fix(S, 0x968, ob.object(RM_GATE_968, 0, sizeof(pe::RmGate968)), "S+0x968");
    {
        const uint32_t items = rd<uint32_t>(S, 0x988);
        if (items > RM_MAX_ITEMS) return out.why = "more items than handed over", out;
        uint8_t* arr = items ? ob.alloc((size_t)items * 0x8d0) : nullptr;
        for (uint32_t i = 0; i < items; i++) ob.place(RM_ITEM, i, arr + (size_t)i * 0x8d0);
        ob.fix(S, 0x990, arr, "S+0x990");
    }
    {
        uint8_t* cf = ob.object(RM_CUBE_FAR, 0, sizeof(pe::RmCubeFar));
        ob.fix(S, 0xb10, cf, "S+0xb10");
        if (cf) ob.fix(cf, 0x28, ob.object(RM_CUBE_FAR_OWNER, 0, 0x158), "cube_far+0x28");
    }
    {
        uint8_t* co = ob.object(RM_CASCADE_OWNER, 0, sizeof(pe::RmCascadeOwner));
        ob.fix(S, 0xb28, co, "S+0xb28");
        if (co) {
            const uint32_t c = rd<uint32_t>(co, 0x10);
            if (c > RM_MAX_CASCADES) return out.why = "more cascade records than handed over", out;
            uint8_t* recs = c ? ob.alloc((size_t)c * 0x7408) : nullptr;
            for (uint32_t i = 0; i < c; i++) ob.place(RM_CASCADE_RECORD, i, recs + (size_t)i * 0x7408);
            ob.fix(co, 0x18, recs, "cascades+0x18");
        }
    }
    ob.fix(S, 0xb30, ob.object(RM_QUALITY, 0, sizeof(pe::RmShadowQuality)), "S+0xb30");
    ob.fix(S, 0xb88, ob.object(RM_B88, 0, 0x12), "S+0xb88");
    ob.fix(S, 0xba8, ob.object(RM_LOCAL_SHADOW, 0, sizeof(pe::RmLocalShadow)), "S+0xba8");
    {
        uint8_t* bf0 = ob.object(RM_BF0, 0, sizeof(pe::RmBf0));
        ob.fix(S, 0xbf0, bf0, "S+0xbf0");
        if (bf0) ob.fix(bf0, 0, ob.object(RM_BF0_INNER, 0, sizeof(pe::RmBf0Inner)), "bf0+0");
    }
    {
        uint8_t* c00 = ob.object(RM_C00, 0, sizeof(pe::RmC00));
        ob.fix(S, 0xc00, c00, "S+0xc00");
        if (c00)
            for (uint32_t k = 0; k < 3; k++)
                if (rd<int32_t>(c00, 0x318 + 0x20 * k) >= 1)
                    ob.fix(c00, 0x320 + 0x20 * k, ob.object(RM_C00_ARRAY, k, 0), "c00 array");
    }
    ob.fix(S, 0xc28, ob.object(RM_C28, 0, 0x1e9), "S+0xc28");
    ob.fix(S, 0xc60, ob.object(RM_C60, 0, sizeof(pe::RmC60)), "S+0xc60");
    ob.fix(S, 0xc98, ob.object(RM_SKY, 0, sizeof(pe::RmSkyGround)), "S+0xc98");
    ob.fix(S, 0xca0, ob.object(RM_SKY, 1, sizeof(pe::RmSkyGround)), "S+0xca0");

    // L's objects
    {
        const uint32_t views = rd<uint32_t>(L, 0x130);
        if (views > RM_MAX_VIEWS) return out.why = "more view records than handed over", out;
        uint8_t* recs = views ? ob.alloc((size_t)views * 0x5548) : nullptr;
        for (uint32_t i = 0; i < views; i++) {
            uint8_t* rec = recs + (size_t)i * 0x5548;
            ob.place(RM_VIEW_RECORD, i, rec);
            uint8_t* grp = ob.object(RM_VIEW_GROUPS, i, 0x108);
            ob.fix(rec, 0x5f8, grp, "view record +0x5f8");
            if (grp) ob.fix(grp, 0x100, ob.object(RM_VIEW_DEPTH_WORDS, i, 0x48), "groups +0x100");
        }
        ob.fix(L, 0x138, recs, "L+0x138");
    }
    ob.fix(L, 0x168, ob.object(RM_SHADOW_PARAMS, 0, sizeof(pe::RmShadowParams)), "L+0x168");
    ob.fix(L, 0x19c0, ob.object(RM_L_19C0, 0, sizeof(pe::RmL19c0)), "L+0x19c0");
    ob.fix(L, 0x1a70, ob.object(RM_L_1A70, 0, sizeof(pe::RmL1a70)), "L+0x1a70");
    ob.fix(L, 0x2ed8, ob.object(RM_L_2ED8, 0, sizeof(pe::RmL2ed8)), "L+0x2ed8");
    ob.fix(L, 0x30f0, ob.object(RM_CUBE_CULL, 0, sizeof(pe::RmCubeCull)), "L+0x30f0");
    if (!ob.missing.empty()) return out.why = "objects not handed over:" + ob.missing, out;

    // The globals: R+0x58 -> the variable holding L; G with the mode byte; the gsys word; the stage owner (the tail's
    // handle, which stops the run)
    uint8_t* root = ob.alloc(sizeof(pe::RmRoot));
    uint8_t* var = ob.alloc(8);
    {
        const uint64_t l = reinterpret_cast<uintptr_t>(L), v = reinterpret_cast<uintptr_t>(var);
        std::memcpy(var, &l, 8), std::memcpy(root + 0x58, &v, 8);
    }
    uint8_t* G = ob.alloc(0x2e6);
    G[0x2e5] = (uint8_t)hd.mode;
    uint8_t* gsys = ob.object(RM_GSYS, 0, sizeof(pe::RmGsys));
    if (!gsys) return out.why = "no gsys region", out;
    pe::RenderingModeGlobals g;
    g.graphics = G, g.root = reinterpret_cast<const pe::RmRoot*>(root), g.gsys = reinterpret_cast<pe::RmGsys*>(gsys);
    g.stage_owner = ob.alloc(0x40);

    Replay h;
    std::vector<rm_call> calls(hd.calls);
    std::memcpy(calls.data(), b + calls_at, hd.calls * sizeof(rm_call));
    h.calls = calls.data(), h.count = hd.calls;
    bool tail = false;
    try {
        pe::scene_rendering_mode_apply(reinterpret_cast<pe::RmScene*>(S), g, h);
    } catch (const TailStop&) {
        tail = true;
    } catch (const std::exception& e) {
        return out.why = e.what(), out;
    }
    if (!tail) return out.why = "the main body returned before its tail call (b[S+0xe20] bit 1 clear)", out;
    if (h.next != h.count) return out.why = "the port made " + std::to_string(h.next) + " of the engine's " + std::to_string(h.count) + " calls", out;
    out.calls = (int)h.next, out.hooks = h.log;

    // The outputs (read through the host pointers, before the engine's pointers are put back)
    for (int k = 0; k < 2; k++)
        if (const auto* s = reinterpret_cast<pe::RmScene*>(S); (k ? s->sky : s->sky_source) != nullptr) {
            out.sky_have[k] = true;
            std::memcpy(out.sky_ground[k], reinterpret_cast<const uint8_t*>(k ? s->sky : s->sky_source) + 0xa48, 0x10);
        }
    if (const pe::RmCubeCull* c = reinterpret_cast<pe::RmModelScene*>(L)->cube_cull) out.cube_have = true, out.cube_far = c->far_distance;
    out.cascades_on = reinterpret_cast<pe::RmModelScene*>(L)->shadow_params->cascades_on;
    out.env_dc8 = reinterpret_cast<pe::RmScene*>(S)->unk_dc8;

    // The check: every region against the engine's at the tail call's entry
    ob.restore();
    for (const Region& r : rout) {
        out.regions++;
        const auto it = ob.at.find(key(r.h.tag, r.h.index));
        if (it == ob.at.end()) {
            out.differ += " " + std::to_string(r.h.tag) + ":" + std::to_string(r.h.index) + " (not rebuilt)";
            continue;
        }
        uint32_t i = 0;
        while (i < r.h.size && it->second[i] == r.bytes[i]) i++;
        if (i == r.h.size) out.regions_equal++;
        else {
            char t[64];
            std::snprintf(t, sizeof t, " %u:%u +%#x (%#x, engine %#x)", r.h.tag, r.h.index, r.h.off + i, it->second[i], r.bytes[i]);
            out.differ += t;
        }
    }
    out.ran = true;
    return out;
}

}  // namespace hr
