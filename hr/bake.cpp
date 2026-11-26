// A map's baked lighting (bake.h).
#include "bake.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>

#include "byml.h"
#include "model.h"

namespace hr {

namespace {
// (the record layout of storage_block_create 0x80c4e250: R records per slot and data element, S slots, K data elements;
// bake_records_first_index 0x80c4e570 = R·slot + R·S·k + 1. STOPGAP(bake-record-layout): R = 0x1600, S = 16, K = 2 are
// Kokiri's capture (C); the config writer is U)
constexpr uint32_t kR = 0x1600, kS = 16, kK = 2;
}  // namespace

bool Bake::load(Device& dev, Pool& pool, Assets& assets, const Stream& st, std::string& error) {
    unload();
    dev_ = &dev, pool_ = &pool;
    // (the grid mode's files and slots, bake_scene_stream_update 0x8083fba0 (light-probes.md "Recipe: which bake files
    // load, and their slots"); mode 1, one <scene>.bkres, is not read)
    const std::string cfg_rel = "Game/BakeSceneLayerConfig/" + st.base + ".game__bake__SceneLayerConfig.bgyml";
    std::vector<uint8_t> cfg_bytes;
    BymlNode cfg;
    if (!assets.romfs->read(cfg_rel, cfg_bytes, nullptr) || !byml_read(cfg_bytes, cfg) || !cfg.get("Grid")) {
        notes.push_back(cfg_rel + ": none, no bake files (the grid mode's index)");
        return true;
    }
    if (!st.have_ref) {
        notes.push_back("no reference position (STOPGAP(bake-ref-player)): no bake files");
        return true;
    }
    // (p5: the position snapped to 5 units (0x8083ff28..); n: the window width, 3 with IsEnableBakeTextureLOD, else 4)
    const int n = st.texture_lod ? 3 : 4;
    float p5[2];
    int F[2], G[2];
    float half[2];
    for (int a = 0; a < 2; a++) {
        p5[a] = std::floor(st.ref[a] * 0.2f + 0.5f) * 5.0f;
        F[a] = ((int)(p5[a] + 62.0f - (float)((125 * n) >> 1)) - st.min[a]) / 125;
        G[a] = ((int)(p5[a] + 500.0f - 500.0f * n) - st.min[a]) / 1000;
        half[a] = (float)(st.max[a] - st.min[a]) / 2;
    }
    auto inside = [&](const float c[2]) { return c[0] >= st.min[0] && c[0] <= st.max[0] && c[1] >= st.min[1] && c[1] <= st.max[1]; };
    auto dist = [&](const float c[2]) { return std::max(std::hypot(p5[0] - c[0], p5[1] - c[1]), 1.0f); };
    struct Cand {
        std::string file;
        float k1;
        int k2;
    };
    std::vector<Cand> cands;
    // (1: the Grid entries in file order, the fine files <scene>_G_<X>_<Z>; 125-unit cells)
    for (const BymlNode& e : cfg.get("Grid")->items) {
        const BymlNode *x = e.get("X"), *z = e.get("Z"), *ld = e.get("LoadDistance");
        if (!x || !z || cands.size() >= 32) continue;
        const int X = (int)x->num, Z = (int)z->num;
        const float load = ld ? (float)ld->num : 0, c[2] = {X * 125 - half[0] + 62.5f, Z * 125 - half[1] + 62.5f};
        if (!inside(c)) continue;
        const float d = dist(c);
        if (load <= 0 && X >= F[0] && X < F[0] + n && Z >= F[1] && Z < F[1] + n) cands.push_back({"_G_" + std::to_string(X) + "_" + std::to_string(Z), 1 / d, 1});
        else if (load > 0 && d <= load) cands.push_back({"_G_" + std::to_string(X) + "_" + std::to_string(Z), 1 / d + 2, 1});
    }
    // (2: with IsEnableBakeTextureLOD, the level-1 window, Z outer and X inner, <scene>_G1_<X>_<Z>; 1000-unit cells
    // (0x80840bd0..0x80840cdc). The config's named list (3) is in no shipped config; the manager's byte +0x2b5 entry
    // (4) is not set in the Hyrule Field run (its slot table has no such file) and is not made here)
    if (st.texture_lod)
        for (int Z = G[1]; Z < G[1] + n; Z++)
            for (int X = G[0]; X < G[0] + n && cands.size() < 32; X++) {
                const float c[2] = {X * 1000 - half[0] + 500.0f, Z * 1000 - half[1] + 500.0f};
                if (inside(c)) cands.push_back({"_G1_" + std::to_string(X) + "_" + std::to_string(Z), 1 / dist(c), 0});
            }
    // (bake_stream_candidates_sort 0x80842640: by the second key, then the first, both descending; an insertion sort
    // below 24 entries, so equal keys keep their creation order (I above 24: not stable there))
    std::stable_sort(cands.begin(), cands.end(), [](const Cand& l, const Cand& r) { return l.k2 != r.k2 ? l.k2 > r.k2 : l.k1 > r.k1; });
    if (cands.size() > 16) cands.resize(16);
    // (the slots: STOPGAP(bake-load-order), a fresh scene whose loads complete in request order: the i-th wanted file
    // that loads takes slot i, the first free one (bake_records_register 0x80c4e67c))
    records.assign(32ull * (1 + (size_t)kR * kS * kK), 0);   // (record 0: all zeros)
    // (the sampler the game's records name: 258, linear and clamped (C: texdump2_sage's handle 0x102007bd); the mips
    // filtered linearly (I: the bake textures have one mip, so the mip filter is not used))
    VkSamplerCreateInfo si{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    si.magFilter = si.minFilter = VK_FILTER_LINEAR, si.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    si.addressModeU = si.addressModeV = si.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    si.maxLod = VK_LOD_CLAMP_NONE;
    const uint32_t sampler = (uint32_t)std::max(0, pool.add_sampler(si));
    for (const Cand& c : cands) {
        const std::string rel = "Bake/Scene/" + st.base + c.file + ".bkres.zs";
        std::vector<uint8_t> sarc;
        std::vector<SarcEntry> entries;
        if (!assets.romfs->read(rel, sarc, nullptr)) {
            notes.push_back(rel + ": wanted, not in the romfs (no slot taken)");
            continue;
        }
        if (!sarc_entries(sarc, entries)) return error = rel + ": not a SARC", false;
        const auto it = std::find_if(entries.begin(), entries.end(), [](const SarcEntry& e) { return e.name == "bkdat.byaml"; });
        if (it == entries.end()) return error = rel + ": no bkdat.byaml", false;
        BymlNode root;
        if (!byml_read(std::vector<uint8_t>(sarc.begin() + it->offset, sarc.begin() + it->offset + it->size), root))
            return error = rel + ": bkdat.byaml is not a BYML file", false;
        File f;
        f.slot = (uint32_t)files_.size();
        f.name = rel;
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
                    x.id = upload_store_texture(dev, pool, assets, t.str, x.image, desc, why);
                    notes.push_back("bake texture " + t.str + ": " + (x.id >= 0 ? desc : why));
                    if (x.id >= 0) textures_.push_back(x), tx->second = x.id;
                }
                handles.push_back(tx->second >= 0 ? Pool::handle(tx->second, sampler) : 0);
            }
            // (Bᵢ = W+0x28 = 1 + R·slot + R·S·i (storage_block_create 0x80c4e4d4 / 0x80c4e50c); a model element's
            // records start at Bᵢ + ME+0x20, the prefix sum of the earlier elements' OriginalMaterialCount
            // (bake_data_element_parse 0x805cdfa8, 0x805ce1d0))
            const uint32_t base = 1 + kR * f.slot + kR * kS * (uint32_t)i;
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
        if (files_.size() == kS) break;
    }
    // (the bind order: bake_resource_list_add 0x806ade50 heap-sorts the registered files by LevelOfDetail, ascending, and
    // bake_entry_bind 0x80431560 takes the first that holds the Guid. Inside one level the heap sort's order is U (I: slot
    // order); no Hyrule Field Guid is in two files of one level)
    std::stable_sort(files_.begin(), files_.end(), [](const File& l, const File& r) { return l.lod < r.lod; });
    return true;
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
    dev_ = nullptr, pool_ = nullptr;
}

}  // namespace hr
