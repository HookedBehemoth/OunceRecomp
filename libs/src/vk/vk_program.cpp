// The engine's programs: vk_program.h
#include "vk_Options.h"
#include "vk_program.h"

#include <cstdio>

#include "os.h"
#include "ounce/ounce_Settings.h"
#include "vk_compute.h"
#include "vk_internal.h"
#include "vk_shader.h"
#include "vk_address_map.h"

extern "C" int hos_mapped_range(const void* p, size_t n);   // (runtime/hos.h)

namespace hsd {
namespace {

std::atomic<uint64_t> serials{0};
std::atomic<int64_t> st_made{0}, st_released{0}, st_freed{0};

/// nvn.shader_dump=<dir>: a stage's code (from its GPU address, up to 64 KiB while mapped) and control section (0x800
/// bytes) as <code address>.code / .ctl, for libs/src/vk/shadertool
void dump_stage(const nn::gfx::ShaderStageCode& st) {
    const char* const dir = vk::GetOptions().shaderDumpFolder.c_str();
    if (!*dir || !st.codeAddress || !st.pControl) return;
    char path[OS_PATH_MAX];
    std::snprintf(path, sizeof path, "%s/%010llx.code", dir, (unsigned long long)st.codeAddress);
    if (os_path_kind(path) != OS_PATH_NONE) return;
    os_mkdir(dir);
    const uint64_t n = vk::GetContiguousSize(st.codeAddress, 0x10000);
    const uint8_t* const code = n ? vk::GetCpuPointer(st.codeAddress) : nullptr;
    if (FILE* f = std::fopen(path, "wb")) {
        if (code) std::fwrite(code, 1, (size_t)n, f);
        std::fclose(f);
    }
    std::snprintf(path, sizeof path, "%s/%010llx.ctl", dir, (unsigned long long)st.codeAddress);
    if (FILE* f = std::fopen(path, "wb")) {
        if (hos_mapped_range(st.pControl, 0x800)) std::fwrite(st.pControl, 1, 0x800, f);
        std::fclose(f);
    }
}

}  // namespace

void program_free(vk::Program* p) {
    graphics_slot_free(p->graphics.load(std::memory_order_acquire));
    compute_slot_free(p->compute.load(std::memory_order_acquire));
    st_freed.fetch_add(1, std::memory_order_relaxed);
    delete p;
}

void program_counts(int64_t* made, int64_t* released, int64_t* freed) {
    *made = st_made.load(std::memory_order_relaxed), *released = st_released.load(std::memory_order_relaxed);
    *freed = st_freed.load(std::memory_order_relaxed);
}

}  // namespace hsd

namespace vk {

Program* CreateProgram(s32 n, const nn::gfx::ShaderStageCode* stages) {
    using namespace hsd;
    if (n < 0 || n > 6) return nullptr;
    vk::Program* p = new vk::Program;
    p->serial = serials.fetch_add(1, std::memory_order_relaxed) + 1;
    p->nstage = (uint32_t)n;
    for (int i = 0; i < n; i++) p->stages[i] = stages[i], dump_stage(stages[i]);
    st_made.fetch_add(1, std::memory_order_relaxed);
    graphics_program_made(p);
    compute_program_made(p);
    return p;
}

void ReleaseProgram(Program* p) {
    if (!p) return;
    hsd::st_released.fetch_add(1, std::memory_order_relaxed);
    p->released.store(true, std::memory_order_release);
    hsd::program_unref(p);
}

}  // namespace vk
