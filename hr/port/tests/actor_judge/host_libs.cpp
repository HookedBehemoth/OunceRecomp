// The libs side of the actor judges: game::ActorJudge, BindPreActor, PrecomputedCulling::IsHidden and ActorJudgePoints
// (libs/src/game/game_ActorJudge.cpp) on emu.py's objects, in place (the judge's virtual table words are not written).
// Compared exactly: the result, the region after the call and the calls in order.
// Knife edge, counted apart: a case of kinds 0..2 whose result becomes the engine's when the placement's position, scale
// or radii move by a few ulps.
#include <sys/mman.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <vector>

#include "game/game_ActorJudge.h"

namespace {
constexpr uint64_t D = 0x10000000;
constexpr size_t kSize = 0x5000;
constexpr uint64_t J = D, SLOT = D + 0x100, INFO = D + 0x200, ROW = D + 0x300, RINFO = D + 0x480, MGR = D + 0x600, LINKS = D + 0x800,
                   GTAB = D + 0x1780, OUT = D + 0x1a00, EVENT = D + 0x1b80, WHOLD = D + 0x3780, GD = D + 0x3800;
uint8_t* const g_data = reinterpret_cast<uint8_t*>(D);
struct Entry { uint32_t id, a, b; bool operator==(const Entry&) const = default; };
std::vector<Entry> g_log;
struct Head { uint32_t kind; float margin; uint32_t area; int32_t index; uint32_t result, exprFound, exprValue, areaResult; } g_head;
template <class T> T get(uint64_t a) { T v; std::memcpy(&v, reinterpret_cast<const void*>(a), sizeof v); return v; }
template <class T> T& at(uint64_t a) { return *reinterpret_cast<T*>(a); }
uint32_t low(const void* p) { return static_cast<uint32_t>(reinterpret_cast<uint64_t>(p)); }
}  // namespace

namespace nn::os {
void LockMutex(MutexType* p) { g_log.push_back({4, low(p), 0}); }
void UnlockMutex(MutexType* p) { g_log.push_back({5, low(p), 0}); }
}  // namespace nn::os
namespace game {
void NotifyActorShown(ActorSlot& s) { g_log.push_back({1, low(&s), 0}); }
void NotifyActorHidden(ActorSlot& s) { g_log.push_back({2, low(&s), 0}); }
ActorStateResult ResetActorState(ActorSlot& s, u32 state) { g_log.push_back({3, low(&s), state}); return ActorStateResult::kReset; }
u32 GetWorldMode() { return get<uint32_t>(WHOLD + 0x40); }
bool IsEventRunning() { return get<uint64_t>(EVENT + 0x68) != 0; }
bool IsActorAreaExcluded(const nn::util::Float3&, u64) { return g_head.areaResult != 0; }
const GameData& GetGameData() { return at<GameData>(GD); }
const ActorLinkTable& GetActorLinkTable() { return at<ActorLinkTable>(LINKS + 0x10); }
PrecomputedCulling* GetPrecomputedCulling() { return &at<PrecomputedCulling>(MGR); }
bool GameData::EvaluateExpression(bool* pOut, u32 hash) const {
    g_log.push_back({6, hash, 0});
    if (g_head.exprFound) *pOut = g_head.exprValue != 0;
    return g_head.exprFound != 0;
}
// (the engine's flag table)
bool GameData::GetBool(bool* pOut, u32 hash) const {
    const uint64_t g = GD, table = get<uint64_t>(g + 0x20);
    const uint32_t capacity = get<uint32_t>(g + 0x2c);
    if (hash == 0 || table == 0) return false;
    for (uint32_t i = 0; i < capacity; i++)
        if (get<uint32_t>(table + 8 * i) == hash) {
            uint32_t k = get<uint32_t>(table + 8 * i + 4);
            if (k >= get<uint32_t>(g + 0x10)) k = 0;
            *pOut = get<uint8_t>(get<uint64_t>(g + 0x18) + 0x18 * k + 0x16) != 0;
            return true;
        }
    return false;
}
}  // namespace game

