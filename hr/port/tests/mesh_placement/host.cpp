// Compares hr/port/foliage/mesh_placement.cpp (with mesh_placement_variation.cpp) with the engine's
// vegetation_mesh_placement (emu.py). The port's inputs are built from the case's region at the emulator's addresses;
// its hooks write the same text lines as the emulator's stubs (the block vfuncs' calls, the alignment stub's words
// returned in the engine's order, the Env word kept as the ldset does); the two logs must be identical.
// Build: hr/port/tests/run.sh mesh_placement (tests.tsv). Run: host <cases.bin>
#include <cinttypes>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "port/foliage/mesh_placement.h"

using namespace hr::port::foliage;

namespace {

constexpr uint64_t kD = 0x10000000;
constexpr uint64_t kNvnCmd = 0x7777000012340000ull;

struct Mem {
    const std::vector<uint8_t>* b;
    template <class T> T rd(uint64_t a) const {
        T v;
        if (a < kD || a - kD + sizeof v > b->size()) { std::fprintf(stderr, "read outside the region: %" PRIx64 "\n", a); std::exit(2); }
        std::memcpy(&v, b->data() + (a - kD), sizeof v);
        return v;
    }
};

struct Recorder final : FoliageHooks {
    std::string log;
    std::vector<uint32_t> aligns;
    size_t next_align = 0;
    uint32_t env_word = 0;
    void line(const char* fmt, ...) {
        char buf[256];
        va_list ap;
        va_start(ap, fmt);
        std::vsnprintf(buf, sizeof buf, fmt, ap);
        va_end(ap);
        log += buf;
        log += '\n';
    }
    static const char* s(const char* x) { return x ? x : "-"; }
    void program_bind(const ShaderProgram* p, GuestAddr cmd) override { line("prog %" PRIx64 " %" PRIx64, p->address, cmd); }
    void ubo_bind_named(GuestAddr cmd, const ShaderProgram* p, const char* name, int32_t slot, GuestAddr ubo) override {
        line("ubo %" PRIx64 " %" PRIx64 " %s %u %" PRIx64 " 0", cmd, p->address, name, (uint32_t)slot, ubo);
    }
    void header_bind_named(GuestAddr cmd, const ShaderProgram* p, const char* name, GuestAddr o, const char* label) override {
        line("hdr %" PRIx64 " %" PRIx64 " %s %" PRIx64 " %s", cmd, p->address, name, o, s(label));
    }
    void list_bind_named(GuestAddr cmd, const ShaderProgram* p, const char* name, GuestAddr l) override {
        line("list %" PRIx64 " %" PRIx64 " %s %" PRIx64 " 0", cmd, p->address, name, l);
    }
    void gather_query_bind(GuestAddr, const ShaderProgram*, const GatherQueryList&) override { line("gather?"); }
    void texture_bind(const ShaderProgram* p, GuestAddr cmd, uint32_t i, GuestAddr t) override {
        line("tex %" PRIx64 " %" PRIx64 " %u %" PRIx64, p->address, cmd, i, t);
    }
    void dispatch(GuestAddr, uint32_t, uint32_t, uint32_t) override { line("dispatch?"); }
    void dispatch_indirect(GuestAddr, uint64_t a) override { line("disp %" PRIx64, a); }
    void barrier(GuestAddr, uint32_t bits) override { line("bar %x", bits); }
    void block_flush_for_read(const GpuBlock& b, GuestAddr cmd, uint32_t arg) override {
        line("flush %" PRIx64 " %" PRIx64 " %x", b.address, cmd, arg);
    }
    void block_barrier(const GpuBlock& b, GuestAddr cmd, uint32_t first, uint32_t second) override {
        line("bar58 %" PRIx64 " %" PRIx64 " %u %u", b.address, cmd, first, second);
    }
    uint32_t block_alignment(const GpuBlock& b) override {
        line("align %" PRIx64, b.address);
        return next_align < aligns.size() ? aligns[next_align++] : 0xdeadbeef;
    }
    const GatherQueryItem* gather_queue_pop(GuestAddr) override { line("pop?"); return nullptr; }
    void gather_done_push(GuestAddr, const GatherQueryItem&) override { line("push?"); }
    uint32_t env_block_claim(GuestAddr) override { const uint32_t old = env_word; env_word |= 1; return old; }
    void env_block_write(GuestAddr pipe, uint32_t arg) override { line("envw %" PRIx64 " %u", pipe, arg); }
    const FoliageParamNode* param_cast(GuestAddr) override { line("cast?"); return nullptr; }
};

/// Everything the port reads, built from one case
struct World {
    Mem m;
    std::deque<GpuBlockVtable> vtables;
    std::map<uint64_t, const GpuBlockVtable*> vt_by_addr;
    std::deque<std::vector<GpuBlock>> blocks;
    ProgramOption options[5][6];
    ProgramVariationSet sets[5];
    std::vector<ShaderProgram> variations[5];
    ShaderProgram defaults[5], table_programs[5];
    FoliageProgramTable table;
    FoliageSystem sys;
    CullView view;
    FoliageScene scn;
    CullCtx ctx;
    DispatchInputs in;
    PipelineInputs pipe;
    ImpostorTextureSource tex;
    MeshTempLists temps;

