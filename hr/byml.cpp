// A BYML reader (byml.h).
#include "byml.h"

#include <cstring>

namespace hr {

namespace {

class Reader {
public:
    Reader(const std::vector<uint8_t>& d, bool be) : d_(d), be_(be) {}
    bool root(BymlNode& out) {
        if (!strtab(u32(4), keys_) || !strtab(u32(8), strs_)) return false;
        const uint32_t r = u32(12);
        return r && node(at(r), r, out, 0);
    }

private:
    const std::vector<uint8_t>& d_;
    const bool be_;
    std::vector<std::string> keys_, strs_;
    bool ok(uint64_t o, uint64_t n) const { return o + n <= d_.size(); }
    uint8_t at(uint64_t o) const { return ok(o, 1) ? d_[o] : 0; }
    uint32_t u32(uint64_t o) const {
        if (!ok(o, 4)) return 0;
        const uint8_t* p = d_.data() + o;
        return be_ ? (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]
                   : (uint32_t)p[3] << 24 | (uint32_t)p[2] << 16 | (uint32_t)p[1] << 8 | p[0];
    }
    uint64_t u64(uint64_t o) const {
        const uint64_t a = u32(o), b = u32(o + 4);
        return be_ ? a << 32 | b : b << 32 | a;
    }
    /// A container header's count (the type byte comes first in both byte orders)
    uint32_t count(uint64_t o) const { return be_ ? u32(o) & 0xFFFFFF : u32(o) >> 8; }
    bool strtab(uint32_t off, std::vector<std::string>& out) const {
        if (!off) return true;
        if (at(off) != 0xC2) return false;
        const uint32_t n = count(off);
        for (uint32_t i = 0; i < n; i++) {
            const uint64_t s = off + (uint64_t)u32(off + 4 + 4ull * i);
            uint64_t e = s;
            while (e < d_.size() && d_[e]) e++;
            if (e >= d_.size()) return false;
            out.emplace_back((const char*)d_.data() + s, e - s);
        }
        return true;
    }
    bool node(uint8_t t, uint32_t v, BymlNode& out, int depth) const {
        if (depth > 32) return false;
        out.type = t;
        switch (t) {
        case 0xA0: out.str = v < strs_.size() ? strs_[v] : ""; return true;
        case 0xA1:
        case 0xA2: {   // (binary: u32 size, then the data; 0xA2 adds a u32 alignment and puts the data at that alignment
            // from the file start (the effect files' PtclBin, vfx_resource_load 0x81272760))
            const uint32_t n = u32(v), align = t == 0xA2 ? u32(v + 4) : 1;
            uint64_t s = v + (t == 0xA2 ? 8 : 4);
            if (t == 0xA2 && align > 1) s = (s + align - 1) / align * align;
            if (!ok(s, n)) return false;
            out.str.assign((const char*)d_.data() + s, n);
            return true;
        }
        case 0xD0: out.num = v != 0, out.u64 = v != 0; return true;
        case 0xD1: out.num = (int32_t)v, out.u64 = (uint64_t)(int64_t)(int32_t)v; return true;
        case 0xD3: out.num = v, out.u64 = v; return true;
        case 0xD2: {
            float f;
            std::memcpy(&f, &v, 4);
            out.num = f;
            return true;
        }
        case 0xD4:
        case 0xD5:
        case 0xD6: {   // (the 64-bit values are stored at offset v)
            if (!ok(v, 8)) return false;
            out.u64 = u64(v);
            if (t == 0xD4) out.num = (double)(int64_t)out.u64;
            else if (t == 0xD5) out.num = (double)out.u64;
            else std::memcpy(&out.num, &out.u64, 8);
            return true;
        }
        case 0xC0: {
            if (at(v) != 0xC0) return false;
            const uint32_t n = count(v);
            const uint64_t vals = v + 4 + ((n + 3) & ~3u);
            if (!ok(v + 4, n) || !ok(vals, 4ull * n)) return false;
            out.items.resize(n);
            for (uint32_t i = 0; i < n; i++)
                if (!node(at(v + 4 + i), u32(vals + 4ull * i), out.items[i], depth + 1)) return false;
            return true;
        }
        case 0xC1: {   // (an entry: the key index in 24 bits, then the type byte; little endian: key in the low bits)
            if (at(v) != 0xC1) return false;
            const uint32_t n = count(v);
            if (!ok(v + 4, 8ull * n)) return false;
            for (uint32_t i = 0; i < n; i++) {
                const uint64_t e = v + 4 + 8ull * i;
                const uint32_t k = be_ ? u32(e) >> 8 : u32(e) & 0xFFFFFF;
                if (k >= keys_.size()) return false;
                if (!node(at(e + 3), u32(e + 4), out.dict[keys_[k]], depth + 1)) return false;
            }
            return true;
        }
        default: return true;   // (other kinds (binary, hash dictionaries): kept as their type only)
        }
    }
};

}  // namespace

bool byml_read(const std::vector<uint8_t>& data, BymlNode& root) {
    if (data.size() < 16) return false;
    const bool le = data[0] == 'Y' && data[1] == 'B', be = data[0] == 'B' && data[1] == 'Y';
    if (!le && !be) return false;
    return Reader(data, be).root(root);
}

}  // namespace hr
