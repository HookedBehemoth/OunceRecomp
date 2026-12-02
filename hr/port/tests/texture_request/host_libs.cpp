// agl::TexResMgr::Request, agl::TextureRetry::Request, agl::TextureDataMgr::MakeAlias and Take (libs/src/agl/
// agl_TextureRequest.cpp, agl_TextureRetry.cpp, agl_TextureData.cpp) against texres_request, texres_request_retry_dummy,
// texdata_make_alias and f_809ef1e0 (emu.py): the calls in order, the result, the owner's flags, and every texture
// afterwards (references, memory, cache and share links, listeners). Exact. The load's options are checked in emu.py: they
// are constant. 32 of 32 planted bugs fail. Not tested: a retry call that is bound to another function or a virtual one; an alias of itself.
// Build and run: LIBS=1 hr/port/tests/run.sh texture_request [seed]
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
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
template <class T> void put(T v) { put(&v, sizeof v); }
void text(const char* s) { const uint16_t n = (uint16_t)std::strlen(s); put(n), put(s, n); }
void key(const agl::TexNameKey& k) { put(k.hash), text(k.pName); }

agl::TextureDataMgr g_mgr;
agl::TextureData g_data[8];
agl::TextureListener g_listeners[61];
bool g_held, g_locked, g_alloc, g_set;
int g_sleep, g_swap, g_created, g_load, g_reg, g_retryTex;
uint32_t g_retryStatus;
struct Load { uint8_t file, cast, description; uint32_t error; } g_loads[5];
struct Reg { int8_t tex; uint32_t status; } g_regs[5];
agl::TexRequest g_req;
agl::TexResMgr* g_tmgr;

void data(const agl::TextureData* p) { g_log += (char)(p - g_data); }
void tex(const agl::TexData* p) {
    if (p == nullptr) { g_log += '\xff'; return; }
    for (auto& d : g_data) if (p == &d.texture) { data(&d); return; }
    g_log += '\xee';
}
void listener(const agl::TextureListener* p) { g_log += p ? (char)(p - g_listeners) : '\xff'; }
agl::TexData* at(int i) { return i < 0 ? nullptr : &g_data[i].texture; }

struct User final : agl::TextureUser {
    void OnTextureChanged(agl::TexData& t, void* pArg) override;
} g_users[4];
void User::OnTextureChanged(agl::TexData& t, void* pArg) { g_log += '\10', g_log += (char)(this - g_users), tex(&t), put((uint64_t)pArg); }

struct OtherCall final : agl::TextureRetryCall {
    agl::TextureRequestResult Request(const agl::TexRequest& r) override {
        g_log += '\1', g_log += (char)(&g_tmgr->GetRetryCall() == this), g_log += (char)(&r == &g_req);
        return {at(g_retryTex), g_retryStatus};
    }
    bool IsSet() const override { return g_set; }
};

char link(const sead::ListNode* p, const sead::ListNode* pHead, size_t offset) {
    if (p == nullptr) return '\xff';
    if (p == pHead) return '\xfe';
    return (char)((reinterpret_cast<const char*>(p) - offset - reinterpret_cast<const char*>(g_data)) / (long)sizeof g_data[0]);
}
std::string state() {
    g_log.clear();
    const sead::ListNode* pHead = &g_mgr.cache.head;
    constexpr size_t cacheAt = NN_OFFSETOF(agl::TextureData, cacheLink), shareAt = NN_OFFSETOF(agl::TextureData, shareLink);
    g_log += link(pHead->prev, pHead, cacheAt), g_log += link(pHead->next, pHead, cacheAt), put(g_mgr.cache.count);
    for (auto& d : g_data) {
        put(d.references), put(d.flags.load()), put(d.unk04.load()), put(d.memory);
        g_log += link(d.cacheLink.prev, pHead, cacheAt), g_log += link(d.cacheLink.next, pHead, cacheAt);
        g_log += link(d.shareLink.prev, nullptr, shareAt), g_log += link(d.shareLink.next, nullptr, shareAt);
        put(d.listeners.count);
        for (auto* l : d.listeners) listener(l);
        g_log += '\xff';
    }
    return g_log;
}
}  // namespace

