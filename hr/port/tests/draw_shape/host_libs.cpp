// The libs/ test of the delegate-drawn shapes: gsys::DrawShapeByItem (gsys_JobRecord.cpp), gsys::FoliageMeshDrawer::
// DrawShape (gsys_FoliageMeshDrawer.cpp) and tera::ShapeDrawer::DrawShape (tera_ShapeDrawer.cpp) against emu.py's runs
// of draw_shape 0x8008f8e0. The shape resource, the globals, the scenes and the views are used in place in the mapped
// data region; the item, context, delegate and drawers are host objects. The call log and the context's geometry mode
// and flags are compared exactly.
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <vector>

#include "gsys/gsys_Foliage.h"
#include "gsys/gsys_JobRecord.h"
#include "nvn/nvn_StateInert.h"
#include "port/tests/libs_backend.h"
#include "tera/tera_ShapeDrawer.h"

namespace {
constexpr uint64_t kData = 0x10000000, kSize = 0x80000, kStubs = 0x30000000;
constexpr uint64_t kInvA = kStubs + 0x20, kOther = kStubs + 0x30, kG20 = kStubs + 0x50;
constexpr uint64_t kFnA = 0x83ac90d0, kInvB = 0x82c015e0, kFnB = 0x82c01120;
template <class T> T g(uint64_t a) { T v; std::memcpy(&v, reinterpret_cast<const void*>(a), sizeof v); return v; }
uint64_t q(uint64_t a) { return g<uint64_t>(a); }
uint64_t A(const void* p) { return reinterpret_cast<uint64_t>(p); }
struct Entry {
    uint32_t id;
    std::vector<uint64_t> v;
    uint64_t ret;
};
const std::vector<Entry>* g_want;
std::vector<Entry> g_got;
uint64_t push(uint32_t id, std::vector<uint64_t> v) {
    const size_t i = g_got.size();
    g_got.push_back({id, std::move(v), 0});
    return i < g_want->size() ? (*g_want)[i].ret : 0;
}
uint64_t g_si, g_ctx, g_cmd, g_F, g_G;
gsys::JobDrawContext* g_host_ctx;
std::vector<uint64_t> rec(std::vector<uint64_t> head, const gsys::ShapeDrawRecord& r) {
    head.push_back(r.pContext == g_host_ctx ? g_ctx : 0);
    head.push_back(g_si), head.push_back(A(r.pSlot)), head.push_back(r.lod | (uint64_t)r.drawFlags << 32);
    return head;
}
struct Backend final : libs_compare::NullBackend {
    void SetGeometryMode(void*, u8 mode) override { push(2, {g_cmd, mode}); }
};
struct Item final : gsys::JobShapeItem {
    uint32_t BindMaterial(gsys::JobDrawContext* c) const override { return (uint32_t)push(1, {c == g_host_ctx ? g_ctx : 0, g_si, 0}); }
};
const gsys::ShapeDrawRecord* g_rec;
struct Foliage final : gsys::FoliageMeshDrawer {
    uint64_t self = 0;
    bool own_gate = false;
    bool IsDrawable() const override { return own_gate ? (push(5, {self}) & 1) != 0 : gsys::FoliageMeshDrawer::IsDrawable(); }
    void Draw(const gsys::MeshDrawRecord&, u32 view) const override { push(7, rec({self, view}, *g_rec)); }
    void OnShape(const gsys::ShapeDrawRecord& r) {
        agl::DrawContext c;
        c.viewSlot = r.pContext->viewSlot;
        gsys::MeshDrawRecord m;
        m.pContext = &c, m.pItem = r.pItem;
        g_rec = &r;
        DrawShape(m, r.pItem->pShape);
    }
};
struct Tera final : tera::ShapeDrawer {
    uint64_t self = 0;
    void Draw(s32 view, const gsys::ShapeDrawRecord& r) override { push(6, rec({self, (uint32_t)view}, r)); }
};
struct Member {
    uint64_t fn = 0, self = 0;
    void OnShape(const gsys::ShapeDrawRecord& r) { push(4, rec({fn, self}, r)); }
};
struct Invoke final : gsys::ShapeDrawFunction {
    uint64_t d8 = 0;
    void invoke(const gsys::ShapeDrawRecord& r) override { push(3, rec({kOther, d8}, r)); }
    gsys::ShapeDrawFunction* clone(sead::Heap*) const override { return nullptr; }
    bool isNoDummy() const override { return true; }
};
template <class T> bool rd(FILE* f, T& v) { return std::fread(&v, sizeof v, 1, f) == 1; }
}  // namespace

void* operator new(std::size_t size, sead::Heap*, s32) { return ::operator new(size); }
const gsys::FoliageSystem& gsys::GetFoliageSystem() { return *reinterpret_cast<const FoliageSystem*>(g_F); }
const tera::DrawGlobals* tera::DrawGlobals::GetInstance() { return reinterpret_cast<const DrawGlobals*>(g_G); }

