// agl::TexResMgr::Rollback (libs/src/agl/agl_TextureRollback.cpp) against the engine's f_806db9c0 (emu.py): the manager's calls in
// order with their names and keys. Exact.
// Build and run: LIBS=1 hr/port/tests/run.sh texture_rollback [seed]
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "agl/agl_TexResMgr.h"

namespace {
constexpr int kNames = 10;
FILE* f;
void rd(void* p, size_t n) { if (n && std::fread(p, n, 1, f) != 1) std::exit(2); }
template <class T> T get() { T v; rd(&v, sizeof v); return v; }
struct Name { uint16_t n; char s[254]; };
void name(Name& x) { x.n = get<uint16_t>(), rd(x.s, x.n), x.s[x.n] = 0; }
const agl::ResString* str(const Name& x) { return reinterpret_cast<const agl::ResString*>(&x); }
std::string g_log;
bool g_enabled;
void put(const void* p, size_t n) { g_log.append(static_cast<const char*>(p), n); }
void text(const char* s) { const uint16_t n = (uint16_t)std::strlen(s); put(&n, 2), put(s, n); }
struct Mgr final : agl::TexResMgr {
    bool IsNameResolverEnabled() const override { return g_enabled; }
    void ResolveName(sead::BufferedSafeString& out, const char** file, const char** tex, const agl::ResFileTex*) override {
        g_log += '\2', text(*file), text(*tex);
        const std::string s = "r" + std::string(*tex).substr(0, 100);
        std::memcpy(out.getBuffer(), s.c_str(), s.size() + 1);
    }
    void ReleaseTexture(const agl::TexNameKey& k, agl::TextureListener* arg28) override { g_log += '\6', put(&k.hash, 4), text(k.pName), put(&arg28, 8); }
};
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
    uint32_t bad = 0, calls = 0;
    for (uint32_t c = 0; c < n; c++) {
        Mgr mgr;
        LockPools pools;
        pools.Init(mgr);
        g_enabled = get<uint8_t>();
        mgr.useUnifyTable = get<uint8_t>();
        const bool hasTable = get<uint8_t>();
        agl::UnifyTexTable table;
        table.bucketCount = get<uint8_t>(), table.hashCount = get<uint8_t>();
        const int ne = get<uint8_t>(), nm = get<uint8_t>(), na = get<uint8_t>();
        Name names[kNames], anames[3], dflt, en[8], et[8];
        int viewOf[128], nameOf[128], p = 0;
        const nn::gfx::TextureView* views[128];
        const agl::ResString* namep[128];
        agl::ResModelTex models[3];
        agl::ResMaterialTex mats[3][3];
        agl::ResMaterialAnim anims[4];
        agl::ResPerMaterialAnim per[4][3];
        agl::ResPatternInfo pats[4][3][4];
        agl::ResPatternConstant consts[4][3][4];
        int animName[4];
        for (int m = 0; m < nm; m++) {
            models[m].pMaterials = mats[m], models[m].materialCount = get<uint8_t>();
            for (int i = 0; i < models[m].materialCount; i++) {
                mats[m][i].textureCount = get<uint8_t>(), mats[m][i].ppViews = views + p, mats[m][i].ppTextureNames = namep + p;
                for (int t = 0; t < mats[m][i].textureCount; t++) nameOf[p++] = get<uint8_t>();
            }
        }
        for (int a = 0; a < na; a++) {
            animName[a] = get<uint8_t>(), anims[a].textureCount = get<uint8_t>(), anims[a].perMaterialCount = get<uint8_t>(), anims[a].pPerMaterial = per[a];
            anims[a].ppViews = views + p, anims[a].ppTextureNames = namep + p;
            for (int t = 0; t < 4; t++) nameOf[p++] = get<uint8_t>();
            for (int k = 0; k < anims[a].perMaterialCount; k++) {
                per[a][k].patternCount = get<uint8_t>(), per[a][k].pPatternInfos = pats[a][k], per[a][k].pConstants = consts[a][k];
                for (int z = 0; z < per[a][k].patternCount; z++) {
                    pats[a][k][z].curveIndex = agl::ResPatternInfo::kConstant, pats[a][k][z].constantIndex = (u16)z;
                    consts[a][k][z].value = get<int32_t>();
                }
            }
        }
        (void)viewOf;
        agl::BindTexturesArg arg;
        agl::ResFileTex file;
        arg.animCount = get<uint8_t>(), arg.bindMaterials = get<uint8_t>(), arg.bindAnims = get<uint8_t>(), arg.listedOnly = get<uint8_t>(), arg.pListener = reinterpret_cast<agl::TextureListener*>(get<uint64_t>());
        const int bound = get<int32_t>();
        const char* listed[4];
        float frames[4] = {1, 1, 1, 1};
        uint8_t lst[4], has[kNames], bname[kNames];
        rd(lst, (size_t)arg.animCount), rd(has, kNames), rd(bname, kNames);
        for (auto& x : names) name(x);
        for (auto& x : anames) name(x);
        name(dflt);
        std::vector<agl::UnifyTexTable::Node> nodes(9);
        agl::UnifyTexTable::Node* buckets[8] = {};
        for (int i = 0; i < ne; i++) {
            name(en[i]), name(et[i]);
            auto& x = nodes[(size_t)i + 1];
            x.hash = get<uint32_t>(), x.pName = en[i].s, x.pTarget = et[i].s;
            nodes[(size_t)i].pNext = &x;
            const uint32_t b = x.hash & (table.hashCount - 1);
            if (b < table.bucketCount && !buckets[b]) buckets[b] = &nodes[(size_t)i];
        }
        table.ppBuckets = buckets;
        mgr.pUnifyTable = hasTable ? &table : nullptr;
        mgr.defaultTexture.hash = agl::CalcTextureNameHash(dflt.s), mgr.defaultTexture.pName = dflt.s;
        agl::BoundTexture textures[kNames];
        agl::BoundTextureView boundViews[kNames];
        for (int i = 0; i < kNames; i++) {
            textures[i].pName = str(names[bname[i]]);
            boundViews[i].pTexture = has[i] == 2 ? &textures[i] : nullptr;
        }
        for (int i = 0; i < p; i++) {
            namep[i] = str(names[nameOf[i]]);
            views[i] = has[nameOf[i]] ? reinterpret_cast<const nn::gfx::TextureView*>(&boundViews[nameOf[i]]) : nullptr;
        }
        for (int a = 0; a < na; a++) anims[a].pName = str(anames[animName[a]]);
        for (int i = 0; i < arg.animCount; i++) listed[i] = anames[lst[i]].s;
        file.pName = str(names[0]), file.pModels = models, file.modelCount = (u16)nm, file.pMaterialAnims = anims, file.materialAnimCount = (u16)na;
        arg.pFile = &file, arg.ppAnimNames = listed, arg.pAnimFrames = frames;
        g_log.clear();
        mgr.Rollback(arg, bound);
        std::string want(get<uint32_t>(), 0);
        rd(want.data(), want.size());
        if (want != g_log) {
            size_t i = 0;
            while (i < want.size() && i < g_log.size() && want[i] == g_log[i]) i++;
            std::printf("case %u differs at byte %zu of %zu / %zu\n", c, i, want.size(), g_log.size()), bad++;
        }
        calls += !want.empty();
    }
    std::printf("%u with calls\n%u cases, %u differ\n", calls, n, bad);
    return bad != 0;
}
