// The foliage UboCtx on the port (foliage_ctx_port.h).
#include "foliage_ctx_port.h"

#include <cstring>
#include <map>
#include <memory>

#include "../hrhost/engine_blocks.h"
#include "port/foliage/ctx_update.h"

namespace hr {
namespace {
namespace pf = port::foliage;

template <class T>
T at(const uint8_t* p, size_t off) {
    T v;
    std::memcpy(&v, p + off, sizeof v);
    return v;
}

/// The hooks on the block's values: the probes' results taken at 0x80588b98, no CPU maps but the copies'
struct Hooks final : pf::CtxUpdateHooks {
    const fol_ctx_in* h = nullptr;
    const pf::CtxState* ctx = nullptr;
    std::map<uint64_t, std::vector<uint8_t>> maps;   // (CPU address -> the host bytes the port writes)
    std::vector<std::string>* incomplete = nullptr;
    void miss(const char* what) {
        for (const std::string& s : *incomplete)
            if (s == what) return;
        incomplete->push_back(what);
    }
    uint32_t block_alignment(const pf::GpuBlock&) override { return miss("a block's alignment vfunc (not the default)"), 0x100; }
    uint8_t* cpu_map(uint64_t a, uint32_t size) override {
        if (a == ctx->bindless.data) return nullptr;   // (UboBindless: hr's own addresses)
        std::vector<uint8_t>& m = maps[a];
        if (m.size() < size) m.resize(size, 0);
        return m.data();
    }
    uint32_t memory_pool_flags(pf::GuestAddr) override { return 0; }   // (the flush is the GPU's view; none here)
    void memory_pool_flush(pf::GuestAddr, uint64_t, uint64_t) override {}
    bool object_ready(pf::GuestAddr) override { return false; }
    void object_update(pf::GuestAddr, uint32_t) override {}
    const pf::VegeParamNode* param_cast(pf::GuestAddr, pf::VegeParamCast) override {
        return miss("a stage parameter node's parent (the cast is not taken)"), nullptr;
    }
    // (the gamedata flags as the code left them: 0xcea220d3 from the flags word's bit 17 (clear: the flag is set),
    // 0xebaec07f from s12; table 1 answers both, as their value)
    int32_t gamedata_table1(uint32_t hash) override {
        if (!(h->probe_seen & 1)) return miss("the gamedata probes' results"), 0;
        if (hash == 0xcea220d3u) return (h->flags_e8 & 0x20000u) ? 0 : 1;
        float s12;
        std::memcpy(&s12, &h->s12, 4);
        return s12 == 1.0f ? 1 : 0;
    }
    int32_t gamedata_table2(uint32_t) override { return miss("gamedata table 2"), -1; }
    bool gamedata_get_bool_81f4c6b5() override { return miss("gamedata_get_bool"), false; }
    void stage_param_78_changed(float, float) override {}   // (its effect is outside the UboCtx)
    uint32_t environment_value() override {
        if (!(h->probe_seen & 1)) return miss("the environment value"), 0x3f800000u;
        return h->env_108;
    }
    void wind_words(uint32_t k, uint32_t out[4]) override {
        if (!(h->seen >> k & 1)) return miss("the wind vfunc's words"), void(std::memset(out, 0, 16));
        std::memcpy(out, h->wind_call[k], 16);
    }
};

void node_from(const uint8_t* b, pf::VegeParamNode& n, const pf::VegeParamLink* link) {
    std::memcpy(n.bytes, b, sizeof n.bytes);
    n.has_parent = at<uint64_t>(b, 0x10);
    n.link = at<uint64_t>(b, 0x18) ? link : nullptr;
    n.generation = at<uint32_t>(b, 0x20);
}

template <class K>
void copy_from(const uint8_t* b, const K& k, pf::UboCopy& c, pf::GpuBlockVtable& vt) {
    vt.alignment = k.align_slot;
    c.block.vtable = &vt;
    c.block.pool = at<uint64_t>(b, 0x30), c.block.size = at<uint32_t>(b, 0x40), c.block.element_count = at<uint16_t>(b, 0x48);
    c.block.copies = b[0x4a], c.block.gpu_address = at<uint64_t>(b, 0x80);
    c.members.resize(16);
    for (int m = 0; m < 16; m++) c.members[m].offset = k.offset[m], c.members[m].type = k.type[m];
    c.pool_offset = at<uint64_t>(b, 0x20), c.cpu_base = k.cpu_base, c.flags_4b = b[0x4b], c.data = at<uint64_t>(b, 0x18);
}
}  // namespace

bool foliage_ctx_port_run(const std::vector<uint8_t>& block, FoliageCtxPort& out, std::string& why) {
    out = {};
    if (block.size() < sizeof(fol_ctx_in)) return why = "the block is shorter than its header", false;
    const fol_ctx_in& h = *reinterpret_cast<const fol_ctx_in*>(block.data());
    const uint32_t nc = h.copies;
    size_t o = (sizeof(fol_ctx_in) + 7) & ~size_t(7);
    const size_t need = o + 0x38 + 0x498 + 0x70 + 0x88 * nc + 0x2ab0 + 0x48 + 0x300;
    if (nc == 0 || nc > 16 || block.size() < need || h.size != need) return why = "the block's size is not its layout's", false;
    const uint8_t* d = block.data();
    const uint8_t* ab = d + o;
    const uint8_t* vb = ab + 0x38;
    const uint8_t* cb = vb + 0x498 + 0x70;
    const uint8_t* C = cb + 0x88 * nc;
    const uint8_t* o48 = C + 0x2ab0;
    const uint8_t* nodes = o48 + 0x48;

    pf::CtxArgs args;
    args.mode = ab[0], args.w04 = at<uint32_t>(ab, 4), args.w08 = at<uint32_t>(ab, 8), args.w0c = at<uint32_t>(ab, 0xc);
    args.w10 = at<uint32_t>(ab, 0x10), args.w14 = at<uint32_t>(ab, 0x14), args.w18 = at<uint32_t>(ab, 0x18);
    args.b1c = ab[0x1c], args.b1d = ab[0x1d], args.f20 = at<float>(ab, 0x20), args.f24 = at<float>(ab, 0x24);
    args.f28 = at<float>(ab, 0x28), args.f2c = at<float>(ab, 0x2c), args.b30 = ab[0x30], args.b31 = ab[0x31];

    std::vector<pf::UboCopy> copies(nc);
    std::vector<pf::GpuBlockVtable> vts(17);
    for (uint32_t k = 0; k < nc; k++) copy_from(cb + 0x88 * k, h.blk[k], copies[k], vts[k]);
    pf::CtxView view;
    std::memcpy(view.bytes, vb, sizeof view.bytes);
    std::memcpy(view.mat_a, vb + 0x498, 0x30), std::memcpy(view.mat_b, vb + 0x498 + 0x30, 0x40);
    view.copies = &copies, view.word0 = at<uint32_t>(vb, 0);

    pf::CtxState ctx;
    ctx.w118 = at<uint32_t>(C, 0x118), ctx.f11c = at<float>(C, 0x11c), ctx.b139 = C[0x139];
    std::memcpy(ctx.w348, C + 0x348, sizeof ctx.w348);
    copy_from(C + 0x2a8, h.blk[16], ctx.bindless, vts[16]);
    ctx.f2a3c = at<float>(C, 0x2a3c), ctx.w2a40 = at<uint32_t>(C, 0x2a40);
    ctx.f2a48_34 = at<float>(o48, 0x34), ctx.f2a48_3c = at<float>(o48, 0x3c), ctx.f2a48_40 = at<float>(o48, 0x40);
    ctx.f2a74 = at<float>(C, 0x2a74);
    // (the stage node A and its children; their parent links as taken)
    pf::VegeParamLink links[3];
    pf::VegeParamNode n[3];
    for (int k = 0; k < 3; k++) {
        links[k].object = h.link_object[k], links[k].generation = h.link_gen[k];
        node_from(nodes + 0x100 * k, n[k], &links[k]);
    }
    const bool A = h.has_stage_node != 0;
    if (A) {
        n[0].child_40 = at<uint64_t>(nodes, 0x40) ? &n[1] : nullptr;
        n[0].child_48 = at<uint64_t>(nodes, 0x48) ? &n[2] : nullptr;
        ctx.stage = &n[0];
    }
    for (int k = 0; k < 2; k++) {
        for (uint32_t i = 0; i < h.point_count[k]; i++) {
            const uint8_t* p = h.points[k][i];
            pf::PointLight L;
            std::memcpy(L.pos, p, 12);
            L.radius = at<float>(p, 0xc), L.dist2 = at<float>(p, 0x10), L.b0 = p[0x14], L.b1 = p[0x15], L.b2 = p[0x16];
            ctx.point_lists[k].push_back(L);
        }
        for (uint32_t i = 0; i < h.line_count[k]; i++) {
            const uint8_t* p = h.lines[k][i];
            pf::LineLight L;
            std::memcpy(L.p, p, 12), std::memcpy(L.q, p + 0xc, 12);
            L.radius = at<float>(p, 0x18), L.dist2 = at<float>(p, 0x1c), L.negate = p[0x20], L.mask = p[0x21];
            ctx.line_lists[k].push_back(L);
        }
    }
    ctx.point_select = at<uint32_t>(C, 0x3c8), ctx.line_select = at<uint32_t>(C, 0x13f0);

    pf::CtxScene scene;
    for (int k = 0; k < 4; k++) scene.units[k >> 1][k & 1].flags = h.unit_flags[k], scene.units[k >> 1][k & 1].count = h.unit_count[k];
    for (int u = 0; u < 6; u++) scene.grids[u].loaded = h.grid_loaded[u], scene.grids[u].cell_count = h.grid_cells[u];
    float c[6];
    std::memcpy(c, h.scn_c20, sizeof c);
    scene.c20 = c[0], scene.c24 = c[1], scene.c28 = c[2], scene.c2c = c[3], scene.c30 = c[4], scene.c34 = c[5];
    std::memcpy(&scene.d50, &h.scn_d50[0], 4), std::memcpy(&scene.d54, &h.scn_d50[1], 4);
    std::memcpy(scene.e88, h.scn_e88, sizeof scene.e88);

    pf::CtxGlobals g;
    g.flags_2b0 = h.flags_2b0, g.flags_2b8 = h.flags_2b8, g.w_2e00_20 = h.w_2e00_20, g.ef4 = h.ef4;
    pf::BandParam* bands[3] = {&g.d611dc, &g.d611e8, &g.d611f4};
    for (int k = 0; k < 3; k++)
        bands[k]->f0 = at<float>(h.bands, 0xc * k), bands[k]->f4 = at<float>(h.bands, 0xc * k + 4), bands[k]->enable = h.bands[0xc * k + 8];
    g.has_wind = h.has_wind, g.wind_default = h.wind_default;
    std::memcpy(g.wind, h.wind, sizeof g.wind);

    Hooks hk;
    hk.h = &h, hk.ctx = &ctx, hk.incomplete = &out.incomplete;
    if (!h.has_wind) hk.miss("the wind registers without a wind source (U)");
    pf::vegetation_ctx_update(ctx, view, args, scene, g, hk);
    for (const pf::UboCopy& cp : copies) {
        const auto m = hk.maps.find(cp.data);
        out.copies.push_back(m != hk.maps.end() ? m->second : std::vector<uint8_t>());
    }
    return true;
}

}  // namespace hr
