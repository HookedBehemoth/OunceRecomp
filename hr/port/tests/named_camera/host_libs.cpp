// Compares gsys::FindNamedCamera (libs/src/gsys/gsys_NamedCamera.cpp) with the engine's two functions from emu.py.
// Build and run: LIBS=1 hr/port/tests/run.sh named_camera [seed]
#include "port/tests/arena.h"

#include "gsys/gsys_NamedCamera.h"

using namespace arena;

namespace nn::os {
void LockMutex(MutexType* pMutex) { next(1, {u(pMutex)}); }
void UnlockMutex(MutexType* pMutex) { next(2, {u(pMutex)}); }
}  // namespace nn::os
namespace gsys {
CameraNameTable* GetCameraNameTable() { return at<CameraNameTable*>(kData + 0x10); }
}  // namespace gsys

int main(int argc, char** argv) {
    g_exact = true;
    return run(argc, argv, [](const Case& k) {
        const auto& manager = at<gsys::CameraManager>(k.a[0]);
        const auto* pCamera = k.kind == 0 ? gsys::FindNamedCamera(manager, at<const char*>(k.a[1]))
                                          : gsys::FindNamedCamera(manager, static_cast<uint32_t>(k.a[1]));
        if (u(pCamera) != k.result) fail("the camera");
    });
}
