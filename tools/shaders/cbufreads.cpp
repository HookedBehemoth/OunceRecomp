// cbufreads: the constant-buffer words one NVN2 stage reads, offline, through the direct back end's translator fork
// (stagetool's twin, work/handover/tools/stagetool.cpp). For the pass verifier (tools/verify/): a draw's blocks are
// compared only at the words its program reads. One line per read, after the translator's passes:
//   read <bank> <offset> <bytes>              (an immediate offset: bank c<bank>, byte offset, width)
//   dyn <bank> <lo> <hi> <bytes> <stride>     (an offset computed in the shader: the byte offsets it can take, lo..hi
//                                              (hi -1: no bound found, up to the bank's end), every one lo + k stride
//                                              (stride 0: lo only), from the offset's IR expression, then for an
//                                              unbounded one the opcode the bound stopped at; bank "?" when the
//                                              bank itself is computed)
//   ssbo <bank> <offset> [written]            (a storage buffer's address and size read from c<bank>+offset)
// Bank 0 is the driver's (c0), 1 the program's own constants (c1), 2 the texture handles (c2), 3.. the user blocks
// (blockdump's slot is the bank).
// Build: tools/shaders/build.sh (as meshtool).
//   cbufreads <stage .bin>...                 (a stage .bin: the 0xd8-byte control section, then the code area; each
//                                              file's lines follow a "stage <file> <code key>" line)
//   cbufreads --seed <seed> [<hex key>...]    (the stages of a shader seed, tools/shadercensus/seed.py: those keys, or
//                                              every stage; "stage seed <key>")
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <map>
#include <set>
#include <tuple>

#include "offline.h"
#include "seed.h"

using offline::Code;
using offline::Env;

