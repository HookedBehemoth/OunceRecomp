// The libs side of the pre-actors' collect rule and load queues: game::ActorJudge::JudgeLoad / GetLoadDistance
// (game_ActorJudge.cpp), game::PreActorRenderer::CollectSlots, QueueLoads, QueueFinishes (game_PreActorRenderer.cpp) on
// emu.py's objects, in place. Compared exactly: the region and the calls in order. The types' distances (+0x2e00) and the
// load distance may differ by rounding (4 ulps).
#include <sys/mman.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "game/game_PreActorRenderer.h"

namespace {
constexpr uint64_t D = 0x10000000, DIST = 0x2e00;
constexpr size_t kSize = 0x5000;
uint8_t* const g_data = reinterpret_cast<uint8_t*>(D);
struct Entry { uint32_t id, a, b; bool operator==(const Entry&) const = default; };
std::vector<Entry> g_log;
struct Head { uint32_t kind, count, observer, result, every; } g_head;
template <class T> T& at(uint64_t a) { return *reinterpret_cast<T*>(D + a); }
uint32_t low(const void* p) { return static_cast<uint32_t>(reinterpret_cast<uint64_t>(p)); }
bool near(float a, float b) {
    int32_t x, y;
    std::memcpy(&x, &a, 4), std::memcpy(&y, &b, 4);
    return std::abs(static_cast<int64_t>(x) - y) <= 4;
}
}  // namespace

namespace nn::os {
void LockMutex(MutexType* p) { g_log.push_back({4, low(p), 0}); }
void UnlockMutex(MutexType* p) { g_log.push_back({5, low(p), 0}); }
void AcquireReadLock(ReaderWriterLockType* p) { g_log.push_back({9, low(p), 0}); }
void ReleaseReadLock(ReaderWriterLockType* p) { g_log.push_back({10, low(p), 0}); }
}  // namespace nn::os
namespace game {
void NotifyActorShown(ActorSlot& s) { g_log.push_back({1, low(&s), 0}); }
void NotifyActorHidden(ActorSlot& s) { g_log.push_back({2, low(&s), 0}); }
ActorStateResult ResetActorState(ActorSlot& s, u32 state) { g_log.push_back({3, low(&s), state}); return ActorStateResult::kReset; }
u32 GetWorldMode() { return 0; }
bool IsEventRunning() { return false; }
bool IsActorAreaExcluded(const nn::util::Float3&, u64) { return false; }
bool IsEveryLoadByReference() { return g_head.every != 0; }
const GameData& GetGameData() { return at<GameData>(0x3900); }
const ActorLinkTable& GetActorLinkTable() { return at<ActorLinkTable>(0x3c10); }
PrecomputedCulling* GetPrecomputedCulling() { return nullptr; }
bool GameData::GetBool(bool*, u32) const { return false; }
bool GameData::EvaluateExpression(bool* pOut, u32 hash) const {
    g_log.push_back({6, hash, 0});
    *pOut = (hash >> 1 & 1) != 0;
    return (hash & 1) != 0;
}
bool PreActorRenderInfo::IsLoadFinished() const { return (reinterpret_cast<const uint8_t*>(this)[0x30] & 1) != 0; }
void PreActorSlotObserver::Add(ActorSlot& s) { g_log.push_back({7, low(&s), 0}); }
void PreActorSlotObserver::Update() { g_log.push_back({8, low(this), 0}); }
}  // namespace game

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    if (mmap(g_data, kSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != g_data) return 2;
    if (mmap(reinterpret_cast<void*>(0x83cdb000), 0x1000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) ==
        MAP_FAILED) return 2;
    std::strcpy(reinterpret_cast<char*>(0x83cdbf46), "Reference");
    FILE* f = std::fopen(argv[1], "rb");
    uint32_t n, bad = 0, counts[5] = {}, trues = 0;
    if (!f || std::fread(&n, 4, 1, f) != 1) return 2;
    std::vector<uint8_t> after(kSize);
    for (uint32_t c = 0; c < n; c++) {
        uint32_t count;
        if (std::fread(&g_head, sizeof g_head, 1, f) != 1 || std::fread(g_data, kSize, 1, f) != 1 || std::fread(after.data(), kSize, 1, f) != 1 ||
            std::fread(&count, 4, 1, f) != 1) return 2;
        std::vector<Entry> want(count);
        if (count && std::fread(want.data(), sizeof(Entry), count, f) != count) return 2;
        g_log.clear();
        auto& judge = at<game::ActorJudge>(0);
        auto& renderer = at<game::PreActorRenderer>(0x100);
        bool ok = true;
        counts[g_head.kind]++;
        switch (g_head.kind) {
            case 0: ok = judge.JudgeLoad(at<game::ActorSlot>(0x800)) == (g_head.result != 0); trues += g_head.result; break;
            case 1: { float e; std::memcpy(&e, &g_head.result, 4); ok = near(judge.GetLoadDistance(at<game::ActorSlot>(0x800)), e); break; }
            case 2: renderer.CollectSlots(&at<game::ActorSlot*>(0x2b00), static_cast<int32_t>(g_head.count), judge,
                                          g_head.observer ? &at<game::PreActorSlotObserver>(0x3360) : nullptr); break;
            case 3: renderer.QueueLoads(); break;
            default: renderer.QueueFinishes(); break;
        }
        const char* what = ok ? nullptr : "result";
        size_t where = 0;
        for (size_t i = 0; i < 8; i++) {
            float a = at<float>(DIST + 4 * i), b;
            std::memcpy(&b, &after[DIST + 4 * i], 4);
            if (near(a, b)) std::memcpy(&after[DIST + 4 * i], &a, 4);
        }
        for (size_t i = 0; i < kSize && !what; i++)
            if (g_data[i] != after[i]) what = "data", where = i;
        if (!what && g_log != want) what = "log";
        if (what && bad++ < 12) std::printf("case %u kind %u: %s at %zx (%zu calls, engine %u)\n", c, g_head.kind, what, where, g_log.size(), count);
    }
    for (int k = 0; k < 5; k++) std::printf("kind %d: %u cases\n", k, counts[k]);
    std::printf("load test: %u true\n%u cases, %u differ\n", trues, n, bad);
    return bad != 0;
}
