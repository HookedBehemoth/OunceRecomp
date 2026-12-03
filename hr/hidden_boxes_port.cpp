// The precomputed culling on libs (hidden_boxes_port.h).
#include "hidden_boxes_port.h"
#include "stand_in.h"

#include <cstdlib>
#include <map>

#include "game/game_PrecomputedCulling.h"
#include "sead/sead_Delegate1.h"

// (the sead heaps the engine code allocates from: the process's own)
void* operator new[](std::size_t size, sead::Heap*, s32, const std::nothrow_t&) noexcept { return std::malloc(size); }
namespace game {
void FreePrecomputedCullingTable(u64* pTable, sead::Heap*) { std::free(pTable); }
}  // namespace game
namespace gsys {
void CloseResourceLoad(ResourceLoadHandle&) { HR_STAND_IN(); }
}  // namespace gsys

namespace hr {

namespace {
/// (the engine wakes its loading thread; hr loads after each step)
struct NoThread final : game::PrecomputedCullingThread {
    bool SendMessage(s64, s32) override { return true; }
};
template <typename T>
void set_ring(game::PrecomputedCullingRing<T>& ring, std::vector<T>& memory, int capacity) {
    memory.assign((size_t)capacity, T{});
    ring.pItems = memory.data(), ring.capacity = capacity;
}
constexpr u32 kQueueSize = 256;   // (a power of two)
}  // namespace

struct HiddenBoxes::State {
    const Romfs* romfs = nullptr;
    std::string stage;
    std::vector<uint8_t> file;
    game::PrecomputedCullingBoxTable table;
    game::PrecomputedCulling culling;
    NoThread thread;
    std::vector<game::PrecomputedCullingCandidate> candidates;
    std::vector<u64> active, previous, kept;
    std::vector<game::PrecomputedCullingEntryList::Node> nodes;
    std::vector<game::PrecomputedCullingEntry*> entries, packed;
    std::vector<game::TaskQueue<game::PrecomputedCullingEntry>::Cell> cells;
    struct Set {
        game::PrecomputedCullingSet set;
        bool ok = false;
    };
    std::map<u64, Set> sets;   // (the lists read so far, by box)

    ~State() {
        std::free(table.pNodes);
        for (auto& [box, s] : sets) std::free(s.set.pHashes), std::free(s.set.pValues);
    }
};

HiddenBoxes::HiddenBoxes() = default;
HiddenBoxes::~HiddenBoxes() = default;

bool HiddenBoxes::start(const Romfs& romfs, const std::string& stage, const Capacities& cap) {
    state_.reset();
    const std::string rel = "PreComputedCulling/" + game::GetPrecomputedCullingStage(stage) + "/Boxes.bbox.zs";
    auto s = std::make_unique<State>();
    std::string why;
    if (!romfs.read(rel, s->file, &why)) return notes.push_back(rel + ": none"), false;
    if (!s->table.Parse(s->file.data(), (u32)s->file.size(), nullptr)) return notes.push_back(rel + ": not read by the game's parser"), false;
    s->romfs = &romfs, s->stage = stage;
    game::PrecomputedCulling& c = s->culling;
    c.flags48 = game::PrecomputedCulling::Flag48_On, c.flags4c = game::PrecomputedCulling::Flag4c_On;
    c.state = game::PrecomputedCulling::State_Loaded;
    s->candidates.resize((size_t)cap.candidates);
    c.pCandidates = s->candidates.data(), c.candidateCapacity = cap.candidates;
    set_ring(c.activeBoxes, s->active, cap.active), set_ring(c.previousBoxes, s->previous, cap.active), set_ring(c.keptBoxes, s->kept, cap.kept);
    s->nodes.resize((size_t)cap.entries), s->entries.resize((size_t)cap.entries), s->packed.resize(kQueueSize);
    for (size_t i = 0; i < s->nodes.size(); i++) s->nodes[i].pNextFree = i + 1 < s->nodes.size() ? &s->nodes[i + 1] : nullptr;
    c.entries.capacity = cap.entries, c.entries.ppEntries = s->entries.data();
    c.entries.pFree = c.entries.pNodes = s->nodes.data();
    s->cells.resize(kQueueSize);
    for (size_t i = 0; i < s->cells.size(); i++) s->cells[i] = {nullptr, i};
    c.queue.capacity = kQueueSize, c.queue.pCells = s->cells.data();
    c.ppPacked = s->packed.data(), c.packedCapacity = (s32)s->packed.size();
    c.pThread = &s->thread;
    state_ = std::move(s);
    return true;
}

void HiddenBoxes::step(const std::vector<std::array<float, 3>>& positions, bool event_running) {
    if (!state_) return;
    State& s = *state_;
    game::PrecomputedCulling& c = s.culling;
    game::PrecomputedCullingPositions list;
    for (const auto& p : positions) list.Add({p[0], p[1], p[2]});
    c.KeepPreviousBoxes();
    c.FindBoxes(s.table, list.positions, list.count, event_running);
    c.RequestLists();
    // (the loading thread's work; a list that does not parse stays asked for, so its boxes hide nothing)
    while (game::PrecomputedCullingEntry* entry = c.queue.Pop()) {
        const auto [it, fresh] = s.sets.try_emplace(entry->boxId);
        if (fresh) {
            entry->path.terminate();
            const std::string rel = std::string(entry->path.cstr()) + ".zs";
            std::vector<uint8_t> bytes;
            if (!s.romfs->read(rel, bytes, nullptr)) notes.push_back(rel + ": wanted, not in the romfs");
            else if (!it->second.set.Parse(bytes.data(), (u32)bytes.size(), nullptr)) notes.push_back(rel + ": not read by the game's parser");
            else it->second.ok = true;
        }
        if (!it->second.ok) continue;
        entry->pSet = &it->second.set, entry->useCount = 0;
    }
    if (!event_running) c.ReleaseLists();
    c.ActivateLists(nullptr);
}

bool HiddenBoxes::hidden(uint64_t hash) const { return state_ && state_->culling.IsHidden(hash); }

bool HiddenBoxes::on() const {
    return state_ && state_->culling.activeBoxes.count != 0 && !(state_->culling.flags4c & game::PrecomputedCulling::Flag4c_Pending);
}

std::vector<uint64_t> HiddenBoxes::hidden_placements() const {
    std::vector<uint64_t> out;
    if (!on()) return out;
    const game::PrecomputedCullingEntryList& entries = state_->culling.entries;
    for (s32 i = 0; i < entries.count; i++) {
        if (entries.ppEntries[i]->isActive != 1) continue;
        const game::PrecomputedCullingSet& set = *entries.ppEntries[i]->pSet;
        for (s32 k = 0; k < set.size; k++)
            if (set.pHashes[k] != 0 && hidden(set.pHashes[k])) out.push_back(set.pHashes[k]);
        break;   // (what is hidden is in every active list)
    }
    return out;
}

std::vector<uint64_t> HiddenBoxes::active_boxes() const {
    std::vector<uint64_t> out;
    if (state_)
        for (s32 i = 0; i < state_->culling.activeBoxes.count; i++) out.push_back(state_->culling.activeBoxes.Get(i));
    return out;
}

std::vector<HiddenBoxes::List> HiddenBoxes::lists() const {
    std::vector<List> out;
    if (state_)
        for (s32 i = 0; i < state_->culling.entries.count; i++) {
            const game::PrecomputedCullingEntry& e = *state_->culling.entries.ppEntries[i];
            out.push_back({e.boxId, e.pSet ? (uint32_t)e.pSet->count : 0, e.isActive == 1, e.pSet != nullptr});
        }
    return out;
}

}  // namespace hr
