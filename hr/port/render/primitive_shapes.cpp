// See primitive_shapes.h.
#include "port/render/primitive_shapes.h"

#include <bit>
#include <cstring>

#include "port/math/sincosf.h"

namespace hr::port::render {

namespace {

constexpr uint32_t kIndexSize[3] = {1, 2, 4};   // 0x83f49528

/// 0x83f4975e: the box's triangles (two a face, 0x24 bytes)
constexpr uint8_t kBoxTriangles[0x24] = {
    0x00, 0x01, 0x02, 0x02, 0x01, 0x03, 0x04, 0x05, 0x06, 0x06, 0x05, 0x07, 0x08, 0x09, 0x0a, 0x0a, 0x09, 0x0b,
    0x0c, 0x0d, 0x0e, 0x0e, 0x0d, 0x0f, 0x10, 0x11, 0x12, 0x12, 0x11, 0x13, 0x14, 0x15, 0x16, 0x16, 0x15, 0x17};
/// 0x83f49782: the box's face edges (four a face, 0x30 bytes)
constexpr uint8_t kBoxLines[0x30] = {
    0x00, 0x01, 0x00, 0x02, 0x03, 0x01, 0x03, 0x02, 0x04, 0x05, 0x04, 0x06, 0x07, 0x05, 0x07, 0x06,
    0x08, 0x09, 0x08, 0x0a, 0x0b, 0x09, 0x0b, 0x0a, 0x0c, 0x0d, 0x0c, 0x0e, 0x0f, 0x0d, 0x0f, 0x0e,
    0x10, 0x11, 0x10, 0x12, 0x13, 0x11, 0x13, 0x12, 0x14, 0x15, 0x14, 0x16, 0x17, 0x15, 0x17, 0x16};

void put16(std::vector<uint8_t>& b, size_t at, uint16_t v) {
    b[at] = (uint8_t)v;
    b[at + 1] = (uint8_t)(v >> 8);
}
uint16_t half(float f) { return primitive_half(std::bit_cast<uint32_t>(f)); }

/// The elements f_8090df00 (0x8090e8bc..0x8090e8e0) and f_809105a0 (0x80910c08..0x80910c30) set over the
/// constructor's (f_80c4bdc0: format 1, offset 0, +8 / +9 0)
void shape_elements(PrimitiveVertexBuffer& vb) {
    vb.elements = {};
    vb.elements[0] = {PrimitiveFormat::kRGBA16F, 0, 1, 0};
    vb.elements[1] = {PrimitiveFormat::kRGBA16F, 6, 1, 0};
    vb.elements[2] = {PrimitiveFormat::kRG16F, 0xc, 1, 0};
}
/// f_80906bd0 (vb, span, stride, size): count = size / stride, size = count * stride (stride 0: count 1, size kept)
void vertex_buffer_setup(PrimitiveVertexBuffer& vb, uint32_t stride, uint32_t size) {
    vb.stride = stride;
    vb.count = stride ? size / stride : 1;
    vb.size = stride ? vb.count * stride : size;
}
/// agl_index_buffer_setup 0x8090ca10 (mesh, span, type, count): the descriptor words (+8, +0x30, +0x34)
void index_setup(PrimitiveIndexMesh& m, uint32_t type, uint32_t count) {
    m.index_type = type;
    m.count = count;
    if (type < 3) m.index_size = kIndexSize[type];
}

/// f_809105a0's angle i: ((float)i * [0x83e600e4]) * [0x3d000000] (ucvtf, fmul, fmul; 0x8091064c..0x80910654)
float ring_angle(uint32_t i) {
    const float two_pi = std::bit_cast<float>(0x40c90fdbu);   // [0x83e600e4]
    volatile float a = (float)i;
    a = a * two_pi;
    a = a * 0.03125f;
    return a;
}

}  // namespace

uint16_t primitive_half(uint32_t b) {
    const uint32_t e = b & 0x7f800000u, m = b & 0x7fffffu;
    const uint16_t hi = (uint16_t)(b >> 16), sign = hi & 0x8000;
    if (e == 0x7f800000u) {
        if (m == 0) return sign | 0x7c00;                     // 0x8090ecd0
        return m < 0x400000u ? (uint16_t)(sign | 0x7dff) : (uint16_t)(hi | 0x7fff);
    }
    if (e > 0x47000000u) return sign | 0x7c00;
    if (e > 0x38000000u) return (uint16_t)((((uint16_t)(b >> 13) & 0x7fff) | sign) ^ 0x4000);
    return sign;
}

void primitive_vertex_pack(uint8_t out[16], const float p[3], const float n[3], const float t[2]) {
    const float v[8] = {p[0], p[1], p[2], n[0], n[1], n[2], t[0], t[1]};
    for (int i = 0; i < 8; i++) {
        const uint16_t h = half(v[i]);
        out[2 * i] = (uint8_t)h, out[2 * i + 1] = (uint8_t)(h >> 8);
    }
}

// 0x8090df7c..0x8090e3d4: four vertices a face, faces -x, +x, -y, +y, -z, +z; uv (0,0) (1,0) (0,1) (1,1)
const float kPrimitiveBoxVertices[24][8] = {
    {-0.5f, 0.5f, 0.5f, -1, 0, 0, 0, 0},   {-0.5f, 0.5f, -0.5f, -1, 0, 0, 1, 0},
    {-0.5f, -0.5f, 0.5f, -1, 0, 0, 0, 1},  {-0.5f, -0.5f, -0.5f, -1, 0, 0, 1, 1},
    {0.5f, 0.5f, -0.5f, 1, 0, 0, 0, 0},    {0.5f, 0.5f, 0.5f, 1, 0, 0, 1, 0},
    {0.5f, -0.5f, -0.5f, 1, 0, 0, 0, 1},   {0.5f, -0.5f, 0.5f, 1, 0, 0, 1, 1},
    {0.5f, -0.5f, 0.5f, 0, -1, 0, 0, 0},   {-0.5f, -0.5f, 0.5f, 0, -1, 0, 1, 0},
    {0.5f, -0.5f, -0.5f, 0, -1, 0, 0, 1},  {-0.5f, -0.5f, -0.5f, 0, -1, 0, 1, 1},
    {0.5f, 0.5f, 0.5f, 0, 1, 0, 0, 0},     {0.5f, 0.5f, -0.5f, 0, 1, 0, 1, 0},
    {-0.5f, 0.5f, 0.5f, 0, 1, 0, 0, 1},    {-0.5f, 0.5f, -0.5f, 0, 1, 0, 1, 1},
    {-0.5f, 0.5f, -0.5f, 0, 0, -1, 0, 0},  {0.5f, 0.5f, -0.5f, 0, 0, -1, 1, 0},
    {-0.5f, -0.5f, -0.5f, 0, 0, -1, 0, 1}, {0.5f, -0.5f, -0.5f, 0, 0, -1, 1, 1},
    {0.5f, 0.5f, 0.5f, 0, 0, 1, 0, 0},     {-0.5f, 0.5f, 0.5f, 0, 0, 1, 1, 0},
    {0.5f, -0.5f, 0.5f, 0, 0, 1, 0, 1},    {-0.5f, -0.5f, 0.5f, 0, 0, 1, 1, 1},
};

PrimitiveVertexBuffer primitive_box_vertices() {
    PrimitiveVertexBuffer vb;
    vb.bytes.assign(0x180, 0);
    for (int i = 0; i < 24; i++) {
        const float* v = kPrimitiveBoxVertices[i];
        primitive_vertex_pack(&vb.bytes[0x10 * i], v, v + 3, v + 6);
    }
    vertex_buffer_setup(vb, 0x10, 0x180);   // 0x8090e874
    shape_elements(vb);
    return vb;
}

PrimitiveIndexMesh primitive_box_triangles() {
    PrimitiveIndexMesh m;                    // the constructor's primitive 4
    m.bytes.assign(kBoxTriangles, kBoxTriangles + sizeof kBoxTriangles);
    index_setup(m, 0, 0x24);                 // 0x8090e960
    return m;
}

PrimitiveIndexMesh primitive_box_lines() {
    PrimitiveIndexMesh m;
    m.bytes.assign(kBoxLines, kBoxLines + sizeof kBoxLines);
    index_setup(m, 0, 0x30);                 // 0x8090ea20
    m.primitive = PrimitiveDraw::kLines;     // 0x8090ea4c
    return m;
}

PrimitiveVertexBuffer primitive_cylinder_vertices() {
    PrimitiveVertexBuffer vb;
    std::vector<uint8_t>& b = vb.bytes;
    b.assign(0x2620, 0);
    auto vertex = [&](uint32_t k, uint16_t x, uint16_t y, uint16_t z, uint16_t nx, uint16_t ny, uint16_t nz,
                      uint16_t u, uint16_t v) {
        const uint16_t h[8] = {x, y, z, nx, ny, nz, u, v};
        for (int i = 0; i < 8; i++) put16(b, 0x10 * k + 2 * i, h[i]);
    };
    // top centre (0x80910624..0x80910640)
    vertex(0, 0, 0x3800, 0, 0, 0x3c00, 0, 0x3800, 0x3800);
    // top rim, vertices 1..32 (0x8091064c..0x8091077c)
    for (uint32_t i = 0; i < 32; i++) {
        const float a = ring_angle(i);
        float s, c;
        math::math_sincosf(a, &s, &c);
        const float hc = c * 0.5f, hs = s * 0.5f;
        vertex(1 + i, half(hc), 0x3800, half(hs), 0, 0x3c00, 0, half(hc + 0.5f), half(hs + 0.5f));
    }
    // 17 side rings r (y = r * -0.0625 + 0.5), vertices 0x21 + 32 r + i (0x809107b4..0x80910a0c)
    for (uint32_t r = 0; r < 17; r++) {
        volatile float y = (float)r;
        y = y * -0.0625f;
        y = y + 0.5f;
        const float yv = y + 0.5f;
        const uint16_t hy = half(y), hv = half(yv);
        for (uint32_t i = 0; i < 32; i++) {
            float s, c;
            math::math_sincosf(ring_angle(i), &s, &c);
            const float hc = c * 0.5f, hs = s * 0.5f;
            vertex(0x21 + 32 * r + i, half(hc), hy, half(hs), half(hc + hc), 0, half(hs + hs), half(hc + 0.5f), hv);
        }
    }
    // bottom rim, vertices 0x241..0x260 (0x80910a50..0x80910b84)
    for (uint32_t i = 0; i < 32; i++) {
        float s, c;
        math::math_sincosf(ring_angle(i), &s, &c);
        const float hc = c * 0.5f, hs = s * 0.5f;
        vertex(0x241 + i, half(hc), 0xb800, half(hs), 0, 0xbc00, 0, half(hc + 0.5f), half(hs + 0.5f));
    }
    // bottom centre 0x261 (0x80910b8c..0x80910bb8)
    vertex(0x261, 0, 0xb800, 0, 0, 0xbc00, 0, 0x3800, 0x3800);
    vertex_buffer_setup(vb, 0x10, 0x2620);   // 0x80910b94
    shape_elements(vb);
    return vb;
}

PrimitiveIndexMesh primitive_cylinder_indices(bool lines, uint32_t level) {
    const uint32_t s = 1u << (level & 31);   // lsl w8, w10, w3 (0x8090cc0c)
    std::vector<uint16_t> ix;
    PrimitiveIndexMesh m;
    if (lines) {
        // the 17 rings' circles at step s (0x8090cc18..0x8090cc68): ring w = 1, 1 + s, .. <= 0x11
        uint32_t base = 0x21;
        for (uint32_t w = 1; w <= 0x11; w += s, base += s * 32) {
            const uint32_t next = (w << 5) | 1;
            uint32_t u = 0;
            do {
                const uint32_t a = base + u;
                u += s;
                ix.push_back((uint16_t)a);
                ix.push_back((uint16_t)((u & 0x1f) + next));
            } while (u < 0x20);
        }
        // per step: centre to top rim, the side line, bottom rim to centre (0x8090cc7c..0x8090ccb4)
        uint32_t u = 0;
        do {
            ix.insert(ix.end(), {0, (uint16_t)(u + 1), (uint16_t)(u + 0x21), (uint16_t)(u + 0x221),
                                 (uint16_t)(u + 0x241), 0x261});
            u += s;
        } while (u < 0x20);
        m.primitive = PrimitiveDraw::kLines;      // 0x8090ccc4
    } else {
        // the top fan (0x8090ccf4..0x8090cd1c)
        uint32_t u = 0;
        do {
            const uint32_t a = u + 1;
            u += s;
            ix.insert(ix.end(), {(uint16_t)a, 0, (uint16_t)((u & 0x1f) + 1)});
        } while (u < 0x20);
        // the side between rings 0 and 16 (0x8090cd24..0x8090cd60)
        u = 0;
        do {
            const uint32_t a = u + 0x21, c = u + 0x221;
            u += s;
            const uint32_t n = u & 0x1f;
            ix.insert(ix.end(), {(uint16_t)a, (uint16_t)(n + 0x21), (uint16_t)c, (uint16_t)c, (uint16_t)(n + 0x21),
                                 (uint16_t)(n + 0x221)});
        } while (u < 0x20);
        // the bottom fan (0x8090cd64..0x8090cd9c): first index 0x261 - s - u, stepping down by s
        const uint32_t top = 0x261 - s;
        uint32_t first = top;
        u = 0;
        do {
            u += s;
            ix.insert(ix.end(), {(uint16_t)first, 0x261, (uint16_t)(top - (u & 0x1f))});
            first -= s;
        } while (u < 0x20);
        m.primitive = PrimitiveDraw::kTriangles;  // 0x8090cdc8
    }
    index_setup(m, 1, (uint32_t)ix.size());
    m.bytes.resize(2 * ix.size());
    for (size_t i = 0; i < ix.size(); i++) put16(m.bytes, 2 * i, ix[i]);
    return m;
}

PrimitiveVertexArray primitive_vertex_array(uint32_t buffer_count, const PrimitiveVertexBinding* bindings, uint32_t n) {
    struct Slot {
        const PrimitiveVertexBuffer* vb = nullptr;   // +0x08 + 0x10 i
        int8_t element = 0;                          // +0x10 + 0x10 i
        int8_t buffer = 0;                           // +0x11 + 0x10 i
    };
    Slot slot[16];
    // f_80905310: the slots' buffers 0, the buffer array zeroed (0x80905370..0x809053c0)
    std::vector<const PrimitiveVertexBuffer*> buf(buffer_count, nullptr);
    for (uint32_t k = 0; k < n; k++) {
        // f_80905a80 (array, slot, vb, element)
        const PrimitiveVertexBinding& b = bindings[k];
        if (b.slot == -1) continue;
        Slot& sl = slot[b.slot];
        if (const PrimitiveVertexBuffer* old = sl.vb) {
            sl.vb = nullptr;
            sl.element = 1;
            bool used = false;
            for (const Slot& o : slot) used |= o.vb == old;
            if (!used) {   // ldrsb, cmp w (unsigned, hi): a negative index takes entry 0 (0x80905b28..0x80905b3c)
                const uint32_t j = (uint32_t)(int32_t)sl.buffer;
                buf[buffer_count > j ? j : 0] = nullptr;
            }
            sl.buffer = -1;
        }
        if (!b.buffer) continue;
        sl.vb = b.buffer;
        sl.element = (int8_t)b.element;
        // the buffer: an existing entry of vb, else the lowest empty one, else entry 0 with index -1
        // (0x80905b54..0x80905ba4, scanning down from count - 1)
        uint64_t pick = ~0ull;
        bool found = false;
        for (uint64_t j = buffer_count; j-- > 0;) {
            if (buf[j] == b.buffer) {
                pick = j, found = true;
                break;
            }
            if (!buf[j]) pick = j;
        }
        if (!found) buf[pick < buffer_count ? pick : 0] = b.buffer;
        sl.buffer = (int8_t)pick;
    }
    // f_80905cc0: defaults, then per bound slot SetFormat / SetStreamIndex / SetDivisor, per buffer SetStride
    PrimitiveVertexArray va;
    for (int i = 0; i < 16; i++) {
        const Slot& sl = slot[i];
        if (!sl.vb) continue;
        const uint64_t e = (uint64_t)(int64_t)sl.element;   // ldursb, cmp #0x10, csel lo (0x80905ebc..0x80905ed4)
        const PrimitiveVertexElement& el = sl.vb->elements[e < 16 ? e : 0];
        va.attribs[i].format = el.format;
        va.attribs[i].offset = el.offset;
        va.attribs[i].stream = sl.buffer;
        if (el.instanced == 1 && sl.buffer >= 0) va.streams[sl.buffer].divisor = 1;   // (the engine: stream [-1])
    }
    for (uint32_t j = 0; j < buffer_count; j++)
        if (buf[j]) va.streams[j].stride = buf[j]->stride;
    va.buffers = buf;
    return va;
}

PrimitiveVertexArray primitive_vertex_array_box(const PrimitiveVertexBuffer& box) {
    const PrimitiveVertexBinding b[] = {{0, &box, 0}};
    return primitive_vertex_array(1, b, 1);
}

PrimitiveVertexArray primitive_vertex_array_cylinder(const PrimitiveVertexBuffer& cylinder) {
    const PrimitiveVertexBinding b[] = {{0, &cylinder, 0}, {1, &cylinder, 1}};
    return primitive_vertex_array(1, b, 2);
}

}  // namespace hr::port::render
