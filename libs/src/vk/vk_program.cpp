// The engine's programs: vk_program.h
#include "vk_program.h"

#include <cstdio>

#include "os.h"
#include "ounce/ounce_Settings.h"
#include "vk_compute.h"
#include "vk_draw.h"
#include "vk_internal.h"
#include "vk_shader.h"
#include "vk_address_map.h"

namespace vk {
namespace {

std::atomic<uint64_t> serials{0};
std::atomic<int64_t> st_made{0}, st_released{0}, st_freed{0};

}  // namespace

void program_free(vk::Program* p) {
    graphics_slot_free(p->graphics.load(std::memory_order_acquire));
    compute_slot_free(p->compute.load(std::memory_order_acquire));
    st_freed.fetch_add(1, std::memory_order_relaxed);
    delete p;
}

}  // namespace vk

namespace vk {

Program* CreateProgram(s32 n, const nn::gfx::ShaderStageCode* stages) {
    using namespace vk;
    if (n < 0 || n > 6) return nullptr;
    vk::Program* p = new vk::Program;
    p->serial = serials.fetch_add(1, std::memory_order_relaxed) + 1;
    p->nstage = (uint32_t)n;
    for (int i = 0; i < n; i++) p->stages[i] = stages[i];
    st_made.fetch_add(1, std::memory_order_relaxed);
    graphics_program_made(p);
    compute_program_made(p);
    return p;
}

void PrepareProgram(Program* p, s32 n, const nn::gfx::VertexAttribState* attributes) {
    uint8_t types[16]{};
    vk::vertex_attribute_types(attributes, n, types);
    vk::graphics_program_prepare(p, types);
}

void ReleaseProgram(Program* p) {
    vk::st_released.fetch_add(1, std::memory_order_relaxed);
    p->released.store(true, std::memory_order_release);
    vk::program_unref(p);
}

}  // namespace vk
