// Verified against 0x8051a860 .. 0x8051a994 by line on 2026-11-27: 0 deviations fixed (on the literal form,
// hr/port/scene_b08_shapes_add.cpp; this file is its readability pass, object code identical:
// work/handover/tools/port_neutral.py)
// model_scene_b08_shapes_add (header: port/model/scene_b08_shapes.h).
#include "port/model/scene_b08_shapes.h"

namespace hr::port::model {

namespace RecordState = render::RecordState;

uint32_t model_scene_b08_shapes_add(SceneB08List& o, const ShadowModel& model) {
    const uint32_t n = model.shape_count;                                  // 0x8051a880 ldrh
    if (n == 0) return 0;                                                  // cbz -> 0x8051a990 (w22 = 0)
    const uint32_t lod = (uint32_t)(model.unk_40->lod & RecordState::kLodMask) << RecordState::kLodShift;   // 0x8051a8ac ubfiz #6, #4
    uint32_t any = 0;                                                      // w22
    for (uint32_t k = 0; k != n; k++) {                                    // x21 (byte offset 2k)
        const ModelShape* shape = model_shape_get(model, model.shape_ids[k]);   // 0x8051a8b4..0x8051a8c8 blr
        const MaterialSetEntry& mat = model.resource->materials[shape->material_index];   // 0x8051a8cc..0x8051a8d8
        if (!(mat.pass_flags >> kMaterialSceneListBit & 1)) continue;      // 0x8051a8e0 tbz #5
        const RecordPool& pool = *o.record_pool;                           // 0x8051a8e4
        any = 1;                                                           // 0x8051a8ec
        const uint32_t idx = o.record_counter++;                           // 0x8051a8f0 ldadd
        const int32_t i = idx < pool.capacity ? (int32_t)idx : 0;          // 0x8051a8fc cmp; csel lo
        CasterRecord& rec = pool.records[i];                               // 0x8051a904 smaddl 0x18
        rec.shape = shape;                                                 // 0x8051a908
        rec.pass_mask = CasterRecord::kAllPasses;                          // 0x8051a90c
        rec.sub_index = 0;                                                 // 0x8051a910
        rec.sort_key = 0;                                                  // 0x8051a914
        const MaterialSetEntry& own = shape->model->resource->materials[shape->material_index];   // 0x8051a918..0x8051a93c
        rec.sub_index = 0;                                                 // 0x8051a940
        rec.state = (uint16_t)(((uint32_t)shape->flags << (RecordState::kGroupBit - ModelShape::kGroupBit) &
                                1u << RecordState::kGroupBit) |
                               lod | (own.state_class & RecordState::kClassMask));   // 0x8051a928..0x8051a94c
        RecordList& list = *o.list;                                        // 0x8051a950
        const int32_t j = list.count++;                                    // 0x8051a95c ldadd
        list.entries[j] = &rec;                                            // 0x8051a960 str sxtw
    }
    return any & 1;                                                        // 0x8051a970 and w0, w22, #1
}

}  // namespace hr::port::model
