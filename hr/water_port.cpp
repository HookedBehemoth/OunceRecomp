// The water-volume list through gsys::BuildWaterVolumeViewList: water_port.h.
#include "water_port.h"
#include "stand_in.h"

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <cstring>

#include "agl/agl_PrimitiveShape.h"
#include "gsys/gsys_ModelComponent.h"
#include "gsys/gsys_Water.h"
#include "port_check.h"
#include "scene_view_jobs.h"
#include "sead/sead_Frustum.h"

namespace hr {
namespace {

/// A physics shape with the answers the game's gave
struct HandedShape : gsys::PhysicsShape {
    const SceneInputs::WaterListInputs::Item::Body* body = nullptr;
};

}  // namespace
}  // namespace hr

// The physics of hr: what the game's shapes answered
namespace gsys {

s32 PhysicsShape::GetKind() const { return static_cast<const hr::HandedShape*>(this)->body->kind; }

void PhysicsShape::CalcBox(sead::BoundBox3f* pBox) const {
    const float (&box)[6] = static_cast<const hr::HandedShape*>(this)->body->box;
    pBox->min = {box[0], box[1], box[2]};
    pBox->max = {box[3], box[4], box[5]};
}

// (the volumes' bodies are found by the game's rays, whose results are handed over: hr casts none)
PhysicsBody* PhysicsWorld::CastWaterRay(const nn::util::Float3&, const nn::util::Float3&, WaterRay) { HR_STAND_IN(); return nullptr; }
s32 PhysicsBodyPool::MakeHandle(PhysicsBody&) { return NoHandle; }

}  // namespace gsys

namespace hr {

namespace {

constexpr uint32_t kVolumes = 0x60, kCopies = 2, kAligned = 0x100, kTableBytes = kVolumes * 16;

/// A model of the inputs: its world matrix as handed over
struct InputModel final : gsys::WaterVolumeModel {
    void GetWorldMatrix(nn::util::MatrixRowMajor4x3f* out, const nn::util::MatrixRowMajor4x3f*) const override {
        std::memcpy(out, world, sizeof *out);
    }
    const float* world = nullptr;  // (12 floats)
    nn::util::Float4 sphere{};
};

/// One uniform object over host memory: 2 copies of `size` bytes, each at a multiple of the alignment, member 0 at offset 0
struct HostBlock {
    agl::UniformBlockMember member;
    agl::UniformBlockLayout layout{&member};
    agl::detail::MemoryPool pool;
    agl::GPUMemBlockBase memory;
    std::vector<uint8_t> bytes;

