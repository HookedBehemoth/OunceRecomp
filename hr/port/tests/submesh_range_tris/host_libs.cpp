// The libs/ variant of submesh_range_tris: gsys::DrawMeshSubmeshRangeTris (libs/src/gsys/gsys_DrawList.cpp, the draw through
// nn::gfx::CommandBuffer::DrawIndexed and its NVN backend) against the engine's draw_mesh_submesh_range_tris 0x83607840 (emu.py): the draw's
// arguments and the triangles returned, exactly. libs takes the index buffer's address from its caller (the engine asks
// nvnBufferGetAddress for it, the log's first entry): the host passes the address the engine got.
// Build and run: LIBS=1 hr/port/tests/run.sh submesh_range_tris [seed]
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "gsys/gsys_DrawList.h"
#include "nn/gfx/gfx_CommandBuffer.h"

namespace {
FILE* g_in;
void rd(void* p, size_t n) {
    if (std::fread(p, n, 1, g_in) != 1) std::exit(2);
}

struct LogEntry {
    uint32_t kind;
    uint64_t a[8];
    bool operator==(const LogEntry&) const = default;
};
std::vector<LogEntry> g_log;

struct Case {
    uint32_t k;
    uint8_t table[16 * 8];
    uint32_t prim, fmt, baseVertex;
    int32_t first, count, instances, baseInstance;
    uint64_t address, nvnBuffer, nvnCmd;
    std::vector<LogEntry> log;
    uint32_t ret = 0;
};

bool ReadCase(Case& c) {
    rd(&c.k, 4); rd(c.table, sizeof c.table);
    rd(&c.prim, 4); rd(&c.fmt, 4); rd(&c.baseVertex, 4); rd(&c.first, 4); rd(&c.count, 4); rd(&c.instances, 4);
    rd(&c.baseInstance, 4); rd(&c.address, 8); rd(&c.nvnBuffer, 8); rd(&c.nvnCmd, 8);
    uint32_t nl;
    rd(&nl, 4);
    c.log.resize(nl);
    for (auto& e : c.log) { rd(&e.kind, 4); rd(e.a, 64); }
    rd(&c.ret, 4);
    return true;
}

void LogDraw(uint64_t cmd, uint32_t mode, uint32_t type, int32_t count, uint64_t address, int32_t baseVertex,
             int32_t baseInstance, int32_t instanceCount) {
    g_log.push_back({1, {cmd, mode, type, (uint32_t)count, address, (uint32_t)baseVertex, (uint32_t)baseInstance,
                         (uint32_t)instanceCount}});
}

struct LogBackend final : nn::gfx::CommandBufferBackend {
    void BindBlendState(void*, const nn::gfx::BlendTargetState*) override {}
    void BindChannelMaskState(void*, const void*) override {}
    void BindColorState(void*, const void*) override {}
    void SetBlendColor(void*, const f32[4]) override {}
    void BindDepthStencilState(void*, const void*) override {}
    void SetStencilValueMask(void*, u32, u32) override {}
    void SetStencilMask(void*, u32, u32) override {}
    void SetStencilRef(void*, u32, u32) override {}
    void SetDepthBounds(void*, bool, f32, f32) override {}
    void BindPolygonState(void*, const void*) override {}
    void SetPolygonOffsetClamp(void*, f32, f32, f32) override {}
    void BindMultisampleState(void*, const void*) override {}
    void SetSampleMask(void*, u32) override {}
    void SetDepthClamp(void*, bool) override {}
    void SetRasterizerDiscard(void*, bool) override {}
    void SetConservativeRasterEnable(void*, bool) override {}
    void BindProgram(void*, const void*, u32) override {}
    void BindVertexAttribState(void*, s32, const void*) override {}
    void BindVertexStreamState(void*, s32, const void*) override {}
    void BindVertexBuffer(void*, s32, u64, usize) override {}
    void BindUniformBuffer(void*, u32, s32, u64, usize) override {}
    void BindStorageBuffer(void*, u32, s32, u64, usize) override {}
    u64 GetTextureHandle(void*, u32, u32) override { return 0; }
    void BindTexture(void*, u32, s32, u64) override {}
    void DrawElementsInstanced(void* pCmd, u32 mode, u32 type, u64 address, s32 count, s32 baseVertex,
                               s32 instanceCount, s32 baseInstance) override {
        LogDraw(reinterpret_cast<uintptr_t>(pCmd), mode, type, count, address, baseVertex, baseInstance,
                instanceCount);
    }
};

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    g_in = std::fopen(argv[1], "rb");
    if (!g_in) return 2;
    uint32_t n = 0, bad = 0;
    rd(&n, 4);
    for (uint32_t ci = 0; ci < n; ci++) {
        Case c;
        ReadCase(c);
        g_log.clear();
        gsys::LodMesh mesh;
        mesh.pSubmeshes = reinterpret_cast<const gsys::MeshSubmesh*>(c.table);
        mesh.primitive = static_cast<nn::gfx::PrimitiveTopology>(c.prim);
        mesh.indexFormat = static_cast<nn::gfx::IndexFormat>(c.fmt);
        mesh.baseVertex = c.baseVertex;
        mesh.submeshCount = static_cast<u16>(c.k);
        LogBackend backend;
        nn::gfx::CommandBuffer cmd;
        cmd.SetBackend(&backend);
        cmd.SetNativeCommandBuffer(reinterpret_cast<void*>(static_cast<uintptr_t>(c.nvnCmd)));
        const s32 ret = gsys::DrawMeshSubmeshRangeTris(mesh, &cmd, c.first, c.count, c.instances, c.baseInstance,
                             nn::gfx::GpuAddress{c.address});
        // The engine's log: the address request, then the draw
        const bool shape = c.log.size() == 2 && c.log[0].kind == 0 && c.log[0].a[0] == c.nvnBuffer;
        const bool differ = !shape || g_log.size() != 1 || !(g_log[0] == c.log[1]) || (uint32_t)ret != c.ret;
        if (differ && bad++ < 10) std::printf("case %u differs (log %zu / %zu)\n", ci, g_log.size(), c.log.size());
    }
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
