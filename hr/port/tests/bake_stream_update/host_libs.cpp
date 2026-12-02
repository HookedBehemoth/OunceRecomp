// Compares gsys::BakeStream::Update (libs/src/gsys/gsys_BakeStream.cpp) with the engine's bake_scene_stream_update from
// emu.py, in place: the manager, its slots, the resources, the probes' objects and the order of the calls. A file request
// is compared by its path.
// Every word is compared exactly. Coverage 1761 / 1962 (unreached: the one-time type set-up, null names, the name's
// length limit, the last reference of the polled config). Thirty-six planted bugs noticed.
// Limits: the file request, the new stage's set-up, the dropping of the files, the probes' functions and the formatting
// are stand-ins; a resource without an object is never released for good (the engine would read address 0).
// Build and run: LIBS=1 hr/port/tests/run.sh bake_stream_update [seed]
#include "port/tests/arena.h"

#include "gsys/gsys_BakeStream.h"

using namespace arena;

enum Tag : uint32_t {
    T_REQUEST = 1, T_FILTER, T_SEED, T_HASH, T_LOCK, T_UNLOCK, T_FOCUS, T_DROP, T_SETUP, T_LEVEL, T_INIT, T_ALLOC, T_UPDATE, T_LOAD
};

namespace {
uint64_t global(int i) { return at<uint64_t>(kData + 8 + 8 * i); }
/// A new probe state's function table is the host's
bool skip(const Case&, uint32_t off) { return (off & ~7u) == global(5) - kData; }
}  // namespace

namespace agl::utl {
const void* CastParameterObject(const void* pObject, const ParameterTypeId&) { return at<const void*>(u(pObject) + 8); }
}  // namespace agl::utl
namespace nn::os {
void LockMutex(MutexType* p) { next(T_LOCK, {u(p)}); }
void UnlockMutex(MutexType* p) { next(T_UNLOCK, {u(p)}); }
}  // namespace nn::os
void* operator new(std::size_t size, sead::Heap* pHeap, s32 alignment) {
    next(T_ALLOC, {u(pHeap), size, static_cast<uint64_t>(alignment)});
    return reinterpret_cast<void*>(global(5));
}
namespace gsys {
bool ResourceReleaseFilter::Accepts(const GameBancParamResource* p) const { return next(T_FILTER, {u(this), u(p)})[2] & 1; }
u64 GameBancParam::GetNameHashSeed() const { return next(T_SEED, {u(this)})[1]; }
u64 CalcMurmurHash64A(const char* p, u64 seed) { return next(T_HASH, {u(p), seed})[2]; }
bool BakeFileRequest::Request(const sead::BufferedSafeString& path) {
    char name[72] = {};
    std::strncpy(name, path.cstr(), sizeof(name) - 1);
    uint64_t w[9];
    std::memcpy(w, name, sizeof(w));
    return next(T_REQUEST, {u(this), w[0], w[1], w[2], w[3], w[4], w[5], w[6], w[7], w[8]})[10] & 1;
}
void PushResourceLoad(void* p) { next(T_LOAD, {u(p)}); }
bool BakeStream::ReleaseFiles(const BakeStreamGlobals&) { return next(T_DROP, {u(this)})[1] & 1; }
void BakeStream::SetUpStage(const BakeStreamGlobals&) { next(T_SETUP, {u(this)}); }
void ProbeStreamState::Update() { next(T_UPDATE, {u(this)}); }
void ProbeStreamState::Initialize(const ProbeGrid& grid, sead::Heap* pHeap) { next(T_INIT, {u(this), u(&grid), u(pHeap)}); }
void ProbeStreamLevel::Update(const ProbeStreamState& state, ProbeWorker&) { next(T_LEVEL, {u(this), u(&state)}); }
nn::util::Float3 BakeFocusOwner::GetPosition() const {
    const auto& w = next(T_FOCUS, {});
    return {bf(w[0]), bf(w[1]), bf(w[2])};
}
}  // namespace gsys

int main(int argc, char** argv) {
    g_exact = true;   // the only floats are copies
    return run(argc, argv, [](const Case& k) {
        static const gsys::ProbeStreamState state;
        auto& stream = at<gsys::BakeStream>(k.a[0]);
        put_vtable(global(4), &state);
        gsys::BakeStreamGlobals globals;
        globals.pStageOwner = reinterpret_cast<const gsys::StageParamOwner*>(global(0));
        globals.pReleaseQueue = reinterpret_cast<gsys::ResourceReleaseQueue*>(global(1));
        globals.pFocus = reinterpret_cast<const gsys::BakeFocusOwner*>(global(2));
        globals.pProbes = reinterpret_cast<gsys::ProbeManager*>(global(3));
        stream.Update(globals);
    }, skip);
}
