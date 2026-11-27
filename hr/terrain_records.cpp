// The terrain drawn from the engine's selection (terrain_records.h)
#include "terrain_records.h"

#include <algorithm>
#include <bit>
#include <cstdio>
#include <cstring>
#include <unordered_map>

#include "port/terrain/ground_draw.h"
#include "terrain_port.h"

namespace hr::port::terrain {

// (the engine functions ground_draw calls, for the stage TerrainStage builds: hr's block buffers are host memory with
// blocks at 0x100-byte steps; the meshes are the default grid draws (their counts the hand-over's); the index buffers
// have no GPU address on the host, the draw's index_address is not used)
uint32_t tera_uniform_buffer_alignment(TeraUniformBuffer* b) {
    const uint32_t given = hr::terrain_port_alignment(b);   // (a buffer of terrain_port_select: the call's value)
    return given ? given : 0x100;
}
uint64_t nvn_buffer_get_address(const void*) { return 0; }
bool tera_mesh_vfunc_is_default(const TeraGridMesh*, uint32_t) { return true; }

}  // namespace hr::port::terrain

namespace hr {

using namespace port::terrain;

namespace {

constexpr uint32_t kBlockAlign = 0x100;
uint32_t aligned(uint32_t size) { return (size + kBlockAlign - 1u) & ~(kBlockAlign - 1u); }

uint64_t get_u64(const uint8_t* p) {
    uint64_t v;
    std::memcpy(&v, p, 8);
    return v;
}

}  // namespace

struct TerrainStage::Impl {
    std::vector<uint64_t> stage_words = std::vector<uint64_t>(0x470 / 8);   // (TeraGroundStage, 8-byte aligned)
    std::vector<TeraRecord> records;
    std::vector<TeraRecord*> record_ptrs;
    std::vector<TeraSeam> seams;
    std::vector<TeraSeam*> seams_z, seams_x;
    std::vector<TeraNode> nodes;
    std::vector<TeraResource> resources;
    std::vector<TeraResource*> resource_ptrs;
    std::vector<TeraDescriptor> descriptors;
    std::vector<TeraDescriptor*> descriptor_ptrs;
    std::vector<TeraTextureEntry> entries;
    std::vector<TeraSeamPair> pairs;
    std::vector<uint8_t> record_blocks, seam_blocks;
    std::vector<uint64_t> mask;
    TeraIndexBuffer index_buffer{};
    TeraGridMesh meshes[6]{};
    TeraGridMesh* mesh_ptrs[6]{};
    uint8_t pass = 0, scene_flags_21 = 0;
    bool cascades_disabled = false;
    uint32_t resolution = 0;

