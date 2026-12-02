// libs' channels (vfx_Channel) against the engine's 0x812ef8c0, 0x812efb80, 0x812ef780, 0x812c6510 and cityhash64, run by
// emu.py (its header lists the stubs). libs runs on the case's region in place. Its allocator, value source and curve
// function source are host classes that log their arguments and give back the engine's logged results.
// Everything is compared exactly, except bytes that mean nothing: the padding in a state (3 bytes of each reference, the
// end of a key and of an input), and the loop fields of a curve by age that does not loop, which the engine leaves unset.
// Not tested: a constant whose file type differs from its kind (the engine aborts; no file has one).
// Planted bugs (the host run directly): 32 of 32 caught, among them masks, table entries, key strides, kind numbers,
// lookup names, the sort's order, duplicate ids and the animated byte range.
// Build and run: LIBS=1 hr/port/tests/run.sh vfx_channels [seed]
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <string_view>
#include <vector>

#include "nn/vfx/vfx_Channel.h"
#include "nn/vfx/vfx_EmitterInit.h"
#include "port/tests/libs_compare.h"

namespace {
using namespace nn::vfx;
constexpr uintptr_t DATA = 0x10000000, SIZE = 0x10000;
uint8_t* const D = reinterpret_cast<uint8_t*>(DATA);
FILE* fin;
void rd(void* p, size_t n) {
    if (n && std::fread(p, n, 1, fin) != 1) { std::puts("short read"); std::exit(2); }
}
uint32_t rd32() { uint32_t v; rd(&v, 4); return v; }
using Event = std::vector<uint32_t>;
std::vector<Event> g_log, g_want;
uint32_t low(const void* p) { return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(p)); }
template <class T>
T field(size_t o) { T v; std::memcpy(&v, D + o, sizeof v); return v; }
uint32_t text(std::string_view name) {
    uint32_t h = static_cast<uint32_t>(name.size());
    for (unsigned char c : name) h = h * 31 + c;
    return h;
}
// the engine's event at this place, when it has this many words
const Event* want(size_t words) {
    const size_t i = g_log.size();
    return i < g_want.size() && g_want[i].size() == words ? &g_want[i] : nullptr;
}
template <class T>
T* pointer(uint32_t v) { return reinterpret_cast<T*>(static_cast<uintptr_t>(v)); }
struct HostAllocator : LinearAllocator {
    void* Allocate(u64 size, u64 alignment) override {
        const Event* e = want(4);
        const uint32_t p = e && (*e)[1] == size && (*e)[2] == alignment ? (*e)[3] : 0;
        g_log.push_back({0, static_cast<uint32_t>(size), static_cast<uint32_t>(alignment), p});
        return pointer<void>(p);
    }
};
struct HostValues : ValueSource {
    FindResult find(uint32_t slot, const void* pOut, std::string_view name, bool* pFound, uint32_t v[2]) {
        const Event* e = want(7);
        const uint32_t r = e ? (*e)[6] : 1;
        v[0] = e ? (*e)[4] : 0, v[1] = e ? (*e)[5] : 0;
        g_log.push_back({1, slot, low(pOut), text(name), v[0], v[1], r});
        *pFound = e && r == 0;
        return static_cast<FindResult>(r);
    }
    FindResult FindFloat(const f32** ppOut, std::string_view name) override {
        uint32_t v[2];
        bool found;
        const FindResult r = find(0x18, ppOut, name, &found, v);
        if (found) *ppOut = pointer<const f32>(v[0]);
        return r;
    }
    FindResult particle(uint32_t slot, ParticleAttributeRef* pOut, std::string_view name) {
        uint32_t v[2];
        bool found;
        const FindResult r = find(slot, pOut, name, &found, v);
        if (found) {
            pOut->pBuffer = pointer<ParticleAttributeBuffer>(v[0]);
            pOut->offset = v[1];
            pOut->unk10 = 5;
            pOut->source = ParticleAttributeSource(7);
        }
        return r;
    }
    FindResult FindParticleFloat(ParticleAttributeRef* p, std::string_view n) override { return particle(0x88, p, n); }
    FindResult FindParticleInt(ParticleAttributeRef* p, std::string_view n) override { return particle(0xb0, p, n); }
};
struct HostFunctions : CurveFunctionSource {
    AnyCurveFunction Find(u64 id, ChannelKind kind) override {
        const Event* e = want(5);
        const uint32_t v = e ? (*e)[4] : 0;
        g_log.push_back({2, static_cast<uint32_t>(id), static_cast<uint32_t>(id >> 32), static_cast<uint32_t>(kind), v});
        return reinterpret_cast<AnyCurveFunction>(static_cast<uintptr_t>(v));
    }
};

