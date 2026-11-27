// The port's side of the differential test: reads scen.txt (scen.py), runs instance_draw_call for each line with
// hooks that print the same event log as emu.py.
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <string>

#include "port/render/instance_draws.h"

using namespace hr::port::render;

namespace {
InstanceConditionalBlock gQ, gC, gO;
uint8_t gFlags[256];
LodDrawList gLists[3];
InstancedShapeResource gShape;
DrawModel gModel;
int gOq;
JobHolder gJob, gJob2;
InstanceDrawContext gCtx;
uint32_t gPerView;
std::string gLog;
constexpr uint64_t kCmdJ = 0x4a, kCmdK = 0x4b;

const char* bname(const void* p) {
    if (!p) return "null";
    if (p == &gQ) return "Q";
    if (p == &gC) return "C";
    if (p == &gO) return "O";
    return "?";
}
const char* cname(uint64_t c) { return c == kCmdJ ? "J" : c == kCmdK ? "K" : "?"; }
std::string addr(uint64_t v) {
    char b[64];
    const char* n = v >= 0x3000000000 ? "O" : v >= 0x2000000000 ? "C" : "Q";
    std::snprintf(b, sizeof b, "%s+%llx", n, (unsigned long long)(v & 0xfffffffffull));
    return b;
}
std::string state() {
    std::string fl;
    for (int i = 0; i < 256; ++i)
        if (gFlags[i]) fl += (fl.empty() ? "" : ",") + std::to_string(i);
    char b[256];
    std::snprintf(b, sizeof b, "[c0=%s c8=%d u28=%x fl=%s]", bname(gCtx.conditional_block), gCtx.conditional_index,
                  gQ.unk_28, fl.c_str());
    return b;
}
void ev(const std::string& s) { gLog += " " + s; }
}  // namespace

namespace hr::port::render {
uint32_t model_blocks_per_view(const DrawModel* m) {
    ev(std::string("BPV(") + (m == &gModel ? "M" : "?") + ")");
    return gPerView;
}
uint32_t occl_gating_a(const void* q, const JobHolder* job, uint8_t view, uint32_t index) {
    char b[128];
    std::snprintf(b, sizeof b, "Gate(%s,%s,%d,%u)", q == &gOq ? "OQ" : "?", job == &gJob ? "JOB" : "?", view, index);
    ev(b + state());
    return 0x5a5a;
}
void shape_lod_draw(const ShapeResource& s, const JobHolder* job, int32_t lod, int32_t n) {
    char b[128];
    std::snprintf(b, sizeof b, "ShapeLod(%s,%s,%d,%d)", &s == &gShape ? "SH" : "?", job == &gJob ? "JOB" : "?", lod, n);
    ev(b + state());
}
void command_call_list(uint64_t cmd, const uint64_t* list) {
    const auto* l = reinterpret_cast<const LodDrawList*>(reinterpret_cast<const char*>(list) -
                                                         offsetof(LodDrawList, command_list));
    char b[128];
    std::snprintf(b, sizeof b, "CallList(%s,1,L%d)", cname(cmd), (int)(l - gLists));
    ev(b + state());
}
void command_reset_counter(uint64_t cmd) { ev(std::string("Reset(") + cname(cmd) + ",1)" + state()); }
void command_report_counter(uint64_t cmd, uint64_t a) {
    ev(std::string("Report(") + cname(cmd) + ",1," + addr(a) + ")" + state());
}
void command_set_render_enable(uint64_t cmd, uint32_t e) {
    ev(std::string("Enable(") + cname(cmd) + "," + std::to_string(e) + ")" + state());
}
void command_set_render_enable_conditional(uint64_t cmd, uint32_t mode, uint64_t a) {
    ev(std::string("EnableCond(") + cname(cmd) + "," + std::to_string(mode) + "," + addr(a) + ")" + state());
}
uint64_t block_buffer_gpu_address(const uint64_t* buffer) {
    const QueryReportBlock* b = buffer == &gQ.buffer ? &gQ : buffer == &gC.buffer ? &gC : &gO;
    ev(std::string("GetAddress(") + bname(b) + ")");
    return b == &gQ ? 0x1000000000 : b == &gC ? 0x2000000000 : 0x3000000000;
}
QueryReportBlock* query_report_block_from_handle(uint64_t h) { return h == 1 ? &gQ : nullptr; }
const InstanceConditionalBlock* instance_conditional_block_from_handle(uint64_t h) { return h == 2 ? &gC : nullptr; }
void instance_lod_list_draw(const ShapeItem&, const JobHolder*, InstanceDrawContext&, int32_t) { ev("LODLIST?"); }
}  // namespace hr::port::render

int main() {
    unsigned key, lod, lod_count, view, per_view, fc, shape, q, c, near, gidx, slots;
    int c8;
    char c0[16], id[256];
    while (std::scanf("%u %u %u %u %u %u %u %u %u %u %u %u %15s %d %255s", &key, &lod, &lod_count, &view, &per_view,
                      &fc, &shape, &q, &c, &near, &gidx, &slots, c0, &c8, id) == 15) {
        std::memset(gFlags, 0, sizeof gFlags);
        for (int l = 0; l < 3; ++l) gLists[l] = LodDrawList{}, gLists[l].command_list = 0x1230 + l,
                                    gLists[l].triangle_count = 100 + l;
        gShape = InstancedShapeResource{};
        gShape.lod_draw_lists = gLists;
        gShape.lod_count = (uint8_t)lod_count;
        gJob.command_buffer = kCmdJ;
        gJob2.command_buffer = kCmdK;
        gCtx = InstanceDrawContext{};
        gCtx.job = &gJob2;
        gCtx.view_slot = (uint8_t)view;
        gCtx.unk_4c = 0x77;
        gCtx.triangle_count = 1000;
        gCtx.conditional_block = !std::strcmp(c0, "Q") ? &gQ : !std::strcmp(c0, "C") ? &gC
                                 : !std::strcmp(c0, "O") ? &gO : nullptr;
        gCtx.conditional_index = c8;
        struct { InstanceConditionalBlock* b; uint16_t spr; uint8_t row; } bl[] = {{&gQ, 3, 2}, {&gC, 5, 3}, {&gO, 7, 1}};
        for (auto& x : bl) {
            *x.b = InstanceConditionalBlock{};
            x.b->slots_per_row = x.spr;
            x.b->row = x.row;
            x.b->flag_count = fc;
            x.b->slot_flags = gFlags;
            x.b->unk_28 = 0x11;
        }
        gC.near_views = (uint16_t)near;
        gPerView = per_view;
        ShapeItem item{};
        item.model = &gModel;
        item.shape_index = (uint16_t)shape;
        item.shape = &gShape;
        item.occlusion_query = &gOq;
        InstanceDrawCall call{};
        call.index = gidx;
        call.conditional_block = c ? 2 : 0;
        call.query_block = q ? 1 : 0;
        call.query_slot_count = slots;
        call.lod = (int32_t)lod;
        gLog.clear();
        instance_draw_call(kInstanceDrawFunctions[key], &item, &gJob, &gCtx, call);
        for (char* p = id; *p; ++p)
            if (*p == '_') *p = ' ';
        std::printf("%u %s |%s END tris=%d %s\n", key, id, gLog.c_str(), gCtx.triangle_count, state().c_str());
    }
}
