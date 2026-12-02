// The libs side of the precomputed culling's update: game::PrecomputedCulling::Update (game_PrecomputedCullingUpdate.cpp)
// on emu.py's scene, in place. Compared exactly: the region after the call and the logged calls in order.
#include <sys/mman.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "agl/agl_Parameter.h"
#include "game/game_ActorJudge.h"
#include "game/game_PrecomputedCulling.h"
#include "gsys/gsys_Env.h"
#include "sead/sead_Camera.h"

namespace {
constexpr uint64_t D = 0x10000000, GD = 0x2400, ARR = 0x2600, THR = 0x5200;
constexpr size_t kSize = 0x8000;
uint8_t* const g_data = reinterpret_cast<uint8_t*>(D);
struct Head { uint32_t answers[16]; uint64_t globals[8]; } g_head;
struct Entry { uint64_t id, value; bool operator==(const Entry&) const = default; };
std::vector<Entry> g_log;
template <class T> T& at(uint64_t a) { return *reinterpret_cast<T*>(D + a); }
template <class T> T& mem(uint64_t a) { return *reinterpret_cast<T*>(a); }
uint64_t addr(const void* p) { return reinterpret_cast<uint64_t>(p); }
void log(uint64_t id, uint64_t value) { g_log.push_back({id, value}); }
bool call(uint64_t id, const void* p, int answer) { log(id, addr(p)); return g_head.answers[answer] != 0; }
uint32_t crc32(const char* s) {
    uint32_t c = ~0u;
    for (; *s; s++) {
        c ^= uint8_t(*s);
        for (int k = 0; k < 8; k++) c = c >> 1 ^ (c & 1 ? 0xedb88320u : 0);
    }
    return ~c;
}
uint64_t vtable(const void* p) { uint64_t v; std::memcpy(&v, p, 8); return v; }
struct Thread : game::PrecomputedCullingThread {
    bool SendMessage(int64_t message, int32_t block) override {
        log(11, addr(this)), log(12, uint64_t(message) << 32 | uint32_t(block));
        return true;
    }
};
struct Array : game::GameDataBoolArray {
    void UnkVirtual00() override {}
    void UnkVirtual08() override {}
    void UnkVirtual10() override {}
    void UnkVirtual18() override {}
    int32_t GetCount() const override { int32_t n; std::memcpy(&n, reserved08, 4); return n; }
};
}  // namespace

namespace nn::os {
void LockMutex(MutexType* p) { log(1, addr(p)); }
void UnlockMutex(MutexType* p) { log(2, addr(p)); }
}  // namespace nn::os

namespace gsys {
void ReleaseResourceLoad(ResourceLoadHandle& h) { log(3, addr(&h)); }
void CloseResourceLoad(ResourceLoadHandle& h) { log(4, addr(&h)); }
bool IsResourceLoadDone(const ResourceLoadHandle& h) { return call(5, &h, 0); }
bool FinishResourceLoad(ResourceLoadHandle& h) { return call(6, &h, 1); }
bool HasResourceLoadFailed(const ResourceLoadHandle& h) { return call(7, &h, 2); }
bool IsResourceReady(const ResourceLoadHandle& h) { return call(8, &h, 3); }
bool ResourceReleaseFilter::Accepts(const GameBancParamResource* p) const { return call(13, p, 7); }
u64 GameBancParam::GetNameHashSeed() const { return 0x1234; }
u64 CalcMurmurHash64A(const char* p, u64 seed) {
    log(14, seed), log(15, crc32(p));
    return g_head.answers[8];
}
}  // namespace gsys
const void* agl::utl::CastParameterObject(const void* p, const ParameterTypeId&) {
    return (mem<uint64_t>(addr(p) + 8) & 1) != 0 ? p : nullptr;
}

namespace game {
bool PrecomputedCullingBoxFile::Request(const char* pPath) {
    log(9, addr(this)), log(10, crc32(pPath));
    return g_head.answers[4] != 0;
}
bool GetStageName(sead::BufferedSafeString* pOut) {
    static const char* const names[] = {"CrumblingGanonCastle", "CrumblingGanonCastleB", "CrumblingGanonCastlf", "Kokiri"};
    if (!g_head.answers[5]) return false;
    pOut->copy(names[g_head.answers[6]]);
    return true;
}
const PlayerComponent1f* GetPlayerComponent1f() {
    const uint64_t P = g_head.globals[6];
    const uint64_t owner = mem<uint64_t>(mem<uint64_t>(P + 0x430) + 0x18);
    if (owner != g_head.globals[7] && (mem<uint8_t>(P + 0x490) >> 5 & 1)) return nullptr;
    const uint64_t list = mem<uint64_t>(P + 0x1f0);
    if (!list || mem<int32_t>(list + 0x50) < 0x20) return nullptr;
    const uint64_t c = mem<uint64_t>(mem<uint64_t>(list + 0x58) + 0xf8);
    return c && (mem<uint64_t>(c + 8) & 1) ? &mem<PlayerComponent1f>(c) : nullptr;
}
}  // namespace game

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    if (mmap(g_data, kSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != g_data) return 2;
    const Thread thread;
    const Array array;
    const game::PrecomputedCullingEntry entry;
    FILE* f = std::fopen(argv[1], "rb");
    uint32_t n, bad = 0;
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
        // the virtual tables: the host's while the update runs
        at<uint64_t>(THR) = vtable(&thread);
        for (int k = 0; k < 3; k++) at<uint64_t>(ARR + 0x40 * k) = vtable(&array);
        const game::PrecomputedCullingGlobals globals{
            &mem<game::PlacementGrid>(g_head.globals[0]), &mem<game::PrecomputedCullingEvents>(g_head.globals[1]),
            &mem<gsys::StageParamOwner>(g_head.globals[2]), &mem<gsys::ResourceReleaseQueue>(g_head.globals[3]),
            &mem<sead::Camera>(g_head.globals[4]), &mem<game::GameData>(g_head.globals[5])};
        at<game::PrecomputedCulling>(0).Update(globals);
        std::memcpy(g_data + THR, before.data() + THR, 8);
        for (int k = 0; k < 3; k++) std::memcpy(g_data + ARR + 0x40 * k, before.data() + ARR + 0x40 * k, 8);
        // a new entry has the host's table where the engine's has its own
        constexpr uint64_t kEntryTable = 0x84b38d40;
        for (size_t i = 0; i + 8 <= kSize; i += 8)
            if (at<uint64_t>(i) == vtable(&entry)) at<uint64_t>(i) = kEntryTable;
        const char* what = nullptr;
        size_t where = 0;
        for (size_t i = 0; i < kSize && !what; i++)
            if (g_data[i] != after[i]) what = "data", where = i;
        if (!what && g_log != want) what = "log";
        if (what && bad++ < 12) std::printf("case %u: %s at %zx (%zu calls, engine %u)\n", c, what, where, g_log.size(), count);
    }
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
