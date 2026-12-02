// Runs tera::NormalizePath (libs/src/tera/tera_Path.cpp) and tera::Scene::SetFolder (tera_SceneFolder.cpp) on emu.py's
// cases: the text, the scene's flags and where the folder's name is.
// Build and run: LIBS=1 hr/port/tests/run.sh terrain_scene_folder [seed]
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "tera/tera_Node.h"
#include "tera/tera_Path.h"

int main(int, char** argv) {
    FILE* f = std::fopen(argv[1], "rb");
    auto rd = [&](void* p, size_t n) { if (std::fread(p, n, 1, f) != 1) std::exit(2); };
    uint32_t n, bad = 0;
    rd(&n, 4);
    alignas(16) static uint8_t memory[sizeof(tera::Scene)];
    auto& scene = *reinterpret_cast<tera::Scene*>(memory);
    for (uint32_t i = 0; i < n; i++) {
        uint32_t kind, separator, on, flags, wantFlags;
        int32_t wantName;
        char path[0x100], want[0x100];
        rd(&kind, 4), rd(&separator, 4), rd(&on, 4), rd(&flags, 4), rd(path, 0x100), rd(want, 0x100), rd(&wantFlags, 4), rd(&wantName, 4);
        auto& folder = scene.folders[0];
        folder.Init();
        std::memset(folder.buffer, 'q', 0xff);
        scene.flags = flags;
        const char* pointer = path;
        if (kind == 0) tera::NormalizePath(folder.top, folder.size, path, static_cast<char>(separator), on & 1);
        else scene.SetFolder(pointer, on & 1);
        const int32_t name = kind == 0 ? 0 : static_cast<int32_t>(scene.folder_name - folder.top);
        const bool ok = std::strcmp(folder.top, want) == 0 && scene.flags == wantFlags && name == wantName;
        if (!ok && bad < 8) std::printf("case %u kind %u sep %c on %u '%s': '%s' engine '%s', flags %x %x, name %d %d\n", i, kind, separator, on, path, folder.top, want, scene.flags, wantFlags, name, wantName);
        bad += !ok;
    }
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
