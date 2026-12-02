// The water-volume list through gsys::BuildWaterVolumeViewList: water_port.h.
#include "water_port.h"

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <cstring>

#include "agl/agl_PrimitiveShape.h"
#include "gsys/gsys_Water.h"
#include "port_check.h"
#include "sead/sead_Frustum.h"

namespace hr {

namespace {

constexpr uint32_t kVolumes = 0x60, kCopies = 2, kAligned = 0x100, kTableBytes = kVolumes * 16;

struct ModelHolder {
    gsys::WaterVolumeModel m;
    const float* world = nullptr;  // (12 floats)
};

void CopyModelWorldMatrix(gsys::WaterVolumeModel& model, gsys::WaterVolumeBlock& out) {
    const ModelHolder& h = reinterpret_cast<const ModelHolder&>(model);
    std::memcpy(out.world, h.world, sizeof out.world);
}

/// One uniform object over host memory: 2 copies of `size` bytes, each at a multiple of `aligned`, member 0 at offset 0
struct HostBlock {
    gsys::WaterGpuBlock g;
    gsys::WaterBlockMemberEntry entry{};
    gsys::WaterBlockLayout layout{};
    std::vector<uint8_t> bytes;
    size_t copy_bytes = 0;

    void init(uint32_t size, uint32_t aligned) {
        copy_bytes = ((size_t)size + aligned - 1) / aligned * aligned;
        bytes.assign(copy_bytes * kCopies, 0);
        layout.pEntries = &entry;
        g.pLayout = &layout;
        g.pCpuBase = bytes.data();
        g.pCurrentCpu = nullptr;
        g.offset = 0;
        g.pMemoryPool = nullptr;
        g.copySize = size;
        g.copyStride = 1;
        g.copyState = kCopies;  // 2 copies, current = 0 -> flips to 1
        g.alignment = aligned;
    }