namespace {
uint32_t Run() {
    auto& judge = at<game::ActorJudge>(J);
    auto& slot = at<game::ActorSlot>(SLOT);
    switch (g_head.kind) {
        case 0: return judge.JudgeDisplay(slot);
        case 1: return judge.JudgePresence(slot);
        case 2: return judge.JudgePresenceDistance(slot, slot.position, (g_head.area & 1) != 0, g_head.margin);
        case 3: game::BindPreActor(slot, g_head.index < 0 ? nullptr : &at<game::ActorInfo>(INFO), &at<game::PreActorRenderInfo>(RINFO)); return 0;
        case 4: return at<game::PrecomputedCulling>(MGR).IsHidden(slot.hash);
        case 5: judge.points.Set(at<nn::util::Float3>(OUT), g_head.index); return 0;
        default: return judge.points.Get(&at<nn::util::Float3>(OUT), g_head.index);
    }
}
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    if (mmap(g_data, kSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != g_data) return 2;
    // (the links' names: the engine compares pointers first, so some cases hold its constants' addresses)
    char* names = static_cast<char*>(mmap(reinterpret_cast<void*>(0x83cdb000), 0x200000, PROT_READ | PROT_WRITE,
                                          MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0));
    if (names == MAP_FAILED) return 2;
    std::strcpy(reinterpret_cast<char*>(0x83e068d5), "StackInfo");
    std::strcpy(reinterpret_cast<char*>(0x83cdbf46), "Reference");
    FILE* f = std::fopen(argv[1], "rb");
    uint32_t n, bad = 0, edges = 0, trues[7] = {}, counts[7] = {};
    if (!f || std::fread(&n, 4, 1, f) != 1) return 2;
    std::vector<uint8_t> before(kSize), after(kSize);
    for (uint32_t c = 0; c < n; c++) {
        uint32_t count;
        if (std::fread(&g_head, sizeof g_head, 1, f) != 1 || std::fread(before.data(), kSize, 1, f) != 1 ||
            std::fread(after.data(), kSize, 1, f) != 1 || std::fread(&count, 4, 1, f) != 1) return 2;
        std::vector<Entry> want(count);
        if (count && std::fread(want.data(), sizeof(Entry), count, f) != count) return 2;
        std::memcpy(g_data, before.data(), kSize);
        g_log.clear();
        const uint32_t got = Run();
        counts[g_head.kind]++, trues[g_head.kind] += g_head.result;
        const char* what = nullptr;
        size_t where = 0;
        for (size_t i = 0; i < kSize && !what; i++)
            if (g_data[i] != after[i]) what = "data", where = i;
        if (!what && g_log != want) what = "log";
        if (!what && got == g_head.result) continue;
        if (!what && g_head.kind <= 2) {
            bool edge = false;
            for (uint64_t a : {SLOT + 0x18, SLOT + 0x1c, SLOT + 0x20, SLOT + 0x48, SLOT + 0x4c, SLOT + 0x50, ROW + 0x88, ROW + 0x94, ROW + 0xa8})
                for (int k = -4; k <= 4 && !edge; k++) {
                    std::memcpy(g_data, before.data(), kSize);
                    float v = get<float>(a);
                    for (int i = 0; i < std::abs(k); i++) v = std::nextafter(v, k < 0 ? -INFINITY : INFINITY);
                    at<float>(a) = v;
                    edge = Run() == g_head.result;
                }
            if (edge) { edges++; continue; }
        }
        if (bad++ < 12)
            std::printf("case %u kind %u: %s at %zx, result %u engine %u (%zu calls, engine %u)\n", c, g_head.kind, what ? what : "result", where,
                        got, g_head.result, g_log.size(), count);
    }
    for (int k = 0; k < 7; k++) std::printf("kind %d: %u of %u true\n", k, trues[k], counts[k]);
    std::printf("%u cases, %u differ\nknife edges: %u\n", n, bad, edges);
    return bad != 0;
}
