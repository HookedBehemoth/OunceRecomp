// hr/port/draw/submesh_range_tris.cpp's draw_mesh_submesh_range_tris against the engine's 0x83607840 (emu.py): the index
// buffer address request and the draw's arguments (the log) and the triangles returned, exactly.
// Build and run: hr/port/tests/run.sh submesh_range_tris [seed]
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "port/draw/submesh_range_tris.h"
#include "port/render/job_record.h"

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

uint64_t g_address;

}  // namespace

namespace hr::port::render {
void index_buffer_address(const void* buffer, uint64_t out[2]) {
    uint64_t nvn;
    std::memcpy(&nvn, static_cast<const uint8_t*>(buffer) + 8, 8);
    g_log.push_back({0, {nvn, 0, 0, 0, 0, 0, 0, 0}});
    out[0] = g_address;
    out[1] = 0;
}
void nvn_command_buffer_draw_elements_instanced(uint64_t cmd, uint32_t mode, uint32_t type, int32_t count,
                                                uint64_t index_address, int32_t base_vertex, int32_t base_instance,
                                                int32_t instance_count) {
    LogDraw(cmd, mode, type, count, index_address, base_vertex, base_instance, instance_count);
}
}  // namespace hr::port::render

namespace {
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
        g_address = c.address;
        struct { uint64_t reserved; uint64_t nvn; } wrapper = {0, c.nvnBuffer};
        hr::port::draw::LodMesh mesh;
        mesh.submeshes = reinterpret_cast<const hr::port::draw::Submesh*>(c.table);
        mesh.index_buffer = &wrapper;
        mesh.primitive = c.prim;
        mesh.index_format = c.fmt;
        mesh.base_vertex = c.baseVertex;
        mesh.submesh_count = (uint16_t)c.k;
        const int32_t ret = hr::port::draw::draw_mesh_submesh_range_tris(mesh, c.nvnCmd, c.first, c.count, c.instances, c.baseInstance);
        const bool differ = g_log != c.log || (uint32_t)ret != c.ret;
        if (differ && bad++ < 10) std::printf("case %u differs (log %zu / %zu)\n", ci, g_log.size(), c.log.size());
    }
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
