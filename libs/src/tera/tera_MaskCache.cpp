#include "tera/tera_GridMesh.h"

namespace tera {

namespace {

constexpr u64 kContextNoSearch = 1ull << 28;
constexpr f32 kNoFarOverride = -1.0f;

bool EntryMatches(const MaskCacheEntry& e, u32 key, u32 stamp) {
    return e.key == key && e.stamp == stamp;
}

u32 CoreIndex(u32 tlsSlot) {
    const u64 v = Thread::GetTlsValue(tlsSlot);
    if (v == 0) return static_cast<u32>(Thread::GetCurrentCoreNumber());
    return static_cast<u32>(v) - 1u;
}

}  // namespace

MaskCacheEntry* MaskCacheLookup(const MaskCacheArgs& a) {
    const agl::DrawContext& ctx = *a.ctx;
    const auto pass = static_cast<TerrainPass>(ctx.passByte);
    const gsys::GridOccluder* occluder = (pass == TerrainPass::kMain2 || pass == TerrainPass::kMain) ? a.occluder : nullptr;

    const u8 teraView = ctx.viewSlot;
    const u8 camera = ctx.viewIndex;
    const u32 stampSlot = a.cameras->count <= camera ? 0u : camera;
    const u32* stamp = &a.cameras->slots[stampSlot].stamp;
    const u32 key = (a.drawer_view << 16) | (static_cast<u32>(teraView) << 8) | camera;

    const u32 workers = a.workers;
    const u32 count = static_cast<u32>(a.cache->entries.size());
    MaskCacheEntry* const entries = a.cache->entries.data();
    MaskCacheEntry* entry = nullptr;
    if ((ctx.passWord & kContextNoSearch) == 0 && workers != 0) {
        const u32 limit = workers << 3;
        u32 i = 0;
        do {
            for (u32 p = 0; p < 4 && entry == nullptr; ++p) {
                const u32 idx = i + p < count ? i + p : 0u;
                MaskCacheEntry* e = entries + idx;
                if (EntryMatches(*e, key, *stamp)) entry = e;
            }
            if (entry != nullptr) break;
            i += 4;
        } while (i != limit);
    }

    if (entry == nullptr) {
        const u32 slot = CoreIndex(a.tls_slot) + (workers << 3);
        entry = entries;
        if (slot < count) entry = entries + static_cast<s64>(static_cast<s32>(slot));
    }

    if (!EntryMatches(*entry, key, *stamp)) {
        entry->key = key;
        entry->stamp = *stamp;
        ViewMaskArgs m;
        m.deformables = a.deformables;
        m.tera_view = teraView;
        m.camera_index = camera;
        m.camera = &a.cameras->slots[camera].camera;
        m.occluder = occluder;
        m.record_count = a.stage->records.size();
        m.records = a.stage->records.data();
        m.mask_records = static_cast<u32>(a.stage->records.size());
        m.far_override = pass == TerrainPass::kAltMeshes ? a.alt_far : kNoFarOverride;
        m.cascade_pass = pass == TerrainPass::kCascade;
        m.deformable_group = 0;
        m.cascades = a.cascades;
        ViewMaskBuild(entry->mask, m);
    }
    return entry;
}

}  // namespace tera
