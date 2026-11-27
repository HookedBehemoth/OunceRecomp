// Verified against 0x801e9390 .. 0x801e93d4 by line on 2026-11-27: 0 deviations fixed
#include "port/model/shape_item_lod.h"

namespace hr::port::model {

// ---- shape_item_submesh_count 0x801e9390..0x801e93d4 --------------------------------------------------------------

/// The LOD count is read through SR's FSHP (SI+0x68 -> +8), the mesh through the unit's entry for SI+0x18 (the same
/// FSHP for an owning shape). lod is sign-extended (smaddl).
int32_t shape_item_submesh_count(const ShapeItemObject& item, int32_t lod) {
    if (item.shape->fshp->lod_count == 0) return 1;                        // 0x801e939c cbz
    const ShapeFile* shape = item.model->shape_entries[item.shape_index].shape;   // umull 0x70
    return shape->lods[lod].submesh_count;                                 // smaddl 0x38; ldrh +0x34
}

}  // namespace hr::port::model
