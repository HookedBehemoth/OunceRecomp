// agl's texture manager's textures through its cache, its moves and their end. What frees video memory is the manager's
// destroying: it finalizes the texture's NVN object, and an image goes with the last texture of it. A texture released to
// the cache keeps its image, as the game may take it back without a load; so the manager is told to evict more when video
// memory is short (docs/direct/texture-streaming.md)
#include <algorithm>
#include <atomic>

#include "agl/agl_TextureData.h"
#include "game_hooks.h"
#include "hos.h"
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

/// The bytes that the card can give the textures: three quarters of it less this process's other use (-1: not known yet)
s64 GetTextureBudget(const vk::VideoMemoryUse& use) {
    // (what the console's texture heap holds, in the store's formats: BC7 for ASTC, about 1.8 times)
    constexpr s64 kLeastBudget = 4378ll << 20;
    return use.textures >= 0 ? std::max(use.heap / 4 * 3 - (use.process - use.textures), kLeastBudget) : -1;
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

u64 GetTextureEvictionThreshold(u64 heapFree, u64 threshold) {   // DEVIATION(texture-eviction-vram)
    // what a scene change allocates before the game releases the old scene's textures (measured: 0.6 to 1.4 GB)
    constexpr s64 kLeastFree = 1536ll << 20;
    // under the budget by so much before eviction stops: a scene at the budget does not evict and reload each frame
    constexpr s64 kSlack = 256ll << 20;
    constexpr s64 kLogInterval = 600;   // presents
    static bool s_IsOverBudget = false;
    static s64 s_RaisedFrames = 0, s_BudgetFrames = 0, s_LastLog = -1;

    const vk::VideoMemoryUse memory = vk::GetVideoMemoryUse();
    const s64 budget = GetTextureBudget(memory);
    if (budget > 0) {
        s_IsOverBudget = memory.textures > (s_IsOverBudget ? budget - kSlack : budget);
    }
    // the heap's free bytes stand for the card's: so many more, in the manager's own order, while there is one to evict
    s64 more = 0;
    if (s_InCache > 0) {
        if (s_IsOverBudget) more = memory.textures - (budget - kSlack);
        if (memory.free >= 0) more = std::max(more, kLeastFree - memory.free);
    }
    if (hos_present_count / kLogInterval != s_LastLog) {
        s_LastLog = hos_present_count / kLogInterval;
        hos_log("assets: VRAM eviction: textures %lld MB of a budget of %lld MB, free VRAM %lld MB (margin %lld MB), textures in agl's "
                "cache %lld, the threshold raised in %lld frames (%lld of them over the budget)",
                (long long)(memory.textures >> 20), (long long)(budget >> 20),
                (long long)(memory.free >> 20), (long long)(kLeastFree >> 20), (long long)s_InCache, (long long)s_RaisedFrames,
                (long long)s_BudgetFrames);
    }
    if (more <= 0 || heapFree + static_cast<u64>(more) <= threshold) return threshold;
    ++s_RaisedFrames;
    if (s_IsOverBudget) ++s_BudgetFrames;
    return heapFree + static_cast<u64>(more);
}

}  // namespace agl
