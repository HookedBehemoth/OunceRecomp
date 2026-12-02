// agl::TextureRetry::Request (libs/src/agl/agl_TextureRetry.cpp) against texres_request_retry_dummy (emu.py): the calls in
// order, the result and the owner's flags. Exact.
// Build and run: LIBS=1 hr/port/tests/run.sh texture_retry [seed]
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "agl/agl_TextureRetry.h"
#include "nn/os/os_Tick.h"

namespace {
FILE* f;
void rd(void* p, size_t n) { if (n && std::fread(p, n, 1, f) != 1) std::exit(2); }
template <class T> T get() { T v; rd(&v, sizeof v); return v; }
std::string str() { std::string s(get<uint16_t>(), 0); rd(s.data(), s.size()); return s; }
std::string g_log;
void put(const void* p, size_t n) { g_log.append(static_cast<const char*>(p), n); }
void text(const char* s) { const uint16_t n = (uint16_t)std::strlen(s); put(&n, 2), put(s, n); }
bool g_held;
struct Answer { uint16_t tex; uint32_t status; } g_answers[5];
int g_next;
agl::TextureDataMgr* g_mgr;
agl::TexData g_tex, g_alias;
}  // namespace

namespace nn::os {
bool IsWriteLockHeldByCurrentThread(const ReaderWriterLockType*) { return g_log += '\4', g_held; }
void AcquireReadLock(ReaderWriterLockType*) { g_log += '\5'; }
void ReleaseReadLock(ReaderWriterLockType*) { g_log += '\6'; }
void InitializeMutex(MutexType*, bool, s32) {}
void FinalizeMutex(MutexType*) {}
void LockMutex(MutexType*) { g_log += '\7'; }
void UnlockMutex(MutexType*) { g_log += '\10'; }
s64 GetSystemTickFrequency() { return 19200001; }
s64 ConvertToTimeSpan(Tick t) { s64 v; static_assert(sizeof v == sizeof t); std::memcpy(&v, &t, 8); return g_log += '\11', put(&v, 8), v; }
void SleepThread(s64 t) { g_log += '\12', put(&t, 8); }
}  // namespace nn::os

namespace agl {
TextureDataMgr& GetTextureDataMgr() { return *g_mgr; }
TextureRequestResult RequestTextureResource(TexResMgr&, const TexRequest& r, u32 fl) {
    if (fl || g_next > 4) std::abort();
    g_log += '\1', text(r.pPrefix), text(r.pName), put(&r.arg28, 8), put(&r.second, 1), put(&r.arg40, 16);
    const Answer a = g_answers[g_next++];
    return {a.tex ? &g_tex : nullptr, a.status};
}
TexData* MakeTextureAlias(TextureDataMgr&, const TexNameKey& a, const TexNameKey& t) {
    g_log += '\2', put(&a.hash, 4), text(a.pName), put(&t.hash, 4), text(t.pName);
    return &g_alias;
}
void NoteRequestedPath(const sead::SafeString& p) { g_log += '\3', text(p.cstr()); }
}  // namespace agl

int main(int argc, char** argv) {
    if (argc < 2 || !(f = std::fopen(argv[1], "rb"))) return 2;
    const uint32_t n = get<uint32_t>();
    uint32_t bad = 0, kinds[4] = {};
    for (uint32_t c = 0; c < n; c++) {
        const int nn_ = get<uint8_t>(), root = get<uint8_t>();
        agl::TexRequest req;
        req.pPrefix = "pre";
        req.second = get<uint8_t>(), req.arg28 = get<uint64_t>(), req.arg40 = get<uint64_t>(), req.dummyOwner = get<uint64_t>();
        agl::TextureRetry own;
        own.flags = get<uint32_t>();
        g_held = get<uint8_t>();
        const std::string name = str();
        req.pName = name.c_str();
        std::vector<decltype(agl::TextureDataMgr::textures)::Node> nodes((size_t)nn_);
        std::vector<agl::LoadedTexture> loaded((size_t)nn_);
        std::vector<std::string> names((size_t)nn_);
        const auto link = [&](uint8_t i) { return i == 255 ? nullptr : &nodes[i]; };
        for (int i = 0; i < nn_; i++) {
            auto& x = nodes[(size_t)i];
            x.key.hash = get<uint32_t>();
            if (get<uint8_t>()) x.value = &loaded[(size_t)i];
            x.pLess = link(get<uint8_t>()), x.pGreater = link(get<uint8_t>());
            names[(size_t)i] = str(), x.key.pName = names[(size_t)i].c_str();
        }
        agl::TextureDataMgr mgr;
        mgr.textures.pRoot = link((uint8_t)root);
        agl::LoadQueue queue;
        agl::LoadQueueBlock blocks[32];
        const int nb = get<uint8_t>(), closed = get<uint8_t>();
        int at = 0;
        for (int i = 0; i < nb; i++) { blocks[at].state = get<uint32_t>(), blocks[at].size = get<int32_t>(); at += blocks[at].size; }
        queue.pFirst = blocks, queue.pEnd = closed ? nullptr : blocks + at, mgr.pLoadQueue = &queue;
        for (auto& a : g_answers) a.tex = get<uint16_t>(), a.status = get<uint32_t>();
        g_mgr = &mgr, g_next = 0, g_log.clear();
        alignas(agl::TexResMgr) static char texMgr[sizeof(agl::TexResMgr)];
        own.pTexResMgr = reinterpret_cast<agl::TexResMgr*>(texMgr);
        const uint32_t wantTex = get<uint32_t>(), wantStatus = get<uint32_t>(), wantFlags = get<uint32_t>();
        std::string want(get<uint32_t>(), 0);
        rd(want.data(), want.size());
        const agl::TextureRequestResult r = own.Request(req);
        uint32_t tex = r.pTexture == nullptr ? 0 : r.pTexture == &g_tex ? 0x555 : r.pTexture == &g_alias ? 0x777 : 1;
        for (int i = 0; i < nn_; i++) if (r.pTexture == &loaded[(size_t)i].texture) tex = 0x1000u + (uint32_t)i;
        kinds[tex == 0 ? 0 : tex == 0x555 ? 1 : tex == 0x777 ? 2 : 3]++;
        if (tex != wantTex || r.status != wantStatus || own.flags != wantFlags || want != g_log)
            std::printf("case %u: %x/%x status %u/%u flags %u/%u log %d\n", c, wantTex, tex, wantStatus, r.status, wantFlags, own.flags.load(), want == g_log), bad++;
    }
    std::printf("none %u loaded %u alias %u found %u\n%u cases, %u differ\n", kinds[0], kinds[1], kinds[2], kinds[3], n, bad);
    return bad != 0;
}
