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
#include <string>
#include <vector>

#include "assets.h"
#include "gpu.h"
#include "pool.h"

namespace hr {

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
    /// The files the grid mode wants for the reference position, each in its slot: the textures its model elements read
    /// into the pools (a linear, clamped sampler), the records at the slot's bases. False: a file did not parse (error
    /// says why); a map without files is no error
    bool load(Device& dev, Pool& pool, Assets& assets, const Stream& st, std::string& error);
    void unload();
    ~Bake() { unload(); }

    /// The c4 words (+0x84, +0x88) of a model element by its banc Hash, from the file it binds to; false: no loaded file
    /// holds it
    bool words(uint64_t hash, uint32_t& w84, uint32_t& w88) const;
    /// gsys_user2's bytes: the 32-byte records (record 0 all zeros)
    std::vector<uint8_t> records;
    std::vector<std::string> notes;   // (per file: its elements; per texture: its description or why it is missing)

private:
    Device* dev_ = nullptr;
    Pool* pool_ = nullptr;
    struct Tex {
        Image image;
        int id = -1;
    };
    std::vector<Tex> textures_;
    std::map<std::string, int> by_name_;   // (texture name -> image id, -1 missing)
    struct File {
        std::string name;
        uint32_t slot = 0;
        int lod = 0;
        std::map<uint64_t, uint32_t> prefix[2];   // (per data element: Guid hash -> ME+0x20)
    };
    std::vector<File> files_;   // (by LevelOfDetail, ascending: the bind order)
};

}  // namespace hr
