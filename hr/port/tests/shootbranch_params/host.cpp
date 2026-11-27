// Compares hr/port/foliage/shootbranch_params.cpp's vegetation_shootbranch_params with the engine's results from
// emu.py: both blocks' whole data regions, bitwise. The inputs the adapter computes come from the ported lookups on the
// case's maps: node_tree_value = vegetation_param_id_lookup(map 0x940, name), the extra's j = param_id_map_find(map
// 0xa60, key). Build (repository root):
//   g++ -std=c++20 -O2 -ffp-contract=off -Ihr hr/port/tests/shootbranch_params/host.cpp \
//       hr/port/foliage/shootbranch_params.cpp hr/port/foliage/shoot_params.cpp hr/port/foliage/tex_params.cpp \
//       hr/port/foliage/param_id_lookup.cpp -ffunction-sections -fdata-sections -fuse-ld=lld -Wl,--gc-sections -o host
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <string>
#include <vector>

#include "port/foliage/param_id_lookup.h"
#include "port/foliage/shootbranch_params.h"

using namespace hr::port::foliage;

static FILE* f;
template <class T> static T rd() {
    T v{};
    if (std::fread(&v, sizeof v, 1, f) != 1) throw 1;
    return v;
}
static std::vector<uint8_t> rdb(size_t n) {
    std::vector<uint8_t> s(n);
    if (n && std::fread(s.data(), 1, n, f) != n) throw 1;
    return s;
}
static ParamIdMap rdmap() {
    ParamIdMap m;
    const uint32_t cap = rd<uint32_t>();
    m.used = rd<uint32_t>();
    rd<uint32_t>();
    m.slots.resize(cap);
    for (auto& s : m.slots) s[0] = rd<uint32_t>(), s[1] = rd<uint32_t>();
    return m;
}

