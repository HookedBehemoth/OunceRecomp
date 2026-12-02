#include "tera/tera_GridMesh.h"

#include "nn/util/util_Memory.h"

namespace tera {

namespace {

constexpr u8 kCtxNoSearch = 1u << 4;
constexpr u8 kPassMain = 0;
constexpr u8 kPassMain2 = 3;
constexpr u8 kPassAltMeshes = 7;
constexpr u8 kPassCascade = 8;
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
    const u8* ctx = a.ctx;
    const u8 pass = ctx[0x39];
    const gsys::GridOccluder* occluder = (pass == kPassMain2 || pass == kPassMain) ? a.occluder : nullptr;

    const u8 teraView = ctx[0x38];
    const u8 camera = ctx[0x63];
    const u32 stampSlot = a.cameras->count <= camera ? 0u : camera;
    const u32* stamp = &a.cameras->slots[stampSlot].stamp;
    const u32 key = (a.drawer_view << 16) | (static_cast<u32>(teraView) << 8) | camera;

    const u32 workers = a.workers;
    const u32 count = static_cast<u32>(a.cache->entries.size());
    MaskCacheEntry* const entries = a.cache->entries.data();
    MaskCacheEntry* entry = nullptr;
    if (!(ctx[3] & kCtxNoSearch) && workers != 0) {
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
        m.far_override = pass == kPassAltMeshes ? a.alt_far : kNoFarOverride;
        m.cascade_pass = pass == kPassCascade;
        m.deformable_group = 0;
        m.cascades = a.cascades;
        ViewMaskBuild(entry->mask, m);
    }
    return entry;
}

bool ShapeLookup(const Drawer& s, const DrawerUnit& unit, u32 viewIndex, const DrawContext& ctx, const ShapeUnit& shape,
                 const DrawGlobals& g, void* const* altMeshes, ShapeLookupResult* out) {
    const u8 pass = ctx.pass;
    const DrawViewEntry& e = s.views[viewIndex < static_cast<u32>(s.views.size()) ? static_cast<s32>(viewIndex) : 0];
    DrawView* tv = e.view;
    void* const* meshes = pass == static_cast<u8>(TerrainPass::kAltMeshes) ? altMeshes : tv->meshes;
    for (s32 k = 0; k < 6; k++) out->meshes[k] = meshes[k];

    if ((~g.flags & 0xcu) != 0) return false;
    if (g.busy != 0) return false;
    if (!(g.config->flags & 1)) return false;
    if (g.override_ != nullptr) {
        if (g.override_->flags & 1) return false;
        if (g.override_->mode != 0xfe) return false;
    }
    if (tv->flags & (1u << 10)) return false;
    if (s.scene == nullptr) return false;

    void* stage = nullptr;
    for (s32 i = 0; i < tv->stages.size(); i++) {   // (a count below 1 finds no stage)
        void* p = tv->stages[i];
        u32 type;
        nn::util::CopyMemory(&type, static_cast<const u8*>(p) + 0x10, 4);
        if (type == kGroundStageType) {
            stage = p;
            break;
        }
    }

    const u32 mi = shape.material_index;
    s32 slot = -1;
    for (s32 k = 0; k < 8; k++) {
        if (static_cast<u32>(unit.material_slots[k]) == mi) {
            slot = k;
            break;
        }
    }
    if (slot < 0) return false;

    out->view = tv;
    out->stage = stage;
    out->material = static_cast<MaterialSlot>(slot);
    const void* const* r1 = static_cast<const void* const*>(shape.res[1]);
    out->name = static_cast<const char*>(r1[1]);
    out->pass = ctx.pass;
    return true;
}

}  // namespace tera
