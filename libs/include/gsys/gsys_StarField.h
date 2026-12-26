#pragma once
// The night sky's stars: their file ("game::gfx::Star", a BYML of records) read into a uniform block (the object is
// the procedural model's, scene_render_objects_create; only the members the load touches are typed)

#include "engine/engine_Boundary.h"
#include "agl/agl_DrawContext.h"
#include "agl/agl_Parameter.h"
#include "engine/engine_Resource.h"
#include "nn/util/util_MathTypes.h"

namespace gsys {

/// A star as the block holds it: the file's eight numbers in order
struct StarRecord {
    nn::util::Float3 position;   // +0x00: the file's 0..2
    f32 unk0c;                   // +0x0c: 3
    nn::util::Float3 color;      // +0x10: 4..6, or the default color
    f32 unk1c;                   // +0x1c: 7 (4 without colors)
};
static_assert(sizeof(StarRecord) == 0x20);

struct StarField {
    u8 reserved000[0x708];
    engine::res::Handle handle;          // +0x708: the file's
    bool isLoaded;                       // +0x730
    u8 reserved731[7];
    agl::UniformBlock block;             // +0x738: the records
    u8 reserved7c0[8];
    s32 starCount;                       // +0x7c8
    nn::util::Float3 defaultColor;       // +0x7cc: of a file without colors

    /// The file of the name read (star_field_load): with "has_color_data" each record of "data" eight numbers, else
    /// four and the default color; the block flushed, isLoaded set, the file let go. Without a file isLoaded is cleared
    GUEST_REPLACE(star_field_load) void Load(const char* const* ppName);
};
static_assert(NN_OFFSETOF(StarField, handle) == 0x708);
static_assert(NN_OFFSETOF(StarField, isLoaded) == 0x730);
static_assert(NN_OFFSETOF(StarField, block) == 0x738);
static_assert(NN_OFFSETOF(StarField, starCount) == 0x7c8);
static_assert(NN_OFFSETOF(StarField, defaultColor) == 0x7cc);

// ---- the engine's (not ported) ----

/// The path past a device or root prefix (the engine's resource path check)
GUEST_CALL(resource_path_skip_root) const char* SkipResourceRoot(const char* pPath);
/// The node of a root that is not a container (the file, the root's offset + 4, its byte order)
GUEST_CALL(byml_resolve_root) u32 ResolveBymlRoot(const u8* pFile, u32 offset, bool isBigEndian);
/// A dictionary's bool by key
GUEST_CALL(byml_try_get_bool_by_key) bool TryGetBymlBool(const agl::utl::BymlIter& iter, bool* pOut, const char* pKey);
/// A dictionary's container by key
GUEST_CALL(byml_try_get_iter_by_key) bool TryGetBymlIter(const agl::utl::BymlIter& iter, agl::utl::BymlIter* pOut,
                                                         const char* pKey);
/// A container's element by index
GUEST_CALL(byml_get_iter_by_index) bool GetBymlIterAt(const agl::utl::BymlIter& iter, agl::utl::BymlIter* pOut, u32 index);
/// An array's float by index
GUEST_CALL(byml_try_get_float_by_index) bool TryGetBymlFloatAt(const agl::utl::BymlIter& iter, f32* pOut, u32 index);

}  // namespace gsys
