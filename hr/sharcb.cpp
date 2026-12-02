// The sharcb reader (sharcb.h), after tools/dump/sharcb.py.
#include "sharcb.h"

#include <algorithm>
#include <cstring>
#include <string_view>

#include "reader.h"

namespace hr {

bool Sharcb::parse(std::vector<uint8_t> bytes, std::string& error) {
    b_ = std::move(bytes);
    const Reader file(b_.data(), b_.size());
    try {
        // (header: "BAHS", u32 version 11, u32 file size, ..., +0x14 u32 data start D, u32 code blob size, u32 code
        // blob start B; +0x150 the string pool)
        Reader h = file.at(0);
        h.magic("BAHS");
        if (h.u32() != 11) throw ParseError("BAHS version not 11");
        h = file.at(0x14);
        const uint32_t base = h.u32(), blob_size = h.u32(), blob = h.u32();
        pool_end_ = base;
        // (D+0x150: u32 program table offset (from D+0x150), u32 stage count; the stage records from D+0x158)
        Reader t = file.at(base + 0x150);
        const uint32_t table = t.u32(), count = t.u32();
        uint64_t at = base + 0x158;
        for (uint32_t i = 0; i < count; i++) {
            // (stage: u32 record bytes, u32 kind, u32, u32, u64 code offset in the blob, u32 control bytes, s32 the control
            // section from record + 0x10; the code area runs to the control's +0x44)
            Reader r = file.at(at);
            const uint32_t step = r.u32();
            StageRec s;
            s.kind = r.u32();
            r.u32(), r.u32();
            const uint64_t off = r.u64();
            r.u32();
            const int32_t rel = r.i32();
            s.control = file.view(at + 16 + rel, 0xd8);
            uint32_t end;
            std::memcpy(&end, s.control + 0x44, 4);
            if (off + end > blob_size) throw ParseError("a stage's code past the blob");
            s.code = file.view(blob + off, end), s.code_size = end;
            stages_.push_back(s);
            if (step < 16) throw ParseError("a stage record of " + std::to_string(step) + " bytes");
            stages_.back().record = file.view(at, step), stages_.back().record_bytes = step;
            at += step;
        }
        // (programs: u32 table bytes, u32 count; each {u32 bytes, u32 name bytes, u32 kinds, u32 first stage, the name,
        // u32 options bytes, u32 option count, options {u32 bytes, u32 name bytes, u32 value count, u32, NUL-terminated
        // name and values}})
        Reader pt = file.at(base + 0x150 + table);
        pt.u32();
        const uint32_t n = pt.u32();
        uint64_t p = pt.pos();
        for (uint32_t i = 0; i < n; i++) {
            Reader r = file.at(p);
            const uint32_t size = r.u32(), nlen = r.u32();
            ProgramEntry e;
            e.kinds = r.u32(), e.first = r.u32();
            const char* nm = (const char*)r.bytes(nlen);
            e.name.assign(nm, strnlen(nm, nlen));
            r.u32();
            const uint32_t ocount = r.u32();
            for (uint32_t k = 0; k < ocount; k++) {
                const uint64_t o = r.pos();
                const uint32_t ob = r.u32();
                r.u32();
                const uint32_t nv = r.u32();
                r.u32();
                const char* s = (const char*)file.view(r.pos(), ob - 16);
                const char* end = s + (ob - 16);
                std::vector<std::string> strs;
                for (const char* q = s; q < end && strs.size() < nv + 1u;) {
                    const size_t l = strnlen(q, end - q);
                    strs.emplace_back(q, l);
                    q += l + 1;
                }
                if (strs.empty()) throw ParseError("an option with no name");
                e.options.emplace_back(strs[0], std::vector<std::string>(strs.begin() + 1, strs.end()));
                r = file.at(o + ob);
            }
            programs_.push_back(std::move(e));
            if (size < 16) throw ParseError("a program record of " + std::to_string(size) + " bytes");
            p += size;
        }
        return true;
    } catch (const ParseError& e) {
        error = e.what();
        return false;
    }
}

const Sharcb::ProgramEntry* Sharcb::program(const std::string& name) const {
    for (const ProgramEntry& p : programs_)
        if (p.name == name) return &p;
    return nullptr;
}

bool Sharcb::stage(const ProgramEntry& p, uint32_t variation, uint32_t kind, StageBinary& out) const {
    if (!(p.kinds >> kind & 1)) return false;
    const uint32_t width = (uint32_t)__builtin_popcount(p.kinds);
    const uint32_t rank = (uint32_t)__builtin_popcount(p.kinds & ((1u << kind) - 1));
    const uint64_t i = (uint64_t)p.first + (uint64_t)variation * width + rank;
    if (i >= stages_.size() || stages_[i].kind != kind) return false;
    out.nvn_stage = kind == 0 ? 0 : kind == 1 ? 1 : -1;
    out.control = stages_[i].control, out.control_size = 0xd8;
    out.code = stages_[i].code, out.code_size = stages_[i].code_size;
    return true;
}

namespace {
// g_83f47500: the gate bit of each engine stage (0 vertex, 1 fragment, 2 geometry, 3 compute, 4 task, 5 mesh, 6)
constexpr uint16_t kStageGate[7] = {0x1, 0x2, 0x4, 0x20, 0x40, 0x80, 0x100};
constexpr uint32_t kNone = 0xffffffffu;
}  // namespace

const uint8_t* Sharcb::engine_stage_record(const ProgramEntry& p, uint32_t variation, uint32_t s) const {
    // f_80b66400 0x80b66648..0x80b6672c: the stage's rank within a variation and the variation's width by the kind
    // bits, the index first + rank + width * variation (32 bits), the records walked from D+0x158 by their +0 sizes
    const uint32_t k = p.kinds;
    uint32_t rank = 0;
    if (k & 0x48) rank = 0;
    else if (k & 0x10) rank = s == 1 ? 0 : s - 3;
    else if (k & 0x20) rank = s != 1;
    else if (k & 1) rank = s;
    if (!(k >> s & 1)) return nullptr;
    uint32_t width = k & 0x20 ? 2 : 1;
    if (k & 1) width = 2;
    if (k & 0x14) width = 3;
    if (k & 8) width = 1;
    const uint32_t i = p.first + rank + width * variation;
    if (i == kNone || i >= stages_.size()) return nullptr;
    return stages_[i].record;
}

uint32_t Sharcb::block_location(const uint8_t* record, List which, const char* name) const {
    // The record R's list (uniform blocks: i32 count R+0x24, u64 offset R+0x28; storage: R+0x30 / R+0x34), made a
    // pointer R+0x10+offset by sharcb_stage_relocate 0x80b66220 (0 stays null), its 16-byte entries {u64 name offset,
    // u32 location, u32}, the name offsets from the file + 0x150 (header +0xc bit 2) else R+0x10. Uniform: f_80656260
    // (count 0: none); storage: inline at 0x80656560..0x8065659c (null list or count 0: none). Samplers: i32 count R+0x54,
    // offset R+0x58, 12-byte entries {u32 name offset, u32, u32 location} (program_sampler_locations_resolve's inline
    // lookup, 0x80655554..0x806555dc: count 0 none; the relocation reads the name offset's low word, 0x80b6631c)
    const uint64_t r = (uint64_t)(record - b_.data());
    const bool storage = which == List::Storage, sampler = which == List::Sampler;
    auto u32 = [&](uint64_t a) { uint32_t v = 0; if (a + 4 <= b_.size()) std::memcpy(&v, b_.data() + a, 4); return v; };
    auto u64 = [&](uint64_t a) { uint64_t v = 0; if (a + 8 <= b_.size()) std::memcpy(&v, b_.data() + a, 8); return v; };
    const uint32_t count = u32(r + (sampler ? 0x54 : storage ? 0x30 : 0x24));
    const uint64_t raw = u64(r + (sampler ? 0x58 : storage ? 0x34 : 0x28));
    const uint32_t stride = sampler ? 12 : 16;
    if (!raw || (int32_t)count <= 0) return kNone;   // (the relocation runs for 0 < count only, 0x80b6623c)
    const uint64_t list = r + 0x10 + raw;
    const uint64_t names = u32(0xc) & 4 ? 0x150 : r + 0x10;
    // a name with '[' (looked for up to its NUL, at most 0x400001 characters) also matches by its part before it, cut
    // to 0x3f characters (0x806562e8..0x80656360)
    const size_t len = std::strlen(name);
    const char* bracket = (const char*)std::memchr(name, '[', std::min<size_t>(len, 0x400001));
    const std::string_view full(name, len);
    const std::string_view key(name, bracket ? std::min<size_t>(bracket - name, 0x3f) : 0);
    for (uint32_t k = 0; k < count; k++) {
        const uint64_t e = list + (uint64_t)stride * k;
        const uint64_t at = names + (sampler ? u32(e) : u64(e));
        if (at >= b_.size()) continue;
        const char* str = (const char*)b_.data() + at;
        const std::string_view sv(str, strnlen(str, b_.size() - at));
        if (sv == full || (bracket && sv == key)) return u32(e + 8);
    }
    return kNone;
}

uint32_t Sharcb::location(const ProgramEntry& p, uint32_t variation, bool storage, const std::string& name,
                          uint32_t word) const {
    return resolve(p, variation, storage ? List::Storage : List::Uniform, name, word);
}

uint32_t Sharcb::sampler_location(const ProgramEntry& p, uint32_t variation, const std::string& name, uint32_t word) const {
    return resolve(p, variation, List::Sampler, name, word);
}

uint32_t Sharcb::compute_sampler_location(const ProgramEntry& p, uint32_t variation, const std::string& name) const {
    if (!(p.kinds >> 3 & 1)) return kNone;
    return sampler_location(p, variation, name);
}

uint32_t Sharcb::resolve(const ProgramEntry& p, uint32_t variation, List list, const std::string& name, uint32_t word) const {
    // The program object (f_80b66400 0x80b66624..0x80b66958, per engine stage 0..6 with a record): the kind byte
    // [prog+0x21] (fresh 0: [prog+0x1c] = 0x2ffffffff, 0x80b664f0) and the record slots [prog+0x88] / +0x98 / +0xa8
    // (each R+0x10): 0 / 2 kind 0, +0x88 / +0x98; 1 +0xa8 (a kind above 1 becomes 0); 3 kind 2, +0x88; 4 / 5 kind 1,
    // +0x88 / +0x98; 6 kind 3, +0x88
    uint8_t kind = 0;
    const uint8_t* slot[3] = {};
    for (uint32_t s = 0; s < 7; s++) {
        const uint8_t* rec = engine_stage_record(p, variation, s);
        if (!rec) continue;
        if (s == 1) {
            if (kind > 1) kind = 0;
            slot[2] = rec;
        } else if (s == 0 || s == 2) {
            kind = 0, slot[s == 0 ? 0 : 1] = rec;
        } else if (s == 3) {
            kind = 2, slot[0] = rec;
        } else if (s == 4 || s == 5) {
            kind = 1, slot[s == 4 ? 0 : 1] = rec;
        } else {
            kind = 3, slot[0] = rec;
        }
    }
    // The record a stage reads by the kind (the resolvers' B21 / B31 / B40 / B48 / B73, shader_program_create's loop)
    auto stage_slot = [&](uint32_t s) -> const uint8_t* {
        switch (s) {
        case 0: return kind == 0 ? slot[0] : nullptr;
        case 1: return kind < 2 ? slot[2] : nullptr;
        case 2: return kind == 0 ? slot[1] : nullptr;
        case 3: return kind == 2 ? slot[0] : nullptr;
        case 4: return kind == 1 ? slot[0] : nullptr;
        case 5: return kind == 1 ? slot[1] : nullptr;
        default: return kind == 3 ? slot[0] : nullptr;
        }
    };
    // The gate [prog+0x168] (shader_program_create: 0x100 for kind 3 with +0x88, 0x80656db4; else the gate bits of the
    // stages whose record is set, 0x80656a3c..0x80656ae4, stored at 0x80656cb8)
    uint16_t gate = 0;
    if (kind == 3 && slot[0]) gate = 0x100;
    else
        for (uint32_t s = 0; s < 7; s++)
            if (stage_slot(s)) gate |= kStageGate[s];

    // The resolve (0x80655edc..0x80656064; f_80656420 the same with the storage lookup): per stage the location v
    // (none unless gated and found), then the word's update by its mode byte
    uint8_t b[4];
    std::memcpy(b, &word, 4);
    auto set = [&](uint32_t w) { std::memcpy(b, &w, 4); };
    for (uint32_t s = 0; s < 7; s++) {
        uint32_t v = kNone;
        if (kStageGate[s] & gate)
            if (const uint8_t* rec = stage_slot(s)) v = block_location(rec, list, name.c_str());
        const uint8_t lo = (uint8_t)v;
        uint8_t m = b[3];
        if (m == 0xfb) {   // (B56: reset, then mode 0xff)
            set(kNone);
            if (s == 1) {
                b[2] = lo;
                continue;
            }
            m = 0xff;
        } else if (s == 1) {   // (B29 / B65 / B66 / B30)
            if (m <= 0xfd) {
                if (v == kNone) continue;
                set(kNone);
            }
            b[2] = lo;
            continue;
        }
        if (s == 0 || s == 2) {   // (B13 / B58..B61 / B14)
            if (m != 0xff) {
                if (v == kNone) continue;
                if (m != 0xfe) b[2] = 0xff;
                b[0] = b[1] = 0xff, b[3] = 0xff;
            }
            b[s == 0 ? 0 : 1] = lo;
        } else if (s == 3) {   // (B26 / B44 / B45)
            if (m != 0xfd) {
                if (v == kNone) continue;
                b[1] = b[2] = 0xff, b[3] = 0xfd;
            }
            b[0] = lo;
        } else if (s == 4 || s == 5) {   // (B10 / B50 / B51 / B78 / B52)
            if (m != 0xfe) {
                if (v == kNone) continue;
                if (m != 0xff) b[2] = 0xff;
                b[0] = b[1] = 0xff, b[3] = 0xfe;
            }
            b[s == 4 ? 0 : 1] = lo;
        } else {   // (stage 6: B36 / B67 / B68)
            if (m != 0xfc) {
                if (v == kNone) break;
                b[1] = b[2] = 0xff, b[3] = 0xfc;
            }
            b[0] = lo;
        }
    }
    std::memcpy(&word, b, 4);
    return word;
}

uint32_t Sharcb::compute_location(const ProgramEntry& p, uint32_t variation, bool storage, const std::string& name) const {
    if (!(p.kinds >> 3 & 1)) return kNone;
    return location(p, variation, storage, name);
}

bool Sharcb::block_slot(const ProgramEntry& p, uint32_t variation, uint32_t kind, const std::string& name, uint32_t& slot,
                        uint32_t& bytes) const {
    if (!(p.kinds >> kind & 1)) return false;
    const uint32_t width = (uint32_t)__builtin_popcount(p.kinds);
    const uint32_t rank = (uint32_t)__builtin_popcount(p.kinds & ((1u << kind) - 1));
    const uint64_t i = (uint64_t)p.first + (uint64_t)variation * width + rank;
    if (i >= stages_.size() || stages_[i].kind != kind) return false;
    const StageRec& s = stages_[i];
    const uint32_t words = s.record_bytes / 4;
    auto w = [&](uint32_t k) { uint32_t v; std::memcpy(&v, s.record + 4 * k, 4); return v; };
    constexpr uint32_t kPool = 0x150;
    for (uint32_t k = 8; k + 3 < words; k++) {
        const uint32_t o = w(k);
        if (o == 0 || kPool + o >= pool_end_ || b_[kPool + o - 1] != 0 || w(k + 1) != 0 || w(k + 3) == 0) continue;
        const char* str = (const char*)b_.data() + kPool + o;
        if (strnlen(str, pool_end_ - kPool - o) != name.size() || name.compare(0, name.size(), str, name.size()) != 0) continue;
        slot = w(k + 2), bytes = w(k + 3);
        return true;
    }
    return false;
}

}  // namespace hr