int main(int argc, char** argv) {
    FILE* f = argc > 1 ? std::fopen(argv[1], "rb") : nullptr;
    uint32_t n = 0, differ = 0;
    if (!f || !rd(f, n)) return 2;
    if (mmap(reinterpret_cast<void*>(kData), kSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) == MAP_FAILED) return 2;
    Backend backend;
    for (uint32_t c = 0; c < n; c++) {
        std::memset(reinterpret_cast<void*>(kData), 0, kSize);
        std::map<uint64_t, uint64_t> image;
        uint32_t nc, nl, nr;
        if (!rd(f, nc)) return 2;
        while (nc--) {
            uint64_t a;
            uint32_t l;
            if (!rd(f, a) || !rd(f, l)) return 2;
            std::vector<uint8_t> b(l);
            if (l && std::fread(b.data(), l, 1, f) != 1) return 2;
            if (a >= kData && a < kData + kSize) std::memcpy(reinterpret_cast<void*>(a), b.data(), l);
            else if (l == 8) std::memcpy(&image[a], b.data(), 8);
        }
        uint64_t top, p[5];
        if (!rd(f, top) || !rd(f, p) || !rd(f, nl)) return 2;
        std::vector<Entry> want(nl);
        for (Entry& e : want) {
            uint32_t k;
            if (!rd(f, e.id) || !rd(f, k)) return 2;
            e.v.resize(k);
            for (uint64_t& v : e.v)
                if (!rd(f, v)) return 2;
            if (!rd(f, e.ret)) return 2;
        }
        g_si = p[0], g_ctx = p[1], g_cmd = p[2], g_F = image[0x84e42540], g_G = image[0x84eb0cf8];
        agl::JobHolder job;
        int mark;
        job.commandBuffer.SetBackend(&backend), job.commandBuffer.SetNativeCommandBuffer(&mark);
        gsys::JobDrawContext ctx;
        g_host_ctx = &ctx;
        ctx.pJob = &job, ctx.viewSlot = g<uint8_t>(g_ctx + 0x38), ctx.passByte = g<uint8_t>(g_ctx + 0x39);
        ctx.geometryMode = g<uint8_t>(g_ctx + 0x3b), ctx.flags = g<uint32_t>(g_ctx + 0x5c), ctx.slotOverride = g<uint8_t>(g_ctx + 0x62);
        Item item;
        item.pShape = reinterpret_cast<const gsys::JobShapeResource*>(q(g_si + 0x68));
        std::memcpy(item.passSlot, reinterpret_cast<const void*>(g_si + 0x2c), sizeof item.passSlot);
        // (the delegate the engine object stands for)
        const uint64_t D = q(g_si + 0x88), inv = q(q(D + 8)), obj = q(D + 0x10), adj = q(D + 0x20);
        uint64_t fn = q(D + 0x18);
        const uint64_t self = obj + (adj >> 1);
        const bool bound = obj != 0 && (fn != 0 || (adj & 1));
        if (bound && (adj & 1)) fn = q(q(self) + fn);
        Foliage foliage;
        Tera tera;
        Member member;
        Invoke other;
        member.fn = fn, member.self = foliage.self = tera.self = self, other.d8 = D + 8;
        if (bound) {
            foliage.own_gate = q(q(self) + 0x20) == kG20;
            foliage.flags = g<uint8_t>(self + 0xc);
            foliage.pCullContext = reinterpret_cast<gsys::FoliageCullContext*>(q(self + 0x18));
            foliage.pSettings = reinterpret_cast<const gsys::FoliageMeshDrawSettings*>(q(self + 0x20));
            tera.scene = reinterpret_cast<tera::Scene*>(q(self + 0x18));
        }
        sead::Delegate1<Foliage, const gsys::ShapeDrawRecord&> dFoliage(bound ? &foliage : nullptr, &Foliage::OnShape);
        sead::Delegate1<tera::ShapeDrawer, const gsys::ShapeDrawRecord&> dTera(bound ? &tera : nullptr, &tera::ShapeDrawer::DrawShape);
        sead::Delegate1<Member, const gsys::ShapeDrawRecord&> dMember(bound ? &member : nullptr, &Member::OnShape);
        if (inv != kInvA && inv != kInvB) item.pDrawFunction = &other;
        else if (inv == kInvA && fn == kFnA) item.pDrawFunction = &dTera;
        else if (inv == kInvB && fn == kFnB) item.pDrawFunction = &dFoliage;
        else item.pDrawFunction = &dMember;
        g_want = &want, g_got.clear();
        gsys::DrawShapeByItem(item, ctx, (uint32_t)p[3], (uint32_t)p[4]);
        uint8_t mode = g<uint8_t>(g_ctx + 0x3b);
        uint32_t flags = g<uint32_t>(g_ctx + 0x5c);
        if (!rd(f, nr)) return 2;
        bool ok = true;
        while (nr--) {
            uint64_t a;
            uint32_t l;
            if (!rd(f, a) || !rd(f, l)) return 2;
            for (uint32_t k = 0; k < l; k++) {
                uint8_t b;
                if (!rd(f, b)) return 2;
                const uint64_t o = a + k - g_ctx;
                if (o == 0x3b) mode = b;
                else if (o >= 0x5c && o < 0x60) flags = (flags & ~(0xffu << 8 * (o - 0x5c))) | (uint32_t)b << 8 * (o - 0x5c);
                else ok = false;
            }
        }
        ok = ok && mode == ctx.geometryMode && flags == ctx.flags && g_got.size() == want.size();
        for (size_t i = 0; ok && i < want.size(); i++) ok = g_got[i].id == want[i].id && g_got[i].v == want[i].v;
        if (!ok && differ++ < 5) {
            std::printf("case %u: log %zu/%zu mode %u/%u flags %x/%x\n", c, g_got.size(), want.size(), ctx.geometryMode, mode, ctx.flags, flags);
            for (size_t i = 0; i < g_got.size() || i < want.size(); i++)
                for (const auto* l : {&want, &g_got})
                    if (i < l->size()) {
                        std::printf("  %u:", (*l)[i].id);
                        for (uint64_t v : (*l)[i].v) std::printf(" %llx", (unsigned long long)v);
                        std::printf("\n");
                    }
        }
    }
    std::printf("%u cases, %u differ\n", n, differ);
    return differ ? 1 : 0;
}
