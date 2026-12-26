#include "vk_arena.h"

#include <algorithm>
#include <memory>
#include <mutex>
#include <vector>

#include "host/host_Log.h"
#include "vk_account.h"
#include "vk_internal.h"
#include "vk_memlog.h"
#include "vk_pool.h"

namespace vk {

namespace {

constexpr uint32_t kPage = 128u << 10;
constexpr uint32_t kPages = kArenaMost / kPage;   // of a block: a bit each
static_assert(kPages == 32);
constexpr int kIdleBlocks = 2;                    // kept while no slot uses them

struct Block {
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    uint8_t* map = nullptr;
    VkDeviceAddress address = 0;
    uint32_t taken = 0;
};

/// Pages next to each other
struct Run {
    Block* block;
    uint32_t mask, first, bytes;
};

std::mutex s_Mutex;
// (never destroyed: threads record until the process ends)
std::vector<std::unique_ptr<Block>>& s_Blocks = *new std::vector<std::unique_ptr<Block>>;

uint32_t MaskOf(uint32_t pages) { return pages == kPages ? ~0u : (1u << pages) - 1; }

Run TakeRun(uint32_t pages) {
    const uint32_t mask = MaskOf(pages);
    const std::lock_guard lock(s_Mutex);
    for (const auto& block : s_Blocks) {
        for (uint32_t first = 0; first + pages <= kPages; ++first) {
            if ((block->taken & mask << first) != 0) continue;
            block->taken |= mask << first;
            return {block.get(), mask << first, first * kPage, pages * kPage};
        }
    }
    auto block = std::make_unique<Block>();
    if (!mapped_buffer(kArenaMost,
                       VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT |
                           VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                       block->buffer, block->memory, block->map, block->address, MO_ARENA)) {
        host::Fatal("no memory for the frame arenas, which have %zu blocks", s_Blocks.size());
    }
    block->taken = mask;
    return {s_Blocks.emplace_back(std::move(block)).get(), mask, 0, pages * kPage};
}

}  // namespace

struct Arena {
    std::vector<Run> runs;
    uint32_t used = 0;    // of the last run
    int64_t bytes = 0;    // in all, since the reset
};

ArenaPiece arena_take(Arena*& pArena, uint32_t bytes) {
    if (pArena == nullptr) pArena = new Arena;   // (its slot's, for the process)
    Arena& arena = *pArena;
    bytes = (bytes + 63) & ~63u;
    if (bytes > kArenaMost) host::Fatal("%u bytes of the frame arena, whose blocks have %u", bytes, kArenaMost);
    if (arena.runs.empty() || arena.used + bytes > arena.runs.back().bytes) {
        arena.runs.push_back(TakeRun(std::max(1u, (bytes + kPage - 1) / kPage)));
        arena.used = 0;
    }
    const Run& run = arena.runs.back();
    const uint32_t at = run.first + arena.used;
    arena.used += bytes, arena.bytes += bytes;
    return {run.block->map + at, run.block->address + at, run.block->buffer, at};
}

void arena_reset(Arena* pArena) {
    if (pArena == nullptr || pArena->runs.empty()) return;
    memlog::NoteUse(memlog::gauges.arenaMost, memlog::gauges.arenaUsed, pArena->bytes);
    {
        const std::lock_guard lock(s_Mutex);
        for (const Run& run : pArena->runs) run.block->taken &= ~run.mask;
        int idle = 0;
        std::erase_if(s_Blocks, [&](const std::unique_ptr<Block>& block) {
            if (block->taken != 0 || ++idle <= kIdleBlocks) return false;
            mapped_buffer_free(block->buffer, block->memory, MO_ARENA);
            return true;
        });
    }
    pArena->runs.clear();
    pArena->used = 0, pArena->bytes = 0;
}

}  // namespace vk
