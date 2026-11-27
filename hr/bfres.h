// BFRES (NintendoWare G3d 10.4.0, the Switch-family 64-bit layout): models, vertex buffers, shapes and meshes,
// materials with their shader assigns, options, render infos, samplers and shader params. A port of tools/dump/bfres.py
// (offsets in work/assets/formats.md). Every pointer into the file stays valid while the Bfres lives.
#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "reader.h"

namespace hr {

struct VertexAttr {
    std::string name;
    uint8_t type = 0, variant = 0;   // (the format's channel layout and its numeric type, bfres.py ATTR_TYPE / ATTR_VAR)
    uint16_t offset = 0, buffer = 0;
};
struct VertexBuffer {
    bool zeroed = false;   // (an encoded (meshlet) shape's: no data)
    std::vector<VertexAttr> attrs;
    struct Buf {
        uint32_t size = 0, stride = 0;
        uint64_t data_off = 0;   // (in the file)
    };
    std::vector<Buf> bufs;
    uint32_t vertex_count = 0;
    uint16_t skin_count = 0;
};
struct Mesh {
    uint32_t primitive = 0;      // (3 triangles)
    uint32_t index_format = 0;   // (0 u8, 1 u16, 2 u32)
    uint32_t index_count = 0, first_vertex = 0, index_size = 0;
    uint64_t index_off = 0;      // (in the file)
    /// (the submesh table, mesh +0 / h+0x34: each the first index's byte offset into the mesh's indices and the index
    /// count; render_job_record's submesh runs draw ranges of it, hr/port/render/job_record.h)
    std::vector<std::pair<uint32_t, int32_t>> submeshes;
};
struct Shape {
    std::string name;
    uint32_t flags = 0;
    uint16_t material = 0, vertex_buffer = 0, bone = 0;
    uint8_t skin_count = 0;
    bool encoded = false;   // (flag 0x10: meshlet geometry, meshlet.h decodes it)
    float sphere[4] = {0, 0, 0, -1};   // (FSHP +0x40's first bounding sphere: centre, radius; -1: none)
    // (FSHP +0x40's spheres shape_sphere_world_update reads, 4 floats each: the first, and a skinned shape's one per skin
    // bone; empty: none) and +0x20's skin bone indices (+0x58 of them)
    std::vector<float> spheres;
    std::vector<uint16_t> skin_bones;
    /// (FSHP +0x38's bounding boxes, 6 floats each (centre, half extent): n(L) + 1 per LOD L, in LOD order, the last of
    /// each the whole mesh's; submesh_boxes_world_update 0x800acd20 reads them)
    std::vector<float> boxes;
    std::vector<Mesh> meshes;   // (LODs)
    /// (the shape's LOD count b[SR+0x69c] as shape_resource_init_from_fshp 0x8044d6c0 writes it (0x8044d870..0x8044d880):
    /// the mesh count b[FSHP+0x5b]; an encoded shape's the meshlet record's u8 +0x45 ([FSHP+0x18] + 0x38·b[FSHP+0x5b]
    /// + 0x45, b[FSHP+0x5b] = 0 there))
    uint8_t lod_count = 0;
    /// (an encoded shape's meshlet blob, from its meshlet mesh record: in the file, and its size)
    uint64_t meshlet_off = 0;
    uint32_t meshlet_size = 0;
};
struct ShaderParam {
    std::string name;
    uint16_t offset = 0;   // (in the material's param data)
    uint16_t type = 0;     // (bfres.py PARAM_TYPE: 12 float .. 15 float4, 30 texsrt)
};
struct ShaderAssign {
    std::string archive, model;
    std::vector<std::pair<std::string, uint8_t>> render_infos;   // (name, type 0 int, 1 float, 2 string)
    std::vector<ShaderParam> params;
    std::vector<std::string> attrib_keys, sampler_keys, option_keys;
    uint16_t param_size = 0;
};
struct RenderInfo {
    uint8_t type = 0;
    std::vector<int32_t> i;
    std::vector<float> f;
    std::vector<std::string> s;
};
/// A sampler record (0x20 bytes, nn::gfx SamplerInfo as the Switch-family BFRES stores it; field meanings ASSUMED from
/// that, the values seen fit: u8 address U, V, W, compare, border colour, max anisotropy, u16 filter mode, f32 min / max
/// LOD, LOD bias)
struct SamplerRec {
    uint8_t address[3] = {}, compare = 0, border = 0, max_aniso = 1;
    uint16_t filter = 0;   // (bits 1:0 mip, 3:2 mag, 5:4 min: 1 point, 2 linear; 0x40 anisotropic, 0x80 comparison)
    float min_lod = 0, max_lod = 1000, lod_bias = 0;
};
struct Material {
    std::string name;
    std::vector<std::string> textures;   // (texture names, in the samplers' order)
    std::vector<std::string> samplers;   // (the material's sampler names)
    std::vector<SamplerRec> sampler_recs;   // (their records, in the same order)
    const ShaderAssign* assign = nullptr;
    std::map<std::string, std::string> options;         // (the options the material sets: name -> choice)
    std::map<std::string, std::string> attrib_assign;   // (shader attribute -> vertex attribute)
    std::map<std::string, std::string> sampler_assign;  // (shader sampler -> material sampler)
    std::map<std::string, RenderInfo> render_infos;
    const uint8_t* param_data = nullptr;   // (the shader params' source data, assign->param_size bytes)

