// A map's baked lighting: romfs Bake/Scene/<base>_G_<x>_<y>.bkres.zs (125-unit cells) and _G1_<x>_<y> (1000-unit
// cells), each a SARC holding a big-endian BYML bkdat.byaml. Its DataElements are the baked AO / shadow (DataType 3, the d0 textures) and the L1 SH
// irradiance (DataType 5, MonoSH: the d1 shgi textures); each lists the models it covers by Guid ("<banc Hash>_0") and
// per material (OriginalMaterialIndex) an atlas rectangle and the textures it reads.
//
// What the game's model programs read (C, the metal program's stages 75a9f6f9e064142c / 339fed8c1bb6097a): c4 +0x84
// (the d0 element) and +0x88 (the d1 element), each 0x80000000 | base, select the 32-byte record base + c5
// gsys_material_id in the storage buffer gsys_user2: (scale.x, scale.y, offset.x, offset.y) as floats, then texture
// handles at +16 / +20 / +24 / +28. The vertex stage maps the bake UV (_u254) with +0x84's rectangle; the fragment
// stage samples +0x84's +16 (AO) and +0x88's +16 (uf3, BC6H) and +24 (un3, BC7). A word without bits 31-30 = 10b reads
// record 0, which is all zeros (no handle: no bake).
#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "assets.h"
#include "gpu.h"
#include "gsys/gsys_BakeEntry.h"
#include "pool.h"

namespace hr {

struct ModelRes;

class Bake {
public:
    /// The streaming's inputs (bake_scene_stream_update 0x8083fba0): the map, its GameBancParam WorldAabbMin / Max (x, z)
    /// and IsEnableBakeTextureLOD, the reference position (x, z)
    struct Stream {
        std::string base;
        int min[2] = {}, max[2] = {};
        bool texture_lod = false;
        bool have_ref = false;
        float ref[2] = {};
    };
    Bake();
    ~Bake();
    /// A map's streaming, without files yet. False: the map has none
    bool start(Device& dev, Pool& pool, Assets& assets, const Stream& st);
    /// One step of it (gsys::BakeStream::UpdateGrid): the files that left are dropped, the new ones loaded, each in its
    /// slot: the textures its model elements read into the pools (a linear, clamped sampler), the records at the slot's
    /// bases. False: a file did not parse (error says why)
    bool update(const float position[3], std::string& error);
    /// start and one step at the reference position; a map without files is no error
    bool load(Device& dev, Pool& pool, Assets& assets, const Stream& st, std::string& error);
    void unload();
    bool changed = false;   // (by the last update: a file came or left)

    /// The c4 words (+0x84, +0x88) of a model by its key, from the file it binds to (gsys::BakeEntry); false: no loaded
    /// file holds it
    /// model: the model the material check looks at (null, or no options set: no check)
    bool words(const gsys::BakeKey& key, const ModelRes* model, uint32_t& w84, uint32_t& w88) const;
    /// The game's table of options (gsys::BakeOptionTable): by kind of bake data, the sampler a material needs for it
    struct Option {
        std::string name;
        uint32_t enabled = 0;
        bool operator==(const Option&) const = default;
    };
    /// What the loaded files hold for a key (a diagnostic)
    std::string describe(const gsys::BakeKey& key) const;
    void set_options(const std::vector<Option>& options);
    /// gsys_user2's bytes: the 32-byte records (record 0 all zeros)
    std::vector<uint8_t> records;
    std::vector<std::string> notes;   // (per file: its elements; per texture: its description or why it is missing)

private:
    Device* dev_ = nullptr;
    Pool* pool_ = nullptr;
    Assets* assets_ = nullptr;
    struct Streaming;
    std::unique_ptr<Streaming> streaming_;
    uint32_t sampler_ = 0;
    bool load_file(const std::string& path, std::string& error);
    void drop_file(const std::string& path);
    struct Tex {
        Image image;
        int id = -1;
    };
    std::vector<Tex> textures_;
    std::map<std::string, int> by_name_;   // (texture name -> image id, -1 missing)
    struct FileData;
    struct ModelObject;
    mutable std::map<const ModelRes*, std::unique_ptr<ModelObject>> objects_;   // (of the present)
    std::vector<Option> options_;
    std::vector<gsys::BakeOption> option_rows_;
    struct File {
        std::string name;
        uint32_t slot = 0;
        int lod = 0;
        std::vector<std::string> textures;
        std::shared_ptr<FileData> data;   // (what the engine's bind asks)
    };
    std::vector<File> files_;   // (by LevelOfDetail, ascending: the bind order)
};

}  // namespace hr
