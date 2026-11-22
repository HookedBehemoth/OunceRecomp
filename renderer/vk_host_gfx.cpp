/* Host-owned graphics entry points. Passes of draw records are checked and counted; resource use that has not yet moved
   to the new renderer is rejected. This module is intentionally independent of NVN command lists. */
#include "graphics_host_api.h"
#include "vk_internal.h"
#include "vk_check.h"
#include <mutex>
#include <unordered_set>

namespace hsd {
namespace {

std::atomic<uint64_t> passes{0}, empty_passes{0}, draws{0}, bindings{0}, data_bytes{0}, unbound{0}, target_w{0},
    target_h{0};
std::mutex programs_lock;
std::unordered_set<uint64_t> program_sources; /* the game programs the recorded draws bind, until host programs exist */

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
        for (uint32_t i = 0; i < p->draw_count; i++) {
            const HostGfxDraw& d = p->draws[i];
            if (!d.program.value) {
                unbound.fetch_add(1, std::memory_order_relaxed);
                program_sources.insert(d.program_source);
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
             "indices; %llu draws wait for host programs (%zu game programs)",
             (unsigned long long)n, (unsigned long long)empty_passes.load(std::memory_order_relaxed),
             (unsigned long long)target_w.load(std::memory_order_relaxed),
             (unsigned long long)target_h.load(std::memory_order_relaxed),
             (unsigned long long)draws.load(std::memory_order_relaxed),
             (unsigned long long)bindings.load(std::memory_order_relaxed),
             (unsigned long long)(data_bytes.load(std::memory_order_relaxed) >> 10),
             (unsigned long long)unbound.load(std::memory_order_relaxed), programs);
    }
}

const HostGfxApi api = {
    unavailable_buffer,
    unavailable_buffer_release,
    unavailable_map,
    unavailable_texture,
    unavailable_texture_release,
    unavailable_upload,
    pass_submit,
};

}  // namespace
}  // namespace hsd

extern "C" MKWVK_EXPORT const HostGfxApi* host_gfx_api() { return &hsd::api; }
