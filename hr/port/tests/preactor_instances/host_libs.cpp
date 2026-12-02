// The libs side of the pre-actors' instance records: game::PreActorRenderer::SetDrawn and game::PlaceInstance
// (libs/src/game/game_PreActorRenderer.cpp) on emu.py's objects, in place. The region and the mutex calls are compared
// exactly, but the instance's matrix and scale may differ by rounding (the engine fuses its multiply-adds): 4e-3 absolute on
// matrix values up to about 1e4, 4 ulps on the scale.
#include <sys/mman.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "game/game_PreActorRenderer.h"

namespace {
constexpr uint64_t D = 0x10000000, REC = 0x1d00;
constexpr size_t kSize = 0x3000;
uint8_t* const g_data = reinterpret_cast<uint8_t*>(D);
struct Entry { uint32_t id, a; bool operator==(const Entry&) const = default; };
std::vector<Entry> g_log;
template <class T> T& at(uint64_t a) { return *reinterpret_cast<T*>(D + a); }
uint32_t low(const void* p) { return static_cast<uint32_t>(reinterpret_cast<uint64_t>(p)); }
}  // namespace

namespace nn::os {
void LockMutex(MutexType* p) { g_log.push_back({1, low(p)}); }
void UnlockMutex(MutexType* p) { g_log.push_back({2, low(p)}); }
void AcquireReadLock(ReaderWriterLockType*) {}
void ReleaseReadLock(ReaderWriterLockType*) {}
}  // namespace nn::os
namespace game {
void NotifyActorShown(ActorSlot&) {}
void NotifyActorHidden(ActorSlot&) {}
ActorStateResult ResetActorState(ActorSlot&, u32) { return ActorStateResult::kReset; }
u32 GetWorldMode() { return 0; }
bool IsEventRunning() { return false; }
bool IsActorAreaExcluded(const nn::util::Float3&, u64) { return false; }
bool IsEveryLoadByReference() { return false; }
const GameData& GetGameData() { return at<GameData>(0); }
const ActorLinkTable& GetActorLinkTable() { return at<ActorLinkTable>(0x1610); }
PrecomputedCulling* GetPrecomputedCulling() { return nullptr; }
bool GameData::GetBool(bool*, u32) const { return false; }
bool GameData::EvaluateExpression(bool*, u32) const { return false; }
bool PreActorRenderInfo::IsLoadFinished() const { return false; }
void PreActorSlotObserver::Add(ActorSlot&) {}
void PreActorSlotObserver::Update() {}
}  // namespace game

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    if (mmap(g_data, kSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != g_data) return 2;
    if (mmap(reinterpret_cast<void*>(0x83cdb000), 0x1000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) ==
        MAP_FAILED) return 2;
    std::strcpy(reinterpret_cast<char*>(0x83cdbf46), "Reference");
    FILE* f = std::fopen(argv[1], "rb");
    uint32_t n, bad = 0;
    float worst = 0;
    if (!f || std::fread(&n, 4, 1, f) != 1) return 2;
    std::vector<uint8_t> after(kSize);
    for (uint32_t c = 0; c < n; c++) {
        uint32_t kind, parents, count;
        if (std::fread(&kind, 4, 1, f) != 1 || std::fread(&parents, 4, 1, f) != 1 || std::fread(g_data, kSize, 1, f) != 1 ||
            std::fread(after.data(), kSize, 1, f) != 1 || std::fread(&count, 4, 1, f) != 1) return 2;
        std::vector<Entry> want(count);
        if (count && std::fread(want.data(), sizeof(Entry), count, f) != count) return 2;
        g_log.clear();
        auto& instance = at<gsys::ModelInstance>(REC);
        auto& slot = at<game::ActorSlot>(0x800);
        if (kind == 0) at<game::PreActorRenderer>(0).SetDrawn(instance, slot);
        else game::PlaceInstance(instance, slot, parents ? &at<game::PreActorParentList>(0x1e80) : nullptr);
        const char* what = nullptr;
        size_t where = 0;
        for (size_t i = 0; kind == 1 && i < 15; i++) {
            const size_t o = REC + 0x30 + 4 * i;
            const float a = at<float>(o);
            float b;
            std::memcpy(&b, &after[o], 4);
            const float diff = std::fabs(a - b), limit = i < 12 ? 4e-3f : 5e-7f * std::fabs(b);
            if (i < 12) worst = std::max(worst, diff);
            if (!(diff <= limit)) what = "float", where = o;
            std::memcpy(&after[o], &a, 4);
        }
        for (size_t i = 0; i < kSize && !what; i++)
            if (g_data[i] != after[i]) what = "data", where = i;
        if (!what && g_log != want) what = "log";
        if (what && bad++ < 12) std::printf("case %u kind %u: %s at %zx (%zu calls, engine %u)\n", c, kind, what, where, g_log.size(), count);
    }
    std::printf("largest matrix difference %g\n%u cases, %u differ\n", worst, n, bad);
    return bad != 0;
}
