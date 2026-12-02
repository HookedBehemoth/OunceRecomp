// The libs/ variant of the record_loop_plain test: gsys::RunPlainRecordLoop (libs/src/gsys/gsys_JobRecord.cpp) with its
// state group and class binds against emu.py's runs of render_job_record's clone for job mask 0. The call log (the NVN
// state calls in order with their values, the observer, the drawers, the material bind) and every context field the
// libs types hold are compared exactly.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "gsys/gsys_JobRecord.h"
#include "nvn/nvn_State.h"
#include "port/tests/libs_backend.h"

namespace {
struct Entry {
    uint32_t id;
    uint64_t v[4];
    bool operator==(const Entry& o) const { return id == o.id && !std::memcmp(v, o.v, sizeof v); }
};
std::vector<Entry> g_log;
void L(uint32_t id, uint64_t a = 0, uint64_t b = 0, uint64_t c = 0, uint64_t d = 0) { g_log.push_back({id, {a, b, c, d}}); }
uint32_t bits(f32 f) { uint32_t u; std::memcpy(&u, &f, 4); return u; }
}  // namespace

namespace nvn {
void BlendState::SetDefaults() { L(1); }
void BlendState::SetBlendTarget(s32 t) { L(2, (u32)t); }
void BlendState::SetBlendFunc(BlendFunc a, BlendFunc b, BlendFunc c, BlendFunc d) { L(3, (u32)a, (u32)b, (u32)c, (u32)d); }
void BlendState::SetBlendEquation(BlendEquation a, BlendEquation b) { L(4, (u32)a, (u32)b); }
void ColorState::SetDefaults() { L(5); }
void ColorState::SetBlendEnable(s32 t, bool e) { L(6, (u32)t, e); }
void ColorState::SetLogicOp(LogicOp op) { L(7, (u32)op); }
void ChannelMaskState::SetChannelMask(s32 t, bool r, bool g, bool b, bool a) { L(10, (u32)t, r | g << 8 | b << 16 | (u32)a << 24); }
void DepthStencilState::SetDepthTestEnable(bool e) { L(12, e); }
void DepthStencilState::SetDepthWriteEnable(bool e) { L(13, e); }
void DepthStencilState::SetDepthFunc(DepthFunc f) { L(14, (u32)f); }
void DepthStencilState::SetStencilTestEnable(bool e) { L(16, e); }
void DepthStencilState::SetStencilFunc(Face f, StencilFunc s) { L(17, (u32)f, (u32)s); }
void DepthStencilState::SetStencilOp(Face f, StencilOp a, StencilOp b, StencilOp c) { L(18, (u32)f, (u32)a, (u32)b, (u32)c); }
void PolygonState::SetCullFace(Face f) { L(25, (u32)f); }
void PolygonState::SetFrontFace(FrontFace f) { L(26, (u32)f); }
void PolygonState::SetPolygonMode(PolygonMode m) { L(27, (u32)m); }
void PolygonState::SetPolygonOffsetEnables(u32 e) { L(28, e); }
void CommandBuffer::BindBlendState(const BlendState*) { L(8); }
void CommandBuffer::BindColorState(const ColorState*) { L(9); }
void CommandBuffer::SetBlendColor(const f32 c[4]) { L(15, bits(c[0]), bits(c[1]), bits(c[2]), bits(c[3])); }
void CommandBuffer::BindChannelMaskState(const ChannelMaskState*) { L(11); }
void CommandBuffer::BindDepthStencilState(const DepthStencilState*) { L(19); }
void CommandBuffer::SetStencilValueMask(Face f, u32 m) { L(20, (u32)f, m); }
void CommandBuffer::SetStencilMask(Face f, u32 m) { L(21, (u32)f, m); }
void CommandBuffer::SetStencilRef(Face f, u32 r) { L(22, (u32)f, r); }
void CommandBuffer::BindPolygonState(const PolygonState*) { L(29); }
void CommandBuffer::SetPolygonOffsetClamp(f32 a, f32 b, f32 c) { L(24, bits(a), bits(b), bits(c)); }
void CommandBuffer::SetDepthClamp(bool e) { L(30, e); }
}  // namespace nvn

