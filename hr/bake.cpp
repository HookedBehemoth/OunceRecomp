// A map's baked lighting (bake.h).
#include "bake.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "byml.h"
#include "gsys/gsys_BakeRecords.h"
#include "gsys/gsys_BakeStream.h"
#include "model.h"

namespace {
std::vector<gsys::BakeFileRequest*>* g_requests = nullptr;   // (the requests of the stream's running step, in their order)
}

// (the engine's loading thread and resource handles, which gsys::BakeStream calls: hr loads the requested files itself
// after each step)
namespace gsys {
BakeFileQueue& GetBakeFileQueue() {
    static BakeFileQueue queue;
    return queue;
}
bool BakeFileQueue::Push(BakeFileRequest& request) {
    if (g_requests) g_requests->push_back(&request);
    return g_requests != nullptr;
}
void BakeFileHandle::Release() {}
void BakeFileOwner::Destroy(void*) {}
void ReleaseResourceLoad(ResourceLoadHandle&) {}
}  // namespace gsys

namespace hr {

namespace {
// (the record layout of storage_block_create 0x80c4e250: R records per slot and data element, S slots, K data elements;
// bake_records_first_index 0x80c4e570 = R·slot + R·S·k + 1. STOPGAP(bake-record-layout): R = 0x1600, S = 16, K = 2 are
// Kokiri's capture (C); the config writer is U)
constexpr uint32_t kR = 0x1600, kS = 16, kK = 2;
}  // namespace

/// The streaming of one map: libs' stream with the map's parameters and the config's entries, and its slots
struct Bake::Streaming {
    Stream params;
    gsys::GameBancParam stage;
    gsys::GameBancParamResource stage_resource, config_resource;
    gsys::BakeSceneLayerConfig config;
    std::vector<gsys::BakeGridEntry> entries;
    std::vector<const gsys::BakeGridEntry*> entry_list;
    u8 used[kS] = {};
    gsys::BakeFileKey keys[kS];
    gsys::BakeFileSlot slots[kS];
    gsys::BakeStream stream;
};
Bake::Bake() = default;
Bake::~Bake() { unload(); }

bool Bake::start(Device& dev, Pool& pool, Assets& assets, const Stream& st) {
    unload();
    dev_ = &dev, pool_ = &pool, assets_ = &assets;
    // (mode 1, one <scene>.bkres, is not read)
    const std::string cfg_rel = "Game/BakeSceneLayerConfig/" + st.base + ".game__bake__SceneLayerConfig.bgyml";
    std::vector<uint8_t> cfg_bytes;
    BymlNode cfg;
    if (!assets.romfs->read(cfg_rel, cfg_bytes, nullptr) || !byml_read(cfg_bytes, cfg) || !cfg.get("Grid")) {
        notes.push_back(cfg_rel + ": none, no bake files (the grid mode's index)");
        return false;
    }
    streaming_ = std::make_unique<Streaming>();
    Streaming& s = *streaming_;
    s.params = st;
    for (int a = 0; a < 2; a++) s.stage.worldAabbMin[2 * a] = st.min[a], s.stage.worldAabbMax[2 * a] = st.max[a];
    s.stage.isEnableBakeTextureLOD = st.texture_lod;
    s.stage.ownWorldAabbMin = s.stage.ownWorldAabbMax = s.stage.ownIsEnableBakeTextureLOD = 1;
    s.stage_resource.pParam = &s.stage;
    // (the config's named list is in no shipped config)
    for (const BymlNode& e : cfg.get("Grid")->items) {
        const BymlNode *x = e.get("X"), *z = e.get("Z"), *ld = e.get("LoadDistance");
        if (!x || !z) continue;
        gsys::BakeGridEntry& entry = s.entries.emplace_back();
        entry.x = (int)x->num, entry.z = (int)z->num, entry.loadDistance = ld ? (float)ld->num : 0.0f;
        entry.ownX = entry.ownZ = entry.ownLoadDistance = 1;
    }
    for (const gsys::BakeGridEntry& e : s.entries) s.entry_list.push_back(&e);
    s.config.grid.count = (u32)s.entry_list.size(), s.config.grid.ppObjs = s.entry_list.data();
    s.config.ownGrid = s.config.ownNamed = 1;
    s.config_resource.pParam = reinterpret_cast<const gsys::GameBancParam*>(&s.config);   // (the handle's object is the config)
    s.stream.pStage = &s.stage_resource, s.stream.pConfig = &s.config_resource;
    s.stream.mode = gsys::BakeStream::Mode_Grid;
    s.stream.path.copy(("Bake/Scene/" + st.base + "_%s_%u_%u.bkres").c_str());
    s.stream.slotUsed.setBuffer(kS, s.used), s.stream.slotKeys.setBuffer(kS, s.keys), s.stream.slots.setBuffer(kS, s.slots);
    records.assign(32ull * (1 + (size_t)kR * kS * kK), 0);   // (record 0: all zeros)
    // (the sampler the game's records name: 258, linear and clamped (C: texdump2_sage's handle 0x102007bd); the mips
    // filtered linearly (I: the bake textures have one mip, so the mip filter is not used))
    VkSamplerCreateInfo si{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    si.magFilter = si.minFilter = VK_FILTER_LINEAR, si.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    si.addressModeU = si.addressModeV = si.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    si.maxLod = VK_LOD_CLAMP_NONE;
    sampler_ = (uint32_t)std::max(0, pool.add_sampler(si));
    return true;
}

bool Bake::update(const float position[3], std::string& error) {
    changed = false;
    if (!streaming_) return true;
    Streaming& s = *streaming_;
    std::vector<gsys::BakeFileRequest*> requests;
    g_requests = &requests;
    s.stream.UpdateGrid({position[0], position[1], position[2]});
    g_requests = nullptr;
    // (the loader: an unwanted file goes first, its slot is free for the next step; then the requested ones in their order)
    for (uint32_t i = 0; i < kS; i++) {
        gsys::BakeFileSlot& slot = s.slots[i];
        if (slot.state == gsys::BakeFileSlot::State_Free || slot.isWanted) continue;
        slot.request.name.terminate();
        drop_file(slot.request.name.cstr());
        slot.request.state = gsys::BakeFileRequest::State::Idle, slot.request.name.clear();
        slot.state = gsys::BakeFileSlot::State_Free;
    }
    for (gsys::BakeFileRequest* r : requests) {
        r->state = gsys::BakeFileRequest::State::Loaded;
        if (!load_file(r->name.cstr(), error)) return false;
    }
    return true;
}

bool Bake::load(Device& dev, Pool& pool, Assets& assets, const Stream& st, std::string& error) {
    if (!start(dev, pool, assets, st)) return true;
    if (!st.have_ref) {
        notes.push_back("no reference position (STOPGAP(bake-ref-player)): no bake files");
        return true;
    }
    const float p[3] = {st.ref[0], 0, st.ref[1]};
    return update(p, error);
}

bool Bake::load_file(const std::string& path, std::string& error) {
    const std::string rel = path + ".zs";
    std::vector<uint8_t> sarc;
    std::vector<SarcEntry> entries;
    if (!assets_->romfs->read(rel, sarc, nullptr)) {
        notes.push_back(rel + ": wanted, not in the romfs (no slot taken)");
        return true;
    }
    if (!sarc_entries(sarc, entries)) return error = rel + ": not a SARC", false;
    const auto it = std::find_if(entries.begin(), entries.end(), [](const SarcEntry& e) { return e.name == "bkdat.byaml"; });
    if (it == entries.end()) return error = rel + ": no bkdat.byaml", false;
    BymlNode root;
    if (!byml_read(std::vector<uint8_t>(sarc.begin() + it->offset, sarc.begin() + it->offset + it->size), root))
        return error = rel + ": bkdat.byaml is not a BYML file", false;
    File f;
    // (the record slot: the first free one (bake_records_register 0x80c4e67c))
    while (std::any_of(files_.begin(), files_.end(), [&](const File& o) { return o.slot == f.slot; })) f.slot++;
    if (f.slot >= kS) return true;
    f.name = path;
    gsys::BakeRecordManager layout;
    layout.recordsPerSlot = kR, layout.recordsPerElement = kR * kS;
    const BymlNode* lod = root.get("LevelOfDetail");
    f.lod = lod ? (int)lod->num : 0;   // (resource +0x30, a signed byte (f_8069c900 0x8069cbe4))
    const BymlNode* elements = root.get("DataElements");
    // (data element i < 2 gives word i (bake_entry_resolve 0x80431960): in every shipped file element 0 is
    // DataType 3 (the AO / shadow textures, c4 +0x84) and element 1 DataType 5 (the SH irradiance, +0x88))
    for (size_t i = 0; elements && i < elements->items.size() && i < kK; i++) {
        const BymlNode& de = elements->items[i];
        const BymlNode* names = de.get("TextureNames");
        const BymlNode* models = de.get("ModelElements");
        if (!names || !models) continue;
        std::vector<uint32_t> handles;
        for (const BymlNode& t : names->items) {
            auto [tx, fresh] = by_name_.try_emplace(t.str, -1);
            if (fresh) {
                Tex x;
                std::string desc, why;
                x.id = upload_store_texture(*dev_, *pool_, *assets_, t.str, x.image, desc, why);
                notes.push_back("bake texture " + t.str + ": " + (x.id >= 0 ? desc : why));
                if (x.id >= 0) textures_.push_back(x), tx->second = x.id;
            }
            if (tx->second >= 0) f.textures.push_back(t.str);
            handles.push_back(tx->second >= 0 ? Pool::handle(tx->second, sampler_) : 0);
        }
        // (Bᵢ = W+0x28 = 1 + R·slot + R·S·i (storage_block_create 0x80c4e4d4 / 0x80c4e50c); a model element's
        // records start at Bᵢ + ME+0x20, the prefix sum of the earlier elements' OriginalMaterialCount
        // (bake_data_element_parse 0x805cdfa8, 0x805ce1d0))
        const uint32_t base = (uint32_t)layout.GetFirstRecord((int)f.slot, (int)i);
        uint32_t prefix = 0;
        for (const BymlNode& me : models->items) {
            const BymlNode* guid = me.get("Guid");
            const BymlNode* count = me.get("OriginalMaterialCount");
            const BymlNode* mats = me.get("MaterialElements");
            const uint32_t cnt = count ? (uint32_t)count->num : 0;
            if (guid && mats && cnt && prefix + cnt <= kR) {
                const std::string& g = guid->str;
                const uint64_t hash = std::strtoull(g.substr(0, g.find('_')).c_str(), nullptr, 10);
                f.prefix[i].try_emplace(hash, prefix);
                // (bake_records_fill 0x83ad7f40 (0x83ad7f70..0x83ad8020): the slots 0 .. OriginalMaterialCount - 1 in
                // order, walking the MaterialElements in their file order: a slot the current element's
                // OriginalMaterialIndex names gets that element's record and the walk moves on (0x83ad7f88..0x83ad7fd4);
                // any other slot gets TexcoordScale (1, 1), TexcoordOffset (0, 0) and handles 0 (0x83ad8008..0x83ad800c).
                // A record: +0 scale, +8 offset, +16 the TextureIndex handle, +24 the TextureIndex1 handle, each handle 0
                // for an index past TextureNames (unsigned compare: -1 is none; 0x83ad7fa8, 0x83ad7fbc). A model whose walk
                // does not use up its elements fails the fill (0x83ad8018..0x83ad8048, return 0; its caller's handling is
                // not traced): noted, its records kept as written)
                const float unit[4] = {1, 1, 0, 0};
                size_t k = 0;
                for (uint32_t m_slot = 0; m_slot < cnt; m_slot++) {
                    uint8_t* r = records.data() + 32ull * (base + prefix + m_slot);
                    const BymlNode* m = k < mats->items.size() ? &mats->items[k] : nullptr;
                    const BymlNode *idx = m ? m->get("OriginalMaterialIndex") : nullptr, *sc = m ? m->get("TexcoordScale") : nullptr,
                                   *of = m ? m->get("TexcoordOffset") : nullptr;
                    if (!idx || !sc || !of || idx->num != (double)m_slot) {
                        std::memcpy(r, unit, 16);
                        continue;
                    }
                    k++;
                    auto fl = [](const BymlNode* v, const char* key) {
                        const BymlNode* x = v->get(key);
                        return x ? (float)x->num : 0.0f;
                    };
                    const float stv[4] = {fl(sc, "X"), fl(sc, "Y"), fl(of, "X"), fl(of, "Y")};
                    std::memcpy(r, stv, 16);
                    for (auto [key, at] : {std::pair<const char*, uint32_t>{"TextureIndex", 16}, {"TextureIndex1", 24}}) {
                        const BymlNode* ti = m->get(key);
                        if (ti && ti->num >= 0 && ti->num < handles.size()) std::memcpy(r + at, &handles[(size_t)ti->num], 4);
                    }
                }
                if (k != mats->items.size())
                    notes.push_back(rel + ": " + g + ": bake_records_fill's walk used " + std::to_string(k) + " of " +
                                    std::to_string(mats->items.size()) + " MaterialElements (the game's fill fails)");
            } else if (cnt && prefix + cnt > kR)
                notes.push_back(rel + ": element " + std::to_string(i) + " past R records, the rest not filled");
            prefix += cnt;
        }
    }
    notes.push_back(rel + ": slot " + std::to_string(f.slot) + ", LevelOfDetail " + std::to_string(f.lod) + ", " +
                    std::to_string(f.prefix[0].size()) + " models");
    files_.push_back(std::move(f));
    changed = true;
    // (the bind order: bake_resource_list_add 0x806ade50 heap-sorts the registered files by LevelOfDetail, ascending, and
    // bake_entry_bind 0x80431560 takes the first that holds the Guid. Inside one level the heap sort's order is U (I: slot
    // order); no Hyrule Field Guid is in two files of one level)
    std::stable_sort(files_.begin(), files_.end(), [](const File& l, const File& r) { return l.lod < r.lod; });
    return true;
}

void Bake::drop_file(const std::string& path) {
    const auto it = std::find_if(files_.begin(), files_.end(), [&](const File& f) { return f.name == path; });
    if (it == files_.end()) return;
    for (uint32_t i = 0; i < kK; i++)
        std::fill_n(records.begin() + 32ull * (1 + kR * it->slot + kR * kS * i), 32ull * kR, 0);
    const std::vector<std::string> gone = std::move(it->textures);
    notes.push_back(path + ": left slot " + std::to_string(it->slot));
    files_.erase(it);
    changed = true;
    bool idle = false;
    for (const std::string& name : gone) {
        const auto t = by_name_.find(name);
        if (t == by_name_.end() || t->second < 0) continue;
        if (std::any_of(files_.begin(), files_.end(), [&](const File& f) { return std::count(f.textures.begin(), f.textures.end(), name) != 0; })) continue;
        if (!idle) vkDeviceWaitIdle(dev_->device), idle = true;
        const auto tex = std::find_if(textures_.begin(), textures_.end(), [&](const Tex& x) { return x.id == t->second; });
        if (tex != textures_.end()) {
            pool_->remove_image(tex->id);
            dev_->free_image(tex->image);
            textures_.erase(tex);
        }
        by_name_.erase(t);
    }
}

bool Bake::words(uint64_t hash, uint32_t& w84, uint32_t& w88) const {
    // (bake_entry_bind 0x80431560 (0x80431658..0x804317c4): the first file of the list whose data element 0 or 1 holds
    // the Guid and passes bake_entry_material_check 0x80431090, STOPGAP(bake-material-check): taken to pass. Then
    // bake_entry_words_build 0x83b0e200: word i = 0x80000000 | (Bᵢ + ME+0x20), the reset value 0x02000000 for an
    // element that does not hold it. False: no file holds it, the entry stays unbound)
    for (const File& f : files_) {
        if (!f.prefix[0].count(hash) && !f.prefix[1].count(hash)) continue;
        uint32_t w[2];
        for (uint32_t i = 0; i < kK; i++) {
            const auto it = f.prefix[i].find(hash);
            w[i] = it == f.prefix[i].end() ? 0x02000000u : 0x80000000u | (1 + kR * f.slot + kR * kS * i + it->second);
        }
        w84 = w[0], w88 = w[1];
        return true;
    }
    return false;
}

void Bake::unload() {
    if (dev_) {
        vkDeviceWaitIdle(dev_->device);
        for (Tex& t : textures_) {
            pool_->remove_image(t.id);
            dev_->free_image(t.image);
        }
    }
    textures_.clear(), by_name_.clear(), files_.clear(), records.clear(), notes.clear();
    streaming_.reset();
    dev_ = nullptr, pool_ = nullptr, assets_ = nullptr;
}

}  // namespace hr
