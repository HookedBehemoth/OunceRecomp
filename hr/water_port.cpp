// The water-volume list through the port: water_port.h.
#include "water_port.h"

#include <algorithm>
#include <cstring>
#include <cstddef>
#include <cstdio>

#include "port/water/water_volume_list.h"
#include "port_check.h"

namespace hr::port::water {

// (the engine functions the list calls, for the objects water_port_list builds: the blocks' memory is host memory
// (their CPU base a host address), no memory pools (no flush), the alignment slots the two devirtualized ones, a
// model's world matrix the handed-over result of its vfunc +0x78 (unported))
namespace {
struct ModelHolder {
    VolumeModel m;
    const float* world = nullptr;   // (12 floats)
};
}  // namespace

uint32_t gpu_block_alignment(uint64_t fn, GpuBlock& block) {
    if (fn == kUboAlignmentGet) return kUboAlignment;
    if (fn == kSsbAlignmentGet) return block.storage_alignment;
    return 0;
}
void model_world_matrix_get(uint64_t, VolumeModel& model, VolumeBlock& out, const float (*)[4]) {
    const ModelHolder& h = reinterpret_cast<const ModelHolder&>(model);
    std::memcpy(out.world, h.world, sizeof out.world);
}
void libc_memcpy_to_guest(uint64_t dst, const void* src, uint64_t n) { std::memcpy(reinterpret_cast<void*>(dst), src, n); }
void guest_store(uint64_t addr, const void* data, uint32_t n) { std::memcpy(reinterpret_cast<void*>(addr), data, n); }
uint32_t nvn_memory_pool_get_flags(uint64_t) { return 0; }
void nvn_memory_pool_flush_mapped_range(uint64_t, uint64_t, uint64_t) {}

}  // namespace hr::port::water

