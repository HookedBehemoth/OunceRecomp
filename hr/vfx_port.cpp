// The effects' draw path on its port (hr/vfx_port.h): the guest objects of tags 62..67 copied to host memory with the
// pointer fields the port reads moved to the copies (typed, memoised by guest address, in the order of
// model_mirror.c mirror_vfx_walk), vtables and function pointers as the guest addresses SNAP_VFX_CODE gives, then
// draw_method_dispatch per SNAP_VFX_CALL in the game's order on one mirror (the per-core cursors and caches carry
// over between calls as in the game).
#include "vfx_port.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <set>

#include "gsys/gsys_VfxCallback.h"
#include "port/vfx/bind_types.h"
#include "port/vfx/draw_method.h"
#include "port/vfx/hooks.h"
#include "port/vfx/types.h"
#include "sead/sead_Frustum.h"

namespace hr {
namespace {

namespace pv = port::vfx;

constexpr int kCores = 6;   // (model_mirror.c kVfxCores)
enum class Tag : uint16_t { kCall = 62, kMethod = 63, kOut = 64, kObj = 65, kCode = 66, kSort = 67 };
enum OutKind : uint32_t { kIndex = 10, kReady = 3,   // (1, 2 retired: the eset cull and the DrawPass run on their ports)
                           kType = 4, kM348 = 5, kM350 = 6, kM370 = 7, kM378 = 8, kSwitchParam = 9 };

#pragma pack(push, 1)
struct CallRec {
    uint64_t mgr, gfx, groups, cb, gsys;
    uint32_t count, mask, last, pad;
    uint8_t cb_bytes[0xf8];
    int32_t group_words[32];
    uint64_t defaults;   // (*g_84eb3030)
    uint64_t caller;     // (the guest return address in the calling pass)
};
struct MethodRec {
    uint64_t cb, sys, cmd8, mask, view;
    int32_t pass, core;
    uint32_t n, pad;
    uint8_t view_bytes[0x210];
};
struct OutRec {
    uint64_t cb, a, b, value;
    uint32_t kind, pad;
};
struct SortRec {
    uint64_t cb, renderer, emitter, buffer;
    int32_t count, pad;
};
#pragma pack(pop)

struct Missing {
    std::string what;
};

/// The host copies of the guest ranges, by range start (the largest range at a start), and the typed objects built on
/// them, by guest address
class Mirror {
public:
    explicit Mirror(const GuestObjects& go) : go_(go) {
        const uint64_t lo = GuestObjects::record_address((GuestTag)Tag::kCode, 0);
        const uint64_t hi = GuestObjects::record_address((GuestTag)Tag::kCode, 0xffffffffu);
        for (auto it = go.ranges.lower_bound(lo); it != go.ranges.end() && it->first <= hi; ++it)
            if (it->second.bytes.size() >= 16) {
                uint64_t f, v;
                std::memcpy(&f, it->second.bytes.data(), 8), std::memcpy(&v, it->second.bytes.data() + 8, 8);
                code_[f] = v;
            }
    }

    /// The host bytes of [g, g + n) (null: not handed over)
    uint8_t* host(uint64_t g, size_t n) {
        if (!g || !n || g >= GuestObjects::kRecordBase) return nullptr;
        // (a copy already made that holds it)
        for (auto it = copies_.upper_bound(g); it != copies_.begin();) {
            --it;
            if (g - it->first > go_.largest) break;
            if (g + n <= it->first + it->second.size) return it->second.data() + (g - it->first);
        }
        for (auto it = go_.ranges.upper_bound(g); it != go_.ranges.begin();) {
            --it;
            if (g - it->first > go_.largest) break;
            if (it->first >= GuestObjects::kRecordBase) continue;
            // (the largest readable range at this start)
            const uint64_t start = it->first;
            const GuestObjects::Range* best = nullptr;
            for (auto [a, b] = go_.ranges.equal_range(start); a != b; ++a)
                if (a->second.ok && (!best || a->second.bytes.size() > best->bytes.size())) best = &a->second;
            if (!best || g + n > start + best->bytes.size()) {
                while (it != go_.ranges.begin() && std::prev(it)->first == start) --it;
                continue;
            }
            Copy& c = copies_[start];
            if (c.size < best->bytes.size()) {   // (a smaller copy at this start would be moved; none is handed out yet)
                c.mem.reset(new uint64_t[(best->bytes.size() + 7) / 8 + 8]());
                c.size = best->bytes.size();
                std::memcpy(c.data(), best->bytes.data(), c.size);
                for (auto f = code_.lower_bound(start); f != code_.end() && f->first + 8 <= start + c.size; ++f)
                    std::memcpy(c.data() + (f->first - start), &f->second, 8);
            }
            return c.data() + (g - start);
        }
        return nullptr;
    }
    template <typename T> T* obj(uint64_t g, size_t n = sizeof(T)) { return reinterpret_cast<T*>(host(g, n)); }

    /// The guest address of a host pointer into a copy (0: none)
    uint64_t guest(const void* p) const {
        const uint8_t* q = static_cast<const uint8_t*>(p);
        for (const auto& [g, c] : copies_)
            if (q >= c.data() && q < c.data() + c.size) return g + (q - c.data());
        return 0;
    }

    /// A pointer field of a copy, moved to the copy of its target (n bytes from it); null stays null. Each field is
    /// moved once
    template <typename T> T* fix(T* const& field, size_t n, bool required, const char* what) {
        void* at = const_cast<T**>(&field);
        if (!fixed_.insert(at).second) return field;
        uint64_t g;
        std::memcpy(&g, at, 8);
        T* h = g ? reinterpret_cast<T*>(host(g, n)) : nullptr;
        if (g && !h && required) {
            char t[48];
            std::snprintf(t, sizeof t, " (%#llx, %zu bytes)", (unsigned long long)g, n);
            throw Missing{std::string(what) + t};
        }
        std::memcpy(at, &h, 8);
        return h;
    }
    bool fixed(const void* at) const { return fixed_.count(at) != 0; }
    const GuestObjects& objects() const { return go_; }
    /// The per-core rings' host mappings (Builder::system): copy 0 at the ring's base GPU address
    struct Ring {
        uint64_t base;
        const uint8_t* host;
        uint64_t size;
    };
    std::vector<Ring> rings;
    /// The port's bytes of [a, a + n) when a ring's mapping holds them (null: none)
    const uint8_t* ring_bytes(uint64_t a, uint64_t n) const {
        for (const Ring& r : rings)
            if (a >= r.base && a + n <= r.base + r.size) return r.host + (a - r.base);
        return nullptr;
    }
    std::map<uint64_t, std::pair<uint32_t, uint64_t>> index_buffers;   // ({buffer, offset} pair -> NVN type, GPU address)
    void mark(const void* at) { fixed_.insert(at); }
    std::deque<std::vector<uint8_t>>& owned() { return owned_; }

private:
    struct Copy {
        std::unique_ptr<uint64_t[]> mem;
        size_t size = 0;
        uint8_t* data() const { return reinterpret_cast<uint8_t*>(mem.get()); }
    };
    const GuestObjects& go_;
    std::map<uint64_t, uint64_t> code_;
    std::map<uint64_t, Copy> copies_;
    std::set<const void*> fixed_;
    std::deque<std::vector<uint8_t>> owned_;   // (host buffers the copies point at: draw lists, run buffers, mappings)
};

/// The shader of a variation record that was not handed over (Builder::resource); its program stops the call at
/// nvn_bind_program
const uint8_t kUnbuiltProgram = 0;
const pv::VfxGfxShader kUnbuiltShader{0, 0, {0, 0}, 0, &kUnbuiltProgram};

/// The typed builders (each fixes its object's pointer fields once; mirror_vfx_walk's sizes)
struct Builder {
    Mirror& m;
    std::map<uint64_t, bool> built;
    size_t unbuilt = 0;   // (variation records not handed over)

