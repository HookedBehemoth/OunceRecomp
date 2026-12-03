// How many calls the translated frame still makes back into the game, by function, per frame: logged once a run
// (docs/graphics/seam/frame-spine.md). What it lists is what is left to translate
#include "hr_host.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <type_traits>
#include <vector>

#include "engine/engine_Calls.h"
#include "spine_calls.h"

// (the executable's log: weak, bound when the module is opened, hr_host.h)
extern "C" __attribute__((weak)) void hr_host_log(const char* line);

namespace {
constexpr int64_t k_first_present = 600, k_last_present = 800, k_every = 600;   // (and again each k_every presents)

using Kind = hrhost::CallKind;
enum Id : int {
#define ENGINE_CALL(result, name, parameters) Id_##name,
    ENGINE_FUNCTION_LIST(ENGINE_CALL) ENGINE_VIRTUAL_LIST(ENGINE_CALL) ENGINE_SYSTEM_LIST(ENGINE_CALL)
#undef ENGINE_CALL
    Id_Count
};
struct Name { const char* text; Kind kind; };
constexpr Name k_names[Id_Count] = {
#define ENGINE_CALL(result, name, parameters) {#name, Kind::Function},
    ENGINE_FUNCTION_LIST(ENGINE_CALL)
#undef ENGINE_CALL
#define ENGINE_CALL(result, name, parameters) {#name, Kind::Virtual},
    ENGINE_VIRTUAL_LIST(ENGINE_CALL)
#undef ENGINE_CALL
#define ENGINE_CALL(result, name, parameters) {#name, Kind::System},
    ENGINE_SYSTEM_LIST(ENGINE_CALL)
#undef ENGINE_CALL
};

// One count per function, and for a virtual call per code pointer it led to
struct Entry {
    std::atomic<uint64_t> key{0};
    std::atomic<uint32_t> count{0};
    std::atomic<const char*> name{nullptr};
    std::atomic<uint64_t> code{0};
    std::atomic<Kind> kind{};
};
std::array<Entry, 4096> g_entries;
std::atomic<uint32_t> g_not_kept{0};
std::atomic<bool> g_counting{false};
engine::Calls g_game;   // the game's own table

}  // namespace

void hrhost::CountCall(CallKind kind, const char* name, uint64_t code) {
    if (!g_counting.load(std::memory_order_relaxed)) return;
    const uint64_t key = code * 0x9e3779b97f4a7c15ull ^ reinterpret_cast<uint64_t>(name);
    uint64_t at = (key ^ (key >> 13) ^ (key >> 41)) * 0x9e3779b97f4a7c15ull >> 52;
    for (size_t tries = 0; tries < g_entries.size(); tries++, at = (at + 1) % g_entries.size()) {
        Entry& e = g_entries[at];
        uint64_t found = e.key.load(std::memory_order_relaxed);
        if (found == 0 && e.key.compare_exchange_strong(found, key)) {
            found = key;
            e.name = name, e.code = code, e.kind = kind;
        }
        if (found == key) { e.count.fetch_add(1, std::memory_order_relaxed); return; }
    }
    g_not_kept++;
}
namespace {
template <class A, class... Rest>
uint64_t first_word(A a, Rest...) {
    if constexpr (std::is_pointer_v<A>) return reinterpret_cast<uint64_t>(a);
    else return 0;
}

template <int Number, auto Member>
struct Counted;
template <int Number, class R, class... A, R (*engine::Calls::*Member)(A...)>
struct Counted<Number, Member> {
    static R call(A... a) {
        uint64_t code = 0;
        if constexpr (k_names[Number].kind == Kind::Virtual) code = first_word(a...);
        hrhost::CountCall(k_names[Number].kind, k_names[Number].text, code);
        return (g_game.*Member)(a...);
    }
};
}  // namespace

namespace hrhost {
engine::Calls counted_calls(const engine::Calls& game) {
    g_game = game;
    engine::Calls counted;
#define ENGINE_CALL(result, name, parameters) counted.name = Counted<Id_##name, &engine::Calls::name>::call;
    ENGINE_FUNCTION_LIST(ENGINE_CALL) ENGINE_VIRTUAL_LIST(ENGINE_CALL) ENGINE_SYSTEM_LIST(ENGINE_CALL)
#undef ENGINE_CALL
    return counted;
}
}  // namespace hrhost

extern "C" __attribute__((visibility("default"))) void hr_host_spine_frame(int64_t present) {
    if (present >= k_first_present && (present - k_first_present) % k_every == 0) {
        for (Entry& e : g_entries) e.count = 0;
        g_counting = true;
    }
    if (present < k_last_present || (present - k_last_present) % k_every != 0 || !g_counting) return;
    g_counting = false;
    const double frames = double(k_last_present - k_first_present);
    struct Row { Kind kind; const char* name; uint64_t code; uint32_t count; };
    std::vector<Row> rows;
    double totals[3] = {};
    for (const Entry& e : g_entries) {
        const char* name = e.name.load();
        if (!name || !e.count.load()) continue;
        rows.push_back({e.kind.load(), name, e.code.load(), e.count.load()});
        totals[int(e.kind.load())] += e.count.load();
    }
    std::sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) { return a.count > b.count; });
    char line[256];
    const auto put = [&] { if (hr_host_log) hr_host_log(line); };
    std::snprintf(line, sizeof line, "frame spine: calls back into the game, presents %lld to %lld, a frame: %.1f functions, %.1f virtual ones; %.1f of the system (%u not kept)",
                  (long long)(present - (k_last_present - k_first_present)), (long long)present, totals[0] / frames, totals[1] / frames, totals[2] / frames, g_not_kept.load());
    put();
    for (const Row& r : rows) {
        const char* kinds[] = {"function", "virtual", "system"};
        std::snprintf(line, sizeof line, "frame spine: call back: %9.2f %-8s %s", r.count / frames, kinds[int(r.kind)], r.name);
        if (r.code) std::snprintf(line, sizeof line, "frame spine: call back: %9.2f %-8s %s %#llx", r.count / frames, kinds[int(r.kind)], r.name, (unsigned long long)r.code);
        put();
    }
}
