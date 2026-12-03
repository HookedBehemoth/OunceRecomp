// The effects' draw path on libs/nn/vfx + libs/gsys (hr/vfx_port.h): the guest objects of tags 62..67 copied to host
// memory with pointer fields relocated to host copies and guest vtable pointers replaced with host nn::vfx / gsys
// classes, then gsys::VfxManager::DrawMethodDispatch per SNAP_VFX_CALL in the game's order on one mirror.
#include "vfx_port.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <set>

#include "gsys/gsys_VfxCallback.h"
#include "gsys/gsys_VfxDraw.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/gfx/gfx_Shader.h"
#include "nn/gfx/gfx_State.h"
#include "nn/gfx/gfx_VulkanShim.h"
#include "nn/vfx/vfx_Primitive.h"
#include "nn/vfx/vfx_Renderer.h"
#include "nn/vfx/vfx_Resource.h"
#include "nn/vfx/vfx_System.h"
#include "nn/vfx/vfx_TemporaryBuffer.h"
#include "sead/sead_Frustum.h"
#include "port_check.h"

namespace hr {
namespace {

constexpr int kCores = gsys::VfxManager::MaxCores;
enum class Tag : uint16_t { kCall = 62, kMethod = 63, kOut = 64, kObj = 65, kCode = 66, kSort = 67 };
enum OutKind : uint32_t {
    kReady = 3,
    kType = 4,
    kM348 = 5,
    kM350 = 6,
    kM370 = 7,
    kM378 = 8,
    kSwitchParam = 9,
    kIndex = 10,
};

// Guest vtable addresses from SNAP_VFX_CODE used to identify polymorphic guest objects during host relocation.
constexpr uint64_t kGsysSystemCallbackVtable = 0x84b3ffb8ull;
constexpr uint64_t kParticleResourceVtable = 0x84895858ull;
constexpr uint64_t kMeshPrimitiveVtable = 0x848989f8ull;
constexpr uint64_t kEmitterSetRecorded = 0x388;   // the part of an emitter set the game records (the draw needs no more)
constexpr uint64_t kSystemBindFunction = 0x80664580ull;   // f_80664580, gsys's manager bind function
constexpr uint64_t kRendererBaseVtable = 0x84880738ull;
constexpr uint64_t kRendererParticleVtable = 0x84895c20ull;
constexpr uint64_t kRendererGsysAVtable = 0x84b3c820ull;
constexpr uint64_t kRendererLightVtable = 0x84b3d148ull;
constexpr uint64_t kRendererGsysBVtable = 0x84b3e778ull;
constexpr uint64_t kRendererVolumeVtable = 0x84b3f0a0ull;

#pragma pack(push, 1)
struct CallRec {
    uint64_t mgr, gfx, groups, cb, gsys;
    uint32_t count, mask, last, pad;
    uint8_t cb_bytes[0xf8];
    int32_t group_words[32];
    uint64_t defaults;
    uint64_t caller;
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
constexpr int32_t kSortRecordEntries = 8192;   // (mirror_vfx_sort sends at most this many of a run's entries)

struct Missing {
    std::string what;
};

uint64_t read_guest_vptr(const void* obj) {
    uint64_t v = 0;
    std::memcpy(&v, obj, sizeof(v));
    return v;
}

template <typename HostType>
void patch_vptr(void* obj) {
    HostType proto;
    std::memcpy(obj, static_cast<const void*>(&proto), sizeof(void*));
}

int32_t nvn_primitive_to_gfx(uint32_t nvn_prim) {
    switch (nvn_prim) {
    case 0: return nn::gfx::PrimitiveTopology_PointList;
    case 1: return nn::gfx::PrimitiveTopology_LineList;
    case 3: return nn::gfx::PrimitiveTopology_LineStrip;
    case 4: return nn::gfx::PrimitiveTopology_TriangleList;
    case 5: return nn::gfx::PrimitiveTopology_TriangleStrip;
    case 0xa: return nn::gfx::PrimitiveTopology_LineListAdjacency;
    case 0xb: return nn::gfx::PrimitiveTopology_LineStripAdjacency;
    case 0xc: return nn::gfx::PrimitiveTopology_TriangleListAdjacency;
    case 0xd: return nn::gfx::PrimitiveTopology_TriangleStripAdjacency;
    case 0xe: return nn::gfx::PrimitiveTopology_PatchList;
    default: return static_cast<int32_t>(nvn_prim);
    }
}

/// Host copies of guest memory ranges, memoised by guest address, plus host-owned auxiliary storage.
class Mirror {
public:
    explicit Mirror(const GuestObjects& go) : go_(go) {
        const uint64_t lo = GuestObjects::record_address((GuestTag)Tag::kCode, 0);
        const uint64_t hi = GuestObjects::record_address((GuestTag)Tag::kCode, 0xffffffffu);
        for (auto it = go.ranges.lower_bound(lo); it != go.ranges.end() && it->first <= hi; ++it)
            if (it->second.bytes.size() >= 16) {
                uint64_t f, v;
                std::memcpy(&f, it->second.bytes.data(), 8);
                std::memcpy(&v, it->second.bytes.data() + 8, 8);
                code_[f] = v;
            }
    }

