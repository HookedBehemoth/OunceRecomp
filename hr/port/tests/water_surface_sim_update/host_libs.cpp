// Compares gsys::UpdateWaterSurface (libs/src/gsys/gsys_Water.cpp) with the engine's water_surface_sim_update from
// emu.py. The case's objects are mapped at the addresses emu.py used and used in place (their vtables replaced by this
// program's). The engine's calls are answered from its log, in order; the parameter casts from a table. Then every word
// the engine or libs changed is compared: the record's, the surface's and the uniform block's floats with libs_compare's
// tolerance (the grid centre also within 1e-6 of the camera's coordinates), everything else exactly.
// Not compared: the block's last word and, without a stage, its height map words (the engine's stack).
// Set apart: a camera coordinate or a grid centre that is not finite or past 2^30 (overflow: the float-to-int
// conversion's result is the machine's), a grid centre within 1e-5 of a cell's border (edge).
// Build and run: LIBS=1 hr/port/tests/run.sh water_surface_sim_update [seed]
#include <sys/mman.h>

#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <vector>

#include "gsys/gsys_Water.h"
#include "port/tests/libs_compare.h"

namespace {

constexpr uint64_t kData = 0x10000000, kDataSize = 0x80000;
enum Tag : uint64_t { T_CAST = 1, T_CAM, T_INT, T_HMAP, T_FILTER, T_SEED, T_HASH, T_ALIGN, T_COPY, T_FLAGS, T_FLUSH };

struct Entry {
    uint64_t tag;
    std::vector<uint64_t> w;
};
std::vector<Entry> g_log;
size_t g_pos;
const char* g_why;
std::map<std::pair<uint64_t, uint64_t>, uint64_t> g_casts;
uint32_t g_align;
std::FILE* g_file;

void rd(void* p, size_t n) {
    if (n && std::fread(p, 1, n, g_file) != n) std::puts("short read"), std::exit(2);
}
template <class T> T take() {
    T v;
    rd(&v, sizeof v);
    return v;
}
template <class T> T& at(uint64_t a) { return *reinterpret_cast<T*>(a); }
uint64_t u(const void* p) { return reinterpret_cast<uint64_t>(p); }

/// The next entry, when it has the tag and its first words are `args`
const uint64_t* next(uint64_t tag, std::initializer_list<uint64_t> args) {
    static const uint64_t zero[64] = {};
    if (g_pos >= g_log.size() || g_log[g_pos].tag != tag) {
        if (!g_why) g_why = "call order";
        return zero;
    }
    const Entry& e = g_log[g_pos++];
    size_t i = 0;
    for (uint64_t a : args)
        if (e.w[i++] != a && !g_why) g_why = "call arguments";
    return e.w.data();
}

struct CaseBlock final : agl::UniformBlock {
    u32 GetAlignment() const override { return g_align; }
};
struct CaseInt final : gsys::ParamArray {
    s32 GetCount() const override { return static_cast<s32>(next(T_INT, {u(this)})[1]); }
};
uint64_t vtable_of(const void* object) {
    uint64_t v;
    std::memcpy(&v, object, 8);
    return v;
}

}  // namespace

namespace agl::utl {
const void* CastParameterObject(const void* pObject, const ParameterTypeId& type) {
    const uint64_t t = type.pId == &gsys::HeightMapParamTypeId ? 0 : type.pId == &gsys::GameBancParamTypeId ? 1
                     : type.pId == &gsys::WaterSurfaceParamTypeId ? 2 : 9;
    const auto it = g_casts.find({u(pObject), t});
    if (it == g_casts.end()) {
        if (!g_why) g_why = "a cast the engine did not make";
        return nullptr;
    }
    return reinterpret_cast<const void*>(it->second);
}
}  // namespace agl::utl
namespace agl::detail {
void FlushMappedRange(MemoryPool* pPool, s64 offset, s64 size) {
    next(T_FLUSH, {u(pPool), static_cast<uint64_t>(offset), static_cast<uint64_t>(size)});
}
}  // namespace agl::detail
namespace gsys {
const NamedCamera* FindNamedCamera(const CameraManager& manager, const char* pName) {
    if (std::strcmp(pName, "Main") != 0) g_why = "the camera's name";
    return reinterpret_cast<const NamedCamera*>(next(T_CAM, {u(&manager)})[1]);
}
void CalcHeightMapParams(f32 y, nn::util::Float4* p0, nn::util::Float4* p1, const void* pParam, u32 layer) {
    const uint64_t* w = next(T_HMAP, {u(pParam), layer, std::bit_cast<uint32_t>(y)});
    uint32_t b[8];
    for (int i = 0; i < 8; i++) b[i] = static_cast<uint32_t>(w[3 + i]);
    std::memcpy(p0, b, 16), std::memcpy(p1, b + 4, 16);
}
bool ResourceReleaseFilter::Accepts(const GameBancParamResource* pResource) const {
    const uint64_t* w = next(T_FILTER, {u(this), u(pResource)});
    if (w[3]) const_cast<GameBancParamResource*>(pResource)->refCount = static_cast<u32>(w[4]);   // (the emulated filter's)
    return w[2] & 1;
}
u64 GameBancParam::GetNameHashSeed() const { return next(T_SEED, {u(this)})[1]; }
u64 CalcMurmurHash64A(const char* pString, u64 seed) { return next(T_HASH, {u(pString), seed})[2]; }
}  // namespace gsys

