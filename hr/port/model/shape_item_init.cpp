// Verified against 0x80511fd0 .. 0x80512128 by line on 2026-11-27: 1 deviation fixed ([[material]+0x88] was read as [[material]+0])
#include "port/model/shape_item_init.h"

#include "port/model/setup_hooks.h"

namespace hr::port::model {

// ---- shape_item_init 0x80511fd0..0x80512128 -----------------------------------------------------------------------

/// index arrives as w2; the engine stores its low half twice before reading the entry with the zero-extended half
/// (ubfiz / sub: k·0x70). The material comes from [unit+0x110][m] when that array exists, else the inline array
/// [unit+0x108] + 0x80·m. The option is read before the LOD tests (the call is unconditional).
void shape_item_init(ShapeItemObject& item, ModelUnitSetup& unit, uint32_t index, Allocator* allocator) {
    item.model = &unit;                                                    // 0x80511fe8 str x1 +8
    item.material_index = (uint16_t)index;                                 // strh w2 +0x1a
    const uint32_t k = index & 0xffff;                                     // and w8, w2, #0xffff
    item.shape_index = (uint16_t)index;                                    // strh w2 +0x18
    const uint16_t material = unit.shape_entries[k].shape->material_index; // ldrh [FSHP+0x52]
    item.material_index = material;                                        // strh +0x1a
    const ShapeResourceObject* resource = unit.shape_entries[k].shape->resource;   // [+0x100] reloaded; [FSHP+0x48]
    item.shape = resource;                                                 // str +0x68
    const UnitMaterial* m = unit.material_pointers != nullptr              // 0x8051202c cbnz
        ? unit.material_pointers[material]                                 // 0x805120cc ldr [x10, x9 lsl #3]
        : &unit.materials[material];                                       // add x9, x10, x9 lsl #7
    const MaterialResource* option_source = m->resource->option_source;    // 0x8051203c ldr [x9]; ldr +0x88
    item.binding_query_arg = option_source;                                // str +0x70
    item.unk_1c = (uint16_t)resource->unk_6a8;                             // ldr w [SR+0x6a8]; strh +0x1c
    const UnitShapeEntry& entry = unit.shape_entries[k];                   // umaddl (k zero-extended)
    uint32_t flags = item.path_flags;                                      // 0x80512060
    flags = (flags & ~ItemPathFlag::kEntryBit2) | (entry.path_bit_2 != 0 ? ItemPathFlag::kEntryBit2 : 0u);
    item.path_flags = flags;                                               // 0x8051207c
    const uint32_t culling = material_option_bool(option_source, &kOptionGeometryCulling);   // 0x80512090

    // 0x80512094..0x805120b4: the occlusion query's conditions
    const ShapeFile* fshp = resource->fshp;                                // [SR+8]
    if (fshp->lod_count == 0) return;                                      // cbz -> 0x805120b8
    const uint32_t not_triangles = fshp->lods[0].primitive != ShapeLodMesh::kTriangleList ? 1u : 0u;   // cset ne
    if (((not_triangles | ~culling) & 1) != 0) return;                     // orn; tbz #0 -> 0x805120d4

    // 0x805120d4..0x80512124
    OcclusionQuery* query = static_cast<OcclusionQuery*>(heap_alloc(kOcclusionQuerySize, allocator, 8));   // f_8005ebe0
    occlusion_query_construct(query);                                      // f_83607c20
    item.occlusion_query = query;                                          // str +0x80
    const int32_t views = model_view_count(unit);                          // blr [[unit]+0x228]
    occlusion_query_init(query, allocator, &item, views);                  // b f_83607ce0
}

}  // namespace hr::port::model