    bool once(const void* p) { return built.emplace(reinterpret_cast<uint64_t>(p), true).second; }

    void list(pv::VfxCallbackList& l) {
        if (l.count <= 0) return;
        m.fix(l.items, 8u * l.count, true, "a callback list's items");
        if (!once(l.items)) return;
        auto** items = const_cast<pv::VfxCallbackObject**>(l.items);
        for (int32_t i = 0; i < l.count; i++) m.fix(items[i], 8, true, "a callback object");
    }
    void primitive(pv::VfxPrimitive* p) {
        if (!p || !once(p)) return;
        uint8_t* b = reinterpret_cast<uint8_t*>(p);
        int32_t n = 0;
        std::memcpy(&n, b + 0x28, 4);
        if (n > 0) m.fix(*reinterpret_cast<uint8_t**>(b + 0x20), 0x20u * n, true, "a primitive's vertex buffer records");
    }
    void resource(pv::VfxRendererResource* r) {
        if (!r || !once(r) || r->vtable != pv::kParticleResourceVtable) return;
        auto* res = reinterpret_cast<pv::VfxParticleResource*>(r);
        int nv = 0;
        for (int8_t i : res->variation_index) nv = std::max(nv, i + 1);
        if (nv) {
            // (the records one by one (mirror_vfx_walk_resource takes each named one), into a host array; a record not
            // handed over is an unbuilt one below)
            const uint64_t g = reinterpret_cast<uint64_t>(res->variations);
            m.mark(&res->variations);
            std::vector<uint8_t>& st = m.owned().emplace_back(0x108u * nv);
            auto* recs = reinterpret_cast<pv::VfxVariationRecord*>(st.data());
            std::vector<bool> have(nv);
            for (int v = 0; v < nv; v++)
                if (const uint8_t* s = g ? m.host(g + 0x108ull * v, 0x108) : nullptr) std::memcpy(st.data() + 0x108 * v, s, 0x108), have[v] = true;
            res->variations = recs;
            for (int v = 0; v < nv; v++) {
                // (a record the capture took (its counts within mirror_vfx_walk's 64 and every pointer handed over) is
                // fixed; another is a record no selector may reach (the index bytes past the used ones) or one the
                // capture lacks: its shader becomes kUnbuiltShader, whose program makes nvn_bind_program stop the call,
                // so a draw that selects it reports it instead of reading the engine's memory)
                pv::VfxVariationRecord& R = recs[v];
                const bool counts = R.vertex_buffer_count >= 0 && R.vertex_buffer_count <= 64 && R.texture_count >= 0 && R.texture_count <= 64;
                bool ok = have[v] && counts;
                if (ok) {
                    auto fixed = [&](auto& field, size_t n) {
                        const bool had = field != nullptr;
                        return m.fix(field, n, false, "") != nullptr || !had;
                    };
                    ok = fixed(R.shader, 0x10);
                    if (ok && R.vertex_buffer_count > 0) ok = fixed(R.vertex_buffers, 0x28u * R.vertex_buffer_count);
                    if (ok && R.texture_count > 0) ok = fixed(R.texture_slots, 2u * R.texture_count) && fixed(R.textures, 0x40u * R.texture_count);
                }
                if (!ok) {
                    for (const void* at : {(const void*)&R.shader, (const void*)&R.vertex_buffers, (const void*)&R.texture_slots, (const void*)&R.textures})
                        m.mark(at);
                    R.shader = &kUnbuiltShader;
                    R.vertex_buffers = nullptr, R.texture_slots = nullptr, R.textures = nullptr;
                    R.vertex_buffer_count = 0, R.texture_count = 0;
                    unbuilt++;
                }
            }
            {   // (the particle buffer slots, 8 bytes per variation, the named ones on their own (mirror_vfx_walk_resource);
                // a slot not handed over stays 0)
                const uint64_t ps = reinterpret_cast<uint64_t>(res->particle_blocks);
                m.mark(&res->particle_blocks);
                std::vector<uint8_t>& sb = m.owned().emplace_back(8u * nv);
                for (int v = 0; v < nv; v++)
                    if (const uint8_t* s = ps ? m.host(ps + 8ull * v, 8) : nullptr) std::memcpy(sb.data() + 8 * v, s, 8);
                res->particle_blocks = reinterpret_cast<const pv::VfxBufferSlots*>(sb.data());
            }
        }
        primitive(m.fix(res->primitive, 0x30, true, "the resource's primitive"));
        if (res->blend.blend_state_count) m.fix(res->blend.blend_states, 8u * res->blend.blend_state_count, true, "the resource's blend states");
    }
    void renderer(pv::VfxRenderer* r) {
        if (!once(r)) return;
        int nm = 0;
        for (pv::VfxModuleList& l : r->module_lists) {
            if (l.count <= 0) continue;
            const uint8_t* ix = m.fix(l.indices, (size_t)l.count, true, "a renderer's module index list");
            for (int32_t i = 0; i < l.count; i++) nm = std::max(nm, ix[i] + 1);
        }
        if (nm) {
            auto** mods = const_cast<pv::VfxModule**>(m.fix(r->modules, 8u * nm, true, "a renderer's modules"));
            for (int i = 0; i < nm; i++) m.fix(mods[i], 8, true, "a renderer's module");
        }
        resource(m.fix(r->resource, 0x100, true, "a renderer's resource"));
        // (+0x1f0 / +0x1f8 / +0x218 are the particle renderer's (vfx_particle_renderer_inst_draw); other classes hold other
        // fields there, a float in one of Kokiri's)
        if ((pv::RendererVtable)r->vtable == pv::RendererVtable::kParticle) {
            m.fix(r->mesh_ready, 4, true, "a particle renderer's mesh ready word");
            m.fix(r->sort_enabled, 4, true, "a particle renderer's sort word");
            primitive(m.fix(r->primitive, 0x30, true, "a particle renderer's primitive"));
        }
    }
    void emitter(pv::VfxEmitter* em) {
        if (!once(em)) return;
        {   // (the translation's vectors +0x558 / +0x560: gsys::SwitchVfxRendererPass)
            auto* tr = reinterpret_cast<gsys::VfxEmitterTranslation*>(em);
            m.fix(tr->pBase, 0xc, true, "an emitter's translation base");
            m.fix(tr->pDir, 0xc, true, "an emitter's translation direction");
        }
        const pv::VfxEmitterOwner* ow = m.fix(em->owner, 0x158, false, "an emitter's owner");
        if (ow) m.fix(const_cast<pv::VfxEmitterOwner*>(ow)->state, 0x90, false, "an emitter owner's state");
        if (em->renderer_count <= 0) return;
        auto** rs = const_cast<pv::VfxRenderer**>(m.fix(em->renderers, 8u * em->renderer_count, true, "an emitter's renderers"));
        for (int32_t q = 0; q < em->renderer_count; q++)
            if (pv::VfxRenderer* r = m.fix(rs[q], 0x220, true, "a renderer")) renderer(r);
    }
    void eset(pv::VfxEmitterSet* e) {
        if (!once(e)) return;
        m.fix(e->cull_radius, 4, true, "an eset's cull radius");
        m.fix(e->cull_centre, 0xc, true, "an eset's cull centre");
        m.fix(e->cull_state, 0xc, true, "an eset's cull state");
        m.fix(e->sort_offset, 4, true, "an eset's sort offset");
        const pv::VfxEsetOwner* ow = m.fix(e->owner, 0x178, false, "an eset's owner");
        if (ow) m.fix(const_cast<pv::VfxEsetOwner*>(ow)->state, 0x68, false, "an eset owner's state");
        if (e->emitter_count <= 0) return;
        auto** ems = const_cast<pv::VfxEmitter**>(m.fix(e->emitters, 8u * e->emitter_count, true, "an eset's emitters"));
        for (int32_t k = 0; k < e->emitter_count; k++)
            if (pv::VfxEmitter* em = m.fix(ems[k], 0xc00, true, "an emitter")) emitter(em);
    }
    std::string system_failed;   // (the build of the system stopped: every call after it is not run either)
    /// The system and everything under it (a build that stops is not retried: the calls report its missing input
    /// instead of running on the pointers it left unfixed, which hold the engine's addresses)
    void system(pv::VfxSystem* s) {
        if (!system_failed.empty()) throw Missing{system_failed};
        if (!once(s)) return;
        try {
            system_build(s);
        } catch (const Missing& e) {
            system_failed = e.what;
            throw;
        }
    }
    void system_build(pv::VfxSystem* s) {
        for (pv::VfxCallbackList* l : {&s->pass_bind, &s->eset_check, &s->emitter_check, &s->renderer_prepare, &s->renderer_check,
                                       &s->renderer_check_cmd, &s->program_bind, &s->renderer_bind, &s->renderer_post, &s->eset_begin,
                                       &s->eset_end, &s->emitter_begin, &s->emitter_end})
            list(*l);
        // (the per-core draw lists: host vectors the port's emplace grows)
        pv::VfxCoreDrawList* dl = m.fix(s->draw_lists, 0x18u * kCores, true, "the system's draw lists");
        for (int c = 0; c < kCores; c++) {
            pv::VfxDrawEntryVector* v = m.fix(dl[c].entries, 0x18, true, "a core's draw list vector");
            std::vector<uint8_t>& st = m.owned().emplace_back(16 * 256);
            v->begin = v->end = reinterpret_cast<pv::VfxDrawEntry*>(st.data());
            v->capacity = v->begin + 256;
        }
        uint8_t* b718 = m.fix(s->core_block_718, 0x1d0u * kCores, true, "the system's per-core ring buffers");
        for (int c = 0; c < kCores; c++) {   // (the c13 copies' mapping: a host buffer, nvn_buffer_map's address)
            auto* rb = reinterpret_cast<pv::VfxRingBuffer*>(b718 + 0x1d0 * c);
            const uint64_t need = rb->stride * (uint64_t)(s->slot_708 > 0 ? s->slot_708 : 0) + rb->size;
            if (need > (256u << 20)) throw Missing{"a per-core ring buffer's mapping (over 256 MB)"};
            std::vector<uint8_t>& st = m.owned().emplace_back(need ? need : 8);
            rb->buffer.nvn_buffer = reinterpret_cast<uint64_t>(st.data());
            m.rings.push_back({rb->base, st.data(), need});
        }
        uint8_t* b760 = m.fix(s->core_block_760, 0x10u * kCores, true, "the system's per-core run buffers");
        for (int c = 0; c < kCores; c++) {
            uint64_t bytes;
            std::memcpy(&bytes, b760 + 0x10 * c + 8, 8);
            if (bytes > (64u << 20)) throw Missing{"a per-core run buffer (over 64 MB)"};
            std::vector<uint8_t>& st = m.owned().emplace_back(bytes ? bytes : 8);
            uint8_t* p = st.data();
            std::memcpy(b760 + 0x10 * c, &p, 8);
        }
        m.fix(s->core_slot_900, 8u * kCores, true, "the system's per-core slots +0x900");
        m.fix(s->core_texture_918, 8u * kCores, true, "the system's per-core textures +0x918");
        auto** t748 = const_cast<uint64_t**>(m.fix(s->core_table_748, 0x18u * kCores, true, "the system's per-core tables +0x748"));
        for (int c = 0; c < kCores; c++) m.fix(t748[3 * c], 8u * (uint32_t)(s->slot_708 + 1), true, "a per-core table +0x748");
        if (s->group_count <= 0) return;
        pv::VfxGroupEsets* ge = m.fix(s->group_esets, 0x18u * s->group_count, true, "the system's group eset arrays");
        pv::VfxGroupRange* gr = m.fix(s->group_ranges, 0xcu * s->group_count, true, "the system's group ranges");
        for (int32_t g = 0; g < s->group_count; g++) {
            if (gr[g].end <= 0) continue;
            pv::VfxEmitterSet** arr = m.fix(ge[g].esets, 8u * gr[g].end, true, "a group's eset array");
            for (int32_t i = std::max(gr[g].begin, 0); i < gr[g].end; i++)
                if (pv::VfxEmitterSet* e = m.fix(arr[i], 0x388, true, "an eset")) eset(e);
        }
    }
};

/// The records of one dispatch call (those after it with its CB, up to its CB's next call)
struct CallRecords {
    const CallRec* call = nullptr;
    const MethodRec* method = nullptr;
    const uint8_t* entries = nullptr;   // (method->n x {eset, key})
    std::vector<OutRec> outs;
    std::vector<bool> used;
    std::vector<std::pair<const SortRec*, const uint8_t*>> sorts;
    std::vector<bool> sorts_used;
};

/// An occluder in its engine layout (O+0x0 .. +0x6df; the cells by pointer: +0x668 depth cells, 8 bytes, w[+0x5c0] x
/// w[+0x5c4]; +0x6b8 pyramid cells, 12 bytes, w[+0x6b0]; +0x6c8 levels, 6 bytes, w[+0x6c0]) as sead::Occluder
struct EngineOcc {
    sead::Occluder o;
    std::vector<sead::OccluderDepthCell> cells;
    std::vector<sead::OccluderPyramidCell> pyramid;
    std::vector<sead::OccluderLevel> levels;
};
std::unique_ptr<EngineOcc> build_occluder(Mirror& m, const uint8_t* b) {
    auto e = std::make_unique<EngineOcc>();
    sead::Occluder& o = e->o;
    auto rd = [&](size_t off, auto& v) { std::memcpy(&v, b + off, sizeof v); };
    int32_t rows = 0;
    uint64_t dc = 0, pc = 0, lv = 0;
    uint8_t proj_mode = 0;
    rd(0x0, o.flags), rd(0x5c0, o.depthRowStride), rd(0x5c4, rows), rd(0x5c8, o.depthFloor), rd(0x5d0, o.gridNxMinus1),
        rd(0x5d2, o.gridNyMinus1), rd(0x5d4, o.projectionScale), rd(0x5dc, o.projectionOffset), rd(0x6a0, o.skipDepth),
        rd(0x6b0, o.pyramidCellCount), rd(0x6c0, o.levelCount), rd(0x6da, o.topLevel), rd(0x6de, proj_mode);
    o.projectionMode = static_cast<sead::OccluderProjectionMode>(proj_mode);
    rd(0x668, dc), rd(0x6b8, pc), rd(0x6c8, lv);
    o.pProjection = b + 0x5a0;
    const size_t nc = o.depthRowStride > 0 && rows > 0 ? (size_t)o.depthRowStride * (size_t)rows : 0;
    const uint8_t* hc = nc ? m.host(dc, 8 * nc) : nullptr;
    const uint8_t* hp = o.pyramidCellCount ? m.host(pc, 12 * (size_t)o.pyramidCellCount) : nullptr;
    const uint8_t* hl = o.levelCount ? m.host(lv, 6 * (size_t)o.levelCount) : nullptr;
    if ((nc && !hc) || (o.pyramidCellCount && !hp) || (o.levelCount && !hl)) throw Missing{"V's occluder cells (V+0x608)"};
    e->cells.resize(nc), e->pyramid.resize(o.pyramidCellCount), e->levels.resize(o.levelCount);
    for (size_t k = 0; k < nc; k++) std::memcpy(&e->cells[k].farDepth, hc + 8 * k, 4), e->cells[k].bits = hc[8 * k + 7];
    for (size_t k = 0; k < e->pyramid.size(); k++)
        std::memcpy(&e->pyramid[k].farDepth, hp + 12 * k, 4), std::memcpy(&e->pyramid[k].nearDepth, hp + 12 * k + 4, 4),
            e->pyramid[k].undecided = hp[12 * k + 8];
    for (size_t k = 0; k < e->levels.size(); k++)
        std::memcpy(&e->levels[k].rowStride, hl + 6 * k, 2), std::memcpy(&e->levels[k].firstCell, hl + 6 * k + 4, 2);
    o.pDepthCells = e->cells.data(), o.pPyramidCells = e->pyramid.data(), o.pLevels = e->levels.data();
    return e;
}

class Hooks final : public pv::VfxHooks {
public:
    Hooks(Mirror& m, CallRecords& r, VfxPortCall& out, uint64_t gsys, const gsys::VfxGsysGlobals& g)
        : m_(m), r_(r), out_(out), gsys_(gsys), g_(g) {}