// Which bytes mean nothing, by the states the engine made
std::vector<uint8_t> g_skip;
void skip(uint64_t at, size_t n) {
    for (size_t i = 0; i < n; ++i) {
        if (at + i - DATA < SIZE) g_skip[at + i - DATA] = 1;
    }
}
void skip_refs(uint64_t at, int n) {
    for (int i = 0; i < n; ++i) skip(at + 0x18 * static_cast<uint64_t>(i) + 0x11, 3);
}
template <class T>
T from(const std::vector<uint8_t>& d, size_t o) { T v; std::memcpy(&v, &d[o], sizeof v); return v; }
void skip_states(const std::vector<uint8_t>& d) {
    const uint64_t table = from<uint64_t>(d, 0x58);
    const int32_t count = from<int32_t>(d, 0x70);
    if (table < DATA || count < 0 || count > 500) return;
    for (int32_t i = 0; i < count; ++i) {
        const size_t at = static_cast<size_t>(table - DATA) + 0x30 * static_cast<size_t>(i);
        const uint64_t state = from<uint64_t>(d, at + 0x18);
        const int32_t kind = from<int32_t>(d, at + 0x20);
        if (state < DATA || state >= DATA + SIZE) continue;
        if (kind >= AnimationKind_Float3Pick && kind < AnimationKind_Float3Pick + CurveKindCount) {
            const uint64_t keys = static_cast<uint64_t>(kind - AnimationKind_Float3Pick + 2);
            skip(state + 8, 8);
            skip_refs(state + 0x10 + 0x10 * keys, 1);
            skip(state + 0x10 + 0x10 * keys + 0x18, 8);
            continue;
        }
        static constexpr int32_t First[] = {AnimationKind_Float, AnimationKind_Float2, AnimationKind_Float3, AnimationKind_Int};
        static constexpr uint64_t KeySize[] = {8, 0x10, 0x20, 8}, Align[] = {8, 8, 0x10, 8};
        for (int t = 0; t < 4; ++t) {
            const int32_t k = kind - First[t];
            if (k < 0 || k >= 6 * CurveKindCount) continue;
            const int32_t input = k / CurveKindCount;
            const uint64_t keys = static_cast<uint64_t>(k % CurveKindCount + 2);
            if (t == 2) skip(state + 8, 8);
            for (uint64_t j = 0; j < keys; ++j) {
                const uint64_t key = state + Align[t] + KeySize[t] * j;
                if (t == 1) skip(key + 0xc, 4);
                if (t == 2) skip(key + 0x14, 0xc);
            }
            const uint64_t in = state + Align[t] + KeySize[t] * keys;
            const uint64_t tail = in + 8;
            switch (input) {
            case 0: skip(tail, t == 2 ? 8 : 0); break;
            case 1: skip(in + 0x14, t == 2 ? 0xc : 4); break;
            case 2: skip_refs(tail, 1); skip(tail + 0x18, 8); if (t == 2) skip(tail + 0x20, 8); break;
            case 3: skip_refs(tail, 2); skip(tail + 0x35, 3); break;
            case 4: skip_refs(tail, 2); skip(tail + 0x35, 3); break;
            case 5: skip_refs(tail, 3); skip(tail + 0x4c, 4); if (t == 2) skip(tail + 0x50, 8); break;
            }
        }
    }
}
template <class T>
uint64_t vptr_of() {
    alignas(16) static T object;
    uint64_t v;
    std::memcpy(&v, &object, 8);
    return v;
}
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    if (mmap(D, SIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != D) return 2;
    fin = std::fopen(argv[1], "rb");
    if (!fin) return 2;
    const uint32_t n = rd32();
    uint32_t differ = 0, kinds[5] = {}, states = 0;
    std::vector<uint8_t> before(SIZE), after(SIZE);
    for (uint32_t c = 0; c < n; ++c) {
        const uint32_t kind = rd32(), events = rd32();
        g_log.clear();
        g_want.assign(events, {});
        for (Event& e : g_want) { e.resize(rd32()); rd(e.data(), 4 * e.size()); }
        rd(before.data(), SIZE), rd(after.data(), SIZE);
        uint64_t wanted[2], got[2] = {0, 0};
        rd(wanted, 16);
        ++kinds[kind];
        std::memcpy(D, before.data(), SIZE);
        auto& buffer = *reinterpret_cast<ParticleAttributeBuffer*>(D);
        auto& layout = *reinterpret_cast<const AttributeLayout*>(D + 0x200);
        const uint64_t engine[3] = {field<uint64_t>(0x100), field<uint64_t>(0x140), field<uint64_t>(0x180)};
        const uint64_t host[3] = {vptr_of<HostAllocator>(), vptr_of<HostValues>(), vptr_of<HostFunctions>()};
        for (int i = 0; i < 3; ++i) std::memcpy(D + 0x100 + 0x40 * i, &host[i], 8);
        auto& allocator = *reinterpret_cast<LinearAllocator*>(D + 0x100);
        const std::string_view name(reinterpret_cast<const char*>(D) + 0x240, 8);
        if (kind == 0 || kind == 4) got[0] = buffer.InitChannels(allocator, layout, name);
        if (kind == 0 && got[0] != 0) {
            AttributeBufferInitInfo info;
            info.pOwner = reinterpret_cast<ValueSource*>(D + 0x140);
            info.pCurveFunctions = reinterpret_cast<CurveFunctionSource*>(D + 0x180);
            got[1] = buffer.InitRecords(allocator, D + 0x300, field<uint32_t>(0x218), layout, field<int64_t>(0x210), info,
                                        field<int32_t>(0x21c), name);
        }
        if (kind == 1) {
            const AlignedSize size = CalcRecordMemorySize(layout, *reinterpret_cast<const IndexSpan*>(D + 0x210));
            got[0] = size.size, got[1] = size.alignment;
        }
        if (kind == 2) got[0] = static_cast<uint32_t>(GetMaxInt(*reinterpret_cast<const AttributeChannelDesc*>(D + 0x1000)));
        if (kind == 3) got[0] = CalcNameHash({reinterpret_cast<const char*>(D) + 0x2000, field<uint32_t>(0x210)});
        // (the vtables go back to the case's own, whatever the size of a name read there)
        for (int i = 0; i < 3; ++i) std::memcpy(D + 0x100 + 0x40 * i, &engine[i], 8);
        g_skip.assign(SIZE, 0);
        if (kind == 2) skip(DATA + 0x380, 8);   // libs returns the number
        if (kind == 0 && wanted[1] != 0) skip_states(after);
        bool same = g_log == g_want && got[0] == wanted[0] && got[1] == wanted[1];
        uint32_t first = 0;
        for (uint32_t i = 0; i < SIZE; ++i) {
            if (D[i] == after[i] || g_skip[i]) continue;
            if (first == 0) first = i + 1;
            same = false;
        }
        if (kind == 0 && wanted[1] != 0) ++states;
        if (!same && differ++ < 8) {
            size_t i = 0;
            while (i < g_log.size() && i < g_want.size() && g_log[i] == g_want[i]) ++i;
            std::printf("case %u kind %u: log %zu / %zu same to %zu, results %llx %llx / %llx %llx, byte %x\n", c, kind, g_log.size(),
                        g_want.size(), i, (unsigned long long)got[0], (unsigned long long)got[1], (unsigned long long)wanted[0],
                        (unsigned long long)wanted[1], first - 1);
            if (first && first < SIZE) std::printf("case   got %02x want %02x\n", D[first - 1], after[first - 1]);
        }
    }
    std::printf("kinds: %u %u %u %u %u, whole set-ups %u\n", kinds[0], kinds[1], kinds[2], kinds[3], kinds[4], states);
    libs_compare::summary(n, differ, 0);
    return differ != 0;
}