int main(int argc, char** argv) {
    g_file = argc > 1 ? std::fopen(argv[1], "rb") : nullptr;
    if (!g_file) return 2;
    if (mmap(reinterpret_cast<void*>(kData), kDataSize, PROT_READ | PROT_WRITE,
             MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != reinterpret_cast<void*>(kData))
        return std::perror("mmap"), 2;
    // the image's names the case's stages point at, at their addresses (the engine compares the pointers first)
    const std::pair<uint64_t, const char*> names[] = {{0x83d056b9, "HyruleField_Adult"}, {0x83cba692, "HyruleField_Child"},
                                                      {0x83cf9938, "KakarikoVillage"}, {0x83e0675c, "Dungeon"}};
    for (const auto& [a, name] : names) {
        void* page = reinterpret_cast<void*>(a & ~uint64_t{0xfff});
        if (mmap(page, 0x2000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != page)
            return std::perror("mmap name"), 2;
        std::memcpy(reinterpret_cast<void*>(a), name, std::strlen(name) + 1);
    }
    const CaseBlock blockClass;
    const CaseInt calledInt;
    const gsys::ParamArray plainInt;
    const uint32_t n = take<uint32_t>();
    uint32_t bad = 0, inexact = 0, overflow = 0, edge = 0;
    for (uint32_t c = 0; c < n; c++) {
        std::memset(reinterpret_cast<void*>(kData), 0, kDataSize);
        const uint32_t chunks = take<uint32_t>();
        for (uint32_t k = 0; k < chunks; k++) {
            const uint64_t a = take<uint64_t>();
            rd(reinterpret_cast<void*>(a), take<uint32_t>());
        }
        uint64_t p[3], o[7];
        uint8_t residue[0x80];
        rd(p, sizeof p), rd(o, sizeof o), rd(residue, sizeof residue);
        g_log.assign(take<uint32_t>(), {});
        for (auto& e : g_log) {
            e.tag = take<uint64_t>();
            e.w.resize(take<uint64_t>());
            rd(e.w.data(), 8 * e.w.size());
        }
        take<uint64_t>();   // (the surface again)
        std::vector<uint64_t> copies(take<uint32_t>());
        rd(copies.data(), 8 * copies.size());
        g_align = take<uint32_t>();
        std::vector<uint8_t> want(reinterpret_cast<uint8_t*>(kData), reinterpret_cast<uint8_t*>(kData) + kDataSize);
        for (uint32_t k = take<uint32_t>(); k; k--) {
            const uint32_t off = take<uint32_t>(), word = take<uint32_t>();
            std::memcpy(&want[off], &word, 4);
        }
        g_casts.clear();
        for (uint32_t k = take<uint32_t>(); k; k--) {
            const uint64_t object = take<uint64_t>(), type = take<uint64_t>();
            g_casts[{object, type}] = take<uint64_t>();
        }

        const gsys::WaterSurfaceGlobals globals{
            &at<gsys::WaterHeightSource>(o[0]), &at<gsys::WaterObject878>(o[1]), &at<gsys::EnvPlayer>(o[2]),
            reinterpret_cast<const gsys::CameraManager*>(o[3]), &at<gsys::StageParamOwner>(o[4]),
            reinterpret_cast<const gsys::EnvEvent*>(o[5]), reinterpret_cast<gsys::ResourceReleaseQueue*>(o[6])};
        auto& surface = at<gsys::EnvWaterSurface>(p[0]);
        const auto& view = at<const gsys::EnvView>(p[2]);
        const uint64_t record = u(&surface.pRecords[view.index < surface.viewCount ? view.index : 0]);

        // this program's vtables, the engine's put back for the comparison
        std::vector<std::pair<uint64_t, uint64_t>> saved;
        auto set_vtable = [&](uint64_t a, uint64_t v) { saved.push_back({a, at<uint64_t>(a)}), at<uint64_t>(a) = v; };
        for (int i = 0; i < 4; i++) set_vtable(u(surface.pRecords) + 0x8b8 * i + 0x810, vtable_of(&blockClass));
        if (globals.pStageOwner->pResource && globals.pStageOwner->pResource->pParam) {
            // (every height map object the case's stage chain can reach: their integer parameters)
            auto set_int = [&](uint64_t a) {
                for (; a && at<uint64_t>(a) >= kData && at<uint64_t>(a) < kData + kDataSize; a = at<uint64_t>(a + 0x10)) {
                    const uint64_t fn = at<uint64_t>(at<uint64_t>(a) + 0x80);
                    set_vtable(a, vtable_of(fn < 0x40000000 ? static_cast<const void*>(&calledInt) : &plainInt));
                }
            };
            std::vector<uint64_t> todo{u(globals.pStageOwner->pResource->pParam->pHeightMapParam)};
            for (const auto& [key, result] : g_casts)
                if (key.second == 0) todo.push_back(result);
                else if (key.second == 1 && result >= kData && result < kData + kDataSize)
                    todo.push_back(u(at<gsys::GameBancParam>(result).pHeightMapParam));
            for (uint64_t h : todo)
                if (h >= kData && h < kData + kDataSize) set_int(h + 0x40);
        }

        g_pos = 0;
        g_why = nullptr;
        gsys::UpdateWaterSurface(surface, at<const gsys::RmModelScene>(p[1]), view, globals);
        for (auto it = saved.rbegin(); it != saved.rend(); ++it) at<uint64_t>(it->first) = it->second;
        if (!g_why && g_pos != g_log.size()) g_why = "calls missing";

        // the camera
        float reach = 0.0f;
        bool finite = true, near_border = false;
        const uint64_t camera = [&] {
            for (const auto& e : g_log)
                if (e.tag == T_CAM && e.w[1]) return at<uint64_t>(e.w[1] + 8);
            return uint64_t{0};
        }();
        for (int i = 0; camera && i < 6; i++) {
            const float x = at<float>(camera + 0x38 + 4 * i);
            finite &= std::isfinite(x) && std::fabs(x) < 1e9f;
            if (i < 3) reach = std::fmax(reach, std::fabs(x));
        }
        for (uint64_t a : {record + 0x8a8, record + 0x8b0}) {
            float x;
            std::memcpy(&x, &want[a - kData], 4);
            near_border |= std::fabs(x - std::round(x)) < 1e-5f * std::fmax(1.0f, std::fabs(x));
        }

        bool near = false;
        size_t where = 0;
        bool stage = false;
        for (const auto& e : g_log) stage |= e.tag == T_HMAP;
        for (size_t off = 0; off < kDataSize && !g_why; off += 4) {
            const uint32_t got = at<uint32_t>(kData + off);
            uint32_t w;
            std::memcpy(&w, &want[off], 4);
            if (got == w) continue;
            const uint64_t a = kData + off;
            bool is_float = (a >= p[0] + 0x1c0 && a < p[0] + 0x1d0) || a == p[0] + 0x1e0;
            bool centre = a >= record + 0x8a8 && a < record + 0x8b4;
            bool unwritten = false;
            for (uint64_t d : copies)
                if (a >= d && a < d + 0x80) {
                    const uint64_t f = a - d;
                    unwritten = f == 0x7c || (!stage && f >= 0x50 && f < 0x70);
                    is_float = f != 0x1c;
                    centre = f >= 0x70 && f < 0x7c;
                }
            if (unwritten) continue;
            near = true;
            if ((is_float || centre) && libs_compare::near(got, w)) continue;
            if (centre && std::fabs(std::bit_cast<float>(got) - std::bit_cast<float>(w)) <= 1e-6f * (reach + 8.0f)) continue;
            g_why = "memory", where = off;
        }
        if (g_why && !finite) {
            overflow++;
            continue;
        }
        if (g_why && near_border) {
            edge++;
            continue;
        }
        inexact += !g_why && near;
        if (g_why && bad++ < 10)
            std::printf("case %u: %s +%#zx (record +%#lx, call %zu of %zu)\n", c, g_why, where, kData + where - record, g_pos, g_log.size());
    }
    std::printf("set apart: %u overflow, %u edge\n", overflow, edge);
    libs_compare::summary(n - overflow - edge, bad, inexact);
    return bad != 0;
}
