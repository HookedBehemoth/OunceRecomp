// agl's texture manager's textures through its cache, its moves and their end. What frees video memory is the manager's
// destroying: it finalizes the texture's NVN object, and an image goes with the last texture of it. A texture released to
// the cache keeps its image, as the game may take it back without a load; so the manager is told to evict more when video
// memory is short (docs/direct/texture-streaming.md)
#include <algorithm>
#include <atomic>
#include <mutex>
#include <unordered_map>

#include "agl/agl_TextureData.h"
#include "game_hooks.h"
#include "hos.h"
#include "ounce/ounce_TextureStore.h"
#include "rx_nvn.h"
#include "ounce/ounce_Settings.h"
#include "vk_list_api.h"

extern "C" volatile int64_t hos_present_count;

namespace ounce {

namespace {

enum class TextureState : u8 {
    Live,
    Cached,   // released to the manager's cache
    Alias,    // it has its memory, and its image, from another
};

std::mutex s_Mutex;
std::unordered_map<const void*, TextureState> s_States;   // (under s_Mutex)
std::atomic<s64> s_Created, s_Aliases, s_Moved, s_Cached, s_TakenBack, s_Destroyed, s_InCache, s_Unknown;
thread_local const void* tl_pMoving;

const NvnTextureObject* GetNvnObject(const agl::TextureDataUnit& data) {
    return data.texture.pTexture != nullptr ? static_cast<nn::gfx::TextureObject*>(data.texture.pTexture)->GetStorage() : nullptr;
}

void SetCached(const agl::TextureDataUnit& data, bool isCached) {
    if (const NvnTextureObject* pObject = GetNvnObject(data)) gpu_texture_cached(pObject, isCached);
}

}  // namespace

TextureEventCounts GetTextureEventCounts() {
    return {s_Created, s_Aliases, s_Moved, s_Cached, s_TakenBack, s_Destroyed, s_InCache, s_Unknown};
}

void NoteTextureMade(const void* pData, bool isAlias) {
    const std::lock_guard lock(s_Mutex);
    TextureState& state = s_States[pData];
    if (state == TextureState::Cached) --s_InCache;
    state = isAlias ? TextureState::Alias : TextureState::Live;
    ++(isAlias ? s_Aliases : s_Created);
}

namespace {

/// What the card can give the textures: the budget in bytes, and what they use of it
struct VideoMemory {
    s64 used = -1;       // the store's images, less those that wait for their end
    s64 budget = -1;     // tex.budget_mb, else three quarters of the card less this process's other use of it
    s64 free = -1;       // as the driver sees it (other processes count)

    static VideoMemory Get();
};

VideoMemory VideoMemory::Get() {
    // (what the console's texture heap holds, in the store's formats: BC7 for ASTC, about 1.8 times)
    constexpr s64 kLeastBudget = 4378ll << 20;
    static const s64 s_Setting = setting_int(SET_TEX_BUDGET_MB) << 20;
    int64_t figures[3] = {-1, -1, -1};   // the textures, the card, this process's use of it
    gpu_vram_textures(figures);
    VideoMemory memory;
    memory.used = figures[0];
    memory.free = gpu_vram_free();
    if (s_Setting != 0) {
        memory.budget = s_Setting;
    } else if (figures[0] >= 0 && figures[1] > 0 && figures[2] >= 0) {
        memory.budget = std::max(figures[1] / 4 * 3 - (figures[2] - figures[0]), kLeastBudget);
    }
    return memory;
}

}  // namespace

}  // namespace ounce

extern "C" const void* game_texture_moving(void) { return ounce::tl_pMoving; }

namespace agl {

using namespace ounce;

void OnTextureCached(TextureDataUnit& data, bool cached) {
    if (!IsTextureStoreOn()) return;
    bool isChanged = false;
    {
        const std::lock_guard lock(s_Mutex);
        const auto it = s_States.find(&data);
        if (it == s_States.end()) {
            ++s_Unknown;
            return;
        }
        const TextureState state = cached ? TextureState::Cached : TextureState::Live;
        isChanged = it->second != state && it->second != TextureState::Alias;
        if (isChanged) {
            it->second = state;
            s_InCache += cached ? 1 : -1;
        }
    }
    ++(cached ? s_Cached : s_TakenBack);
    if (isChanged) SetCached(data, cached);
}

void OnTextureDestroyed(TextureDataUnit& data) {
    if (!IsTextureStoreOn()) return;
    bool wasCached = false;
    {
        const std::lock_guard lock(s_Mutex);
        if (const auto it = s_States.find(&data); it != s_States.end()) {
            wasCached = it->second == TextureState::Cached;
            s_States.erase(it);
        }
        if (wasCached) --s_InCache;
    }
    ++s_Destroyed;
    if (wasCached) SetCached(data, false);
}

// (runtime/nvn_native.c asks game_texture_moving, keeps the object's serial through its end and its making, and tells the
// back end nothing: the image and the registration follow the object)
void SetTextureMoving(const void* pNvnTexture) {
    const auto* pTexture = static_cast<const nvn_tex*>(pNvnTexture);
    tl_pMoving = nullptr;
    if (pTexture == nullptr || !IsTextureStoreOn()) return;
    if (pTexture->magic == NVN_MAGIC('T', 'E', 'X', 0) && pTexture->serial != 0) tl_pMoving = pTexture;
    ++s_Moved;
}

u64 GetTextureEvictionThreshold(u64 heapFree, u64 threshold) {   // DEVIATION(texture-eviction-vram)
    // what a scene change allocates before the game releases the old scene's textures (measured: 0.6 to 1.4 GB)
    constexpr s64 kLeastFree = 1536ll << 20;
    // under the budget by so much before eviction stops: a scene at the budget does not evict and reload each frame
    constexpr s64 kSlack = 256ll << 20;
    constexpr s64 kLogInterval = 600;   // presents
    static bool s_IsOverBudget = false;
    static s64 s_RaisedFrames = 0, s_BudgetFrames = 0, s_LastLog = -1;
    if (!IsTextureStoreOn()) return threshold;

    const VideoMemory memory = VideoMemory::Get();
    if (memory.budget > 0 && memory.used >= 0) {
        s_IsOverBudget = memory.used > (s_IsOverBudget ? memory.budget - kSlack : memory.budget);
    }
    // the heap's free bytes stand for the card's: so many more, in the manager's own order, while there is one to evict
    s64 more = 0;
    if (s_InCache > 0) {
        if (s_IsOverBudget) more = memory.used - (memory.budget - kSlack);
        if (memory.free >= 0) more = std::max(more, kLeastFree - memory.free);
    }
    if (hos_present_count / kLogInterval != s_LastLog) {
        s_LastLog = hos_present_count / kLogInterval;
        hos_log("assets: VRAM eviction: textures %lld MB of a budget of %lld MB (%s), free VRAM %lld MB (margin %lld MB), textures in agl's "
                "cache %lld, the threshold raised in %lld frames (%lld of them over the budget)",
                (long long)(memory.used >> 20), (long long)(memory.budget >> 20), setting_int(SET_TEX_BUDGET_MB) != 0 ? "tex.budget_mb" : "derived",
                (long long)(memory.free >> 20), (long long)(kLeastFree >> 20), (long long)s_InCache, (long long)s_RaisedFrames,
                (long long)s_BudgetFrames);
    }
    if (more <= 0 || heapFree + static_cast<u64>(more) <= threshold) return threshold;
    ++s_RaisedFrames;
    if (s_IsOverBudget) ++s_BudgetFrames;
    return heapFree + static_cast<u64>(more);
}

}  // namespace agl
