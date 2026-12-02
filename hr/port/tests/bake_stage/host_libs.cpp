// Compares gsys::BakeStream::ReleaseFiles (kind 0) and SetUpStage (kind 1, libs/src/gsys/gsys_BakeStage.cpp) with the
// engine's, in place. Every word is compared exactly; what is asked for is compared by its text.
// Coverage 804 / 839 (unreached: the one-time type set-up, null names, a full release queue's retry). Thirty-four planted
// bugs noticed.
// Limits: the frees, the probes' end and load, the config's load and cancel, the bake lights' request and the formatting
// are stand-ins; the engine's warning about a stage size that is no multiple of 125 is left out.
// Build and run: LIBS=1 hr/port/tests/run.sh bake_stage [seed]
#include "port/tests/arena.h"

#include <cstdlib>

#include "gsys/gsys_BakeStream.h"

using namespace arena;

enum Tag : uint32_t { T_FILTER = 1, T_SEED, T_HASH, T_LOCK, T_UNLOCK, T_FREE, T_DELETE, T_END, T_CANCEL, T_LOAD, T_SCENE, T_LIGHTS };

namespace {
uint64_t global(int i) { return at<uint64_t>(kData + 8 + 8 * i); }
/// A text's words from `first` on in the next call
void text(const uint64_t* e, int first, const char* p) {
    uint64_t w[9] = {};
    std::memcpy(w, p, strnlen(p, sizeof(w)));
    for (int i = 0; i < 9; i++)
        if (e[first + i] != w[i]) fail("a text");
}
struct State final : gsys::ProbeStreamState {
    ~State() override { next(T_DELETE, {u(this)}); }
    static void operator delete(void*) {}
};
}  // namespace

void operator delete(void* p) noexcept {
    if (in(u(p))) next(T_FREE, {u(p)});
    else std::free(p);
}
void operator delete(void* p, std::size_t) noexcept { operator delete(p); }

namespace agl::utl {
const void* CastParameterObject(const void* pObject, const ParameterTypeId&) { return at<const void*>(u(pObject) + 8); }
}  // namespace agl::utl
namespace nn::os {
void LockMutex(MutexType* p) { next(T_LOCK, {u(p)}); }
void UnlockMutex(MutexType* p) { next(T_UNLOCK, {u(p)}); }
}  // namespace nn::os
namespace gsys {
bool ResourceReleaseFilter::Accepts(const GameBancParamResource* p) const { return next(T_FILTER, {u(this), u(p)})[2] & 1; }
u64 GameBancParam::GetNameHashSeed() const { return next(T_SEED, {u(this)})[1]; }
u64 CalcMurmurHash64A(const char* p, u64 seed) { return next(T_HASH, {u(p), seed})[2]; }
void ProbeStreamState::Update() {}
bool ProbeScene::Finalize() { return next(T_END, {u(this)})[1] & 1; }
void BakeConfigHandle::Cancel() { next(T_CANCEL, {u(this)}); }
void BakeConfigHandle::Load(const BakeConfigRequest& r) {
    const uint64_t* e = next(T_LOAD, {u(this), static_cast<uint64_t>(r.unk00 | r.unk01 << 8)});
    text(e, 2, r.pPath), text(e, 11, r.pType);
}
void ProbeManager::LoadScene(const ProbeSceneRequest& r) {
    const uint64_t* e = next(T_SCENE, {u(this)});
    text(e, 1, r.pFolder);
    uint32_t w[11];
    std::memcpy(w, &r.levelCount, sizeof(w));
    for (int i = 0; i < 11; i++)
        if (e[10 + i] != w[i]) fail("the scene's sizes");
    if (e[21] != static_cast<uint64_t>(r.unk34 | r.unk35 << 8) || e[22] != r.unk38) fail("the scene's flags");
}
void BakeLightResourceManager::Request(const sead::BufferedSafeString& path) { text(next(T_LIGHTS, {u(this)}), 1, path.cstr()); }
}  // namespace gsys

int main(int argc, char** argv) {
    g_exact = true;
    return run(argc, argv, [](const Case& k) {
        static const State state;
        put_vtable(global(4), &state);
        gsys::BakeStreamGlobals globals;
        globals.pReleaseQueue = reinterpret_cast<gsys::ResourceReleaseQueue*>(global(0));
        globals.pProbes = reinterpret_cast<gsys::ProbeManager*>(global(1));
        globals.pBakeManager = reinterpret_cast<const gsys::BakeManager*>(global(2));
        globals.pPlayer = reinterpret_cast<const gsys::EnvPlayer*>(global(3));
        auto& stream = at<gsys::BakeStream>(k.a[0]);
        if (k.kind == 1) return stream.SetUpStage(globals);
        if (stream.ReleaseFiles(globals) != static_cast<bool>(k.result & 1)) fail("the result");
    });
}
