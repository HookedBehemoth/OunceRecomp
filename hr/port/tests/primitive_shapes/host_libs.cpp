// The libs/ variant of host.cpp: compares agl's primitive shape builders (libs/src/agl/agl_PrimitiveShape.cpp) with the
// engine's from emu.py: the box and cylinder vertex buffers and their descriptors, the box and cylinder index meshes,
// the two vertex arrays agl_primitive_shapes_init builds, agl_vertex_pack on random floats and random vertex arrays.
// Descriptors, indices and vertex states exactly; the half-float vertex words within one half ulp step (a float
// rounding difference before the conversion can move the half by one; libs is not bit-exact).
// Not compared: the box's 24 agl_vertex_pack argument rows (libs builds the box from its faces, not from that table;
// the packed vertices are compared) and the engine's cosf / sinf words (libs uses its own sin / cos).
// Build and run: LIBS=1 hr/port/tests/run.sh primitive_shapes [seed]
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

#include "agl/agl_PrimitiveShape.h"
#include "port/tests/libs_compare.h"

namespace {
FILE* g_f;
uint32_t g_items = 0, g_differ = 0, g_inexact = 0;
void get(void* p, size_t n) {
    if (std::fread(p, 1, n, g_f) != n) throw std::runtime_error("short read");
}
uint32_t rd32() {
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
// 0 equal, 1 within one half step, 2 beyond
int half_cmp(uint16_t a, uint16_t b) {
    if (a == b) return 0;
    if ((a ^ b) & 0x8000) return ((a | b) & 0x7fff) == 0 ? 1 : 2;   // +0 / -0
    return (a > b ? a - b : b - a) <= 1 ? 1 : 2;
}
void cmp_halfs(const std::vector<uint8_t>& want, const void* got, size_t size, const std::string& what) {
    if (want.size() != size) return check(false, what + " length");
    const auto* g = static_cast<const uint8_t*>(got);
    int r = 0;
    for (size_t i = 0; i + 1 < size; i += 2) {
        const uint16_t a = uint16_t(want[i] | want[i + 1] << 8), b = uint16_t(g[i] | g[i + 1] << 8);
        const int c = half_cmp(a, b);
        if (c == 2) {
            char m[96];
            std::snprintf(m, sizeof m, " half at 0x%zx: engine %04x libs %04x", i, a, b);
            return check(false, what + m);
        }
        r = c > r ? c : r;
    }
    g_inexact += r == 1;
    check(true, what);
}
void cmp_bytes(const std::vector<uint8_t>& want, const void* got, size_t size, const std::string& what) {
    check(want.size() == size && std::memcmp(want.data(), got, size) == 0, what);
}

void vertex_buffer(const agl::PrimitiveVertexBufferDesc& d, const void* vertices, const char* name) {
    const uint32_t stride = rd32(), count = rd32(), size = rd32();
    check(stride == d.stride && count == d.count && size == d.size, std::string(name) + " stride / count / size");
    const std::vector<uint8_t> el = bytes(0xc0);
    for (int i = 0; i < 16; i++) {
        uint32_t f, o;
        std::memcpy(&f, &el[12 * i], 4), std::memcpy(&o, &el[12 * i + 4], 4);
        const agl::PrimitiveVertexElement& e = d.elements[i];
        check(f == e.format && o == e.offset && el[12 * i + 8] == e.enabled && el[12 * i + 9] == e.instanced,
              std::string(name) + " element " + std::to_string(i));
    }
    const std::vector<uint8_t> want = bytes(rd32());
    cmp_halfs(want, vertices, d.size, std::string(name) + " vertices");
}
void mesh(const agl::PrimitiveIndexMeshDesc& d, const void* indices, const std::string& name) {
    const uint32_t t = rd32(), pr = rd32(), c = rd32(), s = rd32();
    check(t == d.indexType && pr == d.primitive && c == d.count && s == d.indexSize, name + " descriptor");
    const std::vector<uint8_t> want = bytes(rd32());
    cmp_bytes(want, indices, size_t(d.count) * d.indexSize, name + " indices");
}
uint32_t g_stray = 0;
void vertex_array(const agl::PrimitiveVertexArrayDesc& p, const agl::PrimitiveVertexBufferDesc* const ids[4],
                  const std::string& name) {
    const uint32_t cnt = rd32();
    check(cnt == p.bufferCount, name + " buffer count");
    for (uint32_t j = 0; j < cnt; j++) {
        const uint32_t id = rd32();
        check(j < 16 && p.pBuffers[j] == ids[id], name + " buffer " + std::to_string(j));
    }
    // the engine's NVN calls applied to NVN's defaults
    agl::PrimitiveVertexAttrib attribs[16] = {};
    agl::PrimitiveVertexStream streams[16] = {};
    const uint32_t n = rd32();
    for (uint32_t k = 0; k < n; k++) {
        const uint32_t id = rd32(), a0 = rd32(), a = rd32(), b = rd32();
        const int32_t ix = int32_t(a0);
        if (id == 6 && ix == -1) {   // SetDivisor on stream -1 (a slot whose buffer index is -1): libs omits it
            g_stray++;
            continue;
        }
        if (ix < 0 || ix >= 16) throw std::runtime_error("state index");
        switch (id) {
        case 1: attribs[ix] = {}; break;
        case 2: attribs[ix].format = a, attribs[ix].offset = b; break;
        case 3: attribs[ix].stream = int32_t(a); break;
        case 4: streams[ix] = {}; break;
        case 5: streams[ix].stride = a; break;
        case 6: streams[ix].divisor = a; break;
        default: throw std::runtime_error("call id");
        }
    }
    for (int i = 0; i < 16; i++) {
        const agl::PrimitiveVertexAttrib& g = p.attribs[i];
        check(attribs[i].format == g.format && attribs[i].offset == g.offset && attribs[i].stream == g.stream,
              name + " attribute " + std::to_string(i));
        check(streams[i].stride == p.streams[i].stride && streams[i].divisor == p.streams[i].divisor,
              name + " stream " + std::to_string(i));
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

    static agl::PrimitiveVertex box[agl::PrimitiveBoxVertexCount];
    static agl::PrimitiveVertex cylinder[agl::PrimitiveCylinderVertexCount];
    agl::PrimitiveVertexBufferDesc boxDesc, cylinderDesc;
    agl::BuildPrimitiveBoxVertices(box, &boxDesc);
    agl::BuildPrimitiveCylinderVertices(cylinder, &cylinderDesc);
    u8 boxTriangles[agl::PrimitiveBoxTriangleIndexCount], boxLines[agl::PrimitiveBoxLineIndexCount];
    agl::PrimitiveIndexMeshDesc boxTrianglesDesc, boxLinesDesc;
    agl::BuildPrimitiveBoxTriangles(boxTriangles, &boxTrianglesDesc);
    agl::BuildPrimitiveBoxLines(boxLines, &boxLinesDesc);

    vertex_buffer(boxDesc, box, "box (PS+0x638)");
    mesh(boxTrianglesDesc, boxTriangles, "box triangles (PS+0x760)");
    mesh(boxLinesDesc, boxLines, "box lines (PS+0x7c8)");
    vertex_buffer(cylinderDesc, cylinder, "cylinder (PS+0x2298)");
    for (int lines = 0; lines < 2; lines++)
        for (uint32_t k = 0; k < 6; k++) {
            static u16 indices[agl::PrimitiveCylinderMaxIndexCount];
            agl::PrimitiveIndexMeshDesc d;
            agl::BuildPrimitiveCylinderIndices(lines != 0, k, indices, agl::PrimitiveCylinderMaxIndexCount, &d);
            mesh(d, indices, std::string(lines ? "cylinder lines " : "cylinder triangles ") + std::to_string(k));
        }
    const agl::PrimitiveVertexBufferDesc* ids[4] = {nullptr, &boxDesc, &cylinderDesc, nullptr};
    vertex_array(agl::BuildPrimitiveBoxVertexArray(boxDesc), ids, "VA+8");
    vertex_array(agl::BuildPrimitiveCylinderVertexArray(cylinderDesc), ids, "VA+0x5a8");
    (void)bytes(24 * 32);   // the box's agl_vertex_pack arguments (not compared, see the header)
    (void)bytes(32 * 12);   // the engine's cosf / sinf words (not compared)

    const uint32_t n = rd32();
    uint32_t pack_differ = 0;
    for (uint32_t i = 0; i < n; i++) {
        float v[8];
        get(v, sizeof v);
        const std::vector<uint8_t> want = bytes(16);
        agl::PrimitiveVertex got;
        agl::PackPrimitiveVertex(got, nn::util::Float3{v[0], v[1], v[2]}, nn::util::Float3{v[3], v[4], v[5]},
                                 nn::util::Float2{v[6], v[7]});
        const uint32_t before = g_differ;
        cmp_halfs(want, &got, sizeof got, "agl_vertex_pack case " + std::to_string(i));
        pack_differ += g_differ != before;
    }
    const uint32_t nva = rd32();
    uint32_t va_differ = 0;
    for (uint32_t i = 0; i < nva; i++) {
        const uint32_t cnt = rd32();
        agl::PrimitiveVertexBufferDesc vbs[3];
        for (agl::PrimitiveVertexBufferDesc& vb : vbs) {
            vb.stride = rd32();
            for (agl::PrimitiveVertexElement& el : vb.elements) {
                el.format = rd32(), el.offset = rd32();
                el.enabled = u8(rd32()), el.instanced = u8(rd32());
            }
        }
        std::vector<agl::PrimitiveVertexBinding> binds(rd32());
        for (agl::PrimitiveVertexBinding& b : binds) {
            b.slot = int32_t(rd32());
            const uint32_t id = rd32();
            b.pBuffer = id ? &vbs[id - 1] : nullptr;
            b.element = int32_t(u8(rd32()));
        }
        const agl::PrimitiveVertexBufferDesc* vids[4] = {nullptr, &vbs[0], &vbs[1], &vbs[2]};
        const uint32_t d0 = g_differ;
        vertex_array(agl::BuildPrimitiveVertexArray(cnt, binds.data(), uint32_t(binds.size())), vids,
                     "vertex array case " + std::to_string(i));
        va_differ += g_differ != d0;
    }
    std::printf("vertex arrays: %u cases, %u differ; %u SetDivisor calls on stream -1 not reproduced\n", nva, va_differ,
                g_stray);
    std::printf("agl_vertex_pack: %u cases, %u differ\n", n, pack_differ);
    libs_compare::summary(g_items, g_differ, g_inexact);
    return g_differ ? 1 : 0;
}