    TeraGroundStage* stage() { return reinterpret_cast<TeraGroundStage*>(stage_words.data()); }
    TeraGroundStagePost* post() { return reinterpret_cast<TeraGroundStagePost*>(stage_words.data()); }
    TeraGroundStageDraw* pools() { return reinterpret_cast<TeraGroundStageDraw*>(stage_words.data()); }
};

TerrainStage::TerrainStage() : m_(std::make_unique<Impl>()) {}
TerrainStage::~TerrainStage() = default;

const std::vector<uint8_t>& TerrainStage::record_blocks() const { return m_->record_blocks; }
const std::vector<uint8_t>& TerrainStage::seam_blocks() const { return m_->seam_blocks; }

std::array<int, 6> TerrainStage::entry_levels(int record) const {
    std::array<int, 6> out;
    out.fill(-1);
    if (record < 0 || (size_t)record >= m_->records.size() || !m_->records[record].unk_78) return out;
    const TeraTextureEntry* e = reinterpret_cast<const TeraTextureEntry*>(m_->records[record].unk_78);
    auto level = [](const TeraNode* n) { return n ? (int)(n->bits & 0x0f) : -1; };
    out[0] = level(e->main.node);
    for (int j = 0; j < 5; j++) out[1 + j] = level(e->extras[j].node);
    return out;
}

bool TerrainStage::build(const SceneInputs::TerrainSelection& sel, std::string& error) {
    m_ = std::make_unique<Impl>();
    Impl& m = *m_;
    char why[160];

    // (the nodes and their resources: the pointers fixed once every vector has its final size)
    size_t resource_total = 0;
    for (const auto& n : sel.nodes) resource_total += (size_t)std::popcount(n.resource_mask);
    m.nodes.resize(sel.nodes.size());
    m.resources.resize(resource_total);
    m.resource_ptrs.resize(resource_total);
    std::unordered_map<uint64_t, TeraNode*> node_at;
    for (size_t i = 0; i < sel.nodes.size(); i++) node_at[sel.nodes[i].guest] = &m.nodes[i];
    auto node_of = [&](uint64_t guest, TeraNode*& out) {
        if (guest == 0) return out = nullptr, true;
        const auto it = node_at.find(guest);
        if (it == node_at.end()) return false;
        out = it->second;
        return true;
    };
    size_t r = 0;
    for (size_t i = 0; i < sel.nodes.size(); i++) {
        const auto& src = sel.nodes[i];
        TeraNode& n = m.nodes[i];
        n.bits = src.bits;
        n.resource_mask = src.resource_mask;
        const int present = std::popcount(src.resource_mask);
        if ((int)src.ready.size() < present) {
            std::snprintf(why, sizeof why, "terrain selection: node 0x%llx has %zu ready flags for %d resources",
                          (unsigned long long)src.guest, src.ready.size(), present);
            return error = why, false;
        }
        if (!node_of(src.parent, n.parent)) {
            std::snprintf(why, sizeof why, "terrain selection: node 0x%llx's parent 0x%llx is not handed over",
                          (unsigned long long)src.guest, (unsigned long long)src.parent);
            return error = why, false;
        }
        n.resources = present ? &m.resource_ptrs[r] : nullptr;
        for (int k = 0; k < present; k++, r++) {
            m.resources[r].flags = src.ready[k] ? (uint32_t)ResourceFlag::kReady : 0u;
            m.resource_ptrs[r] = &m.resources[r];
        }
    }

    // (the records: the pointers the draws read resolved, the entry +0x78 cleared (a new frame))
    m.records.resize(sel.records.size());
    m.record_ptrs.resize(sel.records.size());
    std::unordered_map<uint64_t, TeraRecord*> record_at;
    uint32_t max_index = 0;
    for (size_t i = 0; i < sel.records.size(); i++) {
        const auto& src = sel.records[i];
        TeraRecord& rec = m.records[i];
        std::memcpy(&rec, src.bytes, sizeof rec);
        TeraNode *node, *main;
        if (!node_of(get_u64(src.bytes + 0x38), node) || !node_of(get_u64(src.bytes + 0x28), main)) {
            std::snprintf(why, sizeof why, "terrain selection: record %u's node is not handed over", rec.index);
            return error = why, false;
        }
        rec.node = node;
        std::memcpy(&rec.unk_28, &main, sizeof main);
        for (TeraRecord*& nb : rec.neighbours) nb = nullptr;
        rec.unk_78 = 0;
        record_at[src.guest] = &rec;
        m.record_ptrs[i] = &rec;
        max_index = std::max<uint32_t>(max_index, rec.index);
    }

    // (the seams: both lists in one vector, the record pointers resolved, the pair +0x18 cleared)
    m.seams.resize(sel.seams_z.size() + sel.seams_x.size());
    uint32_t max_seam = 0;
    for (size_t i = 0; i < m.seams.size(); i++) {
        const bool z = i < sel.seams_z.size();
        const auto& src = z ? sel.seams_z[i] : sel.seams_x[i - sel.seams_z.size()];
        TeraSeam& s = m.seams[i];
        std::memcpy(&s, src.bytes, sizeof s);
        const auto a = record_at.find(get_u64(src.bytes + 0x08)), b = record_at.find(get_u64(src.bytes + 0x10));
        if (a == record_at.end() || b == record_at.end()) {
            std::snprintf(why, sizeof why, "terrain selection: seam %u's records are not handed over", s.index);
            return error = why, false;
        }
        s.record = a->second, s.neighbour = b->second, s.unk_18 = 0;
        (z ? m.seams_z : m.seams_x).push_back(&s);
        max_seam = std::max<uint32_t>(max_seam, s.index);
    }

    m.descriptors.resize(sel.extra_slots.size());
    for (size_t k = 0; k < sel.extra_slots.size(); k++) {
        m.descriptors[k].slot = sel.extra_slots[k];
        m.descriptor_ptrs.push_back(&m.descriptors[k]);
    }

    m.entries.resize(sel.records.size());
    m.pairs.resize(m.seams.size());
    m.record_blocks.assign((size_t)(max_index + 1) * aligned(sel.record_block_size), 0);
    m.seam_blocks.assign((size_t)(max_seam + 1) * aligned(sel.seam_block_size), 0);
    m.mask = sel.mask;
    m.mask.resize(std::max<size_t>(m.mask.size(), (size_t)(max_index >> 5) + 1), 0);

    TeraGroundStage* st = m.stage();
    st->record_count = (int32_t)m.record_ptrs.size();
    st->record_capacity = st->record_count;
    st->records = m.record_ptrs.data();
    st->extra_descriptor_count = (int32_t)m.descriptor_ptrs.size();
    st->extra_descriptors = m.descriptor_ptrs.data();
    TeraGroundStagePost* P = m.post();
    std::memcpy(reinterpret_cast<uint8_t*>(P) + 0x230, sel.post, sizeof sel.post);
    P->seams_z = {(int32_t)m.seams_z.size(), (int32_t)m.seams_z.size(), m.seams_z.data()};
    P->seams_x = {(int32_t)m.seams_x.size(), (int32_t)m.seams_x.size(), m.seams_x.data()};
    const uint32_t sizes[2] = {sel.record_block_size, sel.seam_block_size};
    uint8_t* bases[2] = {m.record_blocks.data(), m.seam_blocks.data()};
    for (int b = 0; b < 2; b++) {
        TeraUniformBuffer& u = P->buffers[b];
        u.size = sizes[b];
        u.base = reinterpret_cast<uint64_t>(bases[b]);
        u.memory = nullptr, u.copies = 0, u.slot_bits = 0, u.gpu_base = 0;   // (block i at i · aligned size)
    }
    TeraGroundStageDraw* D = m.pools();
    D->entry_capacity = (uint32_t)m.entries.size(), D->entries = m.entries.data();
    D->pair_capacity = (uint32_t)m.pairs.size(), D->pairs = m.pairs.data();
    D->entry_count = 0, D->pair_count = 0;

    m.index_buffer.index_size = 2;
    for (int k = 0; k < 6; k++) {
        m.meshes[k].indices = &m.index_buffer;
        m.meshes[k].index_count = sel.mesh_index_count[k];
        m.mesh_ptrs[k] = &m.meshes[k];
    }
    m.pass = sel.pass, m.scene_flags_21 = sel.scene_flags_21, m.cascades_disabled = sel.cascades_disabled;
    m.resolution = sel.resolution;
    return true;
}

TerrainShapeDraws TerrainStage::draws(const char* material) {
    Impl& m = *m_;
    TerrainShapeDraws out;
    TeraShapeInfo info{};
    if (!tera_shape_parse(material, m.pass, &info)) return out;
    if (!tera_shape_gate(info, m.pass, m.scene_flags_21, m.cascades_disabled)) return out;
    const TeraGroundDraws g = tera_ground_draws(m.stage(), info, m.pass, m.mask.data(), m.resolution, m.mesh_ptrs);
    out.drawn = true, out.blend = g.blend, out.vertex_total = g.vertex_total;
    for (const TeraPatchDraw& d : g.draws) {
        TerrainPatch p;
        p.seam = d.kind == PatchKind::kSeam;
        p.mesh = d.mesh;
        p.base_instance = d.base_instance;
        p.record = (int32_t)(d.record - m.records.data());
        p.neighbour = d.neighbour ? (int32_t)(d.neighbour - m.records.data()) : -1;
        p.block_offset = (uint32_t)d.block_address;
        p.block_size = d.block_size;
        out.patches.push_back(p);
    }
    return out;
}

}  // namespace hr
