/* Host-owned graphics entry points. Stage 1 records semantic UI batches and rejects resource use that has not yet moved
   to the new renderer. This module is intentionally independent of NVN command lists. */
#include "graphics_host_api.h"
#include "vk_internal.h"
#include "vk_check.h"

namespace hsd {
namespace {

std::atomic<uint64_t> ui_batches{0}, ui_items{0}, ui_empty{0}, ui_pictures{0}, ui_texts{0}, ui_captures{0}, ui_glyphs{0},
    ui_untextured{0};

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
void ui_submit(const HostGfxUiBatch* b) {
    if (!b) {
        strict_event("host graphics invalid UI batch", "renderer received no batch");
        return;
    }
    ui_batches.fetch_add(1, std::memory_order_relaxed);
    ui_items.fetch_add(b->item_count, std::memory_order_relaxed);
    if (!b->item_count) ui_empty.fetch_add(1, std::memory_order_relaxed);
    if (b->item_count && !b->items) {
        strict_event("host graphics invalid UI batch", "items missing");
        return;
    }
    for (uint32_t i = 0; i < b->item_count; i++) {
        const HostGfxUiItem& it = b->items[i];
        switch (it.kind) {
        case HOST_GFX_UI_TEXTURE: ui_pictures.fetch_add(1, std::memory_order_relaxed); break;
        case HOST_GFX_UI_GLYPH_RUN:
            ui_texts.fetch_add(1, std::memory_order_relaxed);
            ui_glyphs.fetch_add(it.glyphs, std::memory_order_relaxed);
            break;
        case HOST_GFX_UI_CAPTURE: ui_captures.fetch_add(1, std::memory_order_relaxed); break;
        default: strict_event("host graphics unknown UI item", "a batch carried an item kind the renderer does not draw");
        }
        if (!it.texture_count && it.kind != HOST_GFX_UI_GLYPH_RUN) ui_untextured.fetch_add(1, std::memory_order_relaxed);
    }
    static std::atomic<uint64_t> last_report{0};
    const uint64_t batches = ui_batches.load(std::memory_order_relaxed);
    uint64_t expected = last_report.load(std::memory_order_relaxed);
    if ((batches - expected >= 1000) && last_report.compare_exchange_strong(expected, batches, std::memory_order_relaxed))
        logf("host graphics: %llu UI batches (%llu empty), %llu items: %llu pictures (%llu untextured), %llu text runs "
             "(%llu glyphs), %llu captures (execution pending)",
             (unsigned long long)batches, (unsigned long long)ui_empty.load(std::memory_order_relaxed),
             (unsigned long long)ui_items.load(std::memory_order_relaxed),
             (unsigned long long)ui_pictures.load(std::memory_order_relaxed),
             (unsigned long long)ui_untextured.load(std::memory_order_relaxed),
             (unsigned long long)ui_texts.load(std::memory_order_relaxed),
             (unsigned long long)ui_glyphs.load(std::memory_order_relaxed),
             (unsigned long long)ui_captures.load(std::memory_order_relaxed));
}

const HostGfxApi api = {
    unavailable_buffer,
    unavailable_buffer_release,
    unavailable_map,
    unavailable_texture,
    unavailable_texture_release,
    unavailable_upload,
    ui_submit,
};

}  // namespace
}  // namespace hsd

extern "C" MKWVK_EXPORT const HostGfxApi* host_gfx_api() { return &hsd::api; }