namespace {
struct Backend final : libs_compare::NullBackend {
    void SetRenderEnable(void*, bool e) override { L(31, e); }
    void SetGeometryMode(void*, u8 mode) override { L(32, mode); }
};
struct Model final : gsys::JobDrawModel {
    uint32_t index = 0, own = 0;
    u32 GetBlocksPerView() const override { return own ? L(43, index), 0u : 0u; }
};
struct Item final : gsys::JobShapeItem {
    uint32_t index = 0, own = 0;
    void Draw(gsys::JobDrawContext& ctx, u32 lod, u32 flags) const override {
        if (own) L(44, index, lod, flags);
        else gsys::JobShapeItem::Draw(ctx, lod, flags);
    }
    u32 BindMaterial(gsys::JobDrawContext*) const override { return L(45, index), 0u; }
};
struct Listener final : gsys::JobObserverListener {
    void Invoke(const gsys::JobObserverEvent& e) const override { L(42, (u32)e.passKind); }
};
struct Observer final : gsys::JobPassObserver {
    uint32_t kinds = 0;   // enabled 0 none, 1 always, 2 its own (the bit at 2); notify (bit 3) 0 its own
    bool IsEnabled() const override {
        if ((kinds & 3) != 2) return (kinds & 3) == 1;
        L(40);
        return (kinds & 4) != 0;
    }
    void Notify(const gsys::JobObserverEvent& e) const override {
        if (kinds & 8) gsys::JobPassObserver::Notify(e);
        else L(41, (u32)e.passKind);
    }
};
template <class T> bool get(FILE* f, T& v) { return std::fread(&v, sizeof v, 1, f) == 1; }
/// A field of the raw context
template <class T> void fld(uint8_t* raw, bool store, size_t o, T& v) {
    if (store) std::memcpy(raw + o, &v, sizeof v);
    else std::memcpy(&v, raw + o, sizeof v);
}
void context(uint8_t* raw, bool store, gsys::JobDrawContext& c, gsys::JobStateBindContext& s) {
    auto f = [&](size_t o, auto& v) { fld(raw, store, o, v); };
    f(0x00, c.passWord), f(0x39, c.passByte), f(0x3b, c.geometryMode), f(0x50, c.triangleCount), f(0x5a, c.stateClass), f(0x5b, c.stateGroup);
    f(0x5c, c.flags), f(0x61, c.unk61), f(0x68, c.stateClassMask);
    f(0x3a, s.unk3a), f(0x58, s.polygonOffsetMode), f(0x59, s.groupBits), f(0x60, s.unk60), f(0x64, s.cascade), f(0x70, s.channelMask);
    f(0x78, s.unk78), f(0x88, s.unk88), f(0x98, s.unk98), f(0x9c, s.passKind), f(0xa0, s.blendColorSource), f(0xb2, s.unkB2);
    f(0xc0, s.renderDisabled), f(0xc8, s.unkC8), f(0xd0, s.unkD0), f(0xd8, s.unkD8), f(0xf0, s.depthTest), f(0xf1, s.depthWrite);
    f(0xf2, s.unkF2), f(0xf3, s.stencilTest), f(0xf4, s.blendTargets), f(0xf8, s.blendColor), f(0x10c, s.boundChannelMask);
    f(0x110, s.stencilRef), f(0x114, s.stencilValueMask), f(0x118, s.blend), f(0x148, s.offsetFactor), f(0x14c, s.offsetUnits);
    f(0x150, s.offsetClamp), f(0x154, s.depthFunc), f(0x155, s.cullFace), f(0x156, s.unk156), f(0x157, s.stencilFail);
    f(0x158, s.stencilDepthFail), f(0x159, s.stencilDepthPass), f(0x15a, s.stencilFunc), f(0x15b, s.polygonMode);
    f(0x15c, s.polygonModeLast), f(0x15d, s.polygonOffsetEnables), f(0x15e, s.depthClamp);
}
}  // namespace