    // ---- the engine ----
    int32_t core_number() override { return r_.method ? r_.method->core : 0; }
    uint64_t system_tick() override { return 0; }
    void sysbind_system(pv::VfxCameraBlock&) override { out_.binds++; }
    void system_bind_other(uint64_t, pv::VfxSystem*, pv::VfxCameraBlock&) override { out_.binds++; }
    void set_geometry_processing_mode_off(void*) override {}
    void view_param_build(pv::VfxViewParam& block, int32_t, int32_t, const float[4][4], const float[4][4], float, float) override {
        if (r_.method) std::memcpy(&block, r_.method->view_bytes, sizeof block);
        else out_.misses++;
    }
    void view_param_finish(pv::VfxViewParam& block, float, float) override {
        if (r_.method) std::memcpy(&block, r_.method->view_bytes, sizeof block);
    }
    // ---- the draw list ----
    void draw_list_emplace(pv::VfxDrawEntryVector& v) override {
        if (v.end == v.capacity) {
            const size_t n = v.end - v.begin;
            std::vector<uint8_t>& st = m_.owned().emplace_back(16 * n * 2);
            std::memcpy(st.data(), v.begin, 16 * n);
            v.begin = reinterpret_cast<pv::VfxDrawEntry*>(st.data());
            v.end = v.begin + n;
            v.capacity = v.begin + 2 * n;
        }
        std::memset(v.end, 0, 16);
        ++v.end;
    }
    float draw_list_key(uint64_t, pv::VfxEmitterSet*, const pv::VfxDrawKeyArgs&) override {
        out_.misses++;   // (the game's +0x930 is 0: never reached)
        return 0.0f;
    }
    /// std_sort's order: the game's sorted list (its esets in order; each host entry taken once)
    void draw_list_sort(pv::VfxDrawEntry* begin, pv::VfxDrawEntry* end, uint64_t) override {
        const size_t n = end - begin;
        out_.listed = n;
        if (!r_.method) return;
        out_.listed_game = r_.method->n;
        std::vector<pv::VfxDrawEntry> in(begin, end), sorted;
        std::vector<bool> taken(n);
        for (uint32_t k = 0; k < r_.method->n; k++) {
            uint64_t ge;
            std::memcpy(&ge, r_.entries + 16 * k, 8);
            for (size_t i = 0; i < n; i++)
                if (!taken[i] && m_.guest(in[i].eset) == ge) {
                    taken[i] = true, sorted.push_back(in[i]);
                    break;
                }
        }
        for (size_t i = 0; i < n; i++)
            if (!taken[i]) sorted.push_back(in[i]), out_.misses++;   // (an entry the game's list lacks: kept at the end)
        std::copy(sorted.begin(), sorted.end(), begin);
    }
    // ---- callback objects (the game's lists hold the gsys object only) ----
    bool callback_eset_check(pv::VfxCallbackObject*, pv::VfxEmitterSet*, pv::VfxEsetInfo&) override { return foreign(); }
    bool callback_emitter_check(pv::VfxCallbackObject*, pv::VfxEmitter*, pv::VfxEmitterInfo&) override { return foreign(); }
    void callback_renderer_prepare(pv::VfxCallbackObject*, pv::VfxRenderer*, pv::VfxRenderInfo&) override { foreign(); }
    bool callback_renderer_check(pv::VfxCallbackObject*, pv::VfxRenderer*, pv::VfxRenderInfo&) override { return foreign(); }
    bool callback_renderer_check_cmd(pv::VfxCallbackObject*, pv::VfxCmd8, pv::VfxRenderer*, pv::VfxRenderInfo&) override { return foreign(); }
    void callback_renderer_bind(pv::VfxCallbackObject*, pv::VfxCmd8, pv::VfxRenderer*, pv::VfxRenderInfo&) override { foreign(); }
    void callback_renderer_bind_pass(pv::VfxCallbackObject*, pv::VfxCmd8, pv::VfxRenderer*, int32_t, uint64_t, pv::VfxCallbackDrawArgs&) override { foreign(); }
    void callback_pass_bind(pv::VfxCallbackObject*, pv::VfxCmd8, pv::VfxRenderer*, int32_t, uint64_t, pv::VfxCallbackDrawArgs&) override { foreign(); }
    void callback_renderer_post(pv::VfxCallbackObject*, pv::VfxCmd8, pv::VfxRenderer*, pv::VfxRenderInfo&) override { foreign(); }
    void callback_notify(pv::VfxCallbackObject*, uint32_t, pv::VfxCmd8, void*, void*) override { foreign(); }
    // ---- the gsys callback object ----
    /// vfx_gsys_eset_cull 0x82bf1020 via gsys::CullVfxEmitterSet
    bool gsys_eset_cull(pv::VfxCallbackObject*, pv::VfxEmitterSet* eset, pv::VfxEsetInfo& ei) override {
        cur_eset_ = m_.guest(eset);
        const sead::Occluder* occ = nullptr;
        if (eset && reinterpret_cast<const uint8_t*>(eset)[0xb0] == 1u && ei.camera && ei.camera->groups) {
            const auto* gs = reinterpret_cast<const gsys::VfxGroupSet*>(ei.camera->groups);
            if (gs->pCullView) {
                auto& e = occ_[gs->pCullView];
                if (!e) e = build_occluder(m_, reinterpret_cast<const uint8_t*>(gs->pCullView) + 0x608);
                occ = &e->o;
            }
        }
        const bool kept = gsys::CullVfxEmitterSet(reinterpret_cast<const nn::vfx::EmitterSet*>(eset),
                                                  reinterpret_cast<const nn::vfx::EmitterSetInfo*>(&ei), g_, occ);
        out_.cull_calls++, out_.cull_kept += kept;
        return kept;
    }
    /// vfx_gsys_renderer_pass_switch 0x8003bf90 via gsys::SwitchVfxRendererPass
    void gsys_renderer_prepare(pv::VfxCallbackObject*, pv::VfxRenderer* r, pv::VfxRenderInfo& ri) override {
        current(ri, r);
        const auto* nn_r = reinterpret_cast<const nn::vfx::Renderer*>(r);
        float auto_switch = 3.0f;
        if (nn_r->GetDrawPass() == 7 && !nn_r->TestFlag(3)) {
            uint32_t idx = 0;
            std::memcpy(&idx, g_.pGsys + 0x30c, 4);
            idx = 1u - idx;
            const uint8_t* rec = g_.pGsys + 0xf2d0 + (idx < 2u ? (uint64_t)idx * 12u : 0u);
            if (rec[0] == 1u) {
                uint64_t v = 0;
                if (!take(kSwitchParam, cur_renderer_, 0, false, v))
                    throw Missing{"the renderer parameter's engine result (0x8003c348)"};
                if (v >> 32) {
                    const uint32_t b = (uint32_t)v;
                    std::memcpy(&auto_switch, &b, 4);
                }
            }
        }
        gsys::SwitchVfxRendererPass(nn_r, *reinterpret_cast<nn::vfx::RenderInfo*>(&ri), g_, auto_switch);
        out_.pass_calls++;
    }
    void gsys_renderer_bind(pv::VfxCallbackObject*, pv::VfxCmd8, pv::VfxRenderer* r, pv::VfxRenderInfo& ri) override {
        current(ri, r);
        out_.binds++;
    }
    void pass_draw_callback(uint64_t, pv::VfxCmd8, pv::VfxPassDrawArgs&) override { out_.pass_callbacks++; }
    // ---- resources, sub-modules, primitives ----
    bool resource_ready(pv::VfxRendererResource* res) override {
        cur_resource_ = m_.guest(res);
        uint64_t v;
        return take(kReady, 0, cur_resource_, true, v, true) ? (v & 1) != 0 : false;
    }
    uint32_t resource_type(pv::VfxRendererResource* res) override {
        uint64_t v;
        return take(kType, 0, m_.guest(res), true, v, true) ? (uint32_t)v : 0;
    }
    void module_340(pv::VfxModule*, pv::VfxRenderer* r, pv::VfxRenderInfo& ri) override { current(ri, r); }
    bool module_348(pv::VfxModule* mo, pv::VfxRenderer* r, pv::VfxRenderInfo& ri) override { return module_bool(kM348, mo, r, ri); }
    bool module_350(pv::VfxModule* mo, pv::VfxCmd8, pv::VfxRenderer* r, pv::VfxRenderInfo& ri) override { return module_bool(kM350, mo, r, ri); }
    void module_360(pv::VfxModule*, pv::VfxCmd8, pv::VfxRenderer* r, pv::VfxRenderInfo& ri) override { current(ri, r); }
    void module_368(pv::VfxModule*, pv::VfxCmd8, pv::VfxRenderer* r, pv::VfxRenderInfo& ri) override { current(ri, r); }
    pv::VfxPrimitive* module_370(pv::VfxModule* mo, pv::VfxRenderInfo&) override {
        uint64_t v;
        if (!take(kM370, 0, m_.guest(mo), true, v, true) || !v) return nullptr;
        pv::VfxPrimitive* p = m_.obj<pv::VfxPrimitive>(v, 0x30);
        if (!p) out_.misses++;
        else Builder{m_}.primitive(p);
        return p;
    }
    int32_t module_378(pv::VfxModule* mo, int32_t n, pv::VfxRenderInfo&) override {
        uint64_t v;
        return take(kM378, 0, m_.guest(mo), true, v, true) ? (int32_t)(uint32_t)v : n;
    }
    void renderer_draw(pv::VfxRenderer* r, pv::VfxCmd8, pv::VfxRenderInfo& ri) override {
        current(ri, r);
        out_.renderer_draws++;
    }
    void primitive_draw(pv::VfxPrimitive*, pv::VfxCmd8, int32_t, int32_t, pv::VfxMeshInfo&) override { out_.primitive_draws++; }
    void particle_sort_runs(pv::VfxRenderer* r, pv::VfxSortRuns& runs, int32_t* count, pv::VfxRenderInfo& ri) override {
        current(ri, r);
        for (size_t i = 0; i < r_.sorts.size(); i++) {
            const SortRec* s = r_.sorts[i].first;
            if (r_.sorts_used[i] || s->renderer != cur_renderer_ || s->emitter != cur_emitter_) continue;
            r_.sorts_used[i] = true;
            const uint32_t n = s->count > 0 ? std::min<uint32_t>((uint32_t)s->count, runs.capacity) : 0;
            std::memcpy(runs.buffer, r_.sorts[i].second, 8u * n);
            *count = (int32_t)n;
            return;
        }
        out_.misses++;
        *count = 0;
    }
    // ---- the draws ----
    void draw_arrays_instanced(pv::VfxCmd8, int32_t primitive, int32_t count, int32_t first, int32_t instances, int32_t base) override {
        VfxPortDraw& d = draw();
        d.primitive = primitive, d.count = count, d.first = first, d.instances = instances, d.base_instance = base;
    }
    void draw_elements_instanced(pv::VfxCmd8, int32_t primitive, int32_t, const void* index_buffer, uint32_t count, int32_t first,
                                 int32_t instances, int32_t base) override {
        VfxPortDraw& d = draw();
        d.elements = true, d.primitive = primitive, d.count = (int32_t)count, d.first = first, d.instances = instances, d.base_instance = base;
        d.index_buffer = m_.guest(index_buffer);
        // (the index bytes: the engine's GPU address and NVN type of this {buffer, offset} pair at draw_elements_instanced
        // (VFX_OUT_INDEX), the bytes captured there)
        if (const auto it = m_.index_buffers.find(d.index_buffer); it != m_.index_buffers.end() && it->second.first <= 2) {
            d.index_type = (int32_t)it->second.first;
            const uint64_t n = (uint64_t)count << it->second.first;
            if (const uint8_t* s = m_.objects().find(it->second.second, n, GuestTag::kEmitterBuffer)) d.indices.assign(s, s + n);
        }
    }
    void water_pre_draw(uint64_t, pv::VfxGfxContext*, const pv::VfxViewSet*, pv::VfxDrawView*, uint32_t, pv::VfxPassContext*) override { out_.binds++; }
    void colour_write_mask(pv::VfxCmd8, uint32_t) override { out_.binds++; }
    // ---- the binds (the state the next draw records) ----
    void nvn_bind_program(pv::VfxCmd8, const void* program, uint32_t stage_bits) override {
        if (program == &kUnbuiltProgram) throw Missing{"a variation record the draw selects (not handed over)"};
        st_.program = reinterpret_cast<uint64_t>(program), st_.stage_bits = stage_bits, out_.binds++;
    }
    void nvn_bind_uniform_buffer(pv::VfxCmd8, uint32_t stage, int32_t slot, uint64_t address, uint64_t size) override {
        put(st_.uniforms, resolve(stage, slot, address, size));
    }
    void nvn_bind_storage_buffer(pv::VfxCmd8, uint32_t stage, int32_t slot, uint64_t address, uint64_t size) override {
        put(st_.storages, resolve(stage, slot, address, size));
    }
    void nvn_bind_blend_state(pv::VfxCmd8, const void* p) override {
        st_.blend = m_.guest(p), out_.binds++;
        if (!p) return;
        uint64_t b;
        std::memcpy(&b, p, 8);
        st_.blend_st[b & 7] = b, st_.blend_set |= (uint8_t)(1u << (b & 7));   // (nvn_blend_st: target in bits 0..2)
    }
    void nvn_bind_channel_mask_state(pv::VfxCmd8, const void* p) override {
        out_.binds++;
        if (p) std::memcpy(&st_.chmask_st, p, 4), st_.have |= 2;
    }
    void nvn_bind_color_state(pv::VfxCmd8, const void* p) override {
        out_.binds++;
        if (p) std::memcpy(&st_.color_st, p, 4), st_.have |= 1;
    }
    void nvn_set_blend_color(pv::VfxCmd8, const float* c) override {
        out_.binds++;
        if (c) std::memcpy(st_.blend_color, c, 16), st_.have |= 16;
    }
    void nvn_bind_depth_stencil_state(pv::VfxCmd8, const void* p) override {
        st_.depth = m_.guest(p), out_.binds++;
        if (p) std::memcpy(&st_.depth_st, p, 8), st_.have |= 8;
    }
    void nvn_set_stencil_value_mask(pv::VfxCmd8, int32_t, uint32_t) override { out_.binds++; }
    void nvn_set_stencil_mask(pv::VfxCmd8, int32_t, uint32_t) override { out_.binds++; }
    void nvn_set_stencil_ref(pv::VfxCmd8, int32_t, uint32_t) override { out_.binds++; }
    void nvn_set_depth_bounds(pv::VfxCmd8, bool, float, float) override { out_.binds++; }
    void nvn_bind_polygon_state(pv::VfxCmd8, const void* p) override {
        st_.polygon = m_.guest(p), out_.binds++;
        if (p) std::memcpy(&st_.polygon_st, p, 4), st_.have |= 4;
    }
    void nvn_set_polygon_offset_clamp(pv::VfxCmd8, float, float, float) override { out_.binds++; }
    void nvn_bind_multisample_state(pv::VfxCmd8, const void*) override { out_.binds++; }
    void nvn_set_sample_mask(pv::VfxCmd8, uint32_t) override { out_.binds++; }
    void nvn_set_depth_clamp(pv::VfxCmd8, bool) override { out_.binds++; }
    void nvn_set_rasterizer_discard(pv::VfxCmd8, bool) override { out_.binds++; }
    void nvn_set_conservative_raster_enable(pv::VfxCmd8, bool) override { out_.binds++; }
    /// (hr's handle: the two descriptor ids)
    uint64_t nvn_get_texture_handle(pv::VfxCmd8, uint32_t texture_id, uint32_t sampler_id) override {
        return (uint64_t)sampler_id << 32 | texture_id;
    }
    void nvn_bind_texture(pv::VfxCmd8, uint32_t stage, int32_t slot, uint64_t handle) override {
        out_.binds++;
        for (VfxPortDraw::Texture& t : st_.textures)
            if (t.stage == stage && t.slot == slot) {
                t.texture = (uint32_t)handle, t.sampler = (uint32_t)(handle >> 32);
                return;
            }
        st_.textures.push_back({stage, slot, (uint32_t)handle, (uint32_t)(handle >> 32)});
    }
    void nvn_bind_vertex_attrib_state(pv::VfxCmd8, int32_t n, const void* p) override {
        out_.binds++;
        st_.attribs.assign(static_cast<const uint8_t*>(p), static_cast<const uint8_t*>(p) + (p && n > 0 ? 4 * n : 0));
    }
    void nvn_bind_vertex_stream_state(pv::VfxCmd8, int32_t n, const void* p) override {
        out_.binds++;
        st_.streams.assign(static_cast<const uint8_t*>(p), static_cast<const uint8_t*>(p) + (p && n > 0 ? 8 * n : 0));
    }
    void nvn_bind_vertex_buffer(pv::VfxCmd8, int32_t index, uint64_t address, uint64_t size) override {
        put(st_.vertex_buffers, resolve(0, index, address, size));
    }
    void module_358(pv::VfxModule*, pv::VfxCmd8, pv::VfxRenderer* r, const pv::VfxGfxShader*, pv::VfxRenderInfo& ri) override { current(ri, r); }
    void callback_program_bind(pv::VfxCallbackObject*, pv::VfxCmd8, pv::VfxRenderer*, const pv::VfxGfxShader*, pv::VfxRenderInfo&) override { foreign(); }
    void callback_program_bind_args(pv::VfxCallbackObject*, pv::VfxCmd8, pv::VfxRenderer*, const pv::VfxGfxShader*, pv::VfxCallbackDrawArgs&) override { foreign(); }
    void texture_bind_callback(uint64_t, pv::VfxCmd8, pv::GfxStage, int32_t, uint64_t, uint64_t, pv::VfxTextureBindArgs&) override { out_.binds++; }
    void primitive_bind_vertex_buffer(pv::VfxPrimitive*, pv::VfxCmd8, uint32_t, pv::VfxMeshInfo&) override { out_.binds++; }
    void resource_bind(pv::VfxRendererResource*, pv::VfxCmd8, pv::VfxRenderer* r, pv::VfxRenderInfo& ri) override {
        current(ri, r);
        out_.binds++;
    }
    const pv::VfxBlendStateObject* gsys_blend_state(uint64_t offset) override {
        auto* b = m_.obj<pv::VfxBlendStateObject>(gsys_ + offset, 0x28);
        if (!b) {
            out_.misses++;
            return nullptr;
        }
        if (b->blend_state_count) m_.fix(b->blend_states, 8u * b->blend_state_count, false, "a gsys blend state's states");
        return b;
    }

