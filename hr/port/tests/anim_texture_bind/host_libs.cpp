// agl::TexResMgr::BindMaterialAnimTexture (libs/src/agl/agl_DrawContext.cpp) against the engine's f_83ad1c90 (emu.py): the
// manager's calls in order, the result, the animation's view and slot tables. Exact.
// Build and run: LIBS=1 hr/port/tests/run.sh anim_texture_bind [seed]
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "agl/agl_TexResMgr.h"

namespace {
FILE* f;
void rd(void* p, size_t n) { if (n && std::fread(p, n, 1, f) != 1) std::exit(2); }
template <class T> T get() { T v; rd(&v, sizeof v); return v; }
std::string g_log, g_resolved;
bool g_enabled, g_has;
int g_requests;
agl::TexData g_data;
void put(const void* p, size_t n) { g_log.append(static_cast<const char*>(p), n); }
void text(const char* s) { const uint16_t n = (uint16_t)std::strlen(s); put(&n, 2), put(s, n); }
struct Mgr final : agl::TexResMgr {
    bool IsNameResolverEnabled() const override { return g_enabled; }
    void ResolveName(sead::BufferedSafeString& name, const char** file, const char** tex, const agl::ResFileTex*) override {
        g_log += '\2', text(*file), text(*tex);
        std::memcpy(name.getBuffer(), g_resolved.c_str(), g_resolved.size() + 1);
    }
    agl::TexData* RequestTexture(const agl::TexRequest& r, u32) override {
        g_log += '\3', g_log += r.pPrefix == pPath ? '\0' : '\1', text(r.pName), put(&r.pListener, 9), put(&r.arg40, 16);
        return g_has || ++g_requests > 1 ? &g_data : nullptr;
    }
};
struct Name { uint16_t n; char s[200]; };
void name(Name& x) { x.n = get<uint16_t>(), rd(x.s, x.n), x.s[x.n] = 0; }
// the mutexes of the name locks
agl::TexNameLocks* g_locks;
void mutex(char k, nn::os::MutexType* m) {
    g_log += k;
    if (m == &g_locks->mutex) g_log += "map";
    else text(reinterpret_cast<agl::TexNameLock*>(m)->key.pName);
}
struct LockPools {
    decltype(agl::TexNameLocks::locks)::Node nodes[4];
    agl::TexLockName names[4];
    void Init(agl::TexResMgr& mgr) {
        g_locks = &mgr.nameLocks;
        g_locks->locks.freeNodes.setWork(nodes, sizeof nodes[0], 4), g_locks->locks.capacity = 4;
        g_locks->names.init(NN_OFFSETOF(agl::TexLockName, link));
        g_locks->names.freeObjects.setWork(names, sizeof names[0], 4), g_locks->names.capacity = 4;
    }
};
}  // namespace

namespace nn::os {
void LockMutex(MutexType* m) { mutex(4, m); }
void UnlockMutex(MutexType* m) { mutex(5, m); }
void InitializeMutex(MutexType*, bool recursive, s32 level) { g_log += '\7', g_log += (char)recursive, g_log += (char)level; }
void FinalizeMutex(MutexType* m) { mutex(8, m); }
}  // namespace nn::os

// (the bind asks RequestTexture, which the host overrides)
agl::TextureRequestResult agl::TexResMgr::Request(const TexRequest&, u32) { std::abort(); }
agl::TextureRequestResult agl::TextureRetryCall::Request(const TexRequest&) { std::abort(); }

int main(int argc, char** argv) {
    if (argc < 2 || !(f = std::fopen(argv[1], "rb"))) return 2;
    const uint32_t n = get<uint32_t>();
    uint32_t bad = 0;
    for (uint32_t c = 0; c < n; c++) {
        g_enabled = get<uint8_t>(), g_has = get<uint8_t>();
        const int idx = get<uint8_t>();
        const uint64_t a28 = get<uint64_t>();
        const uint8_t sec = get<uint8_t>();
        const uint64_t a40 = get<uint64_t>(), own = get<uint64_t>();
        uint64_t td[2];
        rd(td, 16), std::memcpy((char*)&g_data + 0x88, td, 16);
        Name tex, file, res;
        name(tex), name(file), name(res);
        g_resolved = res.s;
        char path[0x40];
        std::memset(path, 0xff, sizeof path);
        Mgr mgr;
        LockPools pools;
        pools.Init(mgr);
        mgr.pPath = path, mgr.pathCap = 0x40;
        agl::ResFileTex resFile;
        resFile.pName = reinterpret_cast<const agl::ResString*>(&file);
        const agl::ResString* names[4] = {};
        names[idx] = reinterpret_cast<const agl::ResString*>(&tex);
        uint64_t views[4] = {1, 1, 1, 1}, slots[4] = {2, 2, 2, 2};
        agl::ResMaterialAnim anim;
        anim.ppTextureNames = names;
        anim.ppViews = reinterpret_cast<const nn::gfx::TextureView**>(views), anim.pSlots = reinterpret_cast<nn::gfx::DescriptorSlot*>(slots);
        g_log.clear(), g_requests = 0;
        const u32 r = mgr.BindMaterialAnimTexture(&anim, idx, &resFile, reinterpret_cast<agl::TextureListener*>(a28), sec, a40, own);
        const bool okR = r == get<uint8_t>(), okP = (uint8_t)path[0x3f] == get<uint8_t>();
        std::string want(get<uint32_t>(), 0);
        rd(want.data(), want.size());
        uint64_t wv[4], ws[4];
        rd(wv, 32), rd(ws, 32);
        const bool ok = okR && okP && want == g_log && !std::memcmp(wv, views, 32) && !std::memcmp(ws, slots, 32);
        if (!ok) std::printf("case %u differs: result %d path %d log %d (%zu / %zu)\n", c, okR, okP, want == g_log, want.size(), g_log.size());
        bad += !ok;
    }
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