int main(int argc, char** argv) {
    FILE* f = argc > 1 ? std::fopen(argv[1], "rb") : nullptr;
    uint32_t n = 0, differ = 0;
    if (!f || !get(f, n)) return 2;
    Backend backend;
    int mark = 0;
    for (uint32_t c = 0; c < n; c++) {
        uint8_t raw[0x180], after[0x180];
        uint32_t h[4], it[3][4], rc[8][3], nl;
        float off[16][2];
        if (!get(f, raw) || !get(f, h) || !get(f, it) || !get(f, rc) || !get(f, off) || !get(f, nl)) return 2;
        std::vector<Entry> want(nl);
        for (Entry& e : want)
            if (!get(f, e.id) || !get(f, e.v)) return 2;
        if (!get(f, after)) return 2;
        gsys::JobDrawContext ctx;
        gsys::JobStateBindContext sb;
        context(raw, false, ctx, sb);
        agl::JobHolder job;
        job.commandBuffer.SetBackend(&backend), job.commandBuffer.SetNativeCommandBuffer(&mark);
        gsys::JobRenderPass pass;
        ctx.pJob = &job, ctx.pPass = &pass;
        Model models[3];
        Item items[3];
        gsys::JobShapeResource shapes[3];
        for (uint32_t i = 0; i < 3; i++) {
            models[i].index = items[i].index = i, items[i].own = it[i][0], models[i].own = it[i][1];
            items[i].lodLimitBits = (uint16_t)it[i][2], shapes[i].geometryMode = (uint8_t)it[i][3];
            items[i].pModel = &models[i], items[i].pShape = &shapes[i];
        }
        gsys::JobQueueRecord recs[8];
        const gsys::JobQueueRecord* rp[8];
        for (int k = 0; k < 8; k++) recs[k].passMask = rc[k][0], recs[k].state = (uint16_t)rc[k][1], recs[k].pItem = &items[rc[k][2]], rp[k] = &recs[k];
        gsys::JobPolygonOffset offsets[16];
        static_assert(sizeof offsets == sizeof off);
        std::memcpy(offsets, off, sizeof off);
        Listener listener;
        Observer observer;
        observer.kinds = h[3];
        const uint32_t member = h[3] >> 4;
        if (member == 1 || member == 2) observer.pListener = &listener;
        gsys::JobPassBindState bind;
        bind.pPolygonOffsets = offsets, bind.pObserver = &observer;
        g_log.clear();
        gsys::RunPlainRecordLoop(ctx, sb, bind, rp, (int32_t)h[0], h[1], h[2]);
        context(raw, true, ctx, sb);
        const bool log_ok = g_log == want, ctx_ok = !std::memcmp(raw, after, sizeof raw);
        if ((!log_ok || !ctx_ok) && differ++ < 6) {
            size_t k = 0;
            while (k < g_log.size() && k < want.size() && g_log[k] == want[k]) k++;
            std::printf("case %u: log %zu/%zu first %zu", c, g_log.size(), want.size(), k);
            if (k < want.size()) std::printf(" want %u %llx %llx", want[k].id, (unsigned long long)want[k].v[0], (unsigned long long)want[k].v[1]);
            if (k < g_log.size()) std::printf(" got %u %llx %llx", g_log[k].id, (unsigned long long)g_log[k].v[0], (unsigned long long)g_log[k].v[1]);
            for (size_t o = 0; o < sizeof raw; o++)
                if (raw[o] != after[o]) std::printf(" +%zx %02x/%02x", o, raw[o], after[o]);
            std::printf("\n");
        }
    }
    std::printf("record_loop_plain: %u cases, %u differ\n", n, differ);
    return differ ? 1 : 0;
}