    /// A string render info's first value, or "" when absent
    std::string info_string(const std::string& name) const;
};
/// A bone (0x58 bytes: name, user data, u16 index, parent, smooth and rigid matrix index, billboard, user-data count,
/// u32 flags (bit 12: rotation as Euler XYZ radians, else a quaternion), scale, rotation (float4), translation)
struct Bone {
    std::string name;
    int16_t parent = -1, smooth = -1, rigid = -1;
    uint32_t flags = 0;
    float scale[3] = {1, 1, 1}, rotation[4] = {0, 0, 0, 1}, translation[3] = {};
    bool euler() const { return flags & 0x1000; }
};
/// FSKL: magic, flags, bone dict, bones, matrix -> bone (s16, smooth + rigid entries), inverse model matrices (3x4 per
/// smooth entry), user pointer, ..., +0x38 u16 bone, smooth and rigid counts
struct Skeleton {
    uint32_t flags = 0;   // (FSKL +4: bits 8-9 the scale mode, as the engine's world pass reads b[SK+9] & 3 (I, the census checks it))
    std::vector<Bone> bones;
    std::vector<int16_t> matrix_to_bone;
    std::vector<float> inverse;   // (the inverse model matrices, 3x4 rows, one per smooth entry (I: rows, as hr's palette))
    uint16_t smooth = 0, rigid = 0;
};
/// A model's user data entry (0x40 bytes: name, data, s32 count, u8 type): words = the first min(max(count, 1), 15)
/// 32-bit words at its data, whatever the type (what model_instance_setup 0x805134c0 reads of it)
struct UserData {
    std::string name;
    int32_t count = 0;
    uint8_t type = 0;
    std::vector<uint32_t> words;
};
struct ModelRes {
    std::string name;
    std::vector<UserData> user_data;
    Skeleton skeleton;
    std::vector<VertexBuffer> vertex_buffers;
    std::vector<Shape> shapes;
    std::vector<Material> materials;
    std::vector<std::unique_ptr<ShaderAssign>> assigns;
};

class Bfres {
public:
    /// Parses bytes (kept); ext resolves external string ids (null: none). false: not a BFRES this reader takes (error)
    bool parse(std::vector<uint8_t> bytes, const ExternalStrings* ext, std::string& error);
    /// The external strings this file holds (ExternalBinaryString.bfres)
    bool external_strings(ExternalStrings& out) const;

    const std::vector<uint8_t>& bytes() const { return b_; }
    std::vector<ModelRes> models;

private:
    std::vector<uint8_t> b_;
    Reader file_;
    uint8_t ext_flag_ = 0;
    uint64_t gpu_off_ = 0, ext_ids_ = 0, ext_dict_ = 0;

    void model(Reader r, ModelRes& m);
    void skeleton(Reader r, Skeleton& sk);
    void vertex_buffer(Reader r, VertexBuffer& vb);
    void shape(Reader r, Shape& sh);
    void material(Reader r, ModelRes& m, Material& mt, std::map<uint64_t, const ShaderAssign*>& seen);
    const ShaderAssign* assign(uint64_t at, ModelRes& m, std::map<uint64_t, const ShaderAssign*>& seen);
};

}  // namespace hr
