// tera::RenderTypeOption / RenderTypeValue (libs/src/tera/tera_GridMesh.cpp) against the engine's option callback
// (emu.py): the option's value and the bit.
// Build and run: LIBS=1 hr/port/tests/run.sh terrain_render_type [seed]
#include <cstdio>
#include <cstring>

#include "tera/tera_GridMesh.h"

int main(int argc, char** argv) {
    std::FILE* f = argc < 2 ? nullptr : std::fopen(argv[1], "rb");
    unsigned n, bad = 0, options = 0;
    if (!f || std::fread(&n, 4, 1, f) != 1) return 2;
    for (unsigned i = 0; i < n; i++) {
        struct { char model[64], shape[64], value[64]; u32 bit; } c;
        if (std::fread(&c, sizeof c, 1, f) != 1) return 2;
        u32 bit;
        const char* value = tera::RenderTypeValue(tera::RenderTypeOption(c.model, c.shape, &bit));
        options += value != nullptr;
        bad += bit != c.bit || std::strcmp(value ? value : "", c.value) != 0;
    }
    std::printf("%u cases (%u options): %u differ\n", n, options, bad);
    return bad != 0;
}
