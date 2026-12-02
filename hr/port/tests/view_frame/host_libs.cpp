// gsys::RmViewRecord::BeginFrame (gsys_ViewFrame.cpp) on the cases of emu.py, in place: the calls in order and every word,
// exact.
// Build and run: LIBS=1 hr/port/tests/run.sh view_frame [seed]
#include "port/tests/arena.h"

#include "gsys/gsys_ViewCreate.h"

using namespace arena;

void nn::os::LockMutex(MutexType* m) { next(1, {u(m)}); }
void nn::os::UnlockMutex(MutexType* m) { next(2, {u(m)}); }
namespace gsys {
u32 GetFrameNumber() { return at<u32>(kData + 8); }
void RmViewRecord::WriteSceneView(s32 copy) { next(3, {u(this), static_cast<u32>(copy)}); }
}  // namespace gsys

int main(int argc, char** argv) {
    return run(argc, argv, [](const Case& k) {
        at<gsys::RmViewRecord>(k.a[0]).BeginFrame(k.a[1] != 0, static_cast<s32>(k.a[3]));
        // (run compares floats by tolerance: here every word must be the engine's)
        if (std::memcmp(g_want.data(), reinterpret_cast<const void*>(kData), g_want.size()) != 0) {
            for (size_t i = 0; i < g_want.size() && std::getenv("ARENA_DEBUG"); i++)
                if (g_want[i] != at<uint8_t>(kData + i)) { std::printf("byte +%#zx (view +%#zx)\n", i, i + kData - k.a[0]); break; }
            fail("word");
        }
    });
}