    uint8_t* host(uint64_t g, size_t n) {
        if (!g || !n || g >= GuestObjects::kRecordBase) return nullptr;
        for (auto it = copies_.upper_bound(g); it != copies_.begin();) {
            --it;
            if (g - it->first > go_.largest) break;
            if (g + n <= it->first + it->second.size) return it->second.data() + (g - it->first);
        }
        for (auto it = go_.ranges.upper_bound(g); it != go_.ranges.begin();) {
            --it;
            if (g - it->first > go_.largest) break;
            if (it->first >= GuestObjects::kRecordBase) continue;
            const uint64_t start = it->first;
            const GuestObjects::Range* best = nullptr;
            for (auto [a, b] = go_.ranges.equal_range(start); a != b; ++a)
                if (a->second.ok && (!best || a->second.bytes.size() > best->bytes.size())) best = &a->second;
            if (!best || g + n > start + best->bytes.size()) {
                while (it != go_.ranges.begin() && std::prev(it)->first == start) --it;
                continue;
            }
            Copy& c = copies_[start];
            if (c.size < best->bytes.size()) {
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

    template <typename T>
    T* obj(uint64_t g, size_t n = sizeof(T)) {
        return reinterpret_cast<T*>(host(g, n));
    }

    uint64_t guest(const void* p) const {
        const uint8_t* q = static_cast<const uint8_t*>(p);
        for (const auto& [g, c] : copies_)
            if (q >= c.data() && q < c.data() + c.size) return g + (q - c.data());
        return 0;
    }

    template <typename T>
    T* fix(T* const& field, size_t n, bool required, const char* what) {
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

    const GuestObjects& objects() const { return go_; }

    struct Ring {
        uint64_t base;
        const uint8_t* host;
        uint64_t size;
    };
    std::vector<Ring> rings;

    const uint8_t* ring_bytes(uint64_t a, uint64_t n) const {
        for (const Ring& r : rings)
            if (a >= r.base && a + n <= r.base + r.size) return r.host + (a - r.base);
        return nullptr;
    }

    std::map<uint64_t, std::pair<uint32_t, uint64_t>> index_buffers;
    std::set<const nn::vfx::Emitter*> particles_missing;   // (sorting emitters whose particle storage was not handed over)
    void mark(const void* at) { fixed_.insert(at); }
    std::deque<std::vector<uint8_t>>& owned() { return owned_; }
    std::deque<nn::gfx::vk::VulkanBufferHandle>& vk_handles() { return vk_handles_; }

    template <typename T, typename... Args>
    T* emplace_proxy(Args&&... args) {
        auto p = std::make_unique<T>(std::forward<Args>(args)...);
        T* raw = p.get();
        proxies_.push_back(std::move(p));
        return raw;
    }

private:
    struct Copy {
        std::unique_ptr<uint64_t[]> mem;
        size_t size = 0;
        uint8_t* data() const { return reinterpret_cast<uint8_t*>(mem.get()); }
    };
    struct ProxyBase {
        virtual ~ProxyBase() = default;
    };
    template <typename T>
    struct ProxyHolder final : ProxyBase {
        T value;
        template <typename... Args>
        explicit ProxyHolder(Args&&... args) : value(std::forward<Args>(args)...) {}
    };

    const GuestObjects& go_;
    std::map<uint64_t, uint64_t> code_;
    std::map<uint64_t, Copy> copies_;
    std::set<const void*> fixed_;
    std::deque<std::vector<uint8_t>> owned_;
    std::deque<nn::gfx::vk::VulkanBufferHandle> vk_handles_;
    std::vector<std::unique_ptr<ProxyBase>> proxies_;

public:
    template <typename T, typename... Args>
    T* alloc_proxy(Args&&... args) {
        auto h = std::make_unique<ProxyHolder<T>>(std::forward<Args>(args)...);
        T* raw = &h->value;
        proxies_.push_back(std::move(h));
        return raw;
    }
};

struct CallRecords {
    const CallRec* call = nullptr;
    const MethodRec* method = nullptr;
    const uint8_t* entries = nullptr;
    std::vector<OutRec> outs;
    std::vector<bool> used;
    std::vector<std::pair<const SortRec*, const uint8_t*>> sorts;
};

struct EngineOcc {
    gsys::GridOccluder o{};
    std::vector<gsys::GridCell> cells;
    std::vector<gsys::GridPyramidCell> pyramid;
    std::vector<gsys::GridPyramidLevel> levels;
};

std::unique_ptr<EngineOcc> build_occluder(Mirror& m, const uint8_t* b) {
    auto e = std::make_unique<EngineOcc>();
    gsys::GridOccluder& o = e->o;
    std::memcpy(&o, b, 0x6e0);
    uint64_t dc = 0, pc = 0, lv = 0;
    std::memcpy(&dc, b + 0x668, 8);
    std::memcpy(&pc, b + 0x6b8, 8);
    std::memcpy(&lv, b + 0x6c8, 8);
    const size_t nc = o.currentProj.nx > 0 && o.currentProj.ny > 0
                          ? (size_t)o.currentProj.nx * (size_t)o.currentProj.ny
                          : 0;
    const size_t np = o.pyramidCount;
    const size_t nl = o.levelCapacity;
    const uint8_t* hc = nc ? m.host(dc, nc * sizeof(gsys::GridCell)) : nullptr;
    const uint8_t* hp = np ? m.host(pc, np * sizeof(gsys::GridPyramidCell)) : nullptr;
    const uint8_t* hl = nl ? m.host(lv, nl * sizeof(gsys::GridPyramidLevel)) : nullptr;
    if ((nc && !hc) || (np && !hp) || (nl && !hl)) throw Missing{"V's occluder cells (V+0x608)"};
    e->cells.resize(nc);
    if (nc) std::memcpy(e->cells.data(), hc, nc * sizeof(gsys::GridCell));
    e->pyramid.resize(np);
    if (np) std::memcpy(e->pyramid.data(), hp, np * sizeof(gsys::GridPyramidCell));
    e->levels.resize(nl);
    if (nl) std::memcpy(e->levels.data(), hl, nl * sizeof(gsys::GridPyramidLevel));
    o.pCells = e->cells.data(), o.pPyramid = e->pyramid.data(), o.pLevels = e->levels.data();
    return e;
}

const uint8_t kUnbuiltProgram = 0;
nn::gfx::Shader make_unbuilt_shader() {
    nn::gfx::Shader s;
    s.SetProgram(&kUnbuiltProgram, 0, false);
    return s;
}
const nn::gfx::Shader kUnbuiltShader = make_unbuilt_shader();

struct ReplayContext {
    Mirror& m;
    CallRecords& r;
    VfxPortCall& out;
    uint64_t gsys_addr;
    const gsys::VfxGsysGlobals& g;
    std::map<const void*, std::unique_ptr<EngineOcc>> occ;
    VfxPortDraw st{};
    uint64_t cur_eset = 0;
    uint64_t cur_emitter = 0;
    uint64_t cur_renderer = 0;
    uint64_t cur_resource = 0;
    uint64_t cur_index_buf = 0;
    size_t foreign_calls = 0;
    const nn::vfx::DrawEntry* list = nullptr;   // (the draw list's entries as the dispatch left them: its reset keeps them)
    size_t listed = 0;

    // The particle sort runs the port's draws made (libs ParticleRenderer::SortParticles), in draw order: the run buffer's
    // entries after the sort, as mirror_vfx_sort takes the engine's
    struct ParticleSort {
        uint64_t renderer = 0, emitter = 0;   // (guest)
        std::vector<uint8_t> runs;
        bool paired = false;
    };
    std::vector<ParticleSort> sorts;

    void set_current(const nn::vfx::RenderInfo& ri, const nn::vfx::Renderer* rdr) {
        cur_eset = m.guest(ri.pEmitterSet);
        cur_emitter = m.guest(ri.pEmitter);
        cur_renderer = m.guest(rdr);
    }

    bool take(uint32_t kind, uint64_t a, uint64_t b, bool use_b, uint64_t& v, bool b_only = false) {
        for (size_t i = 0; i < r.outs.size(); ++i) {
            const OutRec& o = r.outs[i];
            if (r.used[i] || o.kind != kind || (!b_only && o.a != a) || (use_b && o.b != b)) continue;
            r.used[i] = true;
            v = o.value;
            return true;
        }
        out.misses++;
        return false;
    }

    VfxPortDraw::Buffer resolve(uint32_t stage, int32_t slot, uint64_t a, uint64_t n) {
        VfxPortDraw::Buffer b;
        b.stage = stage, b.slot = slot, b.address = a, b.size = n;
        if (!a || !n || n > (16u << 20)) return b;
        const uint8_t* port = m.ring_bytes(a, n);
        const uint8_t* eng = m.objects().find(a, n, GuestTag::kEmitterBuffer);
        if (port) {
            b.bytes.assign(port, port + n), b.from = 1;
            if (eng) (std::memcmp(port, eng, n) == 0 ? out.buffers_equal : out.buffers_differ)++;
        } else if (eng) {
            b.bytes.assign(eng, eng + n), b.from = 2;
        } else {
            out.buffers_missing++;
        }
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

    VfxPortDraw& emit_draw() {
        VfxPortDraw& d = out.draws.emplace_back(st);
        d.eset = cur_eset, d.emitter = cur_emitter, d.renderer = cur_renderer, d.resource = cur_resource;
        return d;
    }

    const nn::gfx::BlendState* gsys_blend_state(uint64_t offset) {
        if (!offset) return nullptr;
        auto* b = m.obj<nn::gfx::BlendState>(gsys_addr + offset, sizeof(nn::gfx::BlendState));
        if (!b) {
            out.misses++;
            return nullptr;
        }
        if (b->GetTargetCount()) {
            m.fix(b->TargetsRef(), sizeof(nn::gfx::BlendTargetState) * b->GetTargetCount(), false,
                  "a gsys blend state's states");
        }
        return b;
    }
};

thread_local ReplayContext* g_Replay = nullptr;

/// A manager bind function other than gsys's (the game sets none): counted as a foreign call
void foreign_bind(nn::vfx::System*, nn::vfx::CameraBlock&) {
    if (g_Replay) g_Replay->foreign_calls++;
}

class ReplayCommandBackend final : public nn::gfx::CommandBufferBackend {
public:
    explicit ReplayCommandBackend(ReplayContext& ctx) : ctx_(ctx) {}

    void BindBlendState(void*, const nn::gfx::BlendTargetState* p) override {
        ctx_.st.blend = ctx_.m.guest(p);
        ctx_.out.binds++;
        if (!p) return;
        const uint64_t b = p->raw;
        ctx_.st.blend_st[b & 7] = b;
        ctx_.st.blend_set |= static_cast<uint8_t>(1u << (b & 7));
    }
    void BindChannelMaskState(void*, const void* p) override {
        ctx_.out.binds++;
        if (p) std::memcpy(&ctx_.st.chmask_st, p, 4), ctx_.st.have |= 2;
    }
    void BindColorState(void*, const void* p) override {
        ctx_.out.binds++;
        if (p) std::memcpy(&ctx_.st.color_st, p, 4), ctx_.st.have |= 1;
    }
    void SetBlendColor(void*, const f32 c[4]) override {
        ctx_.out.binds++;
        if (c) std::memcpy(ctx_.st.blend_color, c, 16), ctx_.st.have |= 16;
    }
    void BindDepthStencilState(void*, const void* p) override {
        ctx_.st.depth = ctx_.m.guest(p);
        ctx_.out.binds++;
        if (p) std::memcpy(&ctx_.st.depth_st, p, 8), ctx_.st.have |= 8;
    }
    void SetStencilValueMask(void*, u32, u32) override { ctx_.out.binds++; }
    void SetStencilMask(void*, u32, u32) override { ctx_.out.binds++; }
    void SetStencilRef(void*, u32, u32) override { ctx_.out.binds++; }
    void SetDepthBounds(void*, bool, f32, f32) override { ctx_.out.binds++; }
    void BindPolygonState(void*, const void* p) override {
        ctx_.st.polygon = ctx_.m.guest(p);
        ctx_.out.binds++;
        if (p) std::memcpy(&ctx_.st.polygon_st, p, 4), ctx_.st.have |= 4;
    }
    void SetPolygonOffsetClamp(void*, f32, f32, f32) override { ctx_.out.binds++; }
    void BindMultisampleState(void*, const void*) override { ctx_.out.binds++; }
    void SetSampleMask(void*, u32) override { ctx_.out.binds++; }
    void SetDepthClamp(void*, bool) override { ctx_.out.binds++; }
    void SetRasterizerDiscard(void*, bool) override { ctx_.out.binds++; }
    void SetConservativeRasterEnable(void*, bool) override { ctx_.out.binds++; }
    void BindProgram(void*, const void* program, u32 stage_bits) override {
        if (program == &kUnbuiltProgram) throw Missing{"a variation record the draw selects (not handed over)"};
        ctx_.st.program = reinterpret_cast<uint64_t>(program);
        ctx_.st.stage_bits = stage_bits;
        ctx_.out.binds++;
    }
    void BindVertexAttribState(void*, s32 n, const void* p) override {
        ctx_.out.binds++;
        ctx_.st.attribs.assign(static_cast<const uint8_t*>(p),
                               static_cast<const uint8_t*>(p) + (p && n > 0 ? 4 * n : 0));
    }
    void BindVertexStreamState(void*, s32 n, const void* p) override {
        ctx_.out.binds++;
        ctx_.st.streams.assign(static_cast<const uint8_t*>(p),
                               static_cast<const uint8_t*>(p) + (p && n > 0 ? 8 * n : 0));
    }
    void BindVertexBuffer(void*, s32 index, u64 address, usize size) override {
        ReplayContext::put(ctx_.st.vertex_buffers, ctx_.resolve(0, index, address, size));
    }
    void BindUniformBuffer(void*, u32 stage, s32 slot, u64 address, usize size) override {
        ReplayContext::put(ctx_.st.uniforms, ctx_.resolve(stage, slot, address, size));
    }
    void BindStorageBuffer(void*, u32 stage, s32 slot, u64 address, usize size) override {
        ReplayContext::put(ctx_.st.storages, ctx_.resolve(stage, slot, address, size));
    }
    u64 GetTextureHandle(void*, u32 texture_id, u32 sampler_id) override {
        return (static_cast<uint64_t>(sampler_id) << 32) | texture_id;
    }
    void BindTexture(void*, u32 stage, s32 slot, u64 handle) override {
        ctx_.out.binds++;
        for (VfxPortDraw::Texture& t : ctx_.st.textures)
            if (t.stage == stage && t.slot == slot) {
                t.texture = static_cast<uint32_t>(handle);
                t.sampler = static_cast<uint32_t>(handle >> 32);
                return;
            }
        ctx_.st.textures.push_back({stage, slot, static_cast<uint32_t>(handle), static_cast<uint32_t>(handle >> 32)});
    }
    void DrawArraysInstanced(void*, u32 nvn_primitive, s32 first, s32 count, s32 instances,
                             s32 base) override {
        VfxPortDraw& d = ctx_.emit_draw();
        d.primitive = nvn_primitive_to_gfx(nvn_primitive);
        d.count = count;
        d.first = first;
        d.instances = instances;
        d.base_instance = base;
    }
    void DrawElementsInstanced(void*, u32 nvn_primitive, u32, u64, s32 count, s32 first,
                               s32 instances, s32 base) override {
        VfxPortDraw& d = ctx_.emit_draw();
        d.elements = true;
        d.primitive = nvn_primitive_to_gfx(nvn_primitive);
        d.count = count;
        d.first = first;
        d.instances = instances;
        d.base_instance = base;
        d.index_buffer = ctx_.cur_index_buf;
        if (const auto it = ctx_.m.index_buffers.find(d.index_buffer);
            it != ctx_.m.index_buffers.end() && it->second.first <= 2) {
            d.index_type = static_cast<int32_t>(it->second.first);
            const uint64_t n = static_cast<uint64_t>(count) << it->second.first;
            if (const uint8_t* s = ctx_.m.objects().find(it->second.second, n, GuestTag::kEmitterBuffer)) {
                d.indices.assign(s, s + n);
            }
        }
    }

private:
    ReplayContext& ctx_;
};

// Host polymorphic implementations for guest objects relocated into host memory.

class HostGsysCallback final : public nn::vfx::CallbackObject {
public:
    bool OnEmitterSetCheck(nn::vfx::EmitterSet* eset, nn::vfx::EmitterSetInfo& ei) override {
        auto& ctx = *g_Replay;
        ctx.cur_eset = ctx.m.guest(eset);
        const gsys::GridOccluder* occ = nullptr;
        if (eset && eset->IsOccluderCullEnabled() && ei.pCamera && ei.pCamera->pGroups) {
            const auto* gs = reinterpret_cast<const gsys::VfxGroupSet*>(ei.pCamera->pGroups);
            if (gs->pCullView) {
                auto& e = ctx.occ[gs->pCullView];
                if (!e) e = build_occluder(ctx.m, reinterpret_cast<const uint8_t*>(gs->pCullView) + 0x608);
                occ = &e->o;
            }
        }
        const bool kept = gsys::CullVfxEmitterSet(eset, &ei, ctx.g, occ);
        ctx.out.cull_calls++;
        ctx.out.cull_kept += kept;
        return kept;
    }

    void OnRendererPrepare(nn::vfx::Renderer* r, nn::vfx::RenderInfo& ri) override {
        auto& ctx = *g_Replay;
        ctx.set_current(ri, r);
        float auto_switch = 3.0f;
        if (r->GetDrawPass() == 7 && !r->TestFlag(3)) {
            const uint32_t idx = 1u - ctx.g.pGsys->dofRecordIndex;
            const gsys::VfxDofSwitchRecord& rec = ctx.g.pGsys->dofRecords[idx < 2u ? idx : 0u];
            if (rec.enabled == 1u) {
                uint64_t v = 0;
                if (!ctx.take(kSwitchParam, ctx.cur_renderer, 0, false, v))
                    throw Missing{"the renderer parameter's engine result (0x8003c348)"};
                if (v >> 32) {
                    const uint32_t b = static_cast<uint32_t>(v);
                    std::memcpy(&auto_switch, &b, 4);
                }
            }
        }
        gsys::SwitchVfxRendererPass(r, ri, ctx.g, auto_switch);
        ctx.out.pass_calls++;
    }

    bool OnRendererCheck(nn::vfx::Renderer* r, nn::vfx::RenderInfo& ri) override {
        return gsys::CheckVfxRendererDraw(r, ri);
    }

    void OnRendererBind(nn::gfx::CommandBuffer*, nn::vfx::Renderer* r, nn::vfx::RenderInfo& ri) override {
        g_Replay->set_current(ri, r);
        g_Replay->out.binds++;
    }

    void OnPassBind(nn::gfx::CommandBuffer* pCmd, nn::vfx::Renderer* r, s32, u64 passBit,
                    nn::vfx::CallbackDrawArgs& args) override {
        const nn::gfx::BlendState* states[5] = {};
        for (int i = 0; i < 5; ++i) {
            if (gsys::VfxBlendStateOffsets[i]) {
                states[i] = g_Replay->gsys_blend_state(gsys::VfxBlendStateOffsets[i]);
            }
        }
        gsys::ApplyVfxBlendOverride(r, passBit, args, pCmd, states);
    }
};

class HostForeignCallback final : public nn::vfx::CallbackObject {
public:
    bool OnEmitterSetCheck(nn::vfx::EmitterSet*, nn::vfx::EmitterSetInfo&) override { return foreign(); }
    bool OnEmitterCheck(nn::vfx::Emitter*, nn::vfx::EmitterInfo&) override { return foreign(); }
    void OnRendererPrepare(nn::vfx::Renderer*, nn::vfx::RenderInfo&) override { foreign(); }
    bool OnRendererCheck(nn::vfx::Renderer*, nn::vfx::RenderInfo&) override { return foreign(); }
    bool OnRendererCheckCommand(nn::gfx::CommandBuffer*, nn::vfx::Renderer*, nn::vfx::RenderInfo&) override {
        return foreign();
    }
    void OnProgramBind(nn::gfx::CommandBuffer*, nn::vfx::Renderer*, const nn::gfx::Shader*,
                       nn::vfx::RenderInfo&) override {
        foreign();
    }
    void OnProgramBindArgs(nn::gfx::CommandBuffer*, nn::vfx::Renderer*, const nn::gfx::Shader*,
                           nn::vfx::CallbackDrawArgs&) override {
        foreign();
    }
    void OnRendererBind(nn::gfx::CommandBuffer*, nn::vfx::Renderer*, nn::vfx::RenderInfo&) override { foreign(); }
    void OnRendererBindPass(nn::gfx::CommandBuffer*, nn::vfx::Renderer*, s32, u64,
                            nn::vfx::CallbackDrawArgs&) override {
        foreign();
    }
    void OnPassBind(nn::gfx::CommandBuffer*, nn::vfx::Renderer*, s32, u64,
                    nn::vfx::CallbackDrawArgs&) override {
        foreign();
    }
    void OnRendererPost(nn::gfx::CommandBuffer*, nn::vfx::Renderer*, nn::vfx::RenderInfo&) override { foreign(); }
    void OnEmitterSetBegin(nn::gfx::CommandBuffer*, nn::vfx::EmitterSet*, nn::vfx::EmitterSetInfo&) override {
        foreign();
    }
    void OnEmitterSetEnd(nn::gfx::CommandBuffer*, nn::vfx::EmitterSet*, nn::vfx::EmitterSetInfo&) override {
        foreign();
    }
    void OnEmitterBegin(nn::gfx::CommandBuffer*, nn::vfx::Emitter*, nn::vfx::EmitterInfo&) override { foreign(); }
    void OnEmitterEnd(nn::gfx::CommandBuffer*, nn::vfx::Emitter*, nn::vfx::EmitterInfo&) override { foreign(); }

private:
    static bool foreign() {
        g_Replay->foreign_calls++;
        return true;
    }
};

class HostMeshPrimitive final : public nn::vfx::Primitive {
public:
    void BindVertexBuffer(nn::gfx::CommandBuffer* pCmd, s32 index, nn::vfx::PrimitiveDrawInfo& info) const override {
        reinterpret_cast<const nn::vfx::MeshPrimitive*>(this)->nn::vfx::MeshPrimitive::BindVertexBuffer(pCmd, index,
                                                                                                         info);
    }
    void DrawInstanced(nn::gfx::CommandBuffer* pCmd, s32 instanceCount, s32 baseInstance,
                       nn::vfx::PrimitiveDrawInfo& info) const override {
        const uint64_t g = g_Replay->m.guest(this);
        g_Replay->cur_index_buf = g ? g + 0x10 : 0;
        reinterpret_cast<const nn::vfx::MeshPrimitive*>(this)->nn::vfx::MeshPrimitive::DrawInstanced(
            pCmd, instanceCount, baseInstance, info);
    }
};
static_assert(sizeof(HostMeshPrimitive) == sizeof(nn::vfx::MeshPrimitive));

class HostOtherPrimitive final : public nn::vfx::Primitive {
public:
    void BindVertexBuffer(nn::gfx::CommandBuffer*, s32, nn::vfx::PrimitiveDrawInfo&) const override {
        g_Replay->out.binds++;
    }
    void DrawInstanced(nn::gfx::CommandBuffer*, s32, s32, nn::vfx::PrimitiveDrawInfo&) const override {
        g_Replay->out.primitive_draws++;
    }
};
static_assert(sizeof(HostOtherPrimitive) == sizeof(nn::vfx::Primitive));

class HostParticleResource final : public nn::vfx::RendererResource {
public:
    bool IsReady() const override {
        auto& ctx = *g_Replay;
        ctx.cur_resource = ctx.m.guest(this);
        uint64_t v = 0;
        return ctx.take(kReady, 0, ctx.cur_resource, true, v, true) ? (v & 1) != 0 : false;
    }
    u32 GetResourceType() const override {
        uint64_t v = 0;
        return g_Replay->take(kType, 0, g_Replay->m.guest(this), true, v, true) ? static_cast<u32>(v) : 0u;
    }
    void Bind(nn::gfx::CommandBuffer* pCmd, nn::vfx::Renderer* pRenderer, nn::vfx::RenderInfo& info) override {
        nn::vfx::BindParticleResource(reinterpret_cast<const nn::vfx::ParticleResource*>(this), pCmd, pRenderer, info);
    }
};
static_assert(sizeof(HostParticleResource) == sizeof(nn::vfx::RendererResource));

class HostOtherResource final : public nn::vfx::RendererResource {
public:
    explicit HostOtherResource(uint64_t guest_addr) : guest_addr_(guest_addr) {}
    bool IsReady() const override {
        auto& ctx = *g_Replay;
        ctx.cur_resource = guest_addr_;
        uint64_t v = 0;
        return ctx.take(kReady, 0, guest_addr_, true, v, true) ? (v & 1) != 0 : false;
    }
    u32 GetResourceType() const override {
        uint64_t v = 0;
        return g_Replay->take(kType, 0, guest_addr_, true, v, true) ? static_cast<u32>(v) : 0u;
    }
    void Bind(nn::gfx::CommandBuffer*, nn::vfx::Renderer* r, nn::vfx::RenderInfo& ri) override {
        g_Replay->set_current(ri, r);
        g_Replay->out.binds++;
    }

private:
    uint64_t guest_addr_;
};

class HostParticleRenderer final : public nn::vfx::Renderer {
public:
    void Draw(nn::gfx::CommandBuffer* pCmd, nn::vfx::RenderInfo& info) override {
        auto& ctx = *g_Replay;
        const u32* sort_kind = SortEnabledRef();
        const nn::vfx::CoreSortRunStorage* storage = info.pSortRunStorage;
        const s32 live = info.pEmitter->GetLiveCount();
        const bool sorts = sort_kind && *sort_kind != 0 && storage && storage->pBuffer &&
                           storage->sizeBytes >= sizeof(nn::vfx::SortRunEntry) && live > 0;
        if (sorts && ctx.m.particles_missing.count(info.pEmitter))
            throw Missing{"a sorting emitter's particle storage (Emitter +0x1f8's records, +0x970, +0x988)"};
        // (whether the sort ran (the draw's setup can end the draw before it): SortParticles writes every entry it
        // counts, the first one's record index (>= 0) over this mark)
        auto* entries = sorts ? reinterpret_cast<nn::vfx::SortRunEntry*>(storage->pBuffer) : nullptr;
        if (entries) entries[0].index = -1;
        reinterpret_cast<nn::vfx::ParticleRenderer*>(this)->nn::vfx::ParticleRenderer::Draw(pCmd, info);
        if (!entries || entries[0].index == -1) return;
        // (the run's count: the live count, as SortParticles gives it for every kind it writes (the callback kind's
        // trampoline leaves it))
        const size_t n = std::min<size_t>({static_cast<size_t>(live), static_cast<size_t>(kSortRecordEntries),
                                           storage->sizeBytes / sizeof(nn::vfx::SortRunEntry)});
        ReplayContext::ParticleSort& s = ctx.sorts.emplace_back();
        s.renderer = ctx.m.guest(this);
        s.emitter = ctx.m.guest(info.pEmitter);
        const auto* bytes = reinterpret_cast<const uint8_t*>(entries);
        s.runs.assign(bytes, bytes + n * sizeof(nn::vfx::SortRunEntry));
    }
};
static_assert(sizeof(HostParticleRenderer) == sizeof(nn::vfx::ParticleRenderer));

class HostVolumeRenderer final : public nn::vfx::VolumeRenderer {};
static_assert(sizeof(HostVolumeRenderer) == sizeof(nn::vfx::VolumeRenderer));

class HostNoopRenderer final : public nn::vfx::Renderer {};
static_assert(sizeof(HostNoopRenderer) == sizeof(nn::vfx::Renderer));

class HostOtherRenderer final : public nn::vfx::Renderer {
public:
    void Draw(nn::gfx::CommandBuffer*, nn::vfx::RenderInfo& ri) override {
        g_Replay->set_current(ri, this);
        g_Replay->out.renderer_draws++;
    }
};
static_assert(sizeof(HostOtherRenderer) == sizeof(nn::vfx::Renderer));

void relocate_primitive(Mirror& m, nn::vfx::Primitive* p);

class HostModuleProxy final : public nn::vfx::Module {
public:
    explicit HostModuleProxy(uint64_t guest_addr) : guest_addr_(guest_addr) {}

    void OnPrepare(nn::vfx::Renderer* r, nn::vfx::RenderInfo& ri) override { g_Replay->set_current(ri, r); }
    bool OnCheck(nn::vfx::Renderer* r, nn::vfx::RenderInfo& ri) override { return module_bool(kM348, r, ri); }
    bool OnCheckCommand(nn::gfx::CommandBuffer*, nn::vfx::Renderer* r, nn::vfx::RenderInfo& ri) override {
        return module_bool(kM350, r, ri);
    }
    void OnProgramBind(nn::gfx::CommandBuffer*, nn::vfx::Renderer* r, const nn::gfx::Shader*,
                       nn::vfx::RenderInfo& ri) override {
        g_Replay->set_current(ri, r);
    }
    void OnDrawSetup(nn::gfx::CommandBuffer*, nn::vfx::Renderer* r, nn::vfx::RenderInfo& ri) override {
        g_Replay->set_current(ri, r);
    }
    void OnAfterDraw(nn::gfx::CommandBuffer*, nn::vfx::Renderer* r, nn::vfx::RenderInfo& ri) override {
        g_Replay->set_current(ri, r);
    }
    nn::vfx::Primitive* GetPrimitiveOverride(nn::vfx::RenderInfo&) override {
        auto& ctx = *g_Replay;
        uint64_t v = 0;
        if (!ctx.take(kM370, 0, guest_addr_, true, v, true) || !v) return nullptr;
        auto* p = ctx.m.obj<nn::vfx::Primitive>(v, sizeof(nn::vfx::Primitive));
        if (!p) {
            ctx.out.misses++;
        } else {
            relocate_primitive(ctx.m, p);
        }
        return p;
    }
    s32 ModifyInstanceCount(s32 n, nn::vfx::RenderInfo&) override {
        uint64_t v = 0;
        return g_Replay->take(kM378, 0, guest_addr_, true, v, true) ? static_cast<s32>(static_cast<uint32_t>(v))
                                                                    : n;
    }

private:
    bool module_bool(uint32_t kind, nn::vfx::Renderer* r, nn::vfx::RenderInfo& ri) {
        auto& ctx = *g_Replay;
        ctx.set_current(ri, r);
        uint64_t v = 0;
        return ctx.take(kind, ctx.cur_renderer, guest_addr_, true, v) ? (v & 1) != 0 : true;
    }

    uint64_t guest_addr_;
};

// Trampolines for guest function pointers on nn::vfx::System.
void host_pass_draw_callback(nn::gfx::CommandBuffer*, nn::vfx::PassDrawArgs&) {
    g_Replay->out.pass_callbacks++;
}
void host_texture_bind_callback(nn::gfx::CommandBuffer*, nn::gfx::ShaderStage, s32, nn::gfx::DescriptorSlot,
                                nn::gfx::DescriptorSlot, nn::vfx::TextureBindArgs&) {
    g_Replay->out.binds++;
}
f32 host_draw_key_callback(nn::vfx::EmitterSet*, const nn::vfx::DrawKeyArgs&) {
    g_Replay->out.misses++;
    return 0.0f;
}
/// The system's particle sort callback (the sort's callback kind; the game sets none): counted as a foreign call, the
/// entries and count as SortParticles wrote them
void host_particle_sort_callback(nn::vfx::SortRunEntry*, s32*, nn::vfx::ParticleSortArgs*) {
    g_Replay->foreign_calls++;
}

void relocate_primitive(Mirror& m, nn::vfx::Primitive* p) {
    if (!p) return;
    const uint64_t vt = read_guest_vptr(p);
    if (vt == kMeshPrimitiveVtable) {
        patch_vptr<HostMeshPrimitive>(p);
        const s32 n = p->GetVertexBufferCount();
        if (n > 0) {
            m.fix(p->VertexBuffersRef(), sizeof(nn::vfx::VertexBufferRecord) * n, true,
                  "a primitive's vertex buffer records");
        }
    } else if (vt >= 0x80000000ull) {
        patch_vptr<HostOtherPrimitive>(p);
    }
}

/// Relocates guest VFX object graphs into host memory with real host C++ vtables.
struct Builder {
    Mirror& m;
    std::map<uint64_t, bool> built;
    std::set<const nn::vfx::Renderer*> sorting;   // (the particle renderers whose sort kind is not 0)
    size_t unbuilt = 0;
    HostGsysCallback gsys_cb{};
    HostForeignCallback foreign_cb{};

    bool once(const void* p) { return built.emplace(reinterpret_cast<uint64_t>(p), true).second; }

    void list(nn::vfx::CallbackList& l) {
        if (l.count <= 0) return;
        m.fix(l.ppItems, 8u * l.count, true, "a callback list's items");
        if (!once(l.ppItems)) return;
        auto** items = const_cast<nn::vfx::CallbackObject**>(l.ppItems);
        for (int32_t i = 0; i < l.count; ++i) {
            nn::vfx::CallbackObject* raw = m.fix(items[i], 8, true, "a callback object");
            const uint64_t vt = raw ? read_guest_vptr(raw) : 0;
            items[i] = (vt == kGsysSystemCallbackVtable)
                           ? static_cast<nn::vfx::CallbackObject*>(&gsys_cb)
                           : static_cast<nn::vfx::CallbackObject*>(&foreign_cb);
        }
    }

    void primitive(nn::vfx::Primitive* p) {
        if (!p || !once(p)) return;
        relocate_primitive(m, p);
    }

    nn::vfx::RendererResource* resource(nn::vfx::RendererResource* r) {
        if (!r) return nullptr;
        const uint64_t vt = read_guest_vptr(r);
        if (vt != kParticleResourceVtable) {
            return m.alloc_proxy<HostOtherResource>(m.guest(r));
        }
        if (!once(r)) return r;
        patch_vptr<HostParticleResource>(r);
        auto* res = static_cast<nn::vfx::ParticleResource*>(r);
        int nv = 0;
        for (int8_t i : res->variationIndex) nv = std::max(nv, i + 1);
        if (nv) {
            const uint64_t g = reinterpret_cast<uint64_t>(res->variations.pItems);
            m.mark(&res->variations.pItems);
            std::vector<uint8_t>& st = m.owned().emplace_back(sizeof(nn::vfx::VariationRecord) * nv);
            auto* recs = reinterpret_cast<nn::vfx::VariationRecord*>(st.data());
            std::vector<bool> have(nv);
            for (int v = 0; v < nv; ++v)
                if (const uint8_t* s = g ? m.host(g + sizeof(nn::vfx::VariationRecord) * v,
                                                  sizeof(nn::vfx::VariationRecord))
                                         : nullptr) {
                    std::memcpy(st.data() + sizeof(nn::vfx::VariationRecord) * v, s, sizeof(nn::vfx::VariationRecord));
                    have[v] = true;
                }
            res->variations.pItems = recs;
            for (int v = 0; v < nv; ++v) {
                nn::vfx::VariationRecord& R = recs[v];
                const bool counts = R.vertexAttributes.count >= 0 && R.vertexAttributes.count <= 64 &&
                                    R.textures.count >= 0 && R.textures.count <= 64;
                bool ok = have[v] && counts;
                if (ok) {
                    auto fixed = [&](auto& field, size_t n) {
                        const bool had = field != nullptr;
                        return m.fix(field, n, false, "") != nullptr || !had;
                    };
                    ok = fixed(R.pShader, sizeof(nn::gfx::Shader));
                    if (ok && R.vertexAttributes.count > 0)
                        ok = fixed(R.vertexAttributes.pItems, sizeof(nn::gfx::VertexAttributeStateInfo) * R.vertexAttributes.count);
                    if (ok && R.textures.count > 0)
                        ok = fixed(R.textureSlots.pItems, 2u * R.textures.count) &&
                             fixed(R.textures.pItems, sizeof(nn::vfx::TextureListEntry) * R.textures.count);
                }
                if (!ok) {
                    for (const void* at : {static_cast<const void*>(&R.pShader),
                                           static_cast<const void*>(&R.vertexAttributes.pItems),
                                           static_cast<const void*>(&R.textureSlots.pItems),
                                           static_cast<const void*>(&R.textures.pItems)})
                        m.mark(at);
                    R.pShader = &kUnbuiltShader;
                    R.vertexAttributes.pItems = nullptr;
                    R.textureSlots.pItems = nullptr;
                    R.textures.pItems = nullptr;
                    R.vertexAttributes.count = 0;
                    R.textures.count = 0;
                    unbuilt++;
                }
            }
            {
                const uint64_t ps = reinterpret_cast<uint64_t>(res->particleBlocks.pItems);
                m.mark(&res->particleBlocks.pItems);
                std::vector<uint8_t>& sb = m.owned().emplace_back(sizeof(nn::vfx::VertexBufferSlot) * nv);
                for (int v = 0; v < nv; ++v)
                    if (const uint8_t* s = ps ? m.host(ps + sizeof(nn::vfx::VertexBufferSlot) * v,
                                                       sizeof(nn::vfx::VertexBufferSlot))
                                              : nullptr)
                        std::memcpy(sb.data() + sizeof(nn::vfx::VertexBufferSlot) * v, s, sizeof(nn::vfx::VertexBufferSlot));
                res->particleBlocks.pItems = reinterpret_cast<nn::vfx::VertexBufferSlot*>(sb.data());
            }
        }
        primitive(m.fix(res->pPrimitive, sizeof(nn::vfx::Primitive), true, "the resource's primitive"));
        if (res->blendState.GetTargetCount()) {
            m.fix(res->blendState.TargetsRef(), sizeof(nn::gfx::BlendTargetState) * res->blendState.GetTargetCount(),
                  true, "the resource's blend states");
        }
        return r;
    }

    void renderer(nn::vfx::Renderer* r) {
        if (!once(r)) return;
        const uint64_t vt = read_guest_vptr(r);
        int nm = 0;
        for (nn::vfx::ModuleList& l : r->ModuleListsRef()) {
            if (l.count <= 0) continue;
            const uint8_t* ix = m.fix(l.pIndices, static_cast<size_t>(l.count), true, "a renderer's module index list");
            for (int32_t i = 0; i < l.count; ++i) nm = std::max(nm, ix[i] + 1);
        }
        if (nm) {
            auto** mods = const_cast<nn::vfx::Module**>(m.fix(r->ModulesRef(), 8u * nm, true, "a renderer's modules"));
            for (int i = 0; i < nm; ++i) {
                nn::vfx::Module* raw = m.fix(mods[i], 8, true, "a renderer's module");
                mods[i] = m.alloc_proxy<HostModuleProxy>(m.guest(raw));
            }
        }
        nn::vfx::RendererResource* raw_res = m.fix(r->ResourceRef(), 0x100, true, "a renderer's resource");
        r->ResourceRef() = resource(raw_res);

        if (vt == kRendererParticleVtable) {
            patch_vptr<HostParticleRenderer>(r);
            m.fix(r->MeshReadyRef(), 4, true, "a particle renderer's mesh ready word");
            const u32* sort_kind = m.fix(r->SortEnabledRef(), 4, true, "a particle renderer's sort word");
            if (sort_kind && *sort_kind != 0) sorting.insert(r);
            m.fix(r->FollowTypeRef(), 4, true, "a particle renderer's follow type word");
            primitive(m.fix(r->PrimitiveRef(), sizeof(nn::vfx::Primitive), true, "a particle renderer's primitive"));
        } else if (vt == kRendererVolumeVtable) {
            patch_vptr<HostVolumeRenderer>(r);
        } else if (vt == kRendererBaseVtable || vt == kRendererGsysAVtable || vt == kRendererLightVtable ||
                   vt == kRendererGsysBVtable) {
            patch_vptr<HostNoopRenderer>(r);
        } else {
            patch_vptr<HostOtherRenderer>(r);
        }
    }

    void emitter(nn::vfx::Emitter* em) {
        if (!once(em)) return;
        {
            auto* tr = reinterpret_cast<gsys::VfxEmitterTranslation*>(em);
            m.fix(tr->pBase, 0xc, true, "an emitter's translation base");
            m.fix(tr->pDir, 0xc, true, "an emitter's translation direction");
        }
        // (the depth sort's emitter matrix, libs ParticleRenderer::CalcParticleMatrix: its scale and rotation vectors)
        m.fix(em->ScaleRef(), 0xc, true, "an emitter's scale");
        m.fix(em->RotateRef(), 0xc, true, "an emitter's rotation");
        m.fix(em->RotateRandomRangeRef(), 0xc, true, "an emitter's rotation random range");
        const nn::vfx::EmitterOwner* ow = m.fix(em->OwnerRef(), 0x158, false, "an emitter's owner");
        if (ow) m.fix(const_cast<nn::vfx::EmitterOwner*>(ow)->pState, 0x90, false, "an emitter owner's state");
        const s32 renderer_count = em->GetRendererCount();
        if (renderer_count <= 0) return;
        auto** rs = const_cast<nn::vfx::Renderer**>(
            m.fix(em->RenderersRef(), 8u * renderer_count, true, "an emitter's renderers"));
        bool sorted = false;
        for (s32 q = 0; q < renderer_count; ++q)
            if (nn::vfx::Renderer* r = m.fix(rs[q], sizeof(nn::vfx::Renderer), true, "a renderer")) {
                renderer(r);
                sorted = sorted || sorting.count(r) != 0;
            }
        if (sorted) particles(em);
    }

    // The particle storage a sorting renderer's draw reads (libs ParticleRenderer::SortParticles: the keys and positions
    // of the ring's records; CalcParticleMatrix: follow types 1 and 2 read the live particles' kept emitter matrix
    // rows): the attribute records (stride x n), the life slots and the CPU slots, n the ring's record count or the
    // live count, whichever is larger (mirror_vfx_walk takes the same)
    void particles(nn::vfx::Emitter* em) {
        const s32 n = std::max(em->GetParticleCapacity(), em->GetLiveCount());
        if (n <= 0) return;
        auto relocated = [&](auto& field, uint64_t bytes) {
            const bool had = field != nullptr;
            return m.fix(field, bytes, false, "") != nullptr || !had;
        };
        nn::vfx::ParticleAttributeBuffer& attributes = em->AttributeBufferRef();
        const bool records = relocated(attributes.pData, attributes.stride * static_cast<uint64_t>(n));
        const bool life = relocated(em->LifeSlotsRef(), sizeof(nn::vfx::ParticleLifeSlot) * static_cast<uint64_t>(n));
        const bool cpu = relocated(em->CpuSlotsRef(), sizeof(nn::vfx::ParticleCpuSlot) * static_cast<uint64_t>(n));
        if (!records || !life || !cpu) m.particles_missing.insert(em);
    }

    void eset(nn::vfx::EmitterSet* e) {
        if (!once(e)) return;
        m.fix(e->CullRadiusRef(), 4, true, "an eset's cull radius");
        m.fix(e->CullCentreRef(), 0xc, true, "an eset's cull centre");
        m.fix(e->CullStateRef(), 0xc, true, "an eset's cull state");
        m.fix(e->SortOffsetRef(), 4, true, "an eset's sort offset");
        const nn::vfx::EmitterSetOwner* ow = m.fix(e->OwnerRef(), 0x178, false, "an eset's owner");
        if (ow) m.fix(const_cast<nn::vfx::EmitterSetOwner*>(ow)->pState, 0x68, false, "an eset owner's state");
        const s32 emitter_count = e->GetEmitterCount();
        if (emitter_count <= 0) return;
        auto** ems = const_cast<nn::vfx::Emitter**>(
            m.fix(e->EmittersRef(), 8u * emitter_count, true, "an eset's emitters"));
        for (s32 k = 0; k < emitter_count; ++k)
            if (nn::vfx::Emitter* em = m.fix(ems[k], 0xc00, true, "an emitter")) emitter(em);
    }

    std::string system_failed;
    void system(nn::vfx::System* s) {
        if (!system_failed.empty()) throw Missing{system_failed};
        if (!once(s)) return;
        try {
            system_build(s);
        } catch (const Missing& e) {
            system_failed = e.what;
            throw;
        }
    }

    void system_build(nn::vfx::System* s) {
        for (nn::vfx::CallbackList* l : {&s->PassBindCallbacksRef(), &s->EsetCheckCallbacksRef(),
                                         &s->EmitterCheckCallbacksRef(), &s->RendererPrepareCallbacksRef(),
                                         &s->RendererCheckCallbacksRef(), &s->RendererCheckCmdCallbacksRef(),
                                         &s->ProgramBindCallbacksRef(), &s->RendererBindCallbacksRef(),
                                         &s->RendererPostCallbacksRef(), &s->EsetBeginCallbacksRef(),
                                         &s->EsetEndCallbacksRef(), &s->EmitterBeginCallbacksRef(),
                                         &s->EmitterEndCallbacksRef()}) {
            list(*l);
        }

        // Redirect non-null guest function pointers on System to host trampolines.
        for (nn::vfx::PassDrawCallback& cb : s->PassDrawCallbacksRef()) {
            if (cb.pFunction) cb.pFunction = &host_pass_draw_callback;
        }
        if (s->DrawKeyFunctionRef()) s->DrawKeyFunctionRef() = &host_draw_key_callback;
        if (s->ParticleSortCallbackRef()) s->ParticleSortCallbackRef() = &host_particle_sort_callback;
        if (s->TextureBindCallbackARef()) s->TextureBindCallbackARef() = &host_texture_bind_callback;
        if (s->TextureBindCallbackBRef()) s->TextureBindCallbackBRef() = &host_texture_bind_callback;

        nn::vfx::CoreDrawList* dl =
            m.fix(s->DrawListsRef(), sizeof(nn::vfx::CoreDrawList) * kCores, true, "the system's draw lists");
        for (int c = 0; c < kCores; ++c) {
            auto* v = m.fix(dl[c].pEntries, sizeof(nn::vfx::DrawEntryVector), true, "a core's draw list vector");
            std::vector<uint8_t>& st = m.owned().emplace_back(sizeof(nn::vfx::DrawEntry) * 256);
            v->pBegin = v->pEnd = reinterpret_cast<nn::vfx::DrawEntry*>(st.data());
            v->pCapacity = v->pBegin + 256;
        }

        const s32 buffer_slot = s->GetBufferSlot();
        nn::vfx::CoreRingBuffer* rings = m.fix(s->CoreRingBuffersRef(), sizeof(nn::vfx::CoreRingBuffer) * kCores, true,
                                               "the system's per-core ring buffers");
        for (int c = 0; c < kCores; ++c) {
            nn::vfx::TemporaryBuffer& tb = rings[c].buffer;
            const uint64_t need =
                tb.GetStride() * static_cast<uint64_t>(buffer_slot > 0 ? buffer_slot : 0) + tb.GetSize();
            if (need > (256u << 20)) throw Missing{"a per-core ring buffer's mapping (over 256 MB)"};
            std::vector<uint8_t>& st = m.owned().emplace_back(need ? need : 8);
            nn::gfx::vk::VulkanBufferHandle& h = m.vk_handles().emplace_back();
            h.pMapped = st.data();
            tb.GetBuffer().SetHandle(&h);
            m.rings.push_back({tb.GetBaseAddress().GetValue(), st.data(), need});
        }

        nn::vfx::CoreSortRunStorage* runs = m.fix(s->CoreSortRunStorageRef(),
                                                  sizeof(nn::vfx::CoreSortRunStorage) * kCores, true,
                                                  "the system's per-core run buffers");
        for (int c = 0; c < kCores; ++c) {
            const uint64_t bytes = runs[c].sizeBytes;
            if (bytes > (64u << 20)) throw Missing{"a per-core run buffer (over 64 MB)"};
            std::vector<uint8_t>& st = m.owned().emplace_back(bytes ? bytes : 8);
            runs[c].pBuffer = st.data();
        }

        m.fix(s->CoreSlotsRef(), sizeof(u64) * kCores, true, "the system's per-core slots +0x900");
        m.fix(s->CoreTexturesRef(), sizeof(u64) * kCores, true, "the system's per-core textures +0x918");
        nn::vfx::CoreCursorTable* cursors = m.fix(s->CoreCursorsRef(), sizeof(nn::vfx::CoreCursorTable) * kCores, true,
                                                  "the system's per-core tables +0x748");
        for (int c = 0; c < kCores; ++c) {
            m.fix(cursors[c].pCursors, sizeof(u64) * static_cast<uint32_t>(buffer_slot + 1), true,
                  "a per-core table +0x748");
        }

        const s32 group_count = s->GetGroupCount();
        if (group_count <= 0) return;
        nn::vfx::GroupEsets* ge =
            m.fix(s->GroupEsetsRef(), sizeof(nn::vfx::GroupEsets) * group_count, true, "the system's group eset arrays");
        nn::vfx::GroupRange* gr =
            m.fix(s->GroupRangesRef(), sizeof(nn::vfx::GroupRange) * group_count, true, "the system's group ranges");
        for (s32 g = 0; g < group_count; ++g) {
            if (gr[g].end <= 0) continue;
            auto** arr = m.fix(ge[g].ppEmitterSets, 8u * gr[g].end, true, "a group's eset array");
            for (s32 i = std::max(gr[g].begin, 0); i < gr[g].end; ++i)
                if (nn::vfx::EmitterSet* e = m.fix(arr[i], kEmitterSetRecorded, true, "an eset")) eset(e);
        }
    }
};

}  // namespace

bool vfx_port_run(const GuestObjects& go, VfxPortFrame& out) {
    out = {};
    out.present = go.present;
    struct Rec {
        uint32_t seq;
        Tag tag;
        const GuestObjects::Range* r;
    };
    std::vector<Rec> recs;
    for (Tag t : {Tag::kCall, Tag::kMethod, Tag::kOut, Tag::kSort}) {
        const uint64_t lo = GuestObjects::record_address((GuestTag)t, 0);
        const uint64_t hi = GuestObjects::record_address((GuestTag)t, 0xffffffffu);
        for (auto it = go.ranges.lower_bound(lo); it != go.ranges.end() && it->first <= hi; ++it)
            recs.push_back({static_cast<uint32_t>(it->first), t, &it->second});
    }
    std::sort(recs.begin(), recs.end(), [](const Rec& a, const Rec& b) { return a.seq < b.seq; });

    std::vector<CallRecords> calls;
    std::map<uint64_t, size_t> open;
    std::map<uint32_t, size_t> unpaired;
    std::vector<OutRec> index_records;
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
            const uint32_t n = static_cast<uint32_t>(std::clamp(s->count, 0, kSortRecordEntries));
            if (b.size() >= sizeof(SortRec) + 8ull * n) c.sorts.push_back({s, b.data() + sizeof(SortRec)});
        }
    }
    if (calls.empty()) {
        std::fprintf(stderr, "hr: effects port at present %lld: no draw_method_dispatch calls handed over\n", go.present);
        return false;
    }

    Mirror m(go);
    for (const OutRec& r : index_records) m.index_buffers[r.a] = {static_cast<uint32_t>(r.b), r.value};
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
            constexpr size_t kManagerBytes = 0x1a00;   // what the game hands over of the manager (its start)
            auto* mgr = m.obj<gsys::VfxManager>(k.mgr, kManagerBytes);
            if (!mgr) throw Missing{"the manager"};
            // the bind function (+0x1380): the engine's f_80664580 is libs' gsys::BindVfxSystem, another is foreign
            if (reinterpret_cast<uint64_t>(mgr->pBindFunction) == kSystemBindFunction)
                mgr->pBindFunction = &gsys::BindVfxSystem;
            else if (mgr->pBindFunction && mgr->pBindFunction != &gsys::BindVfxSystem &&
                     mgr->pBindFunction != &foreign_bind)
                mgr->pBindFunction = &foreign_bind;
            nn::vfx::System* sys = m.fix(mgr->pSystem, 0x22d8, true, "the system");
            if (!sys) throw Missing{"the system"};
            bld.system(sys);
            auto* gfx = m.obj<gsys::VfxGfxContext>(k.gfx, sizeof(gsys::VfxGfxContext));
            if (!gfx) throw Missing{"the gfx context"};

            std::vector<uint8_t>& cbm = m.owned().emplace_back(sizeof(nn::vfx::CameraBlock));
            std::memcpy(cbm.data(), k.cb_bytes, sizeof(nn::vfx::CameraBlock));
            auto* cb = reinterpret_cast<nn::vfx::CameraBlock*>(cbm.data());
            auto* cb_gfx = static_cast<gsys::VfxGfxContext*>(
                m.fix(cb->pGfxContext, sizeof(gsys::VfxGfxContext), true, "the camera block's gfx context"));
            auto* pass_ctx = static_cast<gsys::VfxPassContext*>(
                m.fix(cb->pPassContext, sizeof(gsys::VfxPassContext), true, "the camera block's pass context"));
            if (pass_ctx) m.fix(pass_ctx->pGfx, sizeof(gsys::VfxGfxContext), true, "the pass context's gfx context");
            const auto* gs = static_cast<const gsys::VfxGroupSet*>(
                m.fix(cb->pGroups, sizeof(gsys::VfxGroupSet), true, "the camera block's group set"));
            m.fix(cb->pCameraExtra, 0x1d0, true, "the camera block's camera extra (CB+0xa0)");
            if (gs) {
                if (auto* M = const_cast<gsys::VfxCullScene*>(
                        m.fix(gs->pCullScene, 0xd68, true, "the group set's cull scene M"))) {
                    if (M->recordCount) {
                        auto* rlist = const_cast<gsys::VfxCullRecord*>(
                            m.fix(M->pRecords, sizeof(gsys::VfxCullRecord) * M->recordCount, true, "M's view records"));
                        gsys::VfxCullRecord* rec = &rlist[cb->viewIndex < M->recordCount ? cb->viewIndex : 0];
                        if (rec->subCount)
                            m.fix(rec->pSubs, sizeof(gsys::VfxCullPlanes) * rec->subCount, true,
                                  "the view record's planes records");
                    }
                }
                m.fix(gs->pCullView, 0xce8, true, "the group set's cull view V");
            }

            gsys::VfxGsysGlobals gg;
            {
                std::vector<uint8_t>& gb = m.owned().emplace_back(0xf2e8);
                for (const auto [off, n] : {std::pair<uint32_t, uint32_t>{0x300, 0x10},
                                            {0x3f0, 0x18},
                                            {0xf2d0, 0x18}}) {
                    const uint8_t* s = m.host(k.gsys + off, n);
                    if (!s) throw Missing{"the gsys words (+0x300, +0x3f0, +0xf2d0)"};
                    std::memcpy(gb.data() + off, s, n);
                }
                std::vector<uint8_t>& db = m.owned().emplace_back(0x140);
                const uint8_t* s = m.host(k.defaults + 0x13c, 4);
                if (!s) throw Missing{"the default eset cull radius ([g_84eb3030]+0x13c)"};
                std::memcpy(db.data() + 0x13c, s, 4);
                gg.pGsys = reinterpret_cast<const gsys::VfxGsysState*>(gb.data());
                gg.pDefaults = reinterpret_cast<const gsys::VfxGsysDefaults*>(db.data());
            }

            o.outs = c.outs.size();
            ReplayContext rctx{m, c, o, k.gsys, gg};
            ReplayCommandBackend backend(rctx);
            gfx->commandBuffer.SetBackend(&backend);
            if (cb_gfx) cb_gfx->commandBuffer.SetBackend(&backend);
            if (pass_ctx && pass_ctx->pGfx) pass_ctx->pGfx->commandBuffer.SetBackend(&backend);

            g_Replay = &rctx;
            const int32_t count = std::min<int32_t>(static_cast<int32_t>(k.count), 32);
            try {
                mgr->DrawMethodDispatch(gfx, k.group_words, count, k.mask, *cb, k.last != 0);
            } catch (...) {
                g_Replay = nullptr;
                throw;
            }
            g_Replay = nullptr;

            // (the takeover's checks (N10): the view parameters (libs ViewParam::Build / Finish from the camera block, as the
            // dispatch makes them) against the engine's block after vfx_view_param_finish, and the sorted draw list (libs
            // SortDrawEntries) against the one std::sort left: the esets' order, then the keys)
            if (c.method) {
                nn::vfx::ViewParam vp;
                vp.InitializeDefaults();
                nn::util::MatrixColumnMajor4x3f view;
                nn::util::MatrixColumnMajor4x4f projection;
                for (s32 col = 0; col < 4; ++col) {
                    view.c[col] = {cb->view[0][col], cb->view[1][col], cb->view[2][col], 0.0f};
                    projection.c[col] = {cb->projection[0][col], cb->projection[1][col], cb->projection[2][col], cb->projection[3][col]};
                }
                vp.Build(std::max(static_cast<s32>(cb->width), 1), std::max(static_cast<s32>(cb->height), 1), view, projection, cb->nearPlane,
                         cb->farPlane);
                vp.Finish(mgr->pSystem->GetViewParamFinishScale(), cb->value90);
                vp.viewIndex = cb->viewIndex;
                vp.reserved01c = 0;
                char item[96];
                std::snprintf(item, sizeof item, "effects dispatch %zu view parameters", out.calls.size() - 1);
                port_check(item, go.present, &vp, sizeof vp, c.method->view_bytes, sizeof vp);
                std::vector<uint64_t> port_order(rctx.listed), game_order(c.method->n);
                std::vector<float> port_keys(rctx.listed), game_keys(c.method->n);
                for (size_t i = 0; i < rctx.listed; i++) port_order[i] = m.guest(rctx.list[i].pEmitterSet), port_keys[i] = rctx.list[i].key;
                for (uint32_t i = 0; i < c.method->n && c.entries; i++)
                    std::memcpy(&game_order[i], c.entries + 16 * i, 8), std::memcpy(&game_keys[i], c.entries + 16 * i + 8, 4);
                std::snprintf(item, sizeof item, "effects dispatch %zu draw list order", out.calls.size() - 1);
                port_check(item, go.present, port_order.data(), port_order.size() * 8, game_order.data(), game_order.size() * 8);
                std::snprintf(item, sizeof item, "effects dispatch %zu draw list keys", out.calls.size() - 1);
                port_check(item, go.present, port_keys.data(), port_keys.size() * 4, game_keys.data(), game_keys.size() * 4);
            }

            // (the particle sort runs (libs ParticleRenderer::SortParticles), per renderer and emitter in draw order,
            // against the engine's run buffer after vfx_particle_sort_runs (SNAP_VFX_SORT): count x (key, record))
            for (const auto& [s, engine_runs] : c.sorts) {
                ReplayContext::ParticleSort* port = nullptr;
                for (ReplayContext::ParticleSort& p : rctx.sorts)
                    if (!p.paired && p.renderer == s->renderer && p.emitter == s->emitter) {
                        p.paired = true, port = &p;
                        break;
                    }
                const size_t n = static_cast<size_t>(std::clamp(s->count, 0, kSortRecordEntries));
                char item[128];
                std::snprintf(item, sizeof item, "effects dispatch %zu particle sort runs (renderer %#llx, emitter %#llx)",
                              out.calls.size() - 1, (unsigned long long)s->renderer, (unsigned long long)s->emitter);
                port_check(item, go.present, port ? port->runs.data() : nullptr, port ? port->runs.size() : 0, engine_runs,
                           8 * n);
            }
            for (const ReplayContext::ParticleSort& p : rctx.sorts) {
                if (p.paired) continue;
                char item[128];
                std::snprintf(item, sizeof item, "effects dispatch %zu particle sort runs (renderer %#llx, emitter %#llx)",
                              out.calls.size() - 1, (unsigned long long)p.renderer, (unsigned long long)p.emitter);
                port_check(item, go.present, p.runs.data(), p.runs.size(), nullptr, 0);
            }

            o.run = true, run++, draws += o.draws.size();
            if (rctx.foreign_calls) o.why = std::to_string(rctx.foreign_calls) + " foreign callback calls";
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
                     "%zu draws (%zu arrays, %zu elements), %zu other renderer draws, %zu primitive draws, "
                     "%zu pass callbacks, %zu binds, %zu outputs missing; gsys eset cull %zu calls (%zu kept), DrawPass switch %zu calls; %zu engine outputs handed over; caller %#llx; bound ranges: %zu the port's equal "
                     "to the engine's, %zu differ, %zu not handed over\n",
                     go.present, (unsigned long long)o.cb, o.method, o.variation, o.mask, o.count, o.core, o.pass,
                     o.run ? "run" : "not run: missing ", o.run ? "" : o.why.c_str(),
                     o.run && !o.why.empty() ? (" (" + o.why + ")").c_str() : "",
                     o.draws.size(), arrays, elements, o.renderer_draws, o.primitive_draws,
                     o.pass_callbacks, o.binds, o.misses, o.cull_calls, o.cull_kept, o.pass_calls, o.outs,
                     (unsigned long long)o.caller, o.buffers_equal, o.buffers_differ, o.buffers_missing);
    }
    std::string up, paired;
    std::map<uint32_t, size_t> pk;
    for (const CallRecords& c : calls)
        for (const OutRec& r : c.outs) pk[r.kind]++;
    for (const auto& [k, n] : unpaired) up += " " + std::to_string(k) + ":" + std::to_string(n);
    for (const auto& [k, n] : pk) paired += " " + std::to_string(k) + ":" + std::to_string(n);
    std::fprintf(stderr,
                 "hr: effects port at present %lld: %zu dispatch calls, %zu run, %zu draws; engine outputs by kind paired%s, unpaired%s; "
                 "%zu variation records not handed over\n",
                 go.present, out.calls.size(), run, draws, paired.c_str(), up.empty() ? " none" : up.c_str(),
                 bld.unbuilt);
    if (const char* e = std::getenv("HR_VFX_DRAWS"); e && *e)
        for (const GuestObjects::Range* r : go.records(GuestTag::kVfxTexDesc)) {
            if (r->bytes.size() < 8 + 40 + 0x30 + 128) continue;
            uint32_t h[12];
            std::memcpy(h, r->bytes.data(), 48);
            std::fprintf(stderr,
                         "hr: effects descriptor kind %u id %u: gpu %#x%08x %ux%u fmt %#x target %u depth %u levels %u view %#x '%.128s'\n",
                         h[0], h[1], h[3], h[2], h[4], h[5], h[6], h[7], h[8], h[9], h[10],
                         (const char*)r->bytes.data() + 48 + 0x30);
        }
    if (const char* e = std::getenv("HR_VFX_DRAWS"); e && *e)
        for (const VfxPortCall& c : out.calls)
            for (const VfxPortDraw& d : c.draws) {
                std::string s;
                auto bufs = [&](const char* n, const std::vector<VfxPortDraw::Buffer>& l) {
                    s += std::string(" ") + n + ":";
                    for (const auto& b : l)
                        s += " " + std::to_string(b.stage) + "/" + std::to_string(b.slot) + "/" +
                             std::to_string(b.size) + "/f" + std::to_string(b.from);
                };
                bufs("u", d.uniforms), bufs("s", d.storages), bufs("v", d.vertex_buffers);
                s += " t:";
                for (const auto& t : d.textures)
                    s += " " + std::to_string(t.stage) + "/" + std::to_string(t.slot) + "/" +
                         std::to_string(t.texture) + "/" + std::to_string(t.sampler);
                std::fprintf(stderr,
                             "hr: effects draw caller %#llx method %u: prog %#llx bits %#x prim %d %s n %d inst %d idx %d/%zu attribs %zu streams %zu have %#x blend %#x%s\n",
                             (unsigned long long)c.caller, c.method, (unsigned long long)d.program, d.stage_bits,
                             d.primitive, d.elements ? "elements" : "arrays", d.count, d.instances, d.index_type,
                             d.indices.size(), d.attribs.size(), d.streams.size(), d.have, d.blend_set, s.c_str());
            }
    return true;
}

}  // namespace hr

// Strong overrides of weak runtime hooks in libs/nn/vfx and libs/gsys for snapshot replay.

namespace gsys {

s32 GetVfxCoreNumber() {
    if (hr::g_Replay && hr::g_Replay->r.method) return hr::g_Replay->r.method->core;
    return 0;
}

u64 GetVfxSystemTick() {
    return 0;
}

void BindVfxSystemShaderResources(nn::vfx::CameraBlock&) {
    if (hr::g_Replay) hr::g_Replay->out.binds++;
}

}  // namespace gsys

namespace nn::vfx {

void EmplaceDrawEntry(DrawEntryVector& v, const DrawEntry& entry) {
    if (v.pEnd == v.pCapacity && hr::g_Replay) {
        const size_t n = v.size();
        const size_t next = n ? n * 2 : 256;
        std::vector<uint8_t>& st = hr::g_Replay->m.owned().emplace_back(sizeof(DrawEntry) * next);
        if (n) std::memcpy(st.data(), v.pBegin, sizeof(DrawEntry) * n);
        v.pBegin = reinterpret_cast<DrawEntry*>(st.data());
        v.pEnd = v.pBegin + n;
        v.pCapacity = v.pBegin + next;
    }
    if (v.pEnd < v.pCapacity) {
        *v.pEnd = entry;
        ++v.pEnd;
    }
    if (hr::g_Replay) hr::g_Replay->list = v.pBegin, hr::g_Replay->listed = v.size();
}

}  // namespace nn::vfx
