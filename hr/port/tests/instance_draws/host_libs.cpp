// The libs/ variant of the instance_draws test: runs gsys::CallInstanceDrawByKey (libs/src/gsys/gsys_InstanceDraw.cpp,
// the 61 per-instance draws, keys 3..63) on the scenarios of the lines emu.py wrote (scen.py's grid, each line's key and
// id), with host objects that print the same event log as emu.py, and compares the lines. The host objects: the model's
// GetBlocksPerView (BPV, the case's value), the occlusion query's BeginInstanceGate (Gate), the command buffers' ops
// (Reset, Report, Enable, EnableCond, CallList) by their backend; the shape's LOD draw (the engine's shape_lod_draw
// 0x8359f530, a stub in emu.py) is libs' DrawShapeLod, read back from its indexed draw (an index buffer per LOD, one
// submesh) as ShapeLod(SH, JOB, lod, instances). The engine asks nvnBufferGetAddress for a block's report address
// (GetAddress in emu.py's log); libs reads the block's buffer word: those events are left out of the comparison.
// Build and run: LIBS=1 hr/port/tests/run.sh instance_draws
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>

#include "gsys/gsys_InstanceDraw.h"
#include "port/tests/libs_backend.h"

namespace {

gsys::QueryReportBlock gQ, gC, gO;
uint8_t gFlags[256];
gsys::JobLodDrawList gLists[3];
gsys::JobShapeResource gShape;
gsys::ShapeFshpDesc gFshp;
gsys::LodMesh gMeshes[3];
gsys::MeshSubmesh gSubmesh;
gsys::JobDrawContext gCtx;
uint32_t gPerView;
std::string gLog;
int gMarkJ, gMarkK;   // the command buffers' native handles (J: the job's, K: the context's job's)

const char* bname(const void* p) {
    if (!p) return "null";
    if (p == &gQ) return "Q";
    if (p == &gC) return "C";
    if (p == &gO) return "O";
    return "?";
}
const char* cname(const void* c) { return c == &gMarkJ ? "J" : c == &gMarkK ? "K" : "?"; }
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
    std::snprintf(b, sizeof b, "[c0=%s c8=%d u28=%x fl=%s]", bname(gCtx.pConditionalBlock), gCtx.conditionalIndex,
                  gQ.slotTotal, fl.c_str());
    return b;
}
void ev(const std::string& s) { gLog += " " + s; }

struct Backend final : libs_compare::NullBackend {
    void ResetCounter(void* p) override { ev(std::string("Reset(") + cname(p) + ",1)" + state()); }
    void ReportCounter(void* p, u64 a) override { ev(std::string("Report(") + cname(p) + ",1," + addr(a) + ")" + state()); }
    void SetRenderEnable(void* p, bool e) override {
        ev(std::string("Enable(") + cname(p) + "," + std::to_string(e ? 1 : 0) + ")" + state());
    }
    void SetRenderEnableConditional(void* p, u32 mode, u64 a) override {
        ev(std::string("EnableCond(") + cname(p) + "," + std::to_string(mode) + "," + addr(a) + ")" + state());
    }
    void CallCommands(void* p, const u64* pList) override {
        const auto* l = reinterpret_cast<const gsys::JobLodDrawList*>(reinterpret_cast<const char*>(pList) -
                                                                      offsetof(gsys::JobLodDrawList, commandList));
        char b[64];
        std::snprintf(b, sizeof b, "CallList(%s,1,L%d)", cname(p), (int)(l - gLists));
        ev(b + state());
    }
    void DrawElementsInstanced(void* p, u32, u32, u64 address, s32, s32, s32 instances, s32) override {
        // the LOD from its index buffer (LOD l at (l + 1) << 32)
        char b[128];
        std::snprintf(b, sizeof b, "ShapeLod(SH,%s,%d,%d)", p == &gMarkJ ? "JOB" : "?", (int)(address >> 32) - 1, instances);
        ev(b + state());
    }
};

struct Model final : gsys::JobDrawModel {
    u32 GetBlocksPerView() const override {
        ev("BPV(M)");
        return gPerView;
    }
};

struct OcclusionQuery final : gsys::JobOcclusionQuery {
    agl::JobHolder* pJob = nullptr;
    u32 BeginInstanceGate(agl::JobHolder* job, u8 view, u32 index) const override {
        char b[128];
        std::snprintf(b, sizeof b, "Gate(OQ,%s,%d,%u)", job == pJob ? "JOB" : "?", view, index);
        ev(b + state());
        return 0x5a5a;
    }
};