    GpuBlock block(uint64_t a) {
        GpuBlock b;
        b.address = a;
        const uint64_t vt = m.rd<uint64_t>(a);
        auto it = vt_by_addr.find(vt);
        if (it == vt_by_addr.end()) {
            vtables.push_back({m.rd<uint64_t>(vt + 0x10), m.rd<uint64_t>(vt + 0x28), m.rd<uint64_t>(vt + 0x58)});
            it = vt_by_addr.emplace(vt, &vtables.back()).first;
        }
        b.vtable = it->second;
        b.pool = m.rd<uint64_t>(a + 0x30);
        b.size = m.rd<uint32_t>(a + 0x40);
        b.element_count = m.rd<uint16_t>(a + 0x48);
        b.copies = m.rd<uint8_t>(a + 0x4a);
        b.gpu_address = m.rd<uint64_t>(a + 0x80);
        b.storage_alignment = m.rd<uint32_t>(a + 0x88);
        return b;
    }
    /// The ring of a List at `list` (+0x10 index, +0x18 count, +0x20 base: the emulator's four blocks)
    ObjectRing ring(uint64_t list) {
        ObjectRing r;
        r.index = m.rd<uint32_t>(list + 0x10);
        r.count = m.rd<uint32_t>(list + 0x18);
        r.base = m.rd<uint64_t>(list + 0x20);
        std::vector<GpuBlock> v;
        for (int k = 0; k < 4; k++) v.push_back(block(r.base + 0x90ull * k));
        blocks.push_back(std::move(v));
        r.blocks = blocks.back().data();
        return r;
    }