    void init(agl::UniformBlock& g, uint32_t size) {
        bytes.assign((((size_t)size + kAligned - 1) / kAligned * kAligned) * kCopies, 0);
        pool.InitializeMapped(bytes.data(), 0);
        memory.SetUp(bytes.data(), &pool, bytes.size());
        g.SetLayout(&layout);
        g.SetMemBlock(&memory);
        g.SetSize(size);
        g.SetElementCount(1);
        g.SetCopies(kCopies);  // (the current one 0: the list's flip takes 1)
    }
};

/// The volume's matrix, sphere and kind from its body, with the engine's own function
void place_from_body(gsys::WaterVolumeItem& item, const SceneInputs::WaterListInputs::Item& in) {
    const auto& handed = in.body;
    HandedShape shape;
    shape.body = &handed;
    gsys::PhysicsBody body;
    body.pShape = &shape;
    std::memcpy(&body.matrix, handed.matrix, sizeof body.matrix);
    gsys::ModelActor actor;
    std::memcpy(actor.translation, handed.actor_translation, sizeof actor.translation);
    std::memcpy(actor.rows, handed.actor_rows, sizeof actor.rows);
    std::memcpy(actor.boxMin, handed.actor_box, sizeof actor.boxMin);
    std::memcpy(actor.boxMax, handed.actor_box + 3, sizeof actor.boxMax);
    const void* unit = item.pModelUnit;
    item.pModelUnit = handed.has_actor ? &actor : nullptr;
    item.SetFromBody(body);
    item.pModelUnit = unit;
}

/// A volume's place as hr computes it from its physics body, against the engine's
void check_body_volume(const gsys::WaterVolumeItem& computed, const SceneInputs::WaterListInputs::Item& engine, long long present) {
    struct Place {
        float world[12], sphere[4];
    } ours, theirs;
    std::memcpy(ours.world, &computed.world, sizeof ours.world);
    std::memcpy(ours.sphere, &computed.sphere, sizeof ours.sphere);
    std::memcpy(theirs.world, engine.world, sizeof theirs.world);
    std::memcpy(theirs.sphere, engine.sphere, sizeof theirs.sphere);
    char name[64];
    std::snprintf(name, sizeof name, "water volume %u from its body", engine.slot);
    port_check(name, present, &ours, sizeof ours, &theirs, sizeof theirs);
}

}  // namespace

bool water_port_list(const SceneInputs::WaterListInputs& in, WaterPortList& out, std::string& why) {
    out = {};
    if (!(in.obj_flags & gsys::WaterVolumeObject::Flag_Enabled))
        return why = "the object's pass is off (b[obj+0x290] bit 0 clear)", false;
    if (in.capacity < 0 || in.capacity > 0x1000) return why = "list capacity " + std::to_string(in.capacity), false;

    const size_t n = in.items.size();
    std::vector<gsys::WaterVolumeItem> items(n);
    std::vector<gsys::WaterVolumeItem*> item_ptrs(n);
    std::vector<gsys::ModelInstance> insts(n);
    std::vector<InputModel> models(n);
    // (a model with instances: only whether it has them is looked at)
    const gsys::ModelInstanceSet instance_set;
    static const uint8_t model_unit = 0;
    for (size_t i = 0; i < n; i++) {
        const auto& s = in.items[i];
        gsys::WaterVolumeItem& it = items[i];
        it.slot = (int32_t)s.slot;
        it.pModelUnit = s.unit != 0 ? &model_unit : nullptr;
        std::memcpy(&it.world, s.world, sizeof it.world);
        std::memcpy(&it.sphere, s.sphere, sizeof it.sphere);
        it.shapeKind = (int32_t)s.shape;
        it.flags = s.flags;
        if (s.has_body && !(s.flags & gsys::WaterVolumeItem::Flag_FromModel) && it.HasFoundBody()) {
            place_from_body(it, s);
            check_body_volume(it, s, in.present);
        }
        it.fogType = s.fog_type;
        it.causticsRatio = s.caustics;
        if (s.flags & gsys::WaterVolumeItem::Flag_FromModel) {
            InputModel& m = models[i];
            m.viewMask = s.model_view_mask;
            m.viewResult = s.model_view_result;
            m.pInstanceSet = s.model_has_set ? &instance_set : nullptr;
            std::memcpy(&m.sphere, s.model_sphere, sizeof m.sphere);
            m.pSphere = &m.sphere;
            m.world = s.model_world;
            it.pModel = &m;

            gsys::ModelInstance& vi = insts[i];
            vi.pWorldSphere = s.inst_sphere;
            std::memcpy(&vi.matrix, s.inst_matrix, sizeof vi.matrix);
            std::memcpy(&vi.scale, s.inst_scale, sizeof vi.scale);
            vi.viewMask = s.inst_view_mask;
            vi.flags = s.inst_flags;
            it.pInstance = &vi;
        }
        item_ptrs[i] = &it;
    }

    std::vector<HostBlock> memory(kVolumes);
    std::vector<agl::UniformBlock> blocks(kVolumes);
    std::vector<agl::UniformBlock*> block_ptrs(kVolumes);
    for (uint32_t k = 0; k < kVolumes; k++) {
        memory[k].init(blocks[k], sizeof(gsys::WaterVolumeBlock));
        block_ptrs[k] = &blocks[k];
    }
    std::vector<gsys::WaterVolumeItem*> listed(std::max(in.capacity, 1), nullptr);
    const uint32_t view_count = std::max<uint32_t>(in.view_count, 1);
    std::vector<gsys::WaterVolumeViewList> lists(view_count);
    const uint32_t v = in.view < in.view_count ? in.view : 0u;
    gsys::WaterVolumeViewList& list = lists[v];
    list.capacity = in.capacity;
    list.ppItems = listed.data();
    list.ppBlocks = block_ptrs.data();
    HostBlock table;
    table.init(list.table, kTableBytes);
    list.table.SetAlignment(kAligned);

    gsys::WaterVolumeObject obj;
    obj.flags = in.obj_flags;
    obj.viewCount = in.view_count;
    obj.pViewLists = lists.data();
    obj.itemCount = (int32_t)n;
    obj.ppItems = item_ptrs.data();

    SceneViewJobs jobs;
    jobs.scene().pWaterVolumes = &obj;
    jobs.set_view(in.view);
    sead::Frustum& f = jobs.frustum();
    std::memcpy(f.sidePlanes, in.side_planes, sizeof f.sidePlanes);
    std::memcpy(&f.view44, in.view_columns, sizeof f.view44);
    f.nearZ = in.near_distance;
    f.farZ = in.far_distance;

    jobs.run(gsys::ViewJob_WaterVolumes);

    out.table.assign(list.table.GetCpuAddress(), list.table.GetCpuAddress() + kTableBytes);
    for (int32_t k = 0; k < list.count; k++) {
        const gsys::WaterVolumeItem* it = list.ppItems[k];
        const size_t i = (size_t)(it - items.data());
        const auto& s = in.items[i];
        SceneInputs::WaterItem w;
        w.instance = s.instance;
        w.index = (uint32_t)it->GetIndex();
        w.fog_type = s.fog_type;
        w.caustics = s.caustics;
        w.flags = s.flags;
        std::memcpy(w.rows, s.world, sizeof w.rows);
        std::memcpy(w.sphere, s.sphere, sizeof w.sphere);
        w.shape = s.shape;
        out.items.push_back(w);
        const uint8_t* b = w.index < kVolumes ? blocks[w.index].GetCpuAddress() : nullptr;
        out.blocks.emplace_back(b ? std::vector<uint8_t>(b, b + sizeof(gsys::WaterVolumeBlock)) : std::vector<uint8_t>());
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

}  // namespace hr
