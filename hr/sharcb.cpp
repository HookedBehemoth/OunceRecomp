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

uint32_t Sharcb::compute_location(const ProgramEntry& p, uint32_t variation, bool storage, const std::string& name) const {
    constexpr uint32_t kind = 3, kNone = 0xffffffffu;
    if (!(p.kinds >> kind & 1)) return kNone;
    const uint32_t width = (uint32_t)__builtin_popcount(p.kinds);
    const uint32_t rank = (uint32_t)__builtin_popcount(p.kinds & ((1u << kind) - 1));
    const uint64_t i = (uint64_t)p.first + (uint64_t)variation * width + rank;
    if (i >= stages_.size() || stages_[i].kind != kind) return kNone;
    const StageRec& s = stages_[i];
    const uint64_t r = (uint64_t)(s.record - b_.data());
    auto u32 = [&](uint64_t a) { uint32_t v = 0; if (a + 4 <= b_.size()) std::memcpy(&v, b_.data() + a, 4); return v; };
    auto u64 = [&](uint64_t a) { uint64_t v = 0; if (a + 8 <= b_.size()) std::memcpy(&v, b_.data() + a, 8); return v; };
    const uint32_t count = u32(r + (storage ? 0x30 : 0x24));
    const uint64_t list = u64(r + (storage ? 0x34 : 0x28));
    if (!list) return kNone;
    const uint64_t names = u32(0xc) & 4 ? 0x150 : r + 0x10;
    std::string key = name;                                    // (the part before '[', at most 0x3f characters)
    if (const size_t b = key.find('['); b != std::string::npos) key.resize(std::min<size_t>(b, 0x3f));
    for (uint32_t k = 0; k < count; k++) {
        const uint64_t e = r + 0x10 + list + 16ull * k;
        const uint64_t at = names + u64(e);
        if (at >= b_.size()) continue;
        const char* str = (const char*)b_.data() + at;
        const size_t len = strnlen(str, b_.size() - at);
        const std::string_view sv(str, len);
        if (sv == name || (key.size() != name.size() && sv == key)) return 0xfdffff00u | (u32(e + 8) & 0xff);
    }
    return kNone;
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
