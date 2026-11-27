// Verified against 0x80511fd0 .. 0x80512128 by line on 2026-11-27: 1 deviation fixed ([[material]+0x88] was read as [[material]+0])
//
// Translation unit: 0x80511fd0..0x80512128, shape_item_init (likely original unit (I): the model unit's shape item
// class, which sits before the model unit's own code at 0x805132f0..).
//
// The shape items' vfunc +0x10 (all three classes 0x84c2a130, 0x84c324d0, 0x84c29760 point here), called by
// model_unit_shape_item_set 0x8051dd8c right after the item is stored. It ties the item to its unit and shape (the
// shape index, the FSHP's material index, SR = [FSHP+0x48], the material resource [[material]+0x88]), copies
// SR+0x6a8's low half to +0x1c, sets path flag bit 2 from the shape entry's byte +0xd, and gives the item an
// occlusion query object when the shape has LOD meshes, LOD 0 is a triangle list and the material's option
// "gsys_geometry_culling" is true. All of it follows from the bfres model (file data) except the entry byte +0xd,
// whose writer is not traced here (U).
#pragma once

#include <cstdint>

#include "port/model/shape_item_setup_types.h"

namespace hr::port::model {

/// A material option name ({text, length}, the second argument of material_option_bool)
struct OptionName {
    const char* text = nullptr;
    uint64_t length = 0;
};

/// "gsys_geometry_culling" (0x83d0855f, length 0x15)
inline constexpr OptionName kOptionGeometryCulling = {"gsys_geometry_culling", 0x15};

/// Hook: material_option_bool 0x80512b40 (material resource, &name): bit 0 the option's value
uint32_t material_option_bool(const MaterialResource* material, const OptionName* name);
/// Hook: f_83607c20 (query): the occlusion query's constructor
void occlusion_query_construct(OcclusionQuery* query);
/// Hook: f_83607ce0 (query, allocator, item, view count): its init (tail call)
void occlusion_query_init(OcclusionQuery* query, Allocator* allocator, ShapeItemObject* item, int32_t views);

/// shape_item_init 0x80511fd0 (item, unit, index, allocator)
void shape_item_init(ShapeItemObject& item, ModelUnitSetup& unit, uint32_t index, Allocator* allocator);

}  // namespace hr::port::model
