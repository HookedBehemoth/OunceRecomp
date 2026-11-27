// Verified against 0x80435bc0..0x80435de0 (+ the stubs below) and 0x83be2200..0x83be286c by line on 2026-11-27: 0 deviations fixed
// Sections (see shape_lookup.h for the unit):
//   tera_shape_lookup          0x80435bc0..0x80435de0 (+ the stubs 0x804369fc, 0x80436a0c, 0x80436a14, 0x80436ad8,
//                              0x80436c48..0x80436c60, 0x80436d6c, 0x80436ee4..0x80436ef0)
//   tera_render_type_option    f_83be2200 0x83be2200..0x83be2494 (the TeraTerrain branch)
#include "port/terrain/shape_lookup.h"

#include <cstring>

#include "port/terrain/ground_draw.h"

namespace hr::port::terrain {

// ---- tera_shape_lookup (0x80435bc0..0x80435de0) ----

bool tera_shape_lookup(const TeraDrawer& s, const TeraDrawerUnit& unit, uint32_t view_index,
                       const TeraDrawContext& ctx, const TeraShapeUnit& shape, const TeraDrawGlobals& g,
                       void* const* alt_meshes, TeraShapeLookup* out) {
    const uint8_t pass = ctx.pass;                                                     // w23
    const TeraDrawViewEntry& e = s.views[view_index < s.view_count ? view_index : 0u]; // smaddl, csel hs
    TeraDrawView* tv = e.view;
    void* const* meshes = pass == (uint8_t)TerrainPass::kAltMeshes ? alt_meshes : tv->meshes;
    for (int k = 0; k < 6; k++) out->meshes[k] = meshes[k];
    // The gates (0x80435ca4..0x80435d04)
    if ((~g.flags & 0xcu) != 0) return false;                                          // bic, cbnz
    if (g.busy != 0) return false;
    if (!(g.config->flags & 1)) return false;
    if (g.override_ != nullptr) {
        if (g.override_->flags & 1) return false;
        if (g.override_->mode != 0xfe) return false;
    }
    if (tv->flags & (1u << 10)) return false;
    if (s.scene == nullptr) return false;
    // The stage (0x80435d08..0x80435d2c, 0x80436ee4)
    void* stage = nullptr;
    for (int64_t n = tv->stage_count, i = 0; n >= 1 && i < n; i++) {                  // b.lt #1; subs, b.ne
        void* p = tv->stages[i];
        if (*reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(p) + 0x10) == kTeraGroundStageType) {
            stage = p;
            break;
        }
    }
    // The material (0x80435d64..0x80435dc4): the first of U's slots equal to the shape's material index
    const uint32_t mi = shape.material_index;                                          // ldrh
    int slot = -1;
    for (int k = 0; k < 8; k++) {
        if ((uint32_t)unit.material_slots[k] == mi) {
            slot = k;
            break;
        }
    }
    if (slot < 0) return false;                                                        // 0x80436c50
    out->view = tv;
    out->stage = stage;
    out->material = (TeraMaterialSlot)slot;
    const void* const* r1 = static_cast<const void* const*>(shape.res[1]);            // [[shape+0x68]+8]
    out->name = static_cast<const char*>(r1[1]);                                       // [..+8]
    out->pass = ctx.pass;                                                              // re-read (w28)
    return true;
}

// ---- tera_render_type_option (f_83be2200, the TeraTerrain branch) ----

TeraRenderType tera_render_type_option(const char* model_name, const char* shape_name, uint32_t* bit) {
    *bit = 0;
    if (std::strcmp(model_name, "TeraTerrain") != 0) return TeraRenderType::kNone;    // bounded 0x400001 compares
    struct Entry {
        const char* name;
        uint32_t bit;
        TeraRenderType type;
    };
    static constexpr Entry kShapes[] = {
        {"NormalNear", 0x1, TeraRenderType::kNormal},   {"NormalMiddle", 0x2, TeraRenderType::kNormal},
        {"NormalFar", 0x4, TeraRenderType::kNormal},    {"DegeneracyX", 0x8, TeraRenderType::kHiatusX},
        {"DegeneracyY", 0x10, TeraRenderType::kHiatusY},
    };
    for (const Entry& en : kShapes) {
        if (std::strcmp(shape_name, en.name) == 0) {
            *bit = en.bit;                                                             // obj+0x10 |= bit
            return en.type;                                                            // appended to the option list
        }
    }
    return TeraRenderType::kNone;
}

const char* tera_render_type_value(TeraRenderType t) {
    switch (t) {
    case TeraRenderType::kNormal: return "tera_render_normal";
    case TeraRenderType::kHiatusX: return "tera_render_hiatus_x";
    case TeraRenderType::kHiatusY: return "tera_render_hiatus_y";
    case TeraRenderType::kNone: break;
    }
    return nullptr;
}

}  // namespace hr::port::terrain
