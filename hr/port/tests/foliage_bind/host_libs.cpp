// gsys::BindUniformBlockByName, BindStorageBlockByName, BindStorageBlockListByName, BindMeshUniformBlock, BindMeshStorageBlockList,
// BindMeshStorageBlock (gsys_FoliageBind.cpp, gsys_FoliageMeshBind.cpp) and
// agl::ShaderProgram's block locations (agl_ShaderProgram.cpp) against the engine's binds by name (emu.py): the case's
// program, names and blocks used in place; every bind and every update of the program, in order.
// Build and run: LIBS=1 hr/port/tests/run.sh foliage_bind [seed]
#include <sys/mman.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <vector>

#include "gsys/gsys_Foliage.h"

namespace {
constexpr u64 kBase = 0x10000000, kSize = 0x10000;
constexpr u64 kUboAlign = 0x8002a580, kSsbAlign = 0x80365940, kUboBind = 0x8353e5d0, kSsbBind = 0x834bc160;
struct Log {
    u32 kind, stage, slot;
    u64 address, size;
    bool operator==(const Log&) const = default;
};
std::vector<Log> g_log;
u64 g_alignFn, g_bindFn;
template <class T> T rd(u64 a) { T v; std::memcpy(&v, reinterpret_cast<const void*>(a), sizeof v); return v; }

// The block's class: its virtuals as the case's table has them
class Block final : public agl::ShaderStorageBlock {
public:
    u32 GetAlignment() const override {
        if (g_alignFn == kUboAlign) return agl::UniformBlock::GetAlignment();
        if (g_alignFn == kSsbAlign) return agl::ShaderStorageBlock::GetAlignment();
        g_log.push_back({4, 0, 0, 0, 0});
        return 0x40;
    }
    void BindStage(nn::gfx::CommandBuffer*, nvn::ShaderStage stage, s32 slot, u64 address, usize size) const override {
        g_log.push_back({g_bindFn == kUboBind ? 1u : g_bindFn == kSsbBind ? 2u : 3u, static_cast<u32>(stage), static_cast<u32>(slot), address, size});
    }
};
}  // namespace

void agl::ShaderProgramState::Update(const ShaderProgram&) {
    // (f_80654cc0: pending work runs unless another thread has the lock; then it waits for that thread)
    if ((lock & 0x7fffffff) != 0 && (lock >> 31) == 0) g_log.push_back({0, 0, 0, 0, 0});
    lock = 0;
}

int main(int argc, char** argv) {
    auto* mem = mmap(reinterpret_cast<void*>(kBase), kSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    std::FILE* f = argc < 2 ? nullptr : std::fopen(argv[1], "rb");
    unsigned n, bad = 0, binds = 0;
    if (reinterpret_cast<u64>(mem) != kBase || !f || std::fread(&n, 4, 1, f) != 1) return 2;
    for (unsigned c = 0; c < n; c++) {
        struct __attribute__((packed)) { u32 which, hint; u64 program, name, object; u32 size; } h;
        u32 count;
        if (std::fread(&h, sizeof h, 1, f) != 1 || std::fread(mem, 1, h.size, f) != h.size || std::fread(&count, 4, 1, f) != 1) return 2;
        std::vector<Log> want(count);
        for (Log& l : want) {
            struct __attribute__((packed)) { u32 a, b, c; u64 d, e; } w;
            if (std::fread(&w, sizeof w, 1, f) != 1) return 2;
            l = {w.a, w.b, w.c, w.d, w.e};
        }
        const u64 blocks = h.which == 2 || h.which == 4 ? rd<u64>(h.object + 0x20) : h.object;
        const u64 table = rd<u64>(blocks);
        g_alignFn = rd<u64>(table + 0x28), g_bindFn = rd<u64>(table + 0x50);
        alignas(16) const Block host;
        for (int k = 0; k < 3; k++) std::memcpy(reinterpret_cast<void*>(blocks + 0x90ull * k), &host, 8);
        g_log.clear();
        agl::JobHolder holder;
        const auto& program = *reinterpret_cast<const agl::ShaderProgram*>(h.program);
        const char* name = reinterpret_cast<const char*>(h.name);
        if (h.which >= 3) name = "";
        if (h.which == 0) gsys::BindUniformBlockByName(holder, program, name, static_cast<s32>(h.hint), *reinterpret_cast<agl::UniformBlock*>(blocks), 0);
        else if (h.which == 1) gsys::BindStorageBlockByName(holder, program, name, *reinterpret_cast<agl::ShaderStorageBlock*>(blocks), nullptr);
        else if (h.which >= 3) {
            const auto& record = *reinterpret_cast<const gsys::MeshDrawRecord*>(h.name);
            const s32 id = static_cast<s32>(h.hint), element = static_cast<s32>(h.program);
            if (h.which == 3) gsys::BindMeshUniformBlock(holder, record, id, *reinterpret_cast<agl::UniformBlock*>(blocks), element);
            else if (h.which == 4) gsys::BindMeshStorageBlockList(holder, record, id, *reinterpret_cast<gsys::StorageBlockList*>(h.object), element);
            else gsys::BindMeshStorageBlock(holder, record, id, *reinterpret_cast<agl::ShaderStorageBlock*>(blocks), element);
        }
        else gsys::BindStorageBlockListByName(holder, program, name, *reinterpret_cast<gsys::StorageBlockList*>(h.object), 0);
        // An unknown alignment is a pure question: how often it is asked is not compared
        std::erase_if(g_log, [](const Log& l) { return l.kind == 4; });
        std::erase_if(want, [](const Log& l) { return l.kind == 4; });
        binds += want.size();
        if (g_log != want) {
            if (bad++ < 5) {
                std::printf("case %u (%u, '%s', kind %u)\n", c, h.which, name, h.which < 3 ? static_cast<unsigned>(program.kind) : 0u);
                for (const auto* list : {&g_log, &want}) {
                    for (const Log& l : *list) std::printf("  %u %u %u %llx %llx;", l.kind, l.stage, l.slot, (unsigned long long)l.address, (unsigned long long)l.size);
                    std::printf("%s\n", list == &want ? " (engine)" : "");
                }
            }
        }
    }
    std::printf("%u cases (%u binds and updates): %u differ\n", n, binds, bad);
    return bad != 0;
}