// the event log without the engine's nvnBufferGetAddress calls
std::string without_get_address(const std::string& s) {
    std::istringstream in(s);
    std::string w, out;
    while (in >> w)
        if (w.rfind("GetAddress(", 0) != 0) out += (out.empty() ? "" : " ") + w;
    return out;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    std::ifstream f(argv[1]);
    if (!f) return 2;
    Backend backend;
    nn::gfx::CommandBuffer cmdJ, cmdK;
    cmdJ.SetBackend(&backend), cmdJ.SetNativeCommandBuffer(&gMarkJ);
    cmdK.SetBackend(&backend), cmdK.SetNativeCommandBuffer(&gMarkK);
    agl::JobHolder job, job2;
    job.commandBuffer = cmdJ, job2.commandBuffer = cmdK;
    Model model;
    OcclusionQuery oq;
    oq.pJob = &job;
    std::string line;
    uint32_t n = 0, differ = 0;
    while (std::getline(f, line)) {
        const size_t bar = line.find(" | ");
        if (bar == std::string::npos) return 3;
        unsigned key;
        unsigned lod, view, per_view, fc, q, c, near;
        char c0[16];
        int c8;
        if (std::sscanf(line.c_str(), "%u lod%u v%u pv%x fc%u q%u c%u n%x %15[^/]/%d", &key, &lod, &view, &per_view, &fc,
                        &q, &c, &near, c0, &c8) != 10)
            return 3;
        constexpr unsigned kLodCount = 2, kShape = 2, kGateIndex = 7, kSlots = 5;
        std::memset(gFlags, 0, sizeof gFlags);
        for (int l = 0; l < 3; ++l) {
            gLists[l] = gsys::JobLodDrawList{};
            gLists[l].commandList = 0x1230 + l, gLists[l].triangleCount = 100 + l;
            gMeshes[l] = gsys::LodMesh{};
            gMeshes[l].pSubmeshes = &gSubmesh, gMeshes[l].submeshCount = 1;
            gMeshes[l].pIndexBuffer = reinterpret_cast<const void*>(uint64_t(l + 1) << 32);
        }
        gSubmesh = gsys::MeshSubmesh{};
        gFshp = gsys::ShapeFshpDesc{};
        gFshp.pLodMeshes = gMeshes, gFshp.lodCount = 3;
        gShape = gsys::JobShapeResource{};
        gShape.pFshp = &gFshp;
        gShape.pLodDrawLists = gLists;
        gShape.lodCount = (uint8_t)kLodCount;
        gShape.meshKind = gsys::JobMeshKind::kIndexed;
        gCtx = gsys::JobDrawContext{};
        gCtx.pJob = &job2;
        gCtx.viewSlot = (uint8_t)view;
        gCtx.unk4c = 0x77;
        gCtx.triangleCount = 1000;
        gCtx.pConditionalBlock = !std::strcmp(c0, "Q") ? &gQ : !std::strcmp(c0, "C") ? &gC : !std::strcmp(c0, "O") ? &gO : nullptr;
        gCtx.conditionalIndex = c8;
        struct { gsys::QueryReportBlock* b; uint16_t spr; uint8_t row; uint64_t base; } bl[] = {
            {&gQ, 3, 2, 0x1000000000}, {&gC, 5, 3, 0x2000000000}, {&gO, 7, 1, 0x3000000000}};
        for (auto& x : bl) {
            *x.b = gsys::QueryReportBlock{};
            x.b->slotsPerRow = x.spr, x.b->row = x.row, x.b->flagCount = fc, x.b->pSlotFlags = gFlags;
            x.b->slotTotal = 0x11, x.b->buffer = x.base;
        }
        gC.nearViews = (uint16_t)near;
        gPerView = per_view;
        gsys::JobShapeItem item{};
        item.pModel = &model;
        item.shapeIndex = (uint16_t)kShape;
        item.pShape = &gShape;
        item.pOcclusionQuery = &oq;
        gsys::InstanceDrawCall call{};
        call.index = kGateIndex;
        call.pConditionalBlock = c ? static_cast<gsys::InstanceConditionalBlock*>(&gC) : nullptr;
        call.pQueryBlock = q ? &gQ : nullptr;
        call.querySlotCount = kSlots;
        call.lod = (int32_t)lod;
        gLog.clear();
        gsys::CallInstanceDrawByKey(key, item, &job, gCtx, call);
        char end[512];
        std::snprintf(end, sizeof end, " END tris=%d %s", gCtx.triangleCount, state().c_str());
        const std::string got = without_get_address(gLog + end);
        const std::string want = without_get_address(line.substr(bar + 3));
        ++n;
        if (got != want) {
            if (differ < 5) std::printf("case %s\n  engine %s\n  libs   %s\n", line.substr(0, bar).c_str(), want.c_str(), got.c_str());
            ++differ;
        }
    }
    std::printf("%u cases, %u differ\n", n, differ);
    return differ ? 1 : 0;
}