    void build(uint64_t C, uint64_t P, uint64_t F, uint64_t Z0, uint64_t X, uint64_t FB) {
        // the program table
        const uint64_t T = m.rd<uint64_t>(F + 0xf8), A = m.rd<uint64_t>(T + 0x18);
        table.count = m.rd<uint32_t>(T + 0x10);
        for (int i = 0; i < 5; i++) {
            const uint64_t prog = m.rd<uint64_t>(A + 8 * i), S = m.rd<uint64_t>(prog + 8), O = m.rd<uint64_t>(S + 0x30);
            for (int k = 0; k < 6; k++) options[i][k].stride = m.rd<uint16_t>(O + 0x28 * k + 0x20);
            const uint32_t vc = m.rd<uint32_t>(S + 0x18);
            const uint64_t vb = m.rd<uint64_t>(S + 0x20);
            for (uint32_t k = 0; k < (vc ? vc : 1); k++) variations[i].push_back({vb + 0x170ull * k, &sets[i]});
            defaults[i] = {m.rd<uint64_t>(S + 0x10), &sets[i]};
            sets[i] = {&defaults[i], vc, variations[i].data(), m.rd<uint32_t>(S + 0x28), options[i]};
            table_programs[i] = {prog, &sets[i]};
            table.programs.push_back(&table_programs[i]);
        }
        sys.programs = &table;
        sys.manager = m.rd<uint64_t>(F + 0x120);
        sys.flags_141 = m.rd<uint8_t>(F + 0x141);
        sys.flags = m.rd<uint16_t>(F + 0x2b0);
        // the context, the scene
        view.ubo_ctx = m.rd<uint64_t>(m.rd<uint64_t>(C + 0x2a0) + 0x488);
        const uint64_t s = m.rd<uint64_t>(C + 0x338);
        scn.address = s;
        scn.state = m.rd<uint32_t>(s + 8);
        for (int set = 0; set < 2; set++)
            for (int kind = 0; kind < 2; kind++) {
                const uint64_t u = s + 0x598 + 0x90 * set + 0x48 * kind;
                UnitRecord& r = scn.units[set][kind];
                r.flags = m.rd<uint8_t>(u + 8);
                r.count = m.rd<uint32_t>(u + 0x20);
                r.headers = {m.rd<uint32_t>(u + 0x1c), m.rd<uint32_t>(u + 0x28), m.rd<uint64_t>(u + 0x30), nullptr};
            }
        for (int k = 0; k < 2; k++) {
            scn.draw_lists[k].address = s + 0x6d0 + 0x40 * k;
            scn.draw_lists[k].ring = ring(s + 0x6d0 + 0x40 * k);
        }
        for (int g = 0; g < 6; g++) {
            const uint64_t gr = s + 0x878 + 0x130 * g;
            scn.grids[g].address = gr;
            scn.grids[g].loaded = m.rd<uint8_t>(gr + 8);
            if (g == 0 || g == 1 || g == 3) scn.grids[g].draw_list = ring(gr + 0x108);
        }
        ctx.address = C;
        ctx.flags = m.rd<uint32_t>(C + 0x138);
        ctx.view = &view;
        ctx.scene = &scn;
        ctx.mesh_objects = m.rd<uint64_t>(C + 0x340);
        ctx.special_mode = m.rd<uint32_t>(C + 0x2aa0);
        const uint64_t a = ctx.mesh_objects;
        for (int g : {0, 1, 3}) temps.groups[g] = ring(a + 0x70 + 0x28 * g);
        temps.turf = ring(a + 0x610);
        // the depth grid, the projection-shadow textures
        in.system = &sys;
        in.ctx = &ctx;
        in.depth.dbx = m.rd<uint64_t>(m.rd<uint64_t>(Z0 + 0x1b70) + 0x10);
        in.depth.slot = m.rd<uint8_t>(in.depth.dbx + 0x1d3);
        in.depth.shadow_textures = m.rd<uint64_t>(Z0 + 0x19c0);
        in.depth.shadow_texture_count = m.rd<uint32_t>(Z0 + 0x19b8);
        // the pipeline, the textures
        pipe.address = P;
        pipe.texture_f0 = m.rd<uint64_t>(P + 0xf0);
        pipe.env = m.rd<uint64_t>(P + 0x598);
        tex.flags = m.rd<uint8_t>(X + 0x30);
        tex.owner = m.rd<uint64_t>(X + 0x80);
        tex.fallback = m.rd<uint64_t>(FB + 0x18);
    }
};

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    setvbuf(stdout, nullptr, _IOLBF, 0);
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    auto rdf = [&](void* p, size_t n) { if (n && std::fread(p, n, 1, f) != 1) std::exit(2); };
    uint32_t n;
    rdf(&n, 4);
    uint32_t bad = 0, dispatches = 0, empty = 0;
    for (uint32_t ci = 0; ci < n; ci++) {
        uint64_t hdr[7];
        uint32_t size;
        rdf(hdr, sizeof hdr), rdf(&size, 4);
        std::vector<uint8_t> region(size);
        rdf(region.data(), size);
        uint32_t na;
        rdf(&na, 4);
        std::vector<uint32_t> aligns(na);
        rdf(aligns.data(), 4ull * na);
        uint32_t nl;
        rdf(&nl, 4);
        std::string engine(nl, '\0');
        rdf(engine.data(), nl);

        const uint64_t C = hdr[0], cmd = hdr[1], P = hdr[2];
        auto w = std::make_unique<World>();
        w->m.b = &region;
        w->build(C, P, hdr[3], hdr[4], hdr[5], hdr[6]);
        if (w->m.rd<uint64_t>(cmd + 0xd8) != kNvnCmd) return 2;
        Recorder rec;
        rec.aligns = aligns;
        rec.env_word = w->m.rd<uint32_t>(w->pipe.env + 0xc0);
        vegetation_mesh_placement(w->in, cmd, w->pipe, w->tex, w->temps, rec);
        rec.line("env %x", rec.env_word);
        for (size_t at = 0; (at = engine.find("disp ", at)) != std::string::npos; at++) dispatches++;
        if (engine.find("prog ") == std::string::npos) empty++;
        if (rec.log != engine || rec.next_align != aligns.size()) {
            if (bad < 5) {
                size_t k = 0;
                while (k < rec.log.size() && k < engine.size() && rec.log[k] == engine[k]) k++;
                const size_t ls = rec.log.rfind('\n', k ? k - 1 : 0);
                const size_t b0 = ls == std::string::npos ? 0 : ls + 1;
                std::printf("case %u: first difference at line starting\n  port:   %s\n  engine: %s\n", ci,
                            rec.log.substr(b0, rec.log.find('\n', b0) - b0).c_str(),
                            engine.substr(b0, engine.find('\n', b0) - b0).c_str());
            }
            bad++;
        }
    }
    std::printf("%u cases (%u dispatches, %u with no dispatch), %u differ\n", n, dispatches, empty, bad);
    return bad != 0;
}