namespace nn::os {
char number(const MutexType* m) { return m == &g_mgr.mutex; }
bool IsWriteLockHeldByCurrentThread(const ReaderWriterLockType*) { return g_log += '\16', g_held; }
void AcquireReadLock(ReaderWriterLockType*) { g_log += '\17'; }
void ReleaseReadLock(ReaderWriterLockType*) { g_log += '\20'; }
void LockMutex(MutexType* m) { g_log += '\21', g_log += number(m); }
void UnlockMutex(MutexType* m) { g_log += '\22', g_log += number(m); }
bool IsMutexLockedByCurrentThread(const MutexType* m) { return g_log += '\23', g_log += number(m), g_locked; }
void InitializeMutex(MutexType*, bool, s32) { std::abort(); }
void FinalizeMutex(MutexType*) { std::abort(); }
s64 GetSystemTickFrequency() { return 19200001; }
s64 ConvertToTimeSpan(Tick t) { return g_log += '\24', put((int64_t)t), t; }
void SleepThread(s64 t) {
    g_log += '\15', put((int64_t)t);
    if (--g_sleep <= 0) for (auto& d : g_data) d.flags |= 8;
}
}  // namespace nn::os

namespace agl {
TextureDataMgr& GetTextureDataMgr() { return g_mgr; }
TextureData* AllocateTextureData(TextureDataMgr&, u64 size) { return g_log += '\2', put((uint64_t)size), g_alloc ? &g_data[7] : nullptr; }
s32 CreateTexture(TextureDataMgr&, TextureData*& pData, const TexData& description, const void* pTexels, const TexNameKey& k, TextureListener* pListener) {
    if (pTexels) std::abort();
    g_log += '\3', data(pData), tex(&description), key(k), listener(pListener), put(pData->unk04.load()), put(pData->memory);
    if (g_swap >= 0) pData = &g_data[g_swap];
    return g_created;
}
void DestroyTexture(TextureData& d, bool unk) {
    g_log += '\4', data(&d), g_log += (char)unk;
    d.shareLink.unlink(), d.memory.pAddress = nullptr;
}
void DropTextureReplace(TextureDataMgr&, TextureData& d) { g_log += '\5', data(&d); }
void FreeTextureMemoryLater(TextureDataMgr&, TextureData& d) { g_log += '\6', data(&d); }
void MarkTextureMemoryEvictable(TextureMemory& m, bool evictable) {
    g_log += '\7';
    for (auto& d : g_data) if (&d.memory == &m) data(&d);
    g_log += (char)evictable;
}
void NoteRequestedPath(const sead::SafeString& p) { g_log += '\11', text(p.cstr()); }
const TexData* LoadTextureFile(TextureFileHandle&, const sead::SafeString& path, u8 second, s32& error) {
    if (error != -1) std::abort();
    g_log += '\12', text(path.cstr()), put(second);
    const Load l = g_loads[g_load++];
    error = (s32)l.error;
    return l.file && l.cast ? reinterpret_cast<const TexData*>((uintptr_t)l.description) : nullptr;
}
TextureRequestResult RegisterTextureFile(const TextureFileRequest& r, const TexData* pDescription, s32 error) {
    if (r.pMgr != g_tmgr) std::abort();
    g_log += '\13', key(*r.pFileKey), key(*r.pNameKey), text(r.pRequest->pName), put(r.pRequest->second), put(r.pRequest->arg40);
    listener(r.pRequest->pListener);
    g_log += pDescription ? (char)(uintptr_t)pDescription : '\xff', put(error);
    const Reg x = g_regs[g_reg++];
    return {at(x.tex), x.status};
}
void ReleaseTextureFile(TextureFileHandle&) { g_log += '\14'; }
}  // namespace agl

