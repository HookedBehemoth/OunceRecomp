// Compares gsys::WorldMgr::SelectStageWorld (libs/src/gsys/gsys_WorldMgr.cpp) with the engine's f_8083b100 from emu.py, in
// place.
// Build and run: LIBS=1 hr/port/tests/run.sh stage_world [seed]
#include "port/tests/arena.h"

#include "gsys/gsys_WorldMgr.h"

using namespace arena;

namespace agl::utl {
const void* CastParameterObject(const void* pObject, const ParameterTypeId&) { return at<const void*>(u(pObject) + 8); }
}  // namespace agl::utl
namespace nn::os {
void LockMutex(MutexType* p) { next(1, {u(p)}); }
void UnlockMutex(MutexType* p) { next(2, {u(p)}); }
}  // namespace nn::os
namespace gsys {
static const char kDefault[] = "default";
const char* const DefaultWorldName = kDefault;
void GetResourceName(const GameBancParamResource& r, ResourceNameBuffer& name) {
    next(3, {u(&r), static_cast<uint32_t>(name.size), static_cast<uint8_t>(name.pText[0]), static_cast<uint8_t>(name.pText[name.size - 1])});
}
void WorldEnvState::Reload() { next(4, {u(this), static_cast<uint32_t>(paletteSet)}); }
void WorldMgr::SelectWorldParam(const char* const& name) {
    const bool isDefault = name == kDefault;
    next(5, {u(this), isDefault, isDefault ? 0 : u(name)});
}
}  // namespace gsys

int main(int argc, char** argv) {
    g_exact = true;
    return run(argc, argv, [](const Case& k) {
        at<gsys::WorldMgr>(k.a[0]).SelectStageWorld(at<const gsys::GameBancParamResource*>(k.a[1]));
    });
}
