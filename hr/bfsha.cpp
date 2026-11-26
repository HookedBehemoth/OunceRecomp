// The BFSHA reader (bfsha.h), after tools/dump/bfsha.py. Each structure is read top to bottom in its layout order.
#include "bfsha.h"

#include <algorithm>

#include "reader.h"

namespace hr {

namespace {
/// The binary program's 11 stage slots, as NVN stages (0 vertex, 4 fragment, 7 task, 8 mesh; -1 none)
constexpr int kSlotStage[11] = {0, 3, 4, 2, 1, 5, -1, 6, 7, -1, -1};
}  // namespace

int ShaderOption::choice(const std::string& value) const {
    for (size_t i = 0; i < choices.size(); i++)
        if (choices[i] == value) return (int)i;
    return -1;
}

int ShadingModel::block_index(const std::string& n) const {
    for (size_t i = 0; i < blocks.size(); i++)
        if (blocks[i].name == n) return (int)i;
    return -1;
}

ProgramInfo ShadingModel::program(uint32_t i) const {
    // (program 0x40: sampler, image, uniform-block and storage-buffer location tables (per resource one i32 per
    // column), BNSH variation (absolute), parent model, u32 used-attribute bits, u16 flags, u16 counts: samplers, images,
    // blocks, storage buffers)
    Reader r(b_, n_, prog_off_ + 0x40ull * i);
    const uint64_t smp = r.ptr();
    r.ptr();
    const uint64_t ub = r.ptr(), sb = r.ptr(), var = r.ptr();
    r.ptr();
    ProgramInfo p;
    p.attr_bits = r.u32();
    r.u16();
    const uint16_t ns = r.u16();
    r.u16();
    const uint16_t nb = r.u16(), nsb = r.u16();
    p.variation = (uint32_t)((var - bnsh_off_ - var_start_) / 0x40);
    const size_t nc = columns.size();
    auto table = [&](uint64_t t, uint16_t cnt, std::vector<std::vector<int32_t>>& out) {
        Reader e(b_, n_, t);
        for (uint16_t k = 0; k < cnt; k++) {
            std::vector<int32_t> row(nc, -1);
            if (t)
                for (size_t c = 0; c < nc; c++) row[c] = e.i32();
            out.push_back(std::move(row));
        }
    };
    table(smp, ns, p.samplers), table(ub, nb, p.blocks), table(sb, nsb, p.storage);
    return p;
}

std::vector<StageBinary> ShadingModel::stages(uint32_t program) const {
    std::vector<StageBinary> out;
    const ProgramInfo pi = this->program(program);
    if (pi.variation >= n_variations_) return out;
    // (variation 0x40: source program, intermediate program, binary program header, parent grsc; BNSH-relative)
    const Reader bnsh(b_, n_);
    const uint64_t prog = bnsh.at(bnsh_off_ + var_start_ + 0x40ull * pi.variation + 0x10).ptr();
    if (!prog) return out;
    // (binary program: u8 flags, code type, format, pad, u32 binary format, 11 stage slots)
    Reader slots = bnsh.at(bnsh_off_ + prog + 8);
    for (int k = 0; k < 11; k++) {
        const uint64_t s = slots.ptr();
        if (!s) continue;
        // (stage record: 8 zero bytes, control section, code, u32 code size, u32 control size)
        Reader st = bnsh.at(bnsh_off_ + s + 8);
        const uint64_t ctrl = st.ptr(), code = st.ptr();
        StageBinary sb;
        sb.nvn_stage = kSlotStage[k];
        sb.code_size = st.u32(), sb.control_size = st.u32();
        sb.control = bnsh.view(bnsh_off_ + ctrl, sb.control_size);
        sb.code = bnsh.view(bnsh_off_ + code, sb.code_size);
        out.push_back(sb);
    }
    std::sort(out.begin(), out.end(), [](const StageBinary& a, const StageBinary& b) { return a.nvn_stage < b.nvn_stage; });
    return out;
}

std::vector<StageBinary> bnsh_variation_stages(const uint8_t* data, size_t n, uint32_t variation, std::string& why) {
    std::vector<StageBinary> out;
    try {
        const Reader bnsh(data, n);
        Reader g = bnsh.at(0);
        g.magic("BNSH");
        g = bnsh.at(0x60);
        g.magic("grsc").skip(0x18);
        const uint32_t nv = g.u32();
        const uint64_t start = g.u64();
        if (variation >= nv) return why = "variation " + std::to_string(variation) + " of " + std::to_string(nv), out;
        const uint64_t prog = bnsh.at(start + 0x40ull * variation + 0x10).ptr();
        if (!prog) return why = "variation " + std::to_string(variation) + " has no binary program", out;
        Reader slots = bnsh.at(prog + 8);
        for (int k = 0; k < 11; k++) {
            const uint64_t s = slots.ptr();
            if (!s) continue;
            Reader st = bnsh.at(s + 8);
            const uint64_t ctrl = st.ptr(), code = st.ptr();
            StageBinary sb;
            sb.nvn_stage = kSlotStage[k];
            sb.code_size = st.u32(), sb.control_size = st.u32();
            sb.control = bnsh.view(ctrl, sb.control_size);
            sb.code = bnsh.view(code, sb.code_size);
            out.push_back(sb);
        }
    } catch (const ParseError& e) {
        why = e.what();
        out.clear();
        return out;
    }
    std::sort(out.begin(), out.end(), [](const StageBinary& a, const StageBinary& b) { return a.nvn_stage < b.nvn_stage; });
    return out;
}

static std::vector<std::pair<std::string, int>> bnsh_reflection_impl(const Reader& bnsh, uint32_t variation, int stage, int kind) {
    std::vector<std::pair<std::string, int>> out;
    Reader g = bnsh.at(0x60);
    g.magic("grsc").skip(0x18);
    const uint32_t nv = g.u32();
    const uint64_t start = g.u64();
    if (variation >= nv || stage < 0 || stage > 5 || kind < 0 || kind > 4) return out;
    const uint64_t prog = bnsh.at(start + 0x40ull * variation + 0x10).ptr();
    if (!prog) return out;
    const uint64_t refl = bnsh.at(prog + 0x78).ptr();
    if (!refl) return out;
    const uint64_t st = bnsh.at(refl + 8ull * stage).ptr();
    if (!st) return out;
    const std::vector<std::string> names = bnsh.dict_keys(bnsh.at(st + 8ull * kind).ptr());
    const uint64_t slots = bnsh.at(st + 0x38).ptr();
    if (!slots || names.empty()) return out;
    const int first = kind == 0 ? 0 : bnsh.at(st + 0x28 + 4ull * (kind - 1)).i32();
    if (first < 0 || first > 0x1000) return out;
    Reader sl = bnsh.at(slots + 4ull * first);
    for (const std::string& nm : names) out.emplace_back(nm, sl.i32());
    return out;
}

std::vector<std::pair<std::string, int>> bnsh_reflection(const uint8_t* data, size_t n, uint32_t variation, int stage, int kind) {
    try {
        return bnsh_reflection_impl(Reader(data, n), variation, stage, kind);
    } catch (const ParseError&) {
        return {};
    }
}

bool Bfsha::parse(std::vector<uint8_t> bytes, std::string& error) {
    own_ = std::move(bytes);
    return parse_view(own_.data(), own_.size(), error);
}

bool Bfsha::parse_view(const uint8_t* data, size_t size, std::string& error) {
    d_ = data, n_ = size;
    const Reader file(d_, n_);
    try {
        // (header: magic, version, BOM, alignment, ..., +0x48 shading models, +0x50 their dictionary, +0x78 u16 count)
        Reader h = file.at(0);
        h.magic("FSHA    ");
        const uint32_t version = h.u32();
        if (version >> 16 != 9) throw ParseError("BFSHA version " + std::to_string(version >> 16) + ", not 9");
        const uint64_t mo = file.at(0x48).ptr();
        const uint16_t nm = file.at(0x78).u16();
        models.resize(nm);
        for (uint16_t mi = 0; mi < nm; mi++) {
            ShadingModel& m = models[mi];
            m.b_ = d_, m.n_ = n_;
            // (shading model 0x100: name; (array, dictionary) of static options, dynamic options, attributes, samplers,
            // images, uniform blocks; the uniform array; storage buffers (array, dictionary); unknown; programs; key
            // table; parent archive; symbols; BNSH; 0x28 zeros; u32 uniform count, storage count, i32 default program,
            // u16 static options, dynamic options, programs, u8 static and dynamic key words, attributes, samplers,
            // images, blocks)
            Reader r = file.at(mo, 0x100, mi);
            m.name = r.str();
            const uint64_t so = r.ptr();
            r.ptr();
            const uint64_t do_ = r.ptr();
            r.ptr();
            const uint64_t ao = r.ptr(), ad = r.ptr();
            r.ptr();
            const uint64_t smd = r.ptr();
            r.ptr(), r.ptr();
            const uint64_t ubo = r.ptr(), ubd = r.ptr();
            r.ptr(), r.ptr();
            const uint64_t sbd = r.ptr();
            r.ptr();
            m.prog_off_ = r.ptr();
            const uint64_t key_off = r.ptr();
            r.ptr(), r.ptr();
            m.bnsh_off_ = r.ptr();
            r.skip(0x28);
            r.u32(), r.u32(), r.i32();
            const uint16_t n_static = r.u16(), n_dynamic = r.u16();
            m.n_programs = r.u16();
            m.static_len = r.u8(), m.dynamic_len = r.u8();
            const uint8_t n_attribs = r.u8();
            r.u8(), r.u8();
            const uint8_t n_blocks = r.u8();

            // (option 0x28: name, choice dictionary, choice values, u16 choice count, i16 default, pad, u8 flags, u8 key
            // offset, u32 mask, u8 key word, u8 shift)
            auto option = [&](uint64_t at, bool dyn) {
                Reader o = file.at(at);
                ShaderOption op;
                op.name = o.str();
                op.choices = file.dict_keys(o.ptr());
                o.ptr(), o.u16();
                op.def = o.i16();
                o.u16(), o.u8();
                op.key_offset = o.u8();
                op.mask = o.u32();
                op.word = o.u8(), op.shift = o.u8();
                op.dynamic = dyn;
                return op;
            };
            for (uint16_t k = 0; k < n_static; k++) {
                m.static_options.push_back(option(so + 0x28ull * k, false));
                m.static_by_name[m.static_options.back().name] = k;
            }
            for (uint16_t k = 0; k < n_dynamic; k++) {
                m.dynamic_options.push_back(option(do_ + 0x28ull * k, true));
                m.dynamic_by_name[m.dynamic_options.back().name] = k;
            }
            const size_t kl = m.static_len + m.dynamic_len;
            if (key_off % 4) throw ParseError("a key table not on a word");
            m.keys = reinterpret_cast<const uint32_t*>(file.view(key_off, 4 * kl * m.n_programs));
            // (attribute: u8 index, u8 location)
            const std::vector<std::string> attrs = file.dict_keys(ad);
            for (size_t k = 0; k < attrs.size() && k < n_attribs; k++) m.attributes.emplace_back(attrs[k], file.at(ao + 2 * k + 1).u8());
            m.samplers = file.dict_keys(smd);
            m.storage_buffers = file.dict_keys(sbd);
            // (uniform block 0x20: uniform array, member dictionary, default data, u8 index, u8 type, u16 size, u16
            // member count; uniform 0x10: empty name, i32 index, u16 offset + 1 (0 none), u8 block)
            const std::vector<std::string> bnames = file.dict_keys(ubd);
            for (size_t k = 0; k < bnames.size() && k < n_blocks; k++) {
                Reader b = file.at(ubo, 0x20, k);
                UniformBlock blk;
                blk.name = bnames[k];
                const uint64_t ua = b.ptr(), ud = b.ptr(), dflt = b.ptr();
                blk.index = b.u8(), blk.type = b.u8(), blk.size = b.u16();
                const uint16_t nmem = b.u16();
                if (dflt && blk.size) blk.defaults = file.view(dflt, blk.size);
                const std::vector<std::string> mn = file.dict_keys(ud);
                for (uint16_t j = 0; j < nmem; j++) {
                    Reader u = file.at(ua, 0x10, j);
                    u.ptr(), u.i32();
                    const uint16_t off1 = u.u16();
                    blk.members.push_back({j < mn.size() ? mn[j] : std::string(), off1 ? (int32_t)off1 - 1 : -1});
                }
                m.blocks.push_back(std::move(blk));
            }
            // (the BNSH: 'BNSH' header 0x20, 0x40 reserved, 'grsc': ..., u32 variation count at +0x1c, u64 variation
            // start at +0x20, BNSH-relative)
            Reader g = file.at(m.bnsh_off_);
            g.magic("BNSH");
            g = file.at(m.bnsh_off_ + 0x60);
            g.magic("grsc").skip(0x18);
            m.n_variations_ = g.u32();
            m.var_start_ = g.u64();
            // (the location tables' columns: every stage some variation has, in NVN order)
            bool has[8] = {};
            for (uint32_t v = 0; v < m.n_variations_; v++) {
                const uint64_t prog = file.at(m.bnsh_off_ + m.var_start_ + 0x40ull * v + 0x10).ptr();
                if (!prog) continue;
                Reader slots = file.at(m.bnsh_off_ + prog + 8);
                for (int k = 0; k < 11; k++)
                    if (slots.ptr() && kSlotStage[k] >= 0) has[kSlotStage[k]] = true;
            }
            for (int s = 0; s < 8; s++)
                if (has[s]) m.columns.push_back(s);
        }
        return true;
    } catch (const ParseError& e) {
        error = e.what();
        return false;
    }
}

const ShadingModel* Bfsha::model(const std::string& name) const {
    for (const ShadingModel& m : models)
        if (m.name == name) return &m;
    return nullptr;
}

}  // namespace hr
