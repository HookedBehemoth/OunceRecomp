#include "ounce/ounce_TexturePlaces.h"

#include "agl/agl_DynamicTextureAllocator.h"
#include "agl/agl_GameLayer.h"

namespace {

const OunceTexturePlace* g_places = nullptr;
uint32_t g_placeCount = 0;
thread_local int tl_allocating = 0;

}  // namespace

extern "C" {

void ounce_set_texture_places(const OunceTexturePlace* places, uint32_t count) {
    g_places = places;
    g_placeCount = count;
}

void* ounce_dta_alloc(void* dta, void* holder, const void* desc, uint32_t flags, uint64_t caller) {
    tl_allocating = 1;
    void* entry = static_cast<agl::DynamicTextureAllocator*>(dta)->Allocate(
        static_cast<agl::DrawHolder*>(holder), *static_cast<const agl::DynamicTextureDesc*>(desc), flags, caller);
    tl_allocating = 0;
    return entry;
}

int dta_allocating(void) { return tl_allocating; }

}  // extern "C"

namespace ounce {

void* DtaAllocAt(u32 place, void* pAllocator, void* pHolder, const void* pDesc, u32 flags) {
    auto desc = *static_cast<const agl::DynamicTextureDesc*>(pDesc);
    uint64_t caller = 0;
    if (g_places != nullptr && place < g_placeCount) {
        desc.pName = g_places[place].name;
        caller = g_places[place].lr;
    }
    tl_allocating = 1;
    void* entry = static_cast<agl::DynamicTextureAllocator*>(pAllocator)->Allocate(
        static_cast<agl::DrawHolder*>(pHolder), desc, flags, caller);
    tl_allocating = 0;
    return entry;
}

}  // namespace ounce