namespace {

uint32_t width_of(Shader::IR::Opcode op) {
    using O = Shader::IR::Opcode;
    switch (op) {
    case O::GetCbufU8: case O::GetCbufS8: return 1;
    case O::GetCbufU16: case O::GetCbufS16: return 2;
    case O::GetCbufU32: case O::GetCbufF32: return 4;
    case O::GetCbufU32x2: return 8;
    default: return 0;
    }
}

/// The values a computed constant-buffer offset can take: lo..hi (hi < 0: no bound), each lo + k stride (0: lo only)
struct Range {
    int64_t lo = 0, hi = -1;
    uint64_t stride = 1;
};

uint64_t gcd(uint64_t a, uint64_t b) {
    while (b) a %= b, std::swap(a, b);
    return a;
}

Range unbounded(uint64_t stride = 1) { return {0, -1, stride}; }

std::string g_why;   // (the opcode an unbounded range stopped at: the index's source, printed after the dyn line)

/// An offset expression's range (interval arithmetic over the IR; anything not modelled is unbounded, stride 1)
Range range_of(const Shader::IR::Value& v, int depth = 0) {
    using O = Shader::IR::Opcode;
    if (v.IsImmediate()) return {v.U32(), v.U32(), 0};
    if (depth > 24) return unbounded();
    const Shader::IR::Inst* in = v.InstRecursive();
    if (!in) return unbounded();
    const auto stop = [&]() {
        if (g_why.empty()) {
            g_why = std::string(Shader::IR::NameOf(in->GetOpcode()));
            const Shader::IR::Inst* src = in;
            for (int n = 0; n < 3 && src->NumArgs() && !src->Arg(0).IsImmediate() && src->Arg(0).InstRecursive(); n++) {
                src = src->Arg(0).InstRecursive();
                g_why += "<" + std::string(Shader::IR::NameOf(src->GetOpcode()));
            }
        }
        return unbounded();
    };
    auto imm = [&](int i, uint32_t& out) {
        if (!in->Arg(i).IsImmediate()) return false;
        out = in->Arg(i).U32();
        return true;
    };
    uint32_t k = 0, k2 = 0;
    switch (in->GetOpcode()) {
    case O::Identity: return range_of(in->Arg(0), depth + 1);
    case O::IAdd32: {
        const Range a = range_of(in->Arg(0), depth + 1), b = range_of(in->Arg(1), depth + 1);
        const uint64_t st = gcd(a.stride, b.stride);
        if (a.hi < 0 || b.hi < 0) return {a.lo + b.lo, -1, st};
        return {a.lo + b.lo, a.hi + b.hi, st};
    }
    case O::ISub32:
        if (imm(1, k)) {
            const Range a = range_of(in->Arg(0), depth + 1);
            return {a.lo - k, a.hi < 0 ? -1 : a.hi - k, a.stride};
        }
        return stop();
    case O::IMul32:
    case O::ShiftLeftLogical32: {
        int x = 0;
        if (imm(1, k)) x = 0;
        else if (in->GetOpcode() == O::IMul32 && imm(0, k)) x = 1;
        else return stop();
        const uint64_t m = in->GetOpcode() == O::IMul32 ? k : (uint64_t)1 << (k & 31);
        const Range a = range_of(in->Arg(x), depth + 1);
        if (a.hi < 0) return {a.lo * (int64_t)m, -1, (a.stride ? a.stride : 1) * m};
        return {a.lo * (int64_t)m, a.hi * (int64_t)m, a.stride * m};
    }
    case O::BitwiseAnd32:
        if (imm(1, k) || imm(0, k)) {
            const Range a = range_of(in->Arg(in->Arg(1).IsImmediate() ? 0 : 1), depth + 1);
            const uint64_t low = k ? (k & (~k + 1)) : 1;
            int64_t hi = k;
            if (a.hi >= 0 && a.lo >= 0 && a.hi < hi) hi = a.hi;
            return {0, hi, low};
        }
        return stop();
    case O::BitFieldUExtract:
        if (imm(2, k) && k < 32) return {0, ((int64_t)1 << k) - 1, 1};
        return stop();
    case O::ShiftRightLogical32:
        if (imm(1, k)) {
            const Range a = range_of(in->Arg(0), depth + 1);
            if (a.hi >= 0 && a.lo >= 0) return {a.lo >> (k & 31), a.hi >> (k & 31), 1};
            return {0, (int64_t)(0xffffffffull >> (k & 31)), 1};
        }
        return stop();
    case O::UMin32:
    case O::SMin32:
        if (imm(1, k) || imm(0, k)) {
            const Range a = range_of(in->Arg(in->Arg(1).IsImmediate() ? 0 : 1), depth + 1);
            const int64_t hi = a.hi < 0 ? (int64_t)k : std::min<int64_t>(a.hi, k);
            return {std::min<int64_t>(a.lo, k), hi, 1};
        }
        return stop();
    case O::UClamp32:
    case O::SClamp32:
        if (imm(1, k) && imm(2, k2)) return {(int64_t)k, (int64_t)k2, 1};
        return stop();
    case O::ConvertS32F32:
    case O::ConvertU32F32: {   // (a float clamped to immediates, truncated toward zero)
        const Shader::IR::Inst* c = in->Arg(0).IsImmediate() ? nullptr : in->Arg(0).InstRecursive();
        if (c && c->GetOpcode() == O::FPClamp32 && c->Arg(1).IsImmediate() && c->Arg(2).IsImmediate())
            return {(int64_t)std::max(0.0f, c->Arg(1).F32()), (int64_t)c->Arg(2).F32(), 1};
        return stop();
    }
    case O::SelectU32:
    case O::Phi: {
        Range r{0, 0, 0};
        bool first = true;
        for (size_t i = in->GetOpcode() == O::SelectU32 ? 1 : 0; i < in->NumArgs(); i++) {
            const Shader::IR::Value& av = in->Arg(i);
            if (!av.IsImmediate() && av.InstRecursive() && av.InstRecursive()->GetOpcode() == O::UndefU32) continue;   // (a path that sets no offset)
            const Range a = range_of(av, depth + 1);
            if (first) r = a, first = false;
            else {
                const int64_t lo = std::min(r.lo, a.lo);
                uint64_t st = gcd(gcd(r.stride, a.stride), (uint64_t)std::llabs(a.lo - r.lo));
                r.hi = (r.hi < 0 || a.hi < 0) ? -1 : std::max(r.hi, a.hi);
                r.lo = lo, r.stride = st;
            }
        }
        if (r.stride == 0 && r.hi != r.lo) r.stride = 1;
        return r;
    }
    default: return stop();
    }
}

}  // namespace

