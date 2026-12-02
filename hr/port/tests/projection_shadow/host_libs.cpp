// gsys::SunShadowModule::UpdateFrame and BindEnvObjects, gsys::ProjectionShadow's constructor
// (libs/src/gsys/gsys_ProjectionShadow.cpp) on the arenas of emu.py, in place; the engine functions they call are logged
// and compared, the arena after the call compared word by word (libs_compare.h). Masked: the virtual tables the engine's
// constructor sets.
// Build and run: LIBS=1 hr/port/tests/run.sh projection_shadow [seed]
#include <sys/mman.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <string>
#include <vector>

#include "../libs_compare.h"
#include "gsys/gsys_SunShadow.h"

namespace {
// (emu.py's regions)
constexpr uint64_t kModule = 0x10000000, kShadows = 0x10003c60, kManager = 0x100053c0, kEmptyString = 0x83cfdd43;
FILE* fin;
void rd(void* p, size_t n) {
    if (std::fread(p, n, 1, fin) != 1) { std::puts("short read"); std::exit(2); }
}
template <class T> T get() { T v; rd(&v, sizeof v); return v; }
struct Entry {
    uint32_t id;
    uint64_t v[4];
    char text[96];
};
std::vector<Entry> got, want;
void Log(uint32_t id, uint64_t a = 0, uint64_t b = 0, const void* text = nullptr, size_t n = 0) {
    Entry e{};
    e.id = id, e.v[0] = a, e.v[1] = b;
    if (text) std::memcpy(e.text, text, n);
    got.push_back(e);
}
uint64_t A(const void* p) { return reinterpret_cast<uint64_t>(p); }
s16 lightType, projectorType;
struct Object {
    u8 reserved00[0x10];
    gsys::EnvObject* pCast;
    const char* pName;
};
}  // namespace

void nn::os::LockMutex(MutexType* m) { Log(1, A(m)); }
void nn::os::UnlockMutex(MutexType* m) { Log(2, A(m)); }
namespace gsys {
s32 TextureViewManager::RegisterView(const ShadowViewDescriptor& d, const void* pExtra, const void* pArg, const char* pName, u32 flags) {
    const size_t i = got.size();
    const uint64_t id = i < want.size() ? want[i].v[0] : 0;
    if (pArg != nullptr || flags != 0 || std::strcmp(pName, "countup") != 0) std::puts("RegisterView arguments");
    ShadowViewDescriptor copy = d;
    std::memset(copy.reserved0C, 0, 4);
    Log(3, id, A(pExtra), &copy, sizeof copy);
    return static_cast<s32>(id);
}
TextureViewManager& GetTextureViewManager() { return *reinterpret_cast<TextureViewManager*>(kManager); }
void ShadowTextureSampler::Construct() { Log(6, A(this)); }
void ShadowParamObject::Construct() { Log(7, A(this)); }
void ShadowParamObject::Add(ShadowParamObject* p, const char* pName) { Log(9, A(this), A(p), pName, std::strlen(pName)); }
void ShadowValueParamBase::Init(const char* pName, const char* pLabel, ShadowParamObject* pOwner) {
    const std::string s = std::string(pName) + "|" + pLabel;
    Log(8, A(this), A(pOwner), s.data(), s.size());
}
void ProjectionShadow::InitParameterRoot(const char* pTypeName, u32 arg) { Log(arg == 0 ? 5 : 0, A(this), 0, pTypeName, std::strlen(pTypeName)); }
EnvObject* EnvObject::AsDirectionalLight() { Log(10, A(this), 1); return reinterpret_cast<Object*>(this)->pCast; }
EnvObject* EnvObject::AsProjector() { Log(10, A(this), 2); return reinterpret_cast<Object*>(this)->pCast; }
const char* EnvObject::GetName() { Log(11, A(this)); return reinterpret_cast<Object*>(this)->pName; }
s16 EnvObject::GetDirectionalLightType() { return lightType; }
s16 EnvObject::GetProjectorType() { return projectorType; }
}  // namespace gsys

int main(int argc, char** argv) {
    if (argc < 2 || !(fin = std::fopen(argv[1], "rb"))) return 2;
    const auto n = get<uint32_t>();
    const auto base = get<uint64_t>();
    const auto size = get<uint32_t>();
    void* mem = reinterpret_cast<void*>(base);
    if (mmap(mem, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != mem) return 2;
    // (the engine's empty string: a writable page, its last byte is set to 0 again)
    void* page = reinterpret_cast<void*>(kEmptyString & ~0xfffull);
    if (mmap(page, 0x1000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != page) return 2;
    std::vector<uint32_t> after(size / 4), libs(size / 4);
    uint32_t bad = 0, inexact = 0, shown = 0;
    for (uint32_t c = 0; c < n; c++) {
        const auto op = get<uint32_t>();
        lightType = get<s16>(), projectorType = get<s16>();
        rd(mem, size);
        want.resize(get<uint32_t>());
        for (auto& e : want) { rd(&e.id, 4); rd(e.v, sizeof e.v); rd(e.text, sizeof e.text); }
        rd(after.data(), size);
        got.clear();
        auto* pModule = reinterpret_cast<gsys::SunShadowModule*>(kModule);
        if (op == 0) pModule->UpdateFrame();
        else if (op == 1) pModule->BindEnvObjects();
        else new (reinterpret_cast<void*>(kShadows)) gsys::ProjectionShadow;
        std::memcpy(libs.data(), mem, size);
        if (op == 2) {
            for (uint32_t o : {0x0, 0x308, 0x340, 0x368, 0x388, 0x3a8, 0x3c8, 0x3e8, 0x408, 0x428, 0x448, 0x468})
                for (int k = 0; k < 2; k++) after[(kShadows - base + o) / 4 + k] = libs[(kShadows - base + o) / 4 + k] = 0;
        }
        bool events = got.size() != want.size();
        for (size_t i = 0; !events && i < got.size(); i++)
            events = got[i].id != want[i].id || std::memcmp(got[i].v, want[i].v, sizeof got[i].v) || std::memcmp(got[i].text, want[i].text, 96);
        // (only the shadows' computed floats have a tolerance; every other word is exact)
        int r = events ? 2 : 0;
        for (size_t i = 0; i < libs.size() && r != 2; i++) {
            if (libs[i] == after[i]) continue;
            const uint64_t a = base + 4 * i, o = a >= kShadows && a < kShadows + 4 * 0x5d8 ? (a - kShadows) % 0x5d8 : 0;
            const bool computed = (o >= 0x2b8 && o < 0x304) || (o >= 0x548 && o < 0x5c4);
            r = computed && libs_compare::near(libs[i], after[i]) ? 1 : 2;
        }
        bad += r == 2, inexact += r == 1;
        if (r == 2 && shown++ < 6) {
            std::printf("case %u op %u:%s\n", c, op, events ? " calls" : "");
            for (size_t i = 0, k = 0; i < libs.size() && k < 8; i++)
                if (libs[i] != after[i]) k++, std::printf("  +%05zx libs %08x engine %08x\n", i * 4, libs[i], after[i]);
        }
    }
    libs_compare::summary(n, bad, inexact);
    return bad != 0;
}
