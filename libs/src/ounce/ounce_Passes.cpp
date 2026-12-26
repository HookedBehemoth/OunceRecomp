// The renderer knows a pass by the address of its key. A layer list may draw a pass by a copy of its key: the copies are told by
// their bytes
#include "ounce/ounce_Passes.h"

#include <mutex>
#include <shared_mutex>
#include <unordered_map>
#include <vector>

#include "agl/agl_DrawHolder.h"
#include "gsys/gsys_RenderPassKey.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "vk_CommandList.h"

namespace ounce {

namespace {

std::shared_mutex s_Mutex;
/// The keys that jobs were asked for, each with the hash of its bytes then
std::unordered_map<const gsys::RenderPassKey*, u64> s_Hashes;

/// Of what tells the passes apart: up to the name
u64 HashOf(const gsys::RenderPassKey& key) {
    const auto* pBytes = reinterpret_cast<const u8*>(&key);
    u64 hash = 0xcbf29ce484222325ull;
    for (usize i = 0; i < NN_OFFSETOF(gsys::RenderPassKey, pName); ++i) hash = (hash ^ pBytes[i]) * 0x100000001b3ull;
    return hash;
}

void Remember(const gsys::RenderPassKey& key) {
    const u64 hash = HashOf(key);
    {
        const std::shared_lock lock(s_Mutex);
        const auto it = s_Hashes.find(&key);
        if (it != s_Hashes.end() && it->second == hash) return;
    }
    const std::lock_guard lock(s_Mutex);
    s_Hashes[&key] = hash;
}

/// The passes the key stands for: itself, or those it is a copy of
std::vector<u64> FindPasses(const gsys::RenderPassKey& key, bool isViewPass) {
    std::vector<u64> passes;
    const std::shared_lock lock(s_Mutex);
    if (isViewPass) {
        if (s_Hashes.contains(&key)) passes.push_back(reinterpret_cast<u64>(&key));
        return passes;
    }
    const u64 hash = HashOf(key);
    for (const auto& [pKey, known] : s_Hashes) {
        if (known == hash) passes.push_back(reinterpret_cast<u64>(pKey));
    }
    return passes;
}

}  // namespace

bool KnowsPass(const gsys::RenderPassKey& key) {
    Remember(key);
    return vk::KnowsPassFormats(reinterpret_cast<u64>(&key));
}

void InlinePassNote(const gsys::RenderPassKey& key, const agl::DrawHolder& holder, bool isViewPass, bool hasJobs) {
    const std::vector<u64> passes = FindPasses(key, isViewPass);
    if (passes.empty()) return;
    nn::gfx::NativeCommandList* pList = nn::gfx::CommandBuffer(holder.pCommands).GetOpenList();
    for (const u64 pass : passes) vk::NoteInlinePass(pList, pass, hasJobs);
}

}  // namespace ounce
