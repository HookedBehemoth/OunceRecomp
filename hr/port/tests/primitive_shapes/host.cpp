// The host side of tests/primitive_shapes: reads emu.py's output (the engine's builders' bytes, descriptors and NVN
// vertex-state calls) and compares render/primitive_shapes.h's port with it, every byte and word bitwise.
// Usage: host <cases.bin>
#include <bit>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

#include "port/math/sincosf.h"
#include "port/render/primitive_shapes.h"

using namespace hr::port::render;

namespace {
FILE* g_f;
uint32_t g_items = 0, g_differ = 0;
void get(void* p, size_t n) {
    if (std::fread(p, 1, n, g_f) != n) throw std::runtime_error("short read");
}
uint32_t u32() {
    uint32_t v;
    get(&v, 4);
    return v;
}
std::vector<uint8_t> bytes(size_t n) {
    std::vector<uint8_t> b(n);
    if (n) get(b.data(), n);
    return b;
}
void check(bool same, const std::string& what) {
    g_items++;
    if (!same && g_differ++ < 20) std::printf("differs: %s\n", what.c_str());
}
void cmp_bytes(const std::vector<uint8_t>& want, const std::vector<uint8_t>& got, const std::string& what) {
    if (want.size() != got.size()) return check(false, what + " length");
    for (size_t i = 0; i < want.size(); i++)
        if (want[i] != got[i]) {
            char m[96];
            std::snprintf(m, sizeof m, " byte 0x%zx: engine %02x port %02x", i, want[i], got[i]);
            return check(false, what + m);
        }
    check(true, what);
}

void vertex_buffer(const PrimitiveVertexBuffer& p, const char* name) {
    const uint32_t stride = u32(), count = u32(), size = u32();
    check(stride == p.stride && count == p.count && size == p.size, std::string(name) + " stride / count / size");
    const std::vector<uint8_t> el = bytes(0xc0);
    for (int i = 0; i < 16; i++) {
        // +0xa..+0xb of an element: never written (f_80c4bdc0 writes +0 q, +8 h; the builders +0 q / +8 h)
        uint32_t f, o;
        std::memcpy(&f, &el[12 * i], 4), std::memcpy(&o, &el[12 * i + 4], 4);
        const PrimitiveVertexElement e{f, o, el[12 * i + 8], el[12 * i + 9]};
        check(e == p.elements[i], std::string(name) + " element " + std::to_string(i));
    }
    cmp_bytes(bytes(u32()), p.bytes, std::string(name) + " vertices");
}
void mesh(const PrimitiveIndexMesh& p, const std::string& name) {
    const uint32_t t = u32(), pr = u32(), c = u32(), s = u32();
    check(t == p.index_type && pr == p.primitive && c == p.count && s == p.index_size, name + " descriptor");
    cmp_bytes(bytes(u32()), p.bytes, name + " indices");
}
uint32_t g_stray = 0;
void vertex_array(const PrimitiveVertexArray& p, const PrimitiveVertexBuffer* const ids[4], const std::string& name) {
    const uint32_t cnt = u32();
    check(cnt == p.buffers.size(), name + " buffer count");
    for (uint32_t j = 0; j < cnt; j++) {
        const uint32_t id = u32();
        check(j < p.buffers.size() && p.buffers[j] == ids[id], name + " buffer " + std::to_string(j));
    }
    // the engine's NVN calls applied to NVN's defaults
    PrimitiveVertexArray want;
    const uint32_t n = u32();
    for (uint32_t k = 0; k < n; k++) {
        const uint32_t id = u32(), a0 = u32(), a = u32(), b = u32();
        const int32_t ix = (int32_t)a0;
        if (id == 6 && ix == -1) {   // SetDivisor on stream -1 (a slot whose buffer index is -1): the port omits it
            g_stray++;
            continue;
        }
        if (ix < 0 || ix >= 16) throw std::runtime_error("state index");
        switch (id) {
        case 1: want.attribs[ix] = {}; break;
        case 2: want.attribs[ix].format = a, want.attribs[ix].offset = b; break;
        case 3: want.attribs[ix].stream = (int32_t)a; break;
        case 4: want.streams[ix] = {}; break;
        case 5: want.streams[ix].stride = a; break;
        case 6: want.streams[ix].divisor = a; break;
        default: throw std::runtime_error("call id");
        }
    }
    for (int i = 0; i < 16; i++) {
        check(want.attribs[i] == p.attribs[i], name + " attribute " + std::to_string(i));
        check(want.streams[i] == p.streams[i], name + " stream " + std::to_string(i));
    }
}
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    g_f = std::fopen(argv[1], "rb");
    if (!g_f) return 2;
    char magic[4];
    get(magic, 4);
    if (std::memcmp(magic, "PSH1", 4)) return 2;
    const PrimitiveVertexBuffer box = primitive_box_vertices(), cyl = primitive_cylinder_vertices();
    vertex_buffer(box, "box (PS+0x638)");
    mesh(primitive_box_triangles(), "box triangles (PS+0x760)");
    mesh(primitive_box_lines(), "box lines (PS+0x7c8)");
    vertex_buffer(cyl, "cylinder (PS+0x2298)");
    for (int lines = 0; lines < 2; lines++)
        for (uint32_t k = 0; k < 6; k++)
            mesh(primitive_cylinder_indices(lines, k), std::string(lines ? "cylinder lines " : "cylinder triangles ") +
                                                           std::to_string(k));
    const PrimitiveVertexBuffer* ids[4] = {nullptr, &box, &cyl, nullptr};
    vertex_array(primitive_vertex_array_box(box), ids, "VA+8");
    vertex_array(primitive_vertex_array_cylinder(cyl), ids, "VA+0x5a8");
    for (int i = 0; i < 24; i++) {
        uint32_t w[8];
        get(w, sizeof w);
        bool same = true;
        for (int j = 0; j < 8; j++) same &= w[j] == std::bit_cast<uint32_t>(kPrimitiveBoxVertices[i][j]);
        check(same, "box agl_vertex_pack arguments " + std::to_string(i));
    }
    // the engine's cosf / sinf against math_sincosf on f_809105a0's angles
    for (uint32_t u = 0; u < 32; u++) {
        const uint32_t a = u32(), c = u32(), s = u32();
        volatile float x = (float)u;
        x = x * std::bit_cast<float>(0x40c90fdbu);
        x = x * 0.03125f;
        float ps, pc;
        hr::port::math::math_sincosf(x, &ps, &pc);
        check(a == std::bit_cast<uint32_t>((float)x) && c == std::bit_cast<uint32_t>(pc) &&
                  s == std::bit_cast<uint32_t>(ps),
              "cosf / sinf angle " + std::to_string(u));
    }
    const uint32_t n = u32();
    uint32_t pack_differ = 0;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t w[8];
        get(w, sizeof w);
        const std::vector<uint8_t> want = bytes(16);
        float v[8];
        std::memcpy(v, w, sizeof v);
        std::vector<uint8_t> got(16);
        primitive_vertex_pack(got.data(), v, v + 3, v + 6);
        const uint32_t before = g_differ;
        cmp_bytes(want, got, "agl_vertex_pack case " + std::to_string(i));
        pack_differ += g_differ != before;
    }
    // random vertex arrays
    const uint32_t nva = u32();
    const uint32_t items_before = g_items, differ_before = g_differ;
    uint32_t va_differ = 0;
    for (uint32_t i = 0; i < nva; i++) {
        const uint32_t cnt = u32();
        PrimitiveVertexBuffer vbs[3];
        for (PrimitiveVertexBuffer& vb : vbs) {
            vb.stride = u32();
            for (PrimitiveVertexElement& el : vb.elements) {
                el.format = u32(), el.offset = u32();
                el.b8 = (uint8_t)u32(), el.instanced = (uint8_t)u32();
            }
        }
        std::vector<PrimitiveVertexBinding> binds(u32());
        for (PrimitiveVertexBinding& b : binds) {
            b.slot = (int32_t)u32();
            const uint32_t id = u32();
            b.buffer = id ? &vbs[id - 1] : nullptr;
            b.element = (uint8_t)u32();
        }
        const PrimitiveVertexBuffer* vids[4] = {nullptr, &vbs[0], &vbs[1], &vbs[2]};
        const uint32_t d0 = g_differ;
        vertex_array(primitive_vertex_array(cnt, binds.data(), (uint32_t)binds.size()), vids,
                     "vertex array case " + std::to_string(i));
        va_differ += g_differ != d0;
    }
    std::printf("vertex arrays: %u cases (%u words), %u differ; %u SetDivisor calls on stream -1 not reproduced\n", nva,
                g_items - items_before, va_differ, g_stray);
    std::printf("agl_vertex_pack: %u cases, %u differ\n", n, pack_differ);
    std::printf("primitive_shapes: %u cases, %u differ\n", items_before - n, differ_before - pack_differ);
    return g_differ ? 1 : 0;
}