int main(int argc, char** argv) {
    if (argc < 2 || !(f = std::fopen(argv[1], "rb"))) return 2;
    const uint32_t n = get<uint32_t>();
    uint32_t bad = 0, kinds[4] = {}, found[4] = {};
    alignas(agl::TexResMgr) static char memory[sizeof(agl::TexResMgr)];
    for (uint32_t c = 0; c < n; c++) {
        new (&g_mgr) agl::TextureDataMgr;
        g_mgr.cache.init(NN_OFFSETOF(agl::TextureData, cacheLink));
        const int nt = get<uint8_t>(), root = get<uint8_t>();
        std::vector<decltype(g_mgr.textures)::Node> nodes((size_t)nt);
        std::vector<std::string> names((size_t)nt);
        const auto node = [&](uint8_t i) { return i == 255 ? nullptr : &nodes[i]; };
        for (int i = 0; i < nt; i++) {
            auto& x = nodes[(size_t)i];
            x.key.hash = get<uint32_t>();
            if (get<uint8_t>()) x.value = &g_data[i];
            x.pLess = node(get<uint8_t>()), x.pGreater = node(get<uint8_t>());
            names[(size_t)i] = str(), x.key.pName = names[(size_t)i].c_str();
        }
        g_mgr.textures.pRoot = node((uint8_t)root);
        const u8* mips[8];
        for (int i = 0; i < 8; i++) {
            auto& d = *new (&g_data[i]) agl::TextureData;
            d.references = get<uint16_t>(), d.flags = get<uint8_t>(), rd(&d.memory, sizeof d.memory), d.unk04 = get<int32_t>();
            mips[i] = reinterpret_cast<const u8*>(get<uint64_t>()), d.texture.ppMips = &mips[i];
            d.listeners.init(0);
            for (int k = get<uint8_t>(); k > 0; k--) {
                auto& l = g_listeners[get<uint8_t>()];
                l = {}, l.pUser = &g_users[get<uint8_t>()], l.pArg = reinterpret_cast<void*>(get<uint64_t>());
                d.listeners.pushBack(&l);
            }
        }
        for (int k = get<uint8_t>(); k > 0; k--) g_mgr.cache.pushBack(&g_data[get<uint8_t>()]);
        for (int k = get<uint8_t>(); k > 0; k--) {
            agl::TextureData* pLast = nullptr;
            for (int m = get<uint8_t>(); m > 0; m--) {
                auto& d = g_data[get<uint8_t>()];
                if (pLast) pLast->shareLink.next = &d.shareLink, d.shareLink.prev = &pLast->shareLink;
                pLast = &d;
            }
        }
        g_tmgr = new (memory) agl::TexResMgr;
        agl::UnifyTexTable table;
        g_tmgr->useUnifyTable = get<uint8_t>();
        const bool hasTable = get<uint8_t>();
        table.bucketCount = get<uint8_t>(), table.hashCount = get<uint8_t>();
        const int ne = get<uint8_t>();
        std::vector<agl::UnifyTexTable::Node> entries(8);
        std::vector<std::string> en(8), et(8);
        agl::UnifyTexTable::Node* buckets[8] = {};
        for (int i = 0; i < ne; i++) {
            en[(size_t)i] = str(), et[(size_t)i] = str();
            auto& x = entries[(size_t)i + 1];
            x.hash = get<uint32_t>(), x.pName = en[(size_t)i].c_str(), x.pTarget = et[(size_t)i].c_str();
            entries[(size_t)i].pNext = &x;
            const uint32_t b = x.hash & (table.hashCount - 1);
            if (b < table.bucketCount && !buckets[b]) buckets[b] = &entries[(size_t)i];
        }
        table.ppBuckets = buckets;
        g_tmgr->pUnifyTable = hasTable ? &table : nullptr;
        const int dflt = get<int8_t>();
        agl::TexData dfltTexture;
        const u8* dfltMips = reinterpret_cast<const u8*>((uintptr_t)dflt);
        dfltTexture.ppMips = &dfltMips;
        g_tmgr->pDefaultTexture = dflt < 0 ? nullptr : &dfltTexture;
        (void)get<uint8_t>();
        char path[0x30];
        std::memset(path, 0xff, sizeof path);
        const std::string p = str();
        std::memcpy(path, p.c_str(), p.size() + 1);
        g_tmgr->pPath = path, g_tmgr->pathCap = 0x10;
        const bool other = get<uint8_t>();
        agl::TextureRetry own;
        own.pTexResMgr = g_tmgr;
        if (other) new (g_tmgr->retryCall) OtherCall;
        else new (g_tmgr->retryCall) agl::TextureRetryCall;
        g_tmgr->GetRetryCall().pOwner = &own;
        g_set = get<uint8_t>(), g_retryTex = get<uint8_t>(), g_retryStatus = get<uint32_t>();
        static agl::TextureHeap heap;
        agl::TextureHeapBlock blocks[32];
        const int nb = get<uint8_t>(), closed = get<uint8_t>();
        int block = 0;
        for (int i = 0; i < nb; i++) { blocks[block].state = get<uint32_t>(), blocks[block].size = get<int32_t>(); block += blocks[block].size; }
        heap.pFirst = blocks, heap.pEnd = closed ? nullptr : blocks + block, g_mgr.pHeap = &heap;
        g_held = get<uint8_t>(), g_locked = get<uint8_t>(), g_sleep = get<uint8_t>(), g_alloc = get<uint8_t>(), g_swap = get<int8_t>(), g_created = get<int32_t>();
        for (auto& l : g_loads) l.file = get<uint8_t>(), l.cast = get<uint8_t>(), l.description = get<uint8_t>(), l.error = get<uint32_t>();
        for (auto& r : g_regs) r.tex = get<int8_t>(), r.status = get<uint32_t>();
        g_load = g_reg = 0;
        const int kind = get<uint8_t>();
        g_req = {};
        g_req.second = get<uint8_t>(), g_req.arg40 = get<uint64_t>(), g_req.dummyOwner = get<uint64_t>(), own.flags = get<uint32_t>();
        const uint32_t flags = get<uint8_t>();
        agl::TextureListener* pListener = get<uint8_t>() ? &g_listeners[60] : nullptr;
        g_listeners[60] = {};
        const bool wantsResult = get<uint8_t>();
        const std::string name = str(), prefix = str();
        g_req.pName = name.c_str(), g_req.pPrefix = prefix.c_str(), g_req.pListener = pListener;
        agl::TexNameKey keys[2];
        std::string texts[2];
        for (int i = 0; i < 2; i++) keys[i].hash = get<uint32_t>(), texts[i] = str(), keys[i].pName = texts[i].c_str();
        const uint8_t wantTex = get<uint8_t>();
        const uint32_t wantStatus = get<uint32_t>(), wantFlags = get<uint32_t>(), wantPath = get<uint32_t>();
        const std::string wantLog = [] { std::string s(get<uint32_t>(), 0); rd(s.data(), s.size()); return s; }();
        const std::string wantState = [] { std::string s(get<uint32_t>(), 0); rd(s.data(), s.size()); return s; }();
        g_log.clear();
        agl::TextureRequestResult r;
        r.status = 0x7777;
        s32 result = 0x7777;
        if (kind == 0) r = g_tmgr->Request(g_req, flags);
        else if (kind == 1) r = own.Request(g_req);
        else if (kind == 2) r.pTexture = g_mgr.MakeAlias(keys[0], keys[1], pListener, wantsResult ? &result : nullptr), r.status = (uint32_t)result;
        else if (agl::TextureData* pData = g_mgr.Take(keys[0], pListener)) r.pTexture = &pData->texture;
        const std::string log = g_log;
        g_log.clear(), tex(r.pTexture);
        const uint8_t gotTex = (uint8_t)g_log[0];
        const std::string got = state();
        kinds[kind]++, found[kind] += r.pTexture != nullptr;
        if (gotTex != wantTex || r.status != wantStatus || own.flags != wantFlags || (uint8_t)path[0xf] != wantPath || log != wantLog || got != wantState)
            std::printf("case %u kind %d: texture %d/%d status %x/%x flags %u/%u path %d log %d state %d\n", c, kind, gotTex, wantTex, r.status, wantStatus,
                        own.flags.load(), wantFlags, (uint8_t)path[0xf] == wantPath, log == wantLog, got == wantState), bad++;
    }
    std::printf("requests %u (%u), retries %u (%u), aliases %u (%u), takes %u (%u); with a texture in brackets\n%u cases, %u differ\n", kinds[0], found[0], kinds[1],
                found[1], kinds[2], found[2], kinds[3], found[3], n, bad);
    return bad != 0;
}