    size_t foreign_calls = 0;

private:
    bool foreign() {
        foreign_calls++;
        return true;
    }
    void current(const pv::VfxRenderInfo& ri, const pv::VfxRenderer* r) {
        cur_eset_ = m_.guest(ri.eset), cur_emitter_ = m_.guest(ri.emitter), cur_renderer_ = m_.guest(r);
    }
    bool module_bool(uint32_t kind, pv::VfxModule* mo, pv::VfxRenderer* r, pv::VfxRenderInfo& ri) {
        current(ri, r);
        uint64_t v;
        return take(kind, cur_renderer_, m_.guest(mo), true, v) ? (v & 1) != 0 : true;
    }
    /// The next unused output of the kind with a (and b when use_b); b_only: match b alone
    bool take(uint32_t kind, uint64_t a, uint64_t b, bool use_b, uint64_t& v, bool b_only = false) {
        for (size_t i = 0; i < r_.outs.size(); i++) {
            const OutRec& o = r_.outs[i];
            if (r_.used[i] || o.kind != kind || (!b_only && o.a != a) || (use_b && o.b != b)) continue;
            r_.used[i] = true;
            v = o.value;
            return true;
        }
        out_.misses++;
        return false;
    }
    /// A bound range's bytes: the port's own (a core ring's mapping) else the engine's captured at its bind; both: compared
    VfxPortDraw::Buffer resolve(uint32_t stage, int32_t slot, uint64_t a, uint64_t n) {
        VfxPortDraw::Buffer b;
        b.stage = stage, b.slot = slot, b.address = a, b.size = n;
        if (!a || !n || n > (16u << 20)) return b;
        const uint8_t* port = m_.ring_bytes(a, n);
        const uint8_t* eng = m_.objects().find(a, n, GuestTag::kEmitterBuffer);
        if (port) {
            b.bytes.assign(port, port + n), b.from = 1;
            if (eng) (std::memcmp(port, eng, n) == 0 ? out_.buffers_equal : out_.buffers_differ)++;
        } else if (eng)
            b.bytes.assign(eng, eng + n), b.from = 2;
        else
            out_.buffers_missing++;
        return b;
    }
    static void put(std::vector<VfxPortDraw::Buffer>& l, const VfxPortDraw::Buffer& b) {
        for (VfxPortDraw::Buffer& x : l)
            if (x.stage == b.stage && x.slot == b.slot) {
                x = b;
                return;
            }
        l.push_back(b);
    }
    VfxPortDraw& draw() {
        VfxPortDraw& d = out_.draws.emplace_back(st_);
        d.eset = cur_eset_, d.emitter = cur_emitter_, d.renderer = cur_renderer_, d.resource = cur_resource_;
        return d;
    }

