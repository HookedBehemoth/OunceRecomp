// cbufreads: the constant-buffer words one NVN2 stage reads, offline, through the direct back end's translator fork
// (stagetool's twin, work/handover/tools/stagetool.cpp). For the pass verifier (tools/verify/): a draw's blocks are
// compared only at the words its program reads. One line per read, after the translator's passes:
//   read <bank> <offset> <bytes>              (an immediate offset: bank c<bank>, byte offset, width)
//   dyn <bank> <imm> <bytes>                  (an offset computed in the shader: the immediate part, when the offset is
//                                              base + imm, else 0; the word range is not known)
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
        std::set<std::tuple<int, uint32_t, uint32_t, uint32_t>> reads;   // (kind 0 read / 1 dyn, bank, offset, bytes)
        for (Shader::IR::Block* b : p.post_order_blocks)
            for (Shader::IR::Inst& i : b->Instructions()) {
                const uint32_t w = width_of(i.GetOpcode());
                if (!w) continue;
                const Shader::IR::Value bank = i.Arg(0), off = i.Arg(1);
                if (!bank.IsImmediate()) {
                    reads.emplace(1, ~0u, 0, w);
                    continue;
                }
                if (off.IsImmediate()) {
                    reads.emplace(0, bank.U32(), off.U32(), w);
                    continue;
                }
                uint32_t imm = 0;   // (base + imm: the immediate part)
                const Shader::IR::Inst* d = off.InstRecursive();
                if (d && d->GetOpcode() == Shader::IR::Opcode::IAdd32) {
                    if (d->Arg(1).IsImmediate()) imm = d->Arg(1).U32();
                    else if (d->Arg(0).IsImmediate()) imm = d->Arg(0).U32();
                }
                reads.emplace(1, bank.U32(), imm, w);
            }
        for (const auto& [k, bank, off, w] : reads) {
            if (bank == ~0u) std::printf("dyn ? 0 %u\n", w);
            else std::printf("%s %u %#x %u\n", k ? "dyn" : "read", bank, off, w);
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