    const uint8_t* current() const { return bytes.data() + (size_t)(g.copyState >> 4) * copy_bytes; }
};

}  // namespace

bool water_port_list(const SceneInputs::WaterListInputs& in, WaterPortList& out, std::string& why) {
    out = {};
    if (!(in.obj_flags & gsys::WaterObjectFlag::kEnabled))
        return why = "the object's pass is off (b[obj+0x290] bit 0 clear)", false;
    if (in.capacity < 0 || in.capacity > 0x1000) return why = "list capacity " + std::to_string(in.capacity), false;

    const size_t n = in.items.size();
    std::vector<gsys::WaterVolumeItem> items(n);
    std::vector<gsys::WaterVolumeItem*> item_ptrs(n);
    std::vector<gsys::WaterVolumeInstance> insts(n);
    std::vector<ModelHolder> models(n);
    for (size_t i = 0; i < n; i++) {
        const auto& s = in.items[i];
        gsys::WaterVolumeItem& it = items[i];
        it.slot = s.slot;
        it.isModelItem = s.unit != 0;
        std::memcpy(it.world, s.world, sizeof it.world);
        std::memcpy(it.sphere, s.sphere, sizeof it.sphere);
        it.fogType = s.fog_type;
        it.causticsRatio = s.caustics;
        it.flags = s.flags;
        if (s.flags & gsys::WaterVolumeItemFlag::kFromModel) {
            ModelHolder& mh = models[i];
            mh.m.pGetWorldMatrix = &CopyModelWorldMatrix;
            mh.m.viewMask = s.model_view_mask;
            mh.m.viewResult = s.model_view_result;
            mh.m.hasInstanceSet = s.model_has_set;
            mh.m.pSphere = s.model_sphere;
            mh.world = s.model_world;
            it.pModel = &mh.m;

            gsys::WaterVolumeInstance& vi = insts[i];
            vi.pWorldSphere = s.inst_sphere;
            std::memcpy(vi.matrix, s.inst_matrix, sizeof vi.matrix);
            std::memcpy(vi.scale, s.inst_scale, sizeof vi.scale);
            vi.viewMask = s.inst_view_mask;
            vi.flags = s.inst_flags;
            it.pInstance = &vi;
        }
        item_ptrs[i] = &it;
    }
    static_assert(offsetof(ModelHolder, m) == 0);

    std::vector<HostBlock> blocks(kVolumes);
    std::vector<gsys::WaterGpuBlock*> block_ptrs(kVolumes);
    for (uint32_t k = 0; k < kVolumes; k++) {
        blocks[k].init(gsys::WaterVolumeBlockSize, kAligned);
        block_ptrs[k] = &blocks[k].g;
    }
    HostBlock table;
    table.init(kTableBytes, kAligned);
    std::vector<gsys::WaterVolumeItem*> listed(std::max(in.capacity, 1), nullptr);
    const uint32_t view_count = std::max<uint32_t>(in.view_count, 1);
    std::vector<gsys::ViewVolumeList> lists(view_count);
    const uint32_t v = in.view < in.view_count ? in.view : 0u;
    gsys::ViewVolumeList& list = lists[v];
    list.capacity = in.capacity;
    list.ppItems = listed.data();
    list.ppVolumeBlocks = block_ptrs.data();
    list.table = table.g;

    gsys::WaterVolumeObject obj;
    obj.flags = in.obj_flags;
    obj.viewCount = in.view_count;
    obj.pViewLists = lists.data();
    obj.itemCount = (int32_t)n;
    obj.ppItems = item_ptrs.data();

    sead::Frustum f{};
    std::memcpy(f.sidePlanes, in.side_planes, sizeof f.sidePlanes);
    std::memcpy(&f.view44, in.view_columns, sizeof f.view44);
    f.nearZ = in.near_distance;
    f.farZ = in.far_distance;

    gsys::BuildWaterVolumeViewList(obj, in.view, f);

    table.g.copyState = list.table.copyState;
    out.table.assign(table.current(), table.current() + kTableBytes);
    for (int32_t k = 0; k < list.count; k++) {
        const gsys::WaterVolumeItem* it = list.ppItems[k];
        const size_t i = (size_t)(it - items.data());
        const auto& s = in.items[i];
        SceneInputs::WaterItem w;
        w.instance = s.instance;
        w.index = !it->isModelItem ? it->slot : it->slot + (uint32_t)gsys::WaterModelIndexBase;
        w.fog_type = s.fog_type;
        w.caustics = s.caustics;
        w.flags = s.flags;
        std::memcpy(w.rows, s.world, sizeof w.rows);
        std::memcpy(w.sphere, s.sphere, sizeof w.sphere);
        w.shape = s.shape;
        out.items.push_back(w);
        const uint8_t* b = w.index < kVolumes ? blocks[w.index].current() : nullptr;
        out.blocks.emplace_back(b ? std::vector<uint8_t>(b, b + gsys::WaterVolumeBlockSize) : std::vector<uint8_t>());
    }
    return true;
}

bool water_port_check(const SceneInputs::WaterListInputs& in, const std::vector<SceneInputs::WaterItem>* engine,
                      const WaterPortList& port, long long present) {
    auto pack = [](const std::vector<SceneInputs::WaterItem>& v) {
        std::vector<uint8_t> b;
        for (const auto& w : v) {
            auto put = [&](const void* p, size_t n) { b.insert(b.end(), (const uint8_t*)p, (const uint8_t*)p + n); };
            const uint32_t flags = w.flags;
            put(&w.instance, 4), put(&w.index, 4), put(&w.fog_type, 4), put(&w.caustics, 4), put(&flags, 4);
            put(w.rows, sizeof w.rows), put(w.sphere, sizeof w.sphere), put(&w.shape, 4);
        }
        return b;
    };
    bool ok = true;
    if (engine) {
        const std::vector<uint8_t> a = pack(port.items), e = pack(*engine);
        ok &= port_check("water list", present, a.data(), a.size(), e.data(), e.size());
    }
    if (!in.blocks.empty()) {
        std::vector<uint8_t> a, e;
        for (size_t k = 0; k < port.blocks.size() && k < in.blocks.size(); k++)
            a.insert(a.end(), port.blocks[k].begin(), port.blocks[k].end()),
                e.insert(e.end(), in.blocks[k].begin(), in.blocks[k].end());
        ok &= port_check("water volume blocks", present, a.data(), a.size(), e.data(), e.size());
    }
    if (in.table.size() >= kTableBytes) {
        std::vector<uint8_t> a, e;
        for (const auto& w : port.items)
            if (w.index < kVolumes)
                a.insert(a.end(), port.table.begin() + 16 * w.index, port.table.begin() + 16 * w.index + 16),
                    e.insert(e.end(), in.table.begin() + 16 * w.index, in.table.begin() + 16 * w.index + 16);
        ok &= port_check("water table entries", present, a.data(), a.size(), e.data(), e.size());
    }
    return ok;
}

bool water_primitive_build(uint32_t shape, SceneInputs::WaterPrimitive& out) {
    out = {};
    agl::PrimitiveVertexBufferDesc vb{};
    agl::PrimitiveIndexMeshDesc ib{};
    std::vector<uint8_t> verts, index;
    if (shape == 0) {
        agl::PrimitiveVertex v[agl::PrimitiveQuadVertexCount];
        uint8_t i[agl::PrimitiveQuadTriangleIndexCount];
        agl::BuildPrimitiveQuadVertices(v, &vb), agl::BuildPrimitiveQuadTriangles(i, &ib);
        verts.assign((const uint8_t*)v, (const uint8_t*)v + sizeof v), index.assign(i, i + sizeof i);
    } else if (shape == 0xb) {
        agl::PrimitiveVertex v[agl::PrimitiveBoxVertexCount];
        uint8_t i[agl::PrimitiveBoxTriangleIndexCount];
        agl::BuildPrimitiveBoxVertices(v, &vb), agl::BuildPrimitiveBoxTriangles(i, &ib);
        verts.assign((const uint8_t*)v, (const uint8_t*)v + sizeof v), index.assign(i, i + sizeof i);
    } else if (shape == 0xd) {
        static agl::PrimitiveVertex v[agl::PrimitiveCylinderVertexCount];
        uint16_t i[agl::PrimitiveCylinderMaxIndexCount];
        agl::BuildPrimitiveCylinderVertices(v, &vb);
        const uint32_t n = agl::BuildPrimitiveCylinderIndices(false, 1, i, agl::PrimitiveCylinderMaxIndexCount, &ib);
        verts.assign((const uint8_t*)v, (const uint8_t*)v + sizeof v), index.assign((const uint8_t*)i, (const uint8_t*)(i + n));
    } else {
        return false;
    }
    // (the box and the quad bind the position alone, the cylinder the position and the normal)
    const agl::PrimitiveVertexArrayDesc va = shape == 0xd ? agl::BuildPrimitiveCylinderVertexArray(vb) : agl::BuildPrimitiveBoxVertexArray(vb);
    for (int k = 0; k < 16; k++) {
        const uint32_t w = va.attribs[k].format | va.attribs[k].offset << 8 | (uint32_t)(va.attribs[k].stream & 0x1f) << 27;
        const uint32_t s[2] = {va.streams[k].stride, va.streams[k].divisor};
        std::memcpy(out.attribs + 4 * k, &w, 4), std::memcpy(out.streams + 8 * k, s, 8);
    }
    out.vertex.push_back(std::move(verts));
    out.index = std::move(index);
    out.index_count = ib.count, out.index_type = ib.indexType, out.mode = ib.primitive;
    return true;
}

bool water_primitive_check(uint32_t shape, const SceneInputs::WaterPrimitive& port, const SceneInputs::WaterPrimitive& engine,
                           long long present) {
    char item[64];
    auto check = [&](const char* what, const void* a, size_t an, const void* e, size_t en) {
        std::snprintf(item, sizeof item, "water primitive %#x %s", shape, what);
        return port_check(item, present, a, an, e, en);
    };
    const uint32_t pc[4] = {(uint32_t)port.vertex.size(), port.index_count, port.index_type, port.mode};
    const uint32_t ec[4] = {(uint32_t)engine.vertex.size(), engine.index_count, engine.index_type, engine.mode};
    bool ok = check("counts", pc, sizeof pc, ec, sizeof ec);
    ok &= check("attributes", port.attribs, sizeof port.attribs, engine.attribs, sizeof engine.attribs);
    ok &= check("streams", port.streams, sizeof port.streams, engine.streams, sizeof engine.streams);
    for (size_t k = 0; k < port.vertex.size() && k < engine.vertex.size(); k++)
        ok &= check("vertices", port.vertex[k].data(), port.vertex[k].size(), engine.vertex[k].data(), engine.vertex[k].size());
    ok &= check("indices", port.index.data(), port.index.size(), engine.index.data(), engine.index.size());
    if (!ok) {
        std::string t;
        char c[32];
        for (int k = 0; k < 16; k++) {
            uint32_t a, s[2];
            std::memcpy(&a, engine.attribs + 4 * k, 4), std::memcpy(s, engine.streams + 8 * k, 8);
            if (a || s[0] || s[1]) std::snprintf(c, sizeof c, " %d:%08x/%u/%u", k, a, s[0], s[1]), t += c;
        }
        std::fprintf(stderr, "hr: water primitive %#x: the engine's attributes / streams:%s\n", shape, t.c_str());
    }
    return ok;
}

}  // namespace hr
