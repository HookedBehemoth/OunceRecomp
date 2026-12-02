// Compares gsys::BakeFileRequest::Request (kind 0, libs/src/gsys/gsys_BakeFileRequest.cpp), gsys::ProbeStreamLevel::Update
// (kind 1) and gsys::ProbeStreamState::Initialize (kind 2, libs/src/gsys/gsys_ProbeStream.cpp) with the engine's, in place.
// Every word is compared exactly.
// Coverage 403 / 423 (unreached: the allocation without a heap, null paths). Twenty-five planted bugs noticed.
// Limits: the queue's push, the handles' release and the engine classes' virtual functions are stand-ins; a grid has cells
// in x and y and no negative count at a level's update.
// Build and run: LIBS=1 hr/port/tests/run.sh bake_stream_parts [seed]
#include "port/tests/arena.h"

#include "gsys/gsys_BakeStream.h"

using namespace arena;

enum Tag : uint32_t { T_LOCK = 1, T_UNLOCK, T_PUSH, T_HANDLE, T_LOAD, T_DESTROY, T_INDEX, T_SEND, T_WAKE, T_ALLOC };

namespace {
uint64_t global(int i) { return at<uint64_t>(kData + 8 + 8 * i); }
const uint64_t* sent(uint32_t tag, const void* p, const gsys::ProbeCellRequest& request) {
    uint32_t w[8];
    std::memcpy(w, &request, sizeof(w));
    return next(tag, {u(p), w[0], w[1], w[2], w[3], w[4], w[5], w[6], w[7]});
}
}  // namespace

namespace nn::os {
void LockMutex(MutexType* p) { next(T_LOCK, {u(p)}); }
void UnlockMutex(MutexType* p) { next(T_UNLOCK, {u(p)}); }
}  // namespace nn::os
void* operator new[](std::size_t size, sead::Heap* pHeap, s32 alignment, const std::nothrow_t&) noexcept {
    return reinterpret_cast<void*>(next(T_ALLOC, {u(pHeap), size, static_cast<uint64_t>(alignment)})[3]);
}
namespace gsys {
BakeFileQueue& GetBakeFileQueue() { return at<BakeFileQueue>(global(0)); }
bool BakeFileQueue::Push(BakeFileRequest& request) { return next(T_PUSH, {u(this), u(&request)})[2] & 1; }
void BakeFileHandle::Release() { next(T_HANDLE, {u(this)}); }
void ReleaseResourceLoad(ResourceLoadHandle& handle) { next(T_LOAD, {u(&handle)}); }
void BakeFileOwner::Destroy(void* pObject) { next(T_DESTROY, {u(this), u(pObject)}); }
ProbeCellTarget* ProbeLevelSource::GetTarget() { return reinterpret_cast<ProbeCellTarget*>(global(2)); }
s32 ProbeCellTarget::GetIndex(const ProbeCellRequest& request) { return static_cast<s32>(sent(T_INDEX, this, request)[9]); }
void ProbeRequestQueue::Push(const ProbeCellRequest& request) { sent(T_SEND, this, request); }
void ProbeWorker::Wake() { next(T_WAKE, {u(this)}); }
}  // namespace gsys

int main(int argc, char** argv) {
    g_exact = true;
    return run(argc, argv, [](const Case& k) {
        if (k.kind == 0) {
            const bool result = at<gsys::BakeFileRequest>(k.a[0]).Request(at<sead::BufferedSafeString>(k.a[1]));
            if (result != static_cast<bool>(k.result & 1)) fail("the result");
        } else if (k.kind == 1) {
            at<gsys::ProbeStreamLevel>(k.a[0]).Update(at<gsys::ProbeStreamState>(k.a[1]), at<gsys::ProbeWorker>(global(1)));
        } else {
            at<gsys::ProbeStreamState>(k.a[0]).Initialize(*at<gsys::ProbeGrid*>(k.a[1]), reinterpret_cast<sead::Heap*>(k.a[2]));
        }
    });
}
