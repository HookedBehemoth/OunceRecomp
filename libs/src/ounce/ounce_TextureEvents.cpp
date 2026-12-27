// agl's texture manager's textures through its cache, its moves and their end. What frees video memory is the manager's
// destroying: it finalizes the texture's NVN object, and an image goes with the last texture of it. A texture released to
// the cache keeps its image, as the game may take it back without a load; so the manager evicts more when video
// memory is short (docs/direct/texture-streaming.md)
#include <algorithm>
#include <atomic>

#include "agl/agl_TextureData.h"
#include "game_hooks.h"
#include "hos.h"
#include "ounce/ounce_LoadHold.h"
#include "ounce/ounce_TextureStore.h"
#include "vk_Texture.h"
#include "vk_Renderer.h"

extern "C" volatile int64_t hos_present_count;

namespace ounce {

namespace {

using HostState = agl::TextureDataUnit::HostState;

std::atomic<s64> s_Created, s_Aliases, s_Moved, s_Cached, s_TakenBack, s_Destroyed, s_InCache, s_Unknown;

const vk::Texture* GetNvnObject(const agl::TextureDataUnit& data) {
    return data.texture.pTexture != nullptr ? static_cast<nn::gfx::TextureObject*>(data.texture.pTexture)->GetStorage() : nullptr;
}

void SetCached(const agl::TextureDataUnit& data, bool isCached) {
    if (const vk::Texture* pObject = GetNvnObject(data)) vk::TextureCached(*pObject, isCached);
}

}  // namespace

TextureEventCounts GetTextureEventCounts() {
    return {s_Created, s_Aliases, s_Moved, s_Cached, s_TakenBack, s_Destroyed, s_InCache, s_Unknown};
}

void NoteTextureMade(agl::TextureDataUnit& data, bool isAlias) {
    if (data.hostState.exchange(isAlias ? HostState::Alias : HostState::Live) == HostState::Cached) --s_InCache;
    ++(isAlias ? s_Aliases : s_Created);
}

namespace {

// (what the console's texture heap holds, in the store's formats: BC7 for ASTC, about 1.8 times)
constexpr s64 kLeastBudget = 4378ll << 20;

/// The bytes that the card can give the textures: three quarters of it less this process's other use. In a test run a fixed number:
/// what else runs on the PC does not change what a load has to do
s64 GetTextureBudget(const vk::VideoMemoryUse& use) {
    return AreLoadsHeld() ? kLeastBudget : std::max(use.heap / 4 * 3 - (use.process - use.textures), kLeastBudget);
}

}  // namespace

}  // namespace ounce

namespace agl {

using namespace ounce;

void OnTextureCached(TextureDataUnit& data, bool cached) {
    const HostState state = data.hostState.load();
    if (state == HostState::None) {
        ++s_Unknown;
        return;
    }
    const HostState newState = cached ? HostState::Cached : HostState::Live;
    const bool isChanged = state != newState && state != HostState::Alias;
    if (isChanged) {
        data.hostState.store(newState);
        s_InCache += cached ? 1 : -1;
    }
    ++(cached ? s_Cached : s_TakenBack);
    if (cached) data.releasedAt = hos_present_count;
    if (isChanged) SetCached(data, cached);
}

void OnTextureDestroyed(TextureDataUnit& data) {
    const bool wasCached = data.hostState.exchange(HostState::None) == HostState::Cached;
    if (wasCached) --s_InCache;
    ++s_Destroyed;
    if (wasCached) SetCached(data, false);
}

bool IsImageKeptByMove() {
    ++s_Moved;
    return true;
}

s64 GetImageBytesToEvict() {   // DEVIATION(texture-eviction-vram)
    // what a scene change allocates before the game releases the old scene's textures (measured: 0.6 to 1.4 GB)
    constexpr s64 kLeastFree = 1536ll << 20;
    // under the budget by so much before eviction stops: a scene at the budget does not evict and reload each frame
    constexpr s64 kSlack = 256ll << 20;
    constexpr s64 kLogInterval = 600;   // presents
    constexpr s64 kSampled = 2;         // presents until what was evicted is no longer in the numbers
    static bool s_IsOverBudget = false;
    static s64 s_Frames = 0, s_LastLog = -1, s_EvictedAt = -kSampled;

    const vk::VideoMemoryUse memory = vk::GetVideoMemoryUse();
    if (memory.textures < 0) return 0;
    const s64 budget = GetTextureBudget(memory), free = memory.free + memory.room;
    s_IsOverBudget = memory.textures > (s_IsOverBudget ? budget - kSlack : budget);
    const s64 present = hos_present_count;
    if (present / kLogInterval != s_LastLog) {
        s_LastLog = present / kLogInterval;
        hos_log("assets: VRAM eviction: textures %lld MB of a budget of %lld MB, free VRAM %lld MB (margin %lld MB), textures in agl's "
                "cache %lld, asked for in %lld frames",
                (long long)(memory.textures >> 20), (long long)(budget >> 20), (long long)(free >> 20), (long long)(kLeastFree >> 20),
                (long long)s_InCache, (long long)s_Frames);
    }
    if (s_InCache <= 0 || present < s_EvictedAt + kSampled) return 0;
    s64 bytes = s_IsOverBudget ? memory.textures - (budget - kSlack) : 0;
    if (!AreLoadsHeld()) bytes = std::max(bytes, kLeastFree - free);
    if (bytes <= 0) return 0;
    ++s_Frames;
    s_EvictedAt = present;
    return bytes;
}

s64 GetEvictableImageBytes(const TextureDataUnit& data) {
    // a list is sent up to 3 presents after it was begun (kReuseAfter, agl_DynamicTexturePlaces.cpp), and the GPU runs it after that
    constexpr s64 kDrawn = 6;
    if (hos_present_count < data.releasedAt + kDrawn) return -1;
    const vk::Texture* pObject = GetNvnObject(data);
    return pObject != nullptr ? static_cast<s64>(vk::GetImageBytes(*pObject)) : 0;
}

}  // namespace agl