/// One stage's reads printed; false: its translation failed
bool reads_of(const Code& m, const char* name) {
    try {
        const Shader::Stage st = m.stage == 5 ? Shader::Stage::Compute : m.stage == 1 ? Shader::Stage::Fragment
                                 : m.stage == 7 ? Shader::Stage::Mesh : m.stage == 6 ? Shader::Stage::Task : Shader::Stage::VertexB;
        Env env(m, st);
        auto tr = offline::translate(env);
        Shader::IR::Program& p = tr->program;
        std::printf("stage %s %016llx\n", name, (unsigned long long)m.key);
        std::set<std::tuple<uint32_t, uint32_t, uint32_t>> reads;                    // (bank, offset, bytes)
        std::set<std::tuple<uint32_t, int64_t, int64_t, uint32_t, uint64_t, std::string>> dyn;   // (bank or ~0, lo, hi, bytes, stride, why)
        for (Shader::IR::Block* b : p.post_order_blocks)
            for (Shader::IR::Inst& i : b->Instructions()) {
                const uint32_t w = width_of(i.GetOpcode());
                if (!w) continue;
                const Shader::IR::Value bank = i.Arg(0), off = i.Arg(1);
                if (!bank.IsImmediate()) {
                    dyn.emplace(~0u, 0, -1, w, 1, "bank");
                    continue;
                }
                if (off.IsImmediate()) {
                    reads.emplace(bank.U32(), off.U32(), w);
                    continue;
                }
                g_why.clear();
                Range r = range_of(off);
                if (r.lo < 0) r.lo = 0;
                // (a bound past the bank's 64 KiB is printed as it is: the verifier stops at the block's end)
                dyn.emplace(bank.U32(), r.lo, r.hi, w, r.stride, r.hi < 0 ? g_why : std::string());
            }
        for (const auto& [bank, off, w] : reads) std::printf("read %u %#x %u\n", bank, off, w);
        for (const auto& [bank, lo, hi, w, st, why] : dyn) {
            if (bank == ~0u) std::printf("dyn ? 0 -1 %u 1\n", w);
            else std::printf("dyn %u %#llx %lld %u %llu%s%s\n", bank, (long long)lo, (long long)hi, w, (unsigned long long)st,
                             why.empty() ? "" : " ", why.c_str());
        }
        for (const auto& d : p.info.storage_buffers_descriptors)
            std::printf("ssbo %u %#x%s\n", d.cbuf_index, d.cbuf_offset, d.is_written ? " written" : "");
        return true;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s %016llx: FAILED: %s\n", name, (unsigned long long)m.key, e.what());
        return false;
    }
}

int main(int argc, char** argv) {
    if (argc < 2) return std::fprintf(stderr, "cbufreads <stage.bin>... | --seed <seed> [<hex key>...]\n"), 2;
    int bad = 0;
    if (std::string(argv[1]) == "--seed") {
        seed::Seed sd;
        if (argc < 3 || !seed::read(argv[2], sd)) return std::fprintf(stderr, "cbufreads: no seed\n"), 2;
        std::set<uint64_t> want;
        for (int a = 3; a < argc; a++) want.insert(std::strtoull(argv[a], nullptr, 16));
        std::set<uint64_t> done;
        for (const seed::Stage& st : sd.stages) {
            const uint64_t k = st.key();
            if ((!want.empty() && !want.count(k)) || !done.insert(k).second) continue;
            Code m;
            try {
                m = offline::load(st.ctl, st.code, st.code_n);
            } catch (const std::exception& e) {
                std::fprintf(stderr, "seed %016llx: FAILED: %s\n", (unsigned long long)k, e.what());
                bad++;
                continue;
            }
            bad += !reads_of(m, "seed");
        }
        for (uint64_t k : want)
            if (!done.count(k)) std::printf("missing %016llx\n", (unsigned long long)k);
        return bad ? 1 : 0;
    }
    for (int a = 1; a < argc; a++) {
        try {
            bad += !reads_of(offline::load_file(argv[a]), argv[a]);
        } catch (const std::exception& e) {
            std::fprintf(stderr, "%s: FAILED: %s\n", argv[a], e.what());
            bad++;
        }
    }
    return bad ? 1 : 0;
}