int main(int argc, char** argv) {
    if (argc < 2 || !(f = std::fopen(argv[1], "rb"))) return 2;
    const uint32_t n = rd<uint32_t>();
    uint32_t bad = 0, written = 0, nt_found = 0, extra_hit = 0, leaf_set = 0, leaf_id = 0;
    try {
        for (uint32_t c = 0; c < n; c++) {
            const uint32_t count = rd<uint32_t>();
            const int32_t nb = rd<int32_t>(), nl = rd<int32_t>(), ne = rd<int32_t>();
            const uint32_t n830 = rd<uint32_t>(), lt_type = rd<uint32_t>(), col3 = rd<uint32_t>();
            const uint32_t p_off = rd<uint32_t>(), l_off = rd<uint32_t>();
            rd<uint32_t>();
            const ParamIdMap m940 = rdmap();
            std::deque<ResParamNode> nodes(rd<uint32_t>());
            std::vector<int32_t> parents(nodes.size());
            for (size_t k = 0; k < nodes.size(); k++) nodes[k].bytes = rdb(0x180), parents[k] = rd<int32_t>();
            for (size_t k = 0; k < nodes.size(); k++) nodes[k].parent = parents[k] < 0 ? nullptr : &nodes[(size_t)parents[k]];
            const ParamIdMap ma60 = rdmap();
            std::vector<uint32_t> ekeys(n830 ? n830 : 1);
            for (auto& k : ekeys) k = rd<uint32_t>();

            struct Branch { uint32_t kind; int32_t ni; std::string name; int32_t lcount, llook; uint32_t texnull, tex, ff; };
            std::vector<Branch> br(nb > 0 ? (size_t)nb : 0);
            for (auto& b : br) {
                b.kind = rd<uint32_t>();
                b.ni = rd<int32_t>();
                const uint16_t len = rd<uint16_t>();
                const auto s = rdb(len);
                b.name.assign(s.begin(), s.end());
                b.lcount = rd<int32_t>();
                b.llook = rd<int32_t>();
                b.texnull = rd<uint32_t>();
                b.tex = rd<uint32_t>();
                b.ff = rd<uint32_t>();
            }
            struct Extra { uint32_t kind, w[4]; };
            std::vector<Extra> ex(ne > 0 ? (size_t)ne : 0);
            for (auto& e : ex) { e.kind = rd<uint32_t>(); for (auto& x : e.w) x = rd<uint32_t>(); }
            ShootBranchInputs in;
            in.count = count;
            in.leaves.resize(nl > 0 ? (size_t)nl : 0);
            for (auto& l : in.leaves) {
                const uint32_t kind = rd<uint32_t>();
                const int32_t ni = rd<int32_t>();
                l = kind == 2 ? &nodes[(size_t)ni] : nullptr;
            }
            auto pdata = rdb(0x2000), ldata = rdb(0x2400);
            const auto pinit = pdata;
            const auto pwant = rdb(0x2000), lwant = rdb(0x2400);

            for (size_t i = 0; i < br.size(); i++) {
                const Branch& b = br[i];
                ShootBranchSource s;
                s.present = b.kind == 2;
                if (s.present) {
                    s.res = &nodes[(size_t)b.ni];
                    s.node_tree_value = vegetation_param_id_lookup(m940, b.name.c_str());
                    s.leaf_lookup = b.lcount >= 1 ? b.llook : 0;
                    s.tex_id = b.texnull ? 0 : b.tex;
                    std::memcpy(&s.f_81039000, &b.ff, 4);
                    const int32_t j = param_id_map_find(ma60, ekeys[i < n830 ? i : 0]);
                    if (j >= 0 && j < ne && ex[(size_t)j].kind == 2) {
                        s.extra.present = true;
                        s.extra.w30 = ex[(size_t)j].w[0];
                        s.extra.w34 = ex[(size_t)j].w[1];
                        s.extra.w38 = ex[(size_t)j].w[2];
                        s.extra.w3c = ex[(size_t)j].w[3];
                    }
                    written++;
                    nt_found += s.node_tree_value > 0;
                    extra_hit += s.extra.present;
                    if (s.leaf_lookup > 0) leaf_id++;
                    const uint32_t li = (uint32_t)(s.leaf_lookup & ~(s.leaf_lookup >> 31));
                    leaf_set += li < in.leaves.size() && in.leaves[li];
                }
                in.branches.push_back(s);
            }
            ShootBranchTargets t;
            t.params = pdata.data();
            t.params_members = {BlockMember{p_off, 0}};
            t.lowtree = ldata.data();
            t.lowtree_members = {BlockMember{l_off, (uint8_t)lt_type}};
            t.lowtree_stride_col3 = col3 != 0;
            vegetation_shootbranch_params(in, t);
            if (const char* d = std::getenv("SB_CASE"); d && (uint32_t)std::atoi(d) == c) {
                std::printf("count %u nb %d p_off 0x%x\n", count, nb, p_off);
                for (size_t i = 0; i < br.size(); i++) std::printf(" br %zu kind %u\n", i, br[i].kind);
                for (size_t k = 0; k < pdata.size(); k++)
                    if (pdata[k] != pwant[k] || pdata[k] != pinit[k])
                        std::printf("  +0x%zx init %02x got %02x want %02x\n", k, pinit[k], pdata[k], pwant[k]);
            }
            for (size_t k = 0; k < pdata.size(); k++)
                if (pdata[k] != pwant[k]) {
                    if (bad++ < 20) std::printf("case %u: params +0x%zx (rec %ld +0x%lx) got %02x want %02x\n", c, k, ((long)k - (long)p_off) / 0x30, ((long)k - (long)p_off) % 0x30, pdata[k], pwant[k]);
                    break;
                }
            for (size_t k = 0; k < ldata.size(); k++)
                if (ldata[k] != lwant[k]) {
                    if (bad++ < 20) std::printf("case %u: lowtree +0x%zx (off 0x%x type %u col3 %u) got %02x want %02x\n", c, k, l_off, lt_type, col3, ldata[k], lwant[k]);
                    break;
                }
        }
    } catch (int) {
        std::printf("short file\n");
        return 2;
    }
    std::printf("%u cases, %u records (node tree found %u, extra %u, leaf id > 0 %u, leaf resource %u), %u differ\n", n,
                written, nt_found, extra_hit, leaf_id, leaf_set, bad);
    return bad != 0;
}
