// A map's baked lighting (bake.h).
#include "bake.h"

#include <algorithm>
#include <cstring>
#include <filesystem>

#include "byml.h"
#include "model.h"

namespace hr {

bool Bake::load(Device& dev, Pool& pool, Assets& assets, const std::string& base, std::string& error) {
    unload();
    dev_ = &dev, pool_ = &pool;
    records.assign(32, 0);   // (record 0: all zeros)
    const std::string dir = assets.romfs->root() + "/Bake/Scene";
    if (!std::filesystem::is_directory(dir)) return true;
    std::vector<std::string> files;
    const std::string prefix = base + "_G_";
    for (const auto& e : std::filesystem::directory_iterator(dir)) {
        const std::string n = e.path().filename().string();
        if (n.rfind(prefix, 0) == 0 && n.size() > 9 && n.compare(n.size() - 9, 9, ".bkres.zs") == 0) files.push_back(n);
    }
    std::sort(files.begin(), files.end());
    // (the sampler the game's records name: 258, linear and clamped (C: texdump2_sage's handle 0x102007bd); the mips
    // filtered linearly (I: the bake textures have one mip, so the mip filter is not used))
    VkSamplerCreateInfo si{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    si.magFilter = si.minFilter = VK_FILTER_LINEAR, si.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    si.addressModeU = si.addressModeV = si.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    si.maxLod = VK_LOD_CLAMP_NONE;
    const uint32_t sampler = (uint32_t)std::max(0, pool.add_sampler(si));
    for (const std::string& f : files) {
        const std::string rel = "Bake/Scene/" + f;
        std::vector<uint8_t> sarc;
        std::vector<SarcEntry> entries;
        if (!assets.romfs->read(rel, sarc, &error)) return error = rel + ": " + error, false;
        if (!sarc_entries(sarc, entries)) return error = rel + ": not a SARC", false;
        const auto it = std::find_if(entries.begin(), entries.end(), [](const SarcEntry& e) { return e.name == "bkdat.byaml"; });
        if (it == entries.end()) return error = rel + ": no bkdat.byaml", false;
        BymlNode root;
        if (!byml_read(std::vector<uint8_t>(sarc.begin() + it->offset, sarc.begin() + it->offset + it->size), root))
            return error = rel + ": bkdat.byaml is not a BYML file", false;
        const BymlNode* lod = root.get("LevelOfDetail");
        if (!lod || lod->num != 0) continue;   // (LevelOfDetail 1: the far files, e.g. SageRoom_G1_0_0; not the ones near)
        const BymlNode* elements = root.get("DataElements");
        if (!elements) continue;
        for (const BymlNode& de : elements->items) {
            const BymlNode* type = de.get("DataType");
            const BymlNode* names = de.get("TextureNames");
            const BymlNode* models = de.get("ModelElements");
            if (!type || !names || !models || models->items.empty()) continue;
            // (DataType 3: the AO / shadow textures (d0), c4 +0x84; DataType 5: the SH irradiance (d1), c4 +0x88; others
            // unknown, skipped)
            const int dt = (int)type->num;
            if (dt != 3 && dt != 5) {
                notes.push_back(rel + ": DataType " + std::to_string(dt) + " skipped");
                continue;
            }
            std::vector<uint32_t> handles;
            for (const BymlNode& n : names->items) {
                auto [t, fresh] = by_name_.try_emplace(n.str, -1);
                if (fresh) {
                    Tex x;
                    std::string desc, why;
                    x.id = upload_store_texture(dev, pool, assets, n.str, x.image, desc, why);
                    notes.push_back("bake texture " + n.str + ": " + (x.id >= 0 ? desc : why));
                    if (x.id >= 0) textures_.push_back(x), t->second = x.id;
                }
                handles.push_back(t->second >= 0 ? Pool::handle(t->second, sampler) : 0);
            }
            for (const BymlNode& me : models->items) {
                const BymlNode* guid = me.get("Guid");
                const BymlNode* count = me.get("OriginalMaterialCount");
                const BymlNode* mats = me.get("MaterialElements");
                if (!guid || !count || !mats) continue;
                const std::string g = guid->str;
                const size_t us = g.find('_');
                const uint64_t hash = std::strtoull(g.substr(0, us).c_str(), nullptr, 10);
                // (the model's records: base + OriginalMaterialIndex, OriginalMaterialCount of them)
                const uint32_t first = (uint32_t)(records.size() / 32), n = (uint32_t)count->num;
                if (n == 0 || n > 4096) continue;
                // (bake_records_fill 0x83ad7f40: for each slot 0 .. OriginalMaterialCount - 1 the MaterialElement whose
                // OriginalMaterialIndex is the slot. STOPGAP(bake-default): a slot no MaterialElement names stays zeros; the
                // game writes {1, 1, 0, 0} and zero handles there)
                records.resize(records.size() + 32ull * n, 0);
                for (const BymlNode& m : mats->items) {
                    const BymlNode *idx = m.get("OriginalMaterialIndex"), *sc = m.get("TexcoordScale"), *of = m.get("TexcoordOffset");
                    if (!idx || !sc || !of || idx->num < 0 || idx->num >= n) continue;
                    uint8_t* r = records.data() + 32ull * (first + (uint32_t)idx->num);
                    auto f = [](const BymlNode* v, const char* k) {
                        const BymlNode* x = v->get(k);
                        return x ? (float)x->num : 0.0f;
                    };
                    const float st[4] = {f(sc, "X"), f(sc, "Y"), f(of, "X"), f(of, "Y")};
                    std::memcpy(r, st, 16);
                    // (TextureIndex at +16, TextureIndex1 at +24 (C for DataType 5: uf3 at +16, un3 at +24; DataType 3
                    // sets no TextureIndex1 in the Sage Room); -1: none, handle 0)
                    for (auto [key, at] : {std::pair<const char*, uint32_t>{"TextureIndex", 16}, {"TextureIndex1", 24}}) {
                        const BymlNode* ti = m.get(key);
                        if (ti && ti->num >= 0 && ti->num < handles.size()) std::memcpy(r + at, &handles[(size_t)ti->num], 4);
                    }
                }
                auto& w = words_.try_emplace(hash, 0u, 0u).first->second;
                uint32_t& word = dt == 3 ? w.first : w.second;
                if (word) notes.push_back(rel + ": " + g + " DataType " + std::to_string(dt) + " again, the first kept");
                else word = 0x80000000u | first;
                const BymlNode* name = me.get("ModelName");
                notes.push_back(rel + ": DataType " + std::to_string(dt) + " " + (name ? name->str : g) + " records " + std::to_string(first) + ".." +
                                std::to_string(first + n - 1));
            }
        }
    }
    return true;
}

bool Bake::words(uint64_t hash, uint32_t& w84, uint32_t& w88) const {
    const auto it = words_.find(hash);
    if (it == words_.end()) return false;
    w84 = it->second.first, w88 = it->second.second;
    return true;
}

void Bake::unload() {
    if (dev_) {
        vkDeviceWaitIdle(dev_->device);
        for (Tex& t : textures_) {
            pool_->remove_image(t.id);
            dev_->free_image(t.image);
        }
    }
    textures_.clear(), by_name_.clear(), words_.clear(), records.clear(), notes.clear();
    dev_ = nullptr, pool_ = nullptr;
}

}  // namespace hr
