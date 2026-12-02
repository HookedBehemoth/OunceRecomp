// The libs side of the functions the actor judges call: game::ActorArea::Excludes, GameData::GetBool, ResetActorState,
// NotifyActorShown, NotifyActorHidden (libs/src/game/game_ActorState.cpp) on emu.py's objects, in place (the virtual table
// words are the host's during the call). Compared exactly: the result, the region, the calls in order. Knife edge, counted
// apart: an area test whose result becomes the engine's when the position moves by a few ulps.
#include <sys/mman.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "game/game_ActorJudge.h"

namespace {
constexpr uint64_t D = 0x10000000, POS = 0x100, SLOT = 0x200, GD = 0x400, ARRS = 0x700, LIST = 0xb00, LISTENER = 0x3e00;
constexpr size_t kSize = 0x4000;
uint8_t* const g_data = reinterpret_cast<uint8_t*>(D);
struct Entry { uint64_t id, a, b; bool operator==(const Entry&) const = default; };
std::vector<Entry> g_log;
struct Head { uint32_t kind, arg, maps, groups, result, out; uint64_t hash; } g_head;
template <class T> T& at(uint64_t a) { return *reinterpret_cast<T*>(D + a); }
uint64_t addr(const void* p) { return reinterpret_cast<uint64_t>(p); }
struct Listener : game::ActorSlotListener {
    void UnkVirtual00() override {}
    void UnkVirtual08() override {}
    void UnkVirtual10() override {}
    void UnkVirtual18() override {}
    void UnkVirtual20() override {}
    void UnkVirtual28() override {}
    void UnkVirtual30() override {}
    void OnPresenceChanged(bool isPresent) override { g_log.push_back({7, addr(this), isPresent}); }
};
struct Array : game::GameDataBoolArray {
    void UnkVirtual00() override {}
    void UnkVirtual08() override {}
    void UnkVirtual10() override {}
    void UnkVirtual18() override {}
    s32 GetCount() const override { s32 n; std::memcpy(&n, reserved08, 4); return n; }
};
uint64_t vtable(const void* p) { uint64_t v; std::memcpy(&v, p, 8); return v; }
}  // namespace

namespace nn::os {
void LockMutex(MutexType* p) { g_log.push_back({1, addr(p), 0}); }
void UnlockMutex(MutexType* p) { g_log.push_back({2, addr(p), 0}); }
}  // namespace nn::os
namespace game {
void ShowMapPlacementObject(MapPlacementObject& o) { g_log.push_back({3, addr(&o), 0}); }
void HideMapPlacementObject(MapPlacementObject& o) { g_log.push_back({4, addr(&o), 0}); }
void MapInstance::AddToRange(u16 range, s32 change) { g_log.push_back({5, addr(this), uint64_t{range} << 32 | static_cast<uint32_t>(change)}); }
const ActorArea* GetActorArea() { return &at<ActorArea>(0); }
MapList* GetMapList() { return g_head.maps ? &at<MapList>(LIST) : nullptr; }
void SetGroupPresence(u64 hash, bool isPresent) { if (g_head.groups) g_log.push_back({6, hash, isPresent}); }
}  // namespace game

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    if (mmap(g_data, kSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != g_data) return 2;
    const Listener listener;
    const Array array;
    FILE* f = std::fopen(argv[1], "rb");
    uint32_t n, bad = 0, edges = 0, results[5][4] = {};
    if (!f || std::fread(&n, 4, 1, f) != 1) return 2;
    std::vector<uint8_t> after(kSize);
    for (uint32_t c = 0; c < n; c++) {
        uint32_t count;
        if (std::fread(&g_head, sizeof g_head, 1, f) != 1 || std::fread(g_data, kSize, 1, f) != 1 || std::fread(after.data(), kSize, 1, f) != 1 ||
            std::fread(&count, 4, 1, f) != 1) return 2;
        std::vector<Entry> want(count);
        if (count && std::fread(want.data(), sizeof(Entry), count, f) != count) return 2;
        g_log.clear();
        const uint64_t listenerTable = at<uint64_t>(LISTENER), arrayTable = at<uint64_t>(ARRS);
        at<uint64_t>(LISTENER) = vtable(&listener);
        for (int i = 0; i < 8; i++) at<uint64_t>(ARRS + 0x40 * i) = vtable(&array);
        auto& slot = at<game::ActorSlot>(SLOT);
        auto& pos = at<nn::util::Float3>(POS);
        uint32_t got = 0;
        bool out = false, edge = false;
        switch (g_head.kind) {
            case 0: {
                got = game::IsActorAreaExcluded(pos, g_head.hash);
                const nn::util::Float3 kept = pos;
                for (int axis = 0; axis < 3 && got != g_head.result && !edge; axis++)
                    for (int k = -8; k <= 8 && !edge; k++) {
                        nn::util::Float3 v = kept;
                        float& value = axis == 0 ? v.x : axis == 1 ? v.y : v.z;
                        for (int i = 0; i < std::abs(k); i++) value = std::nextafter(value, k < 0 ? -INFINITY : INFINITY);
                        edge = game::IsActorAreaExcluded(v, g_head.hash) == (g_head.result != 0);
                    }
                break;
            }
            case 1: got = at<game::GameData>(GD).GetBool(&out, g_head.arg); break;
            case 2: got = static_cast<uint32_t>(game::ResetActorState(slot, g_head.arg)); break;
            case 3: game::NotifyActorShown(slot); break;
            default: game::NotifyActorHidden(slot); break;
        }
        at<uint64_t>(LISTENER) = listenerTable;
        for (int i = 0; i < 8; i++) at<uint64_t>(ARRS + 0x40 * i) = arrayTable;
        results[g_head.kind][g_head.result & 3]++;
        if (edge) { edges++; continue; }
        const char* what = got == g_head.result ? nullptr : "result";
        if (!what && g_head.kind == 1 && got && out != (g_head.out != 0)) what = "out";
        size_t where = 0;
        for (size_t i = 0; i < kSize && !what; i++)
            if (g_data[i] != after[i]) what = "data", where = i;
        if (!what && g_log != want) what = "log";
        if (what && bad++ < 12) std::printf("case %u kind %u: %s at %zx, result %u engine %u (%zu calls, engine %u)\n", c, g_head.kind, what, where, got, g_head.result, g_log.size(), count);
    }
    for (int k = 0; k < 3; k++) std::printf("kind %d results: %u %u %u %u\n", k, results[k][0], results[k][1], results[k][2], results[k][3]);
    std::printf("%u cases, %u differ\nknife edges: %u\n", n, bad, edges);
    return bad != 0;
}
