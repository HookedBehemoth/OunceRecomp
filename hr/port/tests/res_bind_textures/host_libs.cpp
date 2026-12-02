// agl::TexResMgr::BindResTextures (libs/src/agl/agl_DrawContext.cpp) against the engine's g3d_res_bind_textures
// (emu.py): the callees' calls in order with their arguments (logged in emu.py's format, the engine's results returned
// in call order), the whole input region afterwards (the views, the slots, the path buffer's terminator) and the
// result. The region is mapped at its guest address (0x100000), so the pointers in it are the same. Exact.
// Build and run: LIBS=1 hr/port/tests/run.sh res_bind_textures [seed]
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "agl/agl_TexResMgr.h"

using namespace agl;

static constexpr uintptr_t kObj = 0x100000, kSize = 0x4000;
static constexpr uintptr_t kMgr = kObj, kAlt = kObj + 0x500, kArg = kObj + 0x600;

static std::vector<uint8_t> g_res, g_log;
static size_t g_rp;
static bool g_bad;

static void take(void* p, size_t n) {
    if (g_rp + n > g_res.size()) { g_bad = true; std::memset(p, 0, n); return; }
    std::memcpy(p, g_res.data() + g_rp, n);
    g_rp += n;
}
static void put(const void* p, size_t n) { const uint8_t* b = (const uint8_t*)p; g_log.insert(g_log.end(), b, b + n); }
template <class T> static void put(T v) { put(&v, sizeof v); }
static void put_str(const char* s) {
    size_t n = 0;
    while (n < 0x200 && s[n]) n++;
    put<uint16_t>((uint16_t)n);
    put(s, n);
}

struct NameAccess : sead::BufferedSafeString {
    static void Repoint(sead::BufferedSafeString& name, char* pBuffer, s32 size) {
        name.*(&NameAccess::m_pStringTop) = pBuffer;
        name.*(&NameAccess::m_BufferSize) = size;
    }
};
struct HostMgr final : TexResMgr {
    bool IsNameResolverEnabled() const override {
        put<uint8_t>(1);
        uint32_t v; take(&v, 4); return v & 1;
    }
    void ResolveName(sead::BufferedSafeString& name, const char** file_name, const char** texture_name, const ResFileTex* file) override {
        put<uint8_t>(2); put<uint64_t>((uint64_t)(uintptr_t)file);
        put_str(*file_name); put_str(*texture_name); put<int32_t>(name.getBufferSize());
        uint8_t repoint; int32_t cap; uint16_t len;
        take(&repoint, 1); take(&cap, 4); take(&len, 2);
        if (repoint) NameAccess::Repoint(name, (char*)kAlt, cap);
        if (g_bad) return;
        take(name.getBuffer(), len);
        name.getBuffer()[len] = 0;
    }
    TexData* RequestTexture(const TexRequest& req, u32 flags) override {
        uint8_t kind = req.pPrefix == pPath ? 0 : (req.pPrefix[0] == 0 ? 1 : 2);
        put<uint8_t>(3); put<uint8_t>(kind); put<uint32_t>(flags); put_str(req.pName);
        put(&req.pListener, 9); put(&req.arg40, 16);
        uint64_t v; take(&v, 8); return (TexData*)(uintptr_t)v;
    }
    u32 BindMaterialAnimTexture(const ResMaterialAnim* anim, s32 index, const ResFileTex* file, TextureListener* arg28, u8 second, u64 arg40, u64 dummy) override {
        put<uint8_t>(7); put<uint64_t>((uint64_t)(uintptr_t)anim); put<uint32_t>((uint32_t)index);
        put<uint64_t>((uint64_t)(uintptr_t)file); put<uint64_t>((uint64_t)(uintptr_t)arg28); put<uint8_t>(second); put<uint64_t>(arg40); put<uint64_t>(dummy);
        uint32_t v; take(&v, 4); return v;
    }
    void Rollback(const BindTexturesArg& arg, s32 bound) override { put<uint8_t>(8); put(&arg, 0x38); put<uint32_t>((uint32_t)bound); }
};
s32 agl::ResAnimCurve::EvalInt(CurveCache& cache, f32 frame) const {
    put<uint8_t>(6); put<uint64_t>((uint64_t)(uintptr_t)this); put(cache.start); put<uint8_t>(cache.valid); put(frame);
    int32_t v; take(&v, 4); return v;
}

// the mutexes of the name locks
static agl::TexNameLocks* g_locks;
static void mutex(char k, nn::os::MutexType* m) {
    put(k);
    if (m == &g_locks->mutex) put("map", 3);
    else put_str(reinterpret_cast<agl::TexNameLock*>(m)->key.pName);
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
namespace nn::os {
void LockMutex(MutexType* m) { mutex(4, m); }
void UnlockMutex(MutexType* m) { mutex(5, m); }
void InitializeMutex(MutexType*, bool recursive, s32 level) { put('\12'), put((char)recursive), put((char)level); }
void FinalizeMutex(MutexType* m) { mutex(9, m); }
}  // namespace nn::os

static FILE* f;
static void rd(void* p, size_t sz) { if (sz && std::fread(p, sz, 1, f) != 1) std::exit(2); }

// (the bind asks RequestTexture, which the host overrides)
agl::TextureRequestResult agl::TexResMgr::Request(const TexRequest&, u32) { std::abort(); }
agl::TextureRequestResult agl::TextureRetryCall::Request(const TexRequest&) { std::abort(); }

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    if (mmap((void*)kObj, kSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) !=
        (void*)kObj) {
        std::puts("mmap failed");
        return 2;
    }
    uint32_t n = 0;
    rd(&n, 4);
    uint32_t differ = 0, rets[2] = {0, 0};
    std::vector<uint8_t> before(kSize), expect(kSize), elog;
    for (uint32_t c = 0; c < n; c++) {
        rd(before.data(), kSize);
        uint32_t nres, nlog;
        rd(&nres, 4); rd(&nlog, 4);
        g_res.resize(nres); rd(g_res.data(), nres);
        elog.resize(nlog); rd(elog.data(), nlog);
        expect = before;
        uint32_t nruns; rd(&nruns, 4);
        for (uint32_t r = 0; r < nruns; r++) {
            uint32_t off, len; rd(&off, 4); rd(&len, 4);
            if (off + len > kSize) return 2;
            rd(expect.data() + off, len);
        }
        uint32_t eret; rd(&eret, 4);
        std::memcpy((void*)kObj, before.data(), kSize);
        g_log.clear(); g_rp = 0; g_bad = false;
        HostMgr mgr;
        LockPools pools;
        pools.Init(mgr);
        std::memcpy(&mgr.pPath, (void*)(kMgr + 0x10), 8), std::memcpy(&mgr.pathCap, (void*)(kMgr + 0x18), 4);
        uint32_t ret = mgr.BindResTextures(*(const BindTexturesArg*)kArg);
        rets[ret & 1]++;
        bool d = ret != eret || g_log != elog || g_bad || g_rp != g_res.size() ||
                 std::memcmp((void*)kObj, expect.data(), kSize) != 0;
        if (d) {
            if (differ < 10)
                std::printf("case %u: ret %u/%u log %zu/%u%s res %zu/%u region %s\n", c, ret, eret, g_log.size(), nlog,
                            g_log == elog ? " same" : " differs", g_rp, nres,
                            std::memcmp((void*)kObj, expect.data(), kSize) ? "differs" : "same");
            differ++;
        }
    }
    std::printf("returns: %u bound, %u failed\n", rets[1], rets[0]);
    std::printf("%u cases, %u differ\n", n, differ);
    return differ ? 1 : 0;
}
