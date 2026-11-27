// The BFRES reader (bfres.h), after tools/dump/bfres.py. Each structure is read top to bottom in its layout order.
#include "bfres.h"
#include <algorithm>

namespace hr {

std::string Material::info_string(const std::string& name) const {
    auto it = render_infos.find(name);
    return it != render_infos.end() && !it->second.s.empty() ? it->second.s[0] : std::string();
}

bool Bfres::parse(std::vector<uint8_t> bytes, const ExternalStrings* ext, std::string& error) {
    b_ = std::move(bytes);
    file_ = Reader(b_.data(), b_.size(), 0, ext);
    try {
        // (header: magic, version, BOM, alignment, address size, name offset, flags, block offset, _RLT, file size)
        Reader h = file_.at(0);
        h.magic("FRES    ");
        const uint32_t version = h.u32();
        if (version >> 16 != 10) throw ParseError("BFRES version " + std::to_string(version >> 16) + ", not 10");
        h.skip(4 + 4 + 2 + 2 + 4 + 4);
        h.str();   // (name)
        const uint64_t models_off = h.ptr();
        h.ptr();                  // (model dictionary)
        h.skip(0x20);             // (reserved)
        h.skip(5 * 16);           // (skeletal, material, bone-visibility, shape, scene animations: array + dictionary)
        h.ptr();                  // (memory pool)
        const uint64_t buf_info = h.ptr();
        ext_ids_ = h.ptr(), ext_dict_ = h.ptr();   // (external files; in a string holder: the string ids and names)
        h.skip(8);                // (padding)
        h.ptr(), h.u32();         // (string table, pool size)
        const uint16_t n_models = h.u16();
        h.skip(8 * 2);            // (the other counts)
        ext_flag_ = h.u8();
        if (buf_info) {           // (BufferInfo: u32, u32 GPU data size, u64 GPU data offset)
            Reader bi = file_.at(buf_info);
            bi.u32(), bi.u32();
            gpu_off_ = bi.u64();
        }
        if (ext_flag_ & 4) return true;   // (a string holder: no models)
        models.resize(n_models);
        for (uint16_t i = 0; i < n_models; i++) model(file_.at(models_off, 0x78, i), models[i]);
        return true;
    } catch (const ParseError& e) {
        error = e.what();
        return false;
    }
}

bool Bfres::external_strings(ExternalStrings& out) const {
    if (!(ext_flag_ & 4)) return false;
    const std::vector<std::string> keys = file_.dict_keys(ext_dict_);
    const std::vector<uint64_t> ids = file_.array<uint64_t>(ext_ids_, keys.size());
    for (size_t i = 0; i < keys.size(); i++) out[ids[i]] = keys[i];
    return true;
}

void Bfres::model(Reader r, ModelRes& m) {
    // (FMDL 0x78: magic, flags, name, path, skeleton, vertex buffers, shapes + dict, materials + dict, shader assigns,
    // user data + dict, user pointer, u16 counts: vertex buffers, shapes, materials, shader assigns, user data)
    r.magic("FMDL").u32();
    m.name = r.str();
    r.str();
    const uint64_t skel = r.ptr();
    const uint64_t vbs = r.ptr(), shp = r.ptr();
    r.ptr();
    const uint64_t mat = r.ptr();
    r.ptr();
    const uint64_t sa = r.ptr();
    const uint64_t ud = r.ptr();
    r.skip(8 * 2);
    const uint16_t nvb = r.u16(), nshp = r.u16(), nmat = r.u16(), nsa = r.u16(), nud = r.u16();
    for (uint16_t i = 0; ud && i < nud; i++) {
        Reader e = file_.at(ud, 0x40, i);
        UserData u;
        u.name = e.str();
        const uint64_t data = e.ptr();
        u.count = e.i32(), u.type = e.u8();
        if (data) {
            Reader w = file_.at(data);
            for (int32_t k = 0; k < std::min(std::max(u.count, 1), 15); k++) u.words.push_back(w.u32());
        }
        m.user_data.push_back(std::move(u));
    }
    if (skel) skeleton(file_.at(skel), m.skeleton);
    std::map<uint64_t, const ShaderAssign*> seen;
    for (uint16_t i = 0; i < nsa; i++) assign(sa + 0x58ull * i, m, seen);
    m.vertex_buffers.resize(nvb);
    for (uint16_t i = 0; i < nvb; i++) vertex_buffer(file_.at(vbs, 0x58, i), m.vertex_buffers[i]);
    m.shapes.resize(nshp);
    for (uint16_t i = 0; i < nshp; i++) shape(file_.at(shp, 0x60, i), m.shapes[i]);
    m.materials.resize(nmat);
    for (uint16_t i = 0; i < nmat; i++) material(file_.at(mat, 0xB0, i), m, m.materials[i], seen);
}

void Bfres::skeleton(Reader r, Skeleton& sk) {
    sk.flags = r.magic("FSKL").u32();
    r.ptr();
    const uint64_t bones = r.ptr(), m2b = r.ptr(), inv = r.ptr();
    r.ptr(), r.ptr();   // (user pointer, reserved)
    const uint16_t nbones = r.u16();
    sk.smooth = r.u16(), sk.rigid = r.u16();
    for (uint16_t i = 0; i < nbones; i++) {
        Reader b = file_.at(bones, 0x58, i);
        Bone bn;
        bn.name = b.str();
        b.ptr(), b.ptr(), b.ptr();   // (user data, its dictionary, reserved)
        b.u16();
        bn.parent = b.i16(), bn.smooth = b.i16(), bn.rigid = b.i16();
        b.u16(), b.u16();
        bn.flags = b.u32();
        for (float& v : bn.scale) v = b.f32();
        for (float& v : bn.rotation) v = b.f32();
        for (float& v : bn.translation) v = b.f32();
        sk.bones.push_back(std::move(bn));
    }
    if (m2b) sk.matrix_to_bone = file_.array<int16_t>(m2b, sk.smooth + sk.rigid);
    if (inv) sk.inverse = file_.array<float>(inv, 12u * sk.smooth);
}

void Bfres::vertex_buffer(Reader r, VertexBuffer& vb) {
    if (r.at(r.pos()).u32() == 0) {   // (an encoded shape's: all zero)
        vb.zeroed = true;
        return;
    }
    // (FVTX 0x58: magic, flags, attributes + dict, memory pool, 2 unknown, buffer sizes (0x10 each: u32 size, u32
    // flags), strides (0x10 each: u32 stride), pad, u32 buffer offset, u8 attribute count, u8 buffer count, u16 index,
    // u32 vertex count, u16 skin count, u16 GPU alignment)
    r.magic("FVTX").u32();
    const uint64_t attrs = r.ptr();
    r.ptr(), r.ptr(), r.ptr(), r.ptr();
    const uint64_t sizes = r.ptr(), strides = r.ptr();
    r.skip(8);
    const uint32_t boff = r.u32();
    const uint8_t nattr = r.u8(), nbuf = r.u8();
    r.u16();
    vb.vertex_count = r.u32(), vb.skin_count = r.u16();
    const uint16_t align = r.u16();
    for (uint8_t k = 0; k < nattr; k++) {
        // (attribute 0x10: name, u8 variant, u8 type, pad, u16 offset, u16 buffer)
        Reader a = file_.at(attrs, 0x10, k);
        VertexAttr va;
        va.name = a.str();
        va.variant = a.u8(), va.type = a.u8();
        a.skip(2);
        va.offset = a.u16(), va.buffer = a.u16();
        vb.attrs.push_back(std::move(va));
    }
    uint64_t p = gpu_off_ + boff;
    for (uint8_t k = 0; k < nbuf; k++) {
        VertexBuffer::Buf bf;
        bf.size = file_.at(sizes, 0x10, k).u32(), bf.stride = file_.at(strides, 0x10, k).u32();
        if (align) p = (p + align - 1) / align * align;
        bf.data_off = p;
        file_.view(p, bf.size);
        vb.bufs.push_back(bf);
        p += bf.size;
    }
}

void Bfres::shape(Reader r, Shape& sh) {
    // (FSHP 0x60: magic, flags, name, vertex buffer, meshes, skin bone indices, key shapes + dict, bounding boxes,
    // radii, user pointer, u16 index, material, bone, vertex buffer, skin-bone count, u8 skin count, mesh count, ...)
    r.magic("FSHP");
    sh.flags = r.u32();
    sh.name = r.str();
    r.ptr();
    const uint64_t meshes = r.ptr();
    const uint64_t skin_bones = r.ptr();   // (+0x20: the skin bones' indices, u16 each)
    r.skip(8 * 2);
    const uint64_t boxes_at = r.ptr();   // (+0x38: the bounding boxes)
    const uint64_t sph = r.ptr();   // (+0x40: the bounding spheres, (centre, radius) per entry)
    r.skip(8);
    r.u16();
    sh.material = r.u16(), sh.bone = r.u16(), sh.vertex_buffer = r.u16();
    const uint16_t nskin = r.u16();   // (+0x58: the skin-bone count)
    sh.skin_count = r.u8();
    // (the spheres shape_sphere_world_update 0x800a8400 reads: entry 0, and with a skin entry i for skin bone i < +0x58)
    if (sph) {
        Reader b = file_.at(sph);
        for (float& v : sh.sphere) v = b.f32();
        sh.spheres.assign(sh.sphere, sh.sphere + 4);
        for (uint16_t i = 1; sh.skin_count && i < nskin; i++)
            for (int k = 0; k < 4; k++) sh.spheres.push_back(b.f32());
    }
    if (skin_bones) {
        Reader b = file_.at(skin_bones);
        for (uint16_t i = 0; i < nskin; i++) sh.skin_bones.push_back(b.u16());
    }
    const uint8_t nmesh = r.u8();
    sh.encoded = sh.flags & 0x10;
    sh.lod_count = nmesh;
    if (sh.encoded && meshes) sh.lod_count = file_.at(meshes + 0x38 * nmesh + 0x45).u8();
    if (sh.encoded) {
        // (the meshlet mesh record, 0x50: u64 ?, runtime buffer, size record (u32 size, u32 alignment), u64 blob offset
        // in the GPU data, u32 triangles per LOD, u32 meshlets per LOD, ..., u8 1, u8 LOD count)
        if (!meshes) return;
        Reader me = file_.at(meshes);
        me.ptr(), me.ptr();
        const uint64_t size_at = me.ptr(), off_at = me.ptr();
        if (!size_at || !off_at) return;
        sh.meshlet_size = file_.at(size_at).u32();
        sh.meshlet_off = gpu_off_ + file_.at(off_at).u64();
        if (sh.meshlet_off > b_.size() || sh.meshlet_size > b_.size() - sh.meshlet_off) sh.meshlet_size = 0;   // (past the file: not drawn)
        return;
    }
    for (uint8_t k = 0; k < nmesh; k++) {
        // (mesh 0x38: sub-meshes, memory pool, buffer, buffer-size pointer, u32 face-buffer offset, primitive, index
        // format, index count, first vertex, u16 sub-mesh count)
        Reader me = file_.at(meshes, 0x38, k);
        Mesh mh;
        me.ptr(), me.ptr(), me.ptr();
        const uint64_t bsize = me.ptr();
        mh.index_off = gpu_off_ + me.u32();
        mh.primitive = me.u32(), mh.index_format = me.u32(), mh.index_count = me.u32(), mh.first_vertex = me.u32();
        mh.index_size = file_.at(bsize).u32();
        file_.view(mh.index_off, mh.index_size);
        if (const uint64_t sub = file_.at(meshes, 0x38, k).ptr()) {
            const uint16_t nsub = file_.at(meshes + 0x38 * k + 0x34).u16();
            Reader t = file_.at(sub);
            for (uint16_t i = 0; i < nsub; i++) {
                const uint32_t off = t.u32();
                mh.submeshes.emplace_back(off, (int32_t)t.u32());
            }
        }
        sh.meshes.push_back(mh);
    }
    // (FSHP +0x38: n(L) + 1 boxes per LOD)
    if (const uint64_t bb = boxes_at; bb && !sh.meshes.empty()) {
        size_t nb = 0;
        for (const Mesh& mh : sh.meshes) nb += mh.submeshes.size() + 1;
        Reader b = file_.at(bb);
        sh.boxes.resize(6 * nb);
        for (float& v : sh.boxes) v = b.f32();
    }
}

const ShaderAssign* Bfres::assign(uint64_t at, ModelRes& m, std::map<uint64_t, const ShaderAssign*>& seen) {
    if (auto it = seen.find(at); it != seen.end()) return it->second;
    // (ShaderAssign 0x58: archive, shading model, render-info list (0x10 each: name, u8 type) + dict, param list (0x18
    // each: pad, name, u16 data offset, u16 type) + dict, attribute / sampler / option dicts, u16 render-info count,
    // param count, param data size)
    Reader r = file_.at(at);
    auto a = std::make_unique<ShaderAssign>();
    a->archive = r.str(), a->model = r.str();
    const uint64_t ri_list = r.ptr();
    r.ptr();
    const uint64_t sp_list = r.ptr();
    r.ptr();
    const uint64_t aa_d = r.ptr(), sa_d = r.ptr(), op_d = r.ptr();
    const uint16_t nri = r.u16(), nsp = r.u16();
    a->param_size = r.u16();
    for (uint16_t i = 0; i < nri; i++) {
        Reader e = file_.at(ri_list, 0x10, i);
        std::string name = e.str();
        a->render_infos.emplace_back(std::move(name), e.u8());
    }
    for (uint16_t i = 0; i < nsp; i++) {
        Reader e = file_.at(sp_list, 0x18, i);
        ShaderParam sp;
        e.skip(8);
        sp.name = e.str();
        sp.offset = e.u16(), sp.type = e.u16();
        a->params.push_back(std::move(sp));
    }
    a->attrib_keys = file_.dict_keys(aa_d), a->sampler_keys = file_.dict_keys(sa_d), a->option_keys = file_.dict_keys(op_d);
    const ShaderAssign* p = a.get();
    m.assigns.push_back(std::move(a));
    return seen[at] = p;
}

void Bfres::material(Reader r, ModelRes& m, Material& mt, std::map<uint64_t, const ShaderAssign*>& seen) {
    // (FMAT 0xB0: magic, flags, name, ShaderInfo, texture array, texture names, sampler array, samplers + dict, render-
    // info data, counts (u16[]), data offsets (u16[]), shader-param data, param indices, reserved, user data + dict,
    // volatile flags, user pointer, sampler / texture slots, u16 index, u8 sampler count, u8 texture count, ...)
    r.magic("FMAT").u32();
    mt.name = r.str();
    const uint64_t info = r.ptr();
    r.ptr();
    const uint64_t tex_names = r.ptr();
    r.ptr();
    const uint64_t smp = r.ptr(), smp_d = r.ptr(), ri_data = r.ptr(), ri_count = r.ptr(), ri_offs = r.ptr(), param_src = r.ptr();
    r.skip(8 * 8);
    r.u16();
    const uint8_t nsmp = r.u8(), ntex = r.u8();
    mt.textures = file_.strings(tex_names, ntex);
    mt.samplers = file_.dict_keys(smp_d);
    for (uint8_t k = 0; k < nsmp && smp; k++) {
        Reader e = file_.at(smp, 0x20, k);
        SamplerRec sr;
        for (uint8_t& a : sr.address) a = e.u8();
        sr.compare = e.u8(), sr.border = e.u8(), sr.max_aniso = e.u8();
        sr.filter = e.u16();
        sr.min_lod = e.f32(), sr.max_lod = e.f32(), sr.lod_bias = e.f32();
        mt.sampler_recs.push_back(sr);
    }
    if (!info) return;
    // (ShaderInfo 0x50: assign, attribute-assign values + indices, sampler-assign values + indices, bool option bits
    // (u64[]), choice option strings, option indices (i16); pad, u8 attribute / sampler assign counts, u16 bool options,
    // u16 all options. An index table holds `used` entries, then one per dictionary key: the key's value, -1 none)
    Reader s = file_.at(info);
    const uint64_t sa = s.ptr(), aa = s.ptr(), aai = s.ptr(), sma = s.ptr(), smai = s.ptr(), otog = s.ptr(), ostr = s.ptr(), oidx = s.ptr();
    s.skip(4);
    const uint8_t naa = s.u8(), nsma = s.u8();
    const uint16_t nbool = s.u16(), nchoice = s.u16();
    const ShaderAssign* a = assign(sa, m, seen);
    mt.assign = a;
    auto assign_map = [&](const std::vector<std::string>& keys, uint64_t vals, uint64_t idx, uint8_t used, std::map<std::string, std::string>& out) {
        const std::vector<std::string> v = file_.strings(vals, used);
        const std::vector<int8_t> ix = idx ? file_.array<int8_t>(idx + used, keys.size()) : std::vector<int8_t>();
        for (size_t k = 0; k < keys.size(); k++) {
            const int x = idx ? ix[k] : (int)k;
            if (x >= 0 && (size_t)x < v.size()) out[keys[k]] = v[x];
        }
    };
    assign_map(a->attrib_keys, aa, aai, naa, mt.attrib_assign);
    assign_map(a->sampler_keys, sma, smai, nsma, mt.sampler_assign);
    std::vector<std::string> choices;
    const std::vector<uint64_t> bits = file_.array<uint64_t>(otog, otog ? (nbool + 63) / 64 : 0);
    for (uint16_t k = 0; k < nbool; k++) choices.push_back(bits[k / 64] >> (k % 64) & 1 ? "1" : "0");
    for (std::string& c : file_.strings(ostr, nchoice - nbool)) choices.push_back(std::move(c));
    const std::vector<int16_t> oi = oidx ? file_.array<int16_t>(oidx + 2ull * nchoice, a->option_keys.size()) : std::vector<int16_t>();
    for (size_t k = 0; k < a->option_keys.size(); k++) {
        const int x = oidx ? oi[k] : (int)k;
        if (x >= 0 && (size_t)x < choices.size()) mt.options[a->option_keys[k]] = choices[x];
    }
    // (render infos: per info a u16 count and a u16 offset of its values in the data)
    const std::vector<uint16_t> counts = file_.array<uint16_t>(ri_count, a->render_infos.size());
    const std::vector<uint16_t> offs = file_.array<uint16_t>(ri_offs, a->render_infos.size());
    for (size_t k = 0; k < a->render_infos.size(); k++) {
        RenderInfo ri;
        ri.type = a->render_infos[k].second;
        const uint64_t p = ri_data + offs[k];
        if (ri.type == 2) ri.s = file_.strings(p, counts[k]);
        else if (ri.type == 1) ri.f = file_.array<float>(p, counts[k]);
        else ri.i = file_.array<int32_t>(p, counts[k]);
        mt.render_infos[a->render_infos[k].first] = std::move(ri);
    }
    if (param_src) mt.param_data = file_.view(param_src, a->param_size);
}

}  // namespace hr
