// view/projection.h's ports against emu.py's runs of sead_persp_proj_inline_a 0x8025b910 and f_8025d0c0 0x8025d0c0:
// P's 0xf8 bytes after, the return (P+0xc) and the virtual calls, bitwise. Usage: host <cases.bin>
#include <cstdio>
#include <cstring>
#include <vector>

#include "port/view/projection.h"

using namespace hr::port::view;

namespace {
const uint64_t kUpd = 0x30000010, kRot = 0x30000020, kVt = 0x10000200;
uint8_t kPatM[0x40], kPatD[0x40];
struct Log {
    uint32_t id;
    uint64_t fn;
    int32_t rot;
};
struct Hooks final : ProjectionHooks {
    std::vector<Log> log;
    void update_matrix(uint64_t fn, SeadProjection& p) override { log.push_back({1, fn, 0}), std::memcpy(p.matrix, kPatM, 0x40); }
    void rotate_matrix(uint64_t fn, SeadProjection& p, int32_t r) override { log.push_back({2, fn, r}), std::memcpy(p.device_matrix, kPatD, 0x40); }
};
}  // namespace

int main(int argc, char** argv) {
    for (int i = 0; i < 0x40; i++) kPatM[i] = (uint8_t)(i * 29 + 3), kPatD[i] = (uint8_t)(i * 53 + 7);
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    uint32_t n = 0;
    if (std::fread(&n, 4, 1, f) != 1) return 2;
    uint32_t differ = 0;
    for (uint32_t c = 0; c < n; c++) {
        uint32_t kind;
        uint8_t before[0xf8], after[0xf8];
        float m[4][4];
        int32_t flip, mode;
        uint32_t g[3];
        uint64_t ret;
        uint32_t nlog;
        if (std::fread(&kind, 4, 1, f) != 1 || std::fread(before, 0xf8, 1, f) != 1 || std::fread(m, 0x40, 1, f) != 1 || std::fread(&flip, 4, 1, f) != 1 ||
            std::fread(&mode, 4, 1, f) != 1 || std::fread(g, 12, 1, f) != 1 || std::fread(after, 0xf8, 1, f) != 1 || std::fread(&ret, 8, 1, f) != 1 ||
            std::fread(&nlog, 4, 1, f) != 1)
            return 2;
        std::vector<Log> elog(nlog);
        for (Log& l : elog)
            if (std::fread(&l.id, 4, 1, f) != 1 || std::fread(&l.fn, 8, 1, f) != 1 || std::fread(&l.rot, 4, 1, f) != 1) return 2;
        SeadProjectionVtable vt{};
        SeadProjectionMatrix o;
        std::memcpy(&o, before, 0xf8);
        Hooks h;
        bool bad = false;
        uint64_t upd = 0, rot = 0;
        if (std::fread(&upd, 8, 1, f) != 1 || std::fread(&rot, 8, 1, f) != 1) return 2;
        vt.update_matrix = upd, vt.rotate_matrix = rot;
        o.p.vtable = &vt;
        uint64_t got_ret = ~0ull;
        if (kind == 0) {
            float(*r)[4] = projection_matrix(o.p, mode, h);
            got_ret = (uint64_t)((const uint8_t*)r - (const uint8_t*)&o);
        } else {
            ProjectionGlobals pg{(int32_t)g[0], g[1], g[2]};
            projection_from_matrix(o, m, flip, pg, &vt);
        }
        uint8_t mine[0xf8];
        std::memcpy(mine, &o, 0xf8);
        const uint64_t vt_guest = kind ? 0x84c18df0ull : kVt;
        std::memcpy(mine, &vt_guest, 8);
        if (std::memcmp(mine, after, 0xf8) != 0 || got_ret != ret || h.log.size() != elog.size()) bad = true;
        for (size_t k = 0; !bad && k < elog.size(); k++)
            if (h.log[k].id != elog[k].id || h.log[k].fn != elog[k].fn || h.log[k].rot != elog[k].rot) bad = true;
        if (bad && differ++ < 5) {
            std::printf("case %u kind %u differs:", c, kind);
            for (int k = 0; k < 0xf8; k++)
                if (mine[k] != after[k]) std::printf(" +%x %02x/%02x", k, mine[k], after[k]);
            std::printf(" ret %llx/%llx log %zu/%zu\n", (unsigned long long)got_ret, (unsigned long long)ret, h.log.size(), elog.size());
        }
    }
    std::printf("projection: %u cases, %u differ\n", n, differ);
    return differ ? 1 : 0;
}