    Mirror& m_;
    CallRecords& r_;
    VfxPortCall& out_;
    uint64_t gsys_;
    const gsys::VfxGsysGlobals& g_;
    std::map<const void*, std::unique_ptr<EngineOcc>> occ_;
    VfxPortDraw st_;   // (the bound state)
    uint64_t cur_eset_ = 0, cur_emitter_ = 0, cur_renderer_ = 0, cur_resource_ = 0;
};

}  // namespace

bool vfx_port_run(const GuestObjects& go, VfxPortFrame& out) {
    out = {};
    out.present = go.present;
    // (the records of tags 62..67 in the game's order: the sequence is the address's low word)
    struct Rec {
        uint32_t seq;
        Tag tag;
        const GuestObjects::Range* r;
    };
    std::vector<Rec> recs;
    for (Tag t : {Tag::kCall, Tag::kMethod, Tag::kOut, Tag::kSort}) {
        const uint64_t lo = GuestObjects::record_address((GuestTag)t, 0), hi = GuestObjects::record_address((GuestTag)t, 0xffffffffu);
        for (auto it = go.ranges.lower_bound(lo); it != go.ranges.end() && it->first <= hi; ++it)
            recs.push_back({(uint32_t)it->first, t, &it->second});
    }
    std::sort(recs.begin(), recs.end(), [](const Rec& a, const Rec& b) { return a.seq < b.seq; });
    std::vector<CallRecords> calls;
    std::map<uint64_t, size_t> open;   // (CB -> its latest call)
    std::map<uint32_t, size_t> unpaired;
    std::vector<OutRec> index_records;   // (VFX_OUT_INDEX: cb 0, a the {buffer, offset} pair, b the NVN type, value the GPU address)   // (SNAP_VFX_OUT records with no call of their CB before them, by kind)
    for (const Rec& x : recs) {
        const std::vector<uint8_t>& b = x.r->bytes;
        uint64_t cb = 0;
        if (b.size() >= 8) std::memcpy(&cb, x.tag == Tag::kCall ? b.data() + 24 : b.data(), 8);
        if (x.tag == Tag::kCall) {
            if (b.size() < sizeof(CallRec)) continue;
            open[cb] = calls.size();
            calls.emplace_back().call = reinterpret_cast<const CallRec*>(b.data());
            continue;
        }
        const auto o = open.find(cb);
        if (o == open.end()) {
            if (x.tag == Tag::kOut && b.size() >= sizeof(OutRec)) {
                OutRec r;
                std::memcpy(&r, b.data(), sizeof r);
                if (r.kind == kIndex) index_records.push_back(r);
                else unpaired[r.kind]++;
            }
            continue;
        }
        CallRecords& c = calls[o->second];
        if (x.tag == Tag::kMethod && !c.method && b.size() >= sizeof(MethodRec)) {
            c.method = reinterpret_cast<const MethodRec*>(b.data());
            if (b.size() >= sizeof(MethodRec) + 16ull * c.method->n) c.entries = b.data() + sizeof(MethodRec);
            else c.method = nullptr;
        } else if (x.tag == Tag::kOut && b.size() >= sizeof(OutRec)) {
            OutRec r;
            std::memcpy(&r, b.data(), sizeof r);
            c.outs.push_back(r), c.used.push_back(false);
        } else if (x.tag == Tag::kSort && b.size() >= sizeof(SortRec)) {
            const SortRec* s = reinterpret_cast<const SortRec*>(b.data());
            const uint32_t n = s->count > 0 ? (uint32_t)s->count : 0;
            if (b.size() >= sizeof(SortRec) + 8ull * n) c.sorts.push_back({s, b.data() + sizeof(SortRec)}), c.sorts_used.push_back(false);
        }
    }
    if (calls.empty()) {
        std::fprintf(stderr, "hr: effects port at present %lld: no draw_method_dispatch calls handed over\n", go.present);
        return false;
    }

    Mirror m(go);
    for (const OutRec& r : index_records) m.index_buffers[r.a] = {(uint32_t)r.b, r.value};
    Builder bld{m};
    size_t run = 0, draws = 0;
    std::map<std::string, size_t> left_out;
    for (CallRecords& c : calls) {
        VfxPortCall& o = out.calls.emplace_back();
        const CallRec& k = *c.call;
        o.cb = k.cb, o.mask = k.mask, o.count = k.count, o.caller = k.caller;
        std::memcpy(&o.method, k.cb_bytes + 0xbc, 4), std::memcpy(&o.variation, k.cb_bytes + 0xc0, 4);
        if (c.method) o.core = c.method->core, o.pass = c.method->pass;
        try {
            if (!c.method) throw Missing{"its vfx_draw_method record (SNAP_VFX_METHOD)"};
            auto* mgr = m.obj<pv::VfxManager>(k.mgr, 0x1a00);
            if (!mgr) throw Missing{"the manager"};
            pv::VfxSystem* sys = m.fix(mgr->system, 0x22d8, true, "the system");
            if (!sys) throw Missing{"the system"};
            bld.system(sys);
            auto* gfx = m.obj<pv::VfxGfxContext>(k.gfx, 0x188);
            if (!gfx) throw Missing{"the gfx context"};
            // (the camera block: the call's bytes, its gfx / pass context moved to the copies)
            std::vector<uint8_t>& cbm = m.owned().emplace_back(sizeof(pv::VfxCameraBlock));
            std::memcpy(cbm.data(), k.cb_bytes, sizeof(pv::VfxCameraBlock));
            auto* cb = reinterpret_cast<pv::VfxCameraBlock*>(cbm.data());
            m.fix(cb->gfx, 0x188, true, "the camera block's gfx context");
            if (pv::VfxPassContext* L = m.fix(cb->pass_ctx, 0xc0, true, "the camera block's pass context"))
                m.fix(L->gfx, 0x188, true, "the pass context's gfx context");
            const gsys::VfxGroupSet* gs = reinterpret_cast<const gsys::VfxGroupSet*>(
                m.fix(cb->groups, 0x100, true, "the camera block's group set"));
            // (gsys::CullVfxEmitterSet's objects: E, the group set's M (its view records and the CB's record's planes) and V)
            m.fix(cb->camera_extra, 0x1d0, true, "the camera block's camera extra (CB+0xa0)");
            if (gs) {
                if (auto* M = const_cast<gsys::VfxCullScene*>(
                        m.fix(gs->pCullScene, 0xd68, true, "the group set's cull scene M"))) {
                    if (M->recordCount) {
                        const uint8_t* recs = m.fix(M->pRecords, 0x15d0u * M->recordCount, true, "M's view records");
                        auto* rec = reinterpret_cast<gsys::VfxCullRecord*>(
                            const_cast<uint8_t*>(recs) + 0x15d0ull * (cb->view_index < M->recordCount ? cb->view_index : 0));
                        if (rec->subCount) m.fix(rec->pSubs, 0x628u * rec->subCount, true, "the view record's planes records");
                    }
                }
                m.fix(gs->pCullView, 0xce8, true, "the group set's cull view V");
            }
            // (the gsys object's words the two slots read, in one host buffer at their offsets; the default radius)
            gsys::VfxGsysGlobals gg;
            {
                std::vector<uint8_t>& gb = m.owned().emplace_back(0xf2e8);
                for (const auto [off, n] : {std::pair<uint32_t, uint32_t>{0x300, 0x10}, {0x3f0, 0x18}, {0xf2d0, 0x18}}) {
                    const uint8_t* s = m.host(k.gsys + off, n);
                    if (!s) throw Missing{"the gsys words (+0x300, +0x3f0, +0xf2d0)"};
                    std::memcpy(gb.data() + off, s, n);
                }
                std::vector<uint8_t>& db = m.owned().emplace_back(0x140);
                const uint8_t* s = m.host(k.defaults + 0x13c, 4);
                if (!s) throw Missing{"the default eset cull radius ([g_84eb3030]+0x13c)"};
                std::memcpy(db.data() + 0x13c, s, 4);
                gg.pGsys = gb.data(), gg.pDefaults = db.data();
            }
            o.outs = c.outs.size();
            Hooks h(m, c, o, k.gsys, gg);
            const int32_t count = std::min<int32_t>((int32_t)k.count, 32);
            pv::draw_method_dispatch(*mgr, gfx, k.group_words, count, k.mask, *cb, k.last != 0, h);
            o.run = true, run++, draws += o.draws.size();
            if (h.foreign_calls) o.why = std::to_string(h.foreign_calls) + " foreign callback calls";
        } catch (const Missing& e) {
            o.why = e.what;
            left_out[e.what]++;
        }
    }
    for (const VfxPortCall& o : out.calls) {
        size_t arrays = 0, elements = 0;
        for (const VfxPortDraw& d : o.draws) (d.elements ? elements : arrays)++;
        std::fprintf(stderr,
                     "hr: effects port at present %lld: dispatch CB %#llx method %u variation %u mask %#x groups %u core %d pass %d: %s%s%s; "
                     "list %zu (game %zu), %zu draws (%zu arrays, %zu elements), %zu other renderer draws, %zu primitive draws, "
                     "%zu pass callbacks, %zu binds, %zu outputs missing; gsys eset cull %zu calls (%zu kept), DrawPass switch %zu calls; %zu engine outputs handed over; caller %#llx; bound ranges: %zu the port's equal "
                     "to the engine's, %zu differ, %zu not handed over\n",
                     go.present, (unsigned long long)o.cb, o.method, o.variation, o.mask, o.count, o.core, o.pass,
                     o.run ? "run" : "not run: missing ", o.run ? "" : o.why.c_str(), o.run && !o.why.empty() ? (" (" + o.why + ")").c_str() : "",
                     o.listed, o.listed_game, o.draws.size(), arrays, elements, o.renderer_draws, o.primitive_draws, o.pass_callbacks, o.binds, o.misses,
                     o.cull_calls, o.cull_kept, o.pass_calls, o.outs, (unsigned long long)o.caller, o.buffers_equal, o.buffers_differ,
                     o.buffers_missing);
    }
    std::string up, paired;
    std::map<uint32_t, size_t> pk;
    for (const CallRecords& c : calls)
        for (const OutRec& r : c.outs) pk[r.kind]++;
    for (const auto& [k, n] : unpaired) up += " " + std::to_string(k) + ":" + std::to_string(n);
    for (const auto& [k, n] : pk) paired += " " + std::to_string(k) + ":" + std::to_string(n);
    std::fprintf(stderr, "hr: effects port at present %lld: %zu dispatch calls, %zu run, %zu draws; engine outputs by kind paired%s, unpaired%s; "
                 "%zu variation records not handed over\n",
                 go.present, out.calls.size(), run, draws, paired.c_str(), up.empty() ? " none" : up.c_str(), bld.unbuilt);
    if (const char* e = std::getenv("HR_VFX_DRAWS"); e && *e)   // (diagnostic: the descriptors handed over)
        for (const GuestObjects::Range* r : go.records(GuestTag::kVfxTexDesc)) {
            if (r->bytes.size() < 8 + 40 + 0x30 + 128) continue;
            uint32_t h[12];
            std::memcpy(h, r->bytes.data(), 48);
            std::fprintf(stderr, "hr: effects descriptor kind %u id %u: gpu %#x%08x %ux%u fmt %#x target %u depth %u levels %u view %#x '%.128s'\n", h[0], h[1], h[3], h[2],
                         h[4], h[5], h[6], h[7], h[8], h[9], h[10], (const char*)r->bytes.data() + 48 + 0x30);
        }
    if (const char* e = std::getenv("HR_VFX_DRAWS"); e && *e)   // (diagnostic: each draw's bound state)
        for (const VfxPortCall& c : out.calls)
            for (const VfxPortDraw& d : c.draws) {
                std::string s;
                auto bufs = [&](const char* n, const std::vector<VfxPortDraw::Buffer>& l) {
                    s += std::string(" ") + n + ":";
                    for (const auto& b : l) s += " " + std::to_string(b.stage) + "/" + std::to_string(b.slot) + "/" + std::to_string(b.size) + "/f" + std::to_string(b.from);
                };
                bufs("u", d.uniforms), bufs("s", d.storages), bufs("v", d.vertex_buffers);
                s += " t:";
                for (const auto& t : d.textures) s += " " + std::to_string(t.stage) + "/" + std::to_string(t.slot) + "/" + std::to_string(t.texture) + "/" + std::to_string(t.sampler);
                std::fprintf(stderr, "hr: effects draw caller %#llx method %u: prog %#llx bits %#x prim %d %s n %d inst %d idx %d/%zu attribs %zu streams %zu have %#x blend %#x%s\n",
                             (unsigned long long)c.caller, c.method, (unsigned long long)d.program, d.stage_bits, d.primitive, d.elements ? "elements" : "arrays",
                             d.count, d.instances, d.index_type, d.indices.size(), d.attribs.size(), d.streams.size(), d.have, d.blend_set, s.c_str());
            }
    return true;
}

}  // namespace hr
