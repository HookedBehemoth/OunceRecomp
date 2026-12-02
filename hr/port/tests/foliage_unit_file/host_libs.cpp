// gsys::LoadFoliageUnitPlacementFile (libs/src/gsys/gsys_Foliage.cpp) against the engine's
// foliage_unit_placement_file_load (emu.py): the record's flags, the handle, the request's path and label.
// Build and run: LIBS=1 hr/port/tests/run.sh foliage_unit_file [seed]
#include <cstdio>
#include <cstring>

#include "gsys/gsys_Foliage.h"
#include <cstdlib>
#include "gsys/gsys_Env.h"

// (the test never writes the environment block)
void gsys::RmViewRecord::WriteEnvBlock(s32) { std::abort(); }

namespace {
int g_requests;
char g_path[0x100], g_label[0x100];
}  // namespace
void gsys::RequestResourceLoad(ResourceLoadHandle&, const char* pPath, const char* pLabel) {
    g_requests++;
    std::snprintf(g_path, sizeof g_path, "%s", pPath);
    std::snprintf(g_label, sizeof g_label, "%s", pLabel);
}

int main(int argc, char** argv) {
    std::FILE* f = argc < 2 ? nullptr : std::fopen(argv[1], "rb");
    unsigned n, bad = 0, posted = 0;
    if (!f || std::fread(&n, 4, 1, f) != 1) return 2;
    for (unsigned i = 0; i < n; i++) {
        struct {
            u32 flags, kind, enabled;
            u8 handle[8];
            char folder[0x100], banc[0x100];
            u32 flagsAfter;
            u8 handleAfter[8];
            s32 requests;
            char path[0x100], label[0x100];
        } c;
        if (std::fread(&c, sizeof c, 1, f) != 1) return 2;
        gsys::FoliageUnitRecord record;
        std::memcpy(&record.flags, &c.flags, 4), record.kind = c.kind, record.enabled = c.enabled;
        gsys::ResourceLoadHandle handle;
        std::memcpy(static_cast<void*>(&handle), c.handle, 8);
        g_requests = 0, g_path[0] = g_label[0] = 0;
        gsys::LoadFoliageUnitPlacementFile(record, handle, c.folder, c.banc);
        posted += g_requests;
        if (std::memcmp(&record.flags, &c.flagsAfter, 4) || std::memcmp(&handle, c.handleAfter, 8) ||
            g_requests != c.requests || std::strcmp(g_path, c.path) || std::strcmp(g_label, c.label)) {
            if (bad++ < 5) std::printf("case %u: '%s' / '%s', '%s' / '%s'\n", i, g_path, c.path, g_label, c.label);
        }
    }
    std::printf("%u cases (%u requests): %u differ\n", n, posted, bad);
    return bad != 0;
}
