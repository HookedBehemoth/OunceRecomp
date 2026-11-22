/* Host-owned graphics entry points. Passes of draw records are checked and counted; resource use that has not yet moved
   to the new renderer is rejected. This module is intentionally independent of NVN command lists. */
#include "graphics_host_api.h"
#include "vk_internal.h"
#include "vk_check.h"
#include <mutex>
#include <unordered_map>
#include <unordered_set>

namespace hsd {
namespace {

std::atomic<uint64_t> passes{0}, empty_passes{0}, draws{0}, bindings{0}, data_bytes{0}, unbound{0}, with_program{0},
    target_w{0}, target_h{0};
std::mutex programs_lock;
std::unordered_set<uint64_t> program_sources; /* game programs bound by draws that have no host program */

/* Host programs: the game's stages as it set them up. They are translated by the shader translator on their first
   execution, through a program whose serial is the handle's (with bit 62 set, past the runtime's own serials); the
   legacy path prefetches the same code meanwhile, and the translator shares translations by code. */
std::mutex host_programs_lock;
std::unordered_map<uint64_t, nvn_prog> host_programs;
uint64_t next_program = 1;
std::atomic<uint64_t> programs_made{0}, programs_gone{0};

HostGfxHandle program_create(const HostGfxProgramDesc* d) {
    nvn_prog p{};
    p.magic = NVN_MAGIC('P', 'R', 'O', 'G');
    p.nstage = d->stage_count;
    for (uint32_t i = 0; i < d->stage_count; i++) p.sd[i] = {d->stages[i].code_source, d->stages[i].control_source};
    std::lock_guard<std::mutex> g(host_programs_lock);
    const uint64_t h = next_program++;
    p.serial = 1ull << 62 | h;
    host_programs.emplace(h, p);
    programs_made.fetch_add(1, std::memory_order_relaxed);
    return {h};
}

void program_release(HostGfxHandle h) {
    std::lock_guard<std::mutex> g(host_programs_lock);
    if (!host_programs.erase(h.value)) {
        strict_event("host graphics invalid program", "released a program the renderer did not make");
        return;
    }
    programs_gone.fetch_add(1, std::memory_order_relaxed);
}

HostGfxHandle unavailable_buffer(const HostGfxBufferDesc*) {
    strict_event("host graphics buffer not implemented", "a migrated OoT path created a host buffer");
    return {};
}
void unavailable_buffer_release(HostGfxHandle) {}
void* unavailable_map(HostGfxHandle, uint64_t, uint64_t) { return nullptr; }
HostGfxHandle unavailable_texture(const HostGfxTextureDesc*) {
    strict_event("host graphics texture not implemented", "a migrated OoT path created a host texture");
    return {};
}
void unavailable_texture_release(HostGfxHandle) {}
void unavailable_upload(HostGfxHandle, const HostGfxUpload*) {
    strict_event("host graphics upload not implemented", "a migrated OoT path uploaded host texture data");
}
/* Records are checked and counted. They are not executed yet: a record names its program, states, textures and samplers
   by the game's identity until those are host-owned, and a record without host handles is not executable. */
void pass_submit(const HostGfxPass* p) {
    if (!p) {
        strict_event("host graphics invalid pass", "renderer received no pass");
        return;
    }
    passes.fetch_add(1, std::memory_order_relaxed);
    if (!p->draw_count) {
        empty_passes.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    if (!p->width || !p->height) {
        strict_event("host graphics invalid pass", "a pass with draws has no target size");
        return;
    }
    target_w.store(p->width, std::memory_order_relaxed);
    target_h.store(p->height, std::memory_order_relaxed);
    draws.fetch_add(p->draw_count, std::memory_order_relaxed);
    bindings.fetch_add(p->binding_count, std::memory_order_relaxed);
    data_bytes.fetch_add(p->data_bytes, std::memory_order_relaxed);
    {
        std::lock_guard<std::mutex> g(programs_lock);
        std::lock_guard<std::mutex> h(host_programs_lock);
        for (uint32_t i = 0; i < p->draw_count; i++) {
            const HostGfxDraw& d = p->draws[i];
            if (!d.program.value) {
                unbound.fetch_add(1, std::memory_order_relaxed);
                program_sources.insert(d.program_source);
            } else if (!host_programs.count(d.program.value)) {
                strict_event("host graphics invalid program", "a draw binds a program the renderer does not hold");
            } else {
                with_program.fetch_add(1, std::memory_order_relaxed);
            }
        }
    }
    static std::atomic<uint64_t> last_report{0};
    const uint64_t n = passes.load(std::memory_order_relaxed);
    uint64_t expected = last_report.load(std::memory_order_relaxed);
    if (n - expected >= 1000 && last_report.compare_exchange_strong(expected, n, std::memory_order_relaxed)) {
        size_t programs;
        {
            std::lock_guard<std::mutex> g(programs_lock);
            programs = program_sources.size();
        }
        logf("host graphics: %llu passes (%llu empty) to %llux%llu, %llu draws, %llu bindings, %llu KiB of blocks and "
             "indices; %llu draws with a host program, %llu without (%zu game programs); host programs %llu made, %llu released",
             (unsigned long long)n, (unsigned long long)empty_passes.load(std::memory_order_relaxed),
             (unsigned long long)target_w.load(std::memory_order_relaxed),
             (unsigned long long)target_h.load(std::memory_order_relaxed),
             (unsigned long long)draws.load(std::memory_order_relaxed),
             (unsigned long long)bindings.load(std::memory_order_relaxed),
             (unsigned long long)(data_bytes.load(std::memory_order_relaxed) >> 10),
             (unsigned long long)with_program.load(std::memory_order_relaxed),
             (unsigned long long)unbound.load(std::memory_order_relaxed), programs,
             (unsigned long long)programs_made.load(std::memory_order_relaxed),
             (unsigned long long)programs_gone.load(std::memory_order_relaxed));
    }
}

const HostGfxApi api = {
    unavailable_buffer,
    unavailable_buffer_release,
    unavailable_map,
    unavailable_texture,
    unavailable_texture_release,
    unavailable_upload,
    program_create,
    program_release,
    pass_submit,
};

}  // namespace
}  // namespace hsd

extern "C" MKWVK_EXPORT const HostGfxApi* host_gfx_api() { return &hsd::api; }