namespace hr {

namespace pw = port::water;

namespace {

constexpr uint32_t kVolumes = 0x60, kCopies = 2, kAligned = 0x100, kTableBytes = kVolumes * 16;

/// One uniform object over host memory: 2 copies of `size` bytes, each at a multiple of `aligned`, member 0 at offset 0
struct HostBlock {
    pw::GpuBlock g;
    port::view::MemberEntry entry{};
    port::view::MemberLayout layout{};
    port::view::BlockMemoryInner inner{};
    port::view::BlockMemory memory{};
    std::vector<uint8_t> bytes;
    size_t copy_bytes = 0;   // (one copy's size rounded up to the alignment: the port's copy stride)
    void init(uint32_t size, uint32_t aligned, uint64_t vfunc) {
        copy_bytes = ((size_t)size + aligned - 1) / aligned * aligned;
        bytes.assign(copy_bytes * kCopies, 0);
        layout.entries = &entry;
        inner.cpu_base = reinterpret_cast<uint64_t>(bytes.data());
        memory.inner = &inner;
        g.block.alignment_vfunc = vfunc;
        g.block.layout = &layout;
        g.block.memory = &memory;
        g.block.copy_size = size;
        g.block.copy_stride = 1;
        g.block.copy_state = kCopies;   // (2 copies, the current 0: the call flips to 1)
        g.storage_alignment = aligned;
    }
    const uint8_t* current() const { return bytes.data() + (size_t)(g.block.copy_state >> port::view::kCurrentCopyShift) * copy_bytes; }
};

}  // namespace

bool water_port_list(const SceneInputs::WaterListInputs& in, WaterPortList& out, std::string& why) {
    out = {};
    if (!(in.obj_flags & pw::WaterObjectFlag::kEnabled)) return why = "the object's pass is off (b[obj+0x290] bit 0 clear)", false;
    if (in.capacity < 0 || in.capacity > 0x1000) return why = "list capacity " + std::to_string(in.capacity), false;

    // (the items, their models and instances)
    const size_t n = in.items.size();
    std::vector<pw::VolumeItem> items(n);
    std::vector<pw::VolumeItem*> item_ptrs(n);
    std::vector<pw::VolumeInstance> insts(n);
    using MH = pw::ModelHolder;
    std::vector<MH> models(n);
    for (size_t i = 0; i < n; i++) {
        const auto& s = in.items[i];
        pw::VolumeItem& it = items[i];
        it.slot = s.slot;
        it.model_unit = reinterpret_cast<const void*>(s.unit);
        std::memcpy(it.world, s.world, sizeof it.world);
        std::memcpy(it.sphere, s.sphere, sizeof it.sphere);
        it.fog_type = s.fog_type, it.caustics_ratio = s.caustics, it.flags = s.flags;
        if (s.flags & pw::VolumeItemFlag::kFromModel) {
            MH& mh = models[i];
            mh.m.view_mask = s.model_view_mask, mh.m.view_result = s.model_view_result;
            mh.m.instance_set = s.model_has_set ? &mh : nullptr;   // (only tested for null)
            mh.m.sphere = s.model_sphere;
            mh.world = s.model_world;
            it.model = &mh.m;
            pw::VolumeInstance& vi = insts[i];
            vi.world_sphere = s.inst_sphere;
            std::memcpy(vi.matrix, s.inst_matrix, sizeof vi.matrix);
            std::memcpy(vi.scale, s.inst_scale, sizeof vi.scale);
            vi.view_mask = s.inst_view_mask, vi.flags = s.inst_flags;
            it.instance = &vi;
        }
        item_ptrs[i] = &it;
    }
    static_assert(offsetof(MH, m) == 0);

    // (the view's list: its item array, the 0x60 volume blocks, the table)
    std::vector<HostBlock> blocks(kVolumes);
    std::vector<pw::GpuBlock*> block_ptrs(kVolumes);
    for (uint32_t k = 0; k < kVolumes; k++) blocks[k].init(pw::kVolumeBlockSize, kAligned, pw::kUboAlignmentGet), block_ptrs[k] = &blocks[k].g;
    HostBlock table;
    table.init(kTableBytes, kAligned, pw::kSsbAlignmentGet);
    std::vector<pw::VolumeItem*> listed(std::max(in.capacity, 1), nullptr);
    const uint32_t view_count = std::max<uint32_t>(in.view_count, 1);
    std::vector<pw::ViewVolumeList> lists(view_count);
    const uint32_t v = in.view < in.view_count ? in.view : 0u;
    pw::ViewVolumeList& list = lists[v];
    list.capacity = in.capacity;
    list.items = listed.data();
    list.volume_blocks = block_ptrs.data();
    // (the table: a GpuBlock is the list's member, its memory our HostBlock's)
    list.table = table.g;

    pw::WaterVolumeObject obj;
    obj.flags = in.obj_flags;
    obj.view_count = in.view_count;
    obj.view_lists = lists.data();
    obj.item_count = (int32_t)n;
    obj.items = item_ptrs.data();

    pw::ViewFrustum f{};
    std::memcpy(f.side_planes, in.side_planes, sizeof f.side_planes);
    std::memcpy(f.view_columns, in.view_columns, sizeof f.view_columns);
    f.near_distance = in.near_distance, f.far_distance = in.far_distance;

    pw::water_volume_view_list_build(obj, in.view, f);

    // (the outputs in list order)
    table.g.block.copy_state = list.table.block.copy_state;
    out.table.assign(table.current(), table.current() + kTableBytes);
    for (int32_t k = 0; k < list.count; k++) {
        const pw::VolumeItem* it = list.items[k];
        const size_t i = (size_t)(it - items.data());
        const auto& s = in.items[i];
        SceneInputs::WaterItem w;
        w.instance = s.instance;
        w.index = it->model_unit == nullptr ? it->slot : it->slot + (uint32_t)pw::kModelIndexBase;
        w.fog_type = s.fog_type, w.caustics = s.caustics, w.flags = s.flags;
        std::memcpy(w.rows, s.world, sizeof w.rows), std::memcpy(w.sphere, s.sphere, sizeof w.sphere);
        w.shape = s.shape;
        out.items.push_back(w);
        const uint8_t* b = w.index < kVolumes ? blocks[w.index].current() : nullptr;
        out.blocks.emplace_back(b ? std::vector<uint8_t>(b, b + pw::kVolumeBlockSize) : std::vector<uint8_t>());
    }
    return true;
}

bool water_port_check(const SceneInputs::WaterListInputs& in, const std::vector<SceneInputs::WaterItem>* engine, const WaterPortList& port,
                      long long present) {
    // (an item as its fields, packed: instance, index, fog, caustics, flags, rows, sphere, shape)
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
    if (!engine) {
        std::fprintf(stderr, "hr port check: water list at present %lld: the engine's list is not handed over\n", present);
        ok = false;
    } else {
        const std::vector<uint8_t> a = pack(port.items), e = pack(*engine);
        ok &= port_check("water list", present, a.data(), a.size(), e.data(), e.size());
    }
    if (!in.blocks.empty()) {
        std::vector<uint8_t> a, e;
        for (size_t k = 0; k < port.blocks.size() && k < in.blocks.size(); k++)
            a.insert(a.end(), port.blocks[k].begin(), port.blocks[k].end()), e.insert(e.end(), in.blocks[k].begin(), in.blocks[k].end());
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

}  // namespace hr
