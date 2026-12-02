// Compares gsys::UpdateFluid (libs/src/gsys/gsys_Fluid.cpp, with gsys_HeightMap.cpp, gsys_ShadowTextureSampler.cpp and
// gsys_FrameTimer.cpp) with the engine's fluid_update from emu.py, in place.
// The words the engine leaves unset are the emulator's stack fill (kUnset); libs' are 0.
// Coverage 1644 / 1678 (unreached: the one-time type set-up, the name's length limit). Thirty-six planted bugs
// noticed; the integers are compared exactly. Limit: the main camera's lookup, the view's registration, powf and sinf are stand-
// ins; a null event is never followed (the engine would read address 0x68).
// Build and run: LIBS=1 hr/port/tests/run.sh fluid_update [seed]
#include "port/tests/arena.h"

#include "gsys/gsys_Fluid.h"
#include "gsys/gsys_RenderPipeline.h"

using namespace arena;

enum Tag : uint32_t { T_ITEM = 1, T_COUNT, T_FILTER, T_SEED, T_HASH, T_TLS, T_CORE, T_LOCK, T_UNLOCK, T_VIEW, T_CAM };

namespace {
uint64_t global(int i) { return at<uint64_t>(kData + 8 + 8 * i); }

/// The engine's plain array classes, by their items' size
template <int Size, bool LogCount> struct Plain final : gsys::ParamArray {
    const void* GetItem(s32 i) const override { return static_cast<const uint8_t*>(pItems) + Size * (i < count && i >= 0 ? i : 0); }
    s32 GetCount() const override { return LogCount ? static_cast<s32>(next(T_COUNT, {u(this)})[1]) : count; }
};
/// A class of its own: both calls logged
struct Other final : gsys::ParamArray {
    const void* GetItem(s32 i) const override { return reinterpret_cast<const void*>(next(T_ITEM, {u(this), static_cast<uint32_t>(i)})[2]); }
    s32 GetCount() const override { return static_cast<s32>(next(T_COUNT, {u(this)})[1]); }
};
void fix(uint64_t array) {
    static const Plain<8, false> a8; static const Plain<12, false> a12; static const Plain<16, false> a16;
    static const Plain<8, true> b8; static const Plain<12, true> b12; static const Plain<16, true> b16;
    static const Other other;
    for (; array; array = at<uint64_t>(array + 0x10)) {
        const uint64_t vt = at<uint64_t>(array), item = at<uint64_t>(vt + 0x78), count = at<uint64_t>(vt + 0x80);
        const bool logged = count < 0x40000000;
        const void* c = item == 0x834b03d0 ? (logged ? (const void*)&b8 : &a8) : item == 0x834afa30 ? (logged ? (const void*)&b12 : &a12)
                      : item == 0x834aff20 ? (logged ? (const void*)&b16 : &a16) : &other;
        put_vtable(array, c);
    }
}
void exact(const void* p, int words) {
    for (int i = 0; i < words; i++) {
        uint32_t w;
        std::memcpy(&w, static_cast<const uint32_t*>(p) + i, 4);
        if (w != fb(wanted(static_cast<uint32_t>(u(p) - kData) + 4 * i))) fail("an integer");
    }
}
constexpr uint32_t kUnset = 0xa5a5a5a5;
bool skip(const Case&, uint32_t off) { return g_want_word == kUnset && at<uint32_t>(kData + off) == 0; }
}  // namespace

namespace agl::utl {
const void* CastParameterObject(const void* pObject, const ParameterTypeId&) { return at<const void*>(u(pObject) + 8); }
}  // namespace agl::utl
namespace gsys {
s32 NamedFlagObject::GetReadyCount() const { return at<s32>(u(this) + 0x38); }
bool ResourceReleaseFilter::Accepts(const GameBancParamResource* p) const { return next(T_FILTER, {u(this), u(p)})[2] & 1; }
u64 GameBancParam::GetNameHashSeed() const { return next(T_SEED, {u(this)})[1]; }
u64 CalcMurmurHash64A(const char* p, u64 seed) { return next(T_HASH, {u(p), seed})[2]; }
u32 GetCoreIndex(nn::os::TlsSlot slot) {
    const u64 value = nn::os::GetTlsValue(slot);
    return value ? static_cast<u32>(value) - 1 : static_cast<u32>(nn::os::GetCurrentCoreNumber());
}
const NamedCamera* FindNamedCamera(const CameraManager& manager, const char* pName) {
    if (std::strcmp(pName, "Main") != 0) fail("the camera's name");
    return reinterpret_cast<const NamedCamera*>(next(T_CAM, {u(&manager)})[1]);
}
s32 TextureViewManager::RegisterView(const ShadowViewDescriptor& d, const void* pExtra, const void* pArg, const char* pName, u32 flags) {
    if (std::strcmp(pName, "countup") != 0) fail("the view's name");
    return static_cast<s32>(next(T_VIEW, {u(this), u(pExtra), u(pArg), flags, d.word00, d.word08, d.word10, d.word18})[8]);
}
TextureViewManager& GetTextureViewManager() { return at<TextureViewManager>(global(12)); }
}  // namespace gsys
namespace nn::os {
u64 GetTlsValue(TlsSlot slot) { return next(T_TLS, {slot.innerValue})[1]; }
s32 GetCurrentCoreNumber() { return static_cast<s32>(next(T_CORE, {})[0]); }
void LockMutex(MutexType* pMutex) { next(T_LOCK, {u(pMutex)}); }
void UnlockMutex(MutexType* pMutex) { next(T_UNLOCK, {u(pMutex)}); }
}  // namespace nn::os

int main(int argc, char** argv) {
    return run(argc, argv, [](const Case& k) {
        for (int i = 0; i < 3; i++)
            if (const uint64_t param = at<uint64_t>(kData + 0x80 + 8 * i)) fix(param + 0x40);
        gsys::FrameTimerGlobals timer;
        timer.pTimer = reinterpret_cast<const gsys::FrameTimer*>(global(4));
        timer.pThreadSystem = reinterpret_cast<const gsys::ThreadSystem*>(global(5));
        timer.pThreadRegistry = reinterpret_cast<const gsys::ThreadRegistry*>(global(6));
        timer.coreSlot = {static_cast<u32>(global(7))};
        gsys::FluidGlobals globals;
        globals.heightMap = {reinterpret_cast<const gsys::NamedFlagTable*>(global(0)), reinterpret_cast<const gsys::WaterObject878*>(global(1)),
                             reinterpret_cast<const gsys::StageParamOwner*>(global(2)), reinterpret_cast<gsys::ResourceReleaseQueue*>(global(3))};
        globals.pFrameTimer = &timer;
        globals.pVfxGsys = reinterpret_cast<const gsys::VfxGsysState*>(global(8));
        globals.pCameraManager = reinterpret_cast<const gsys::CameraManager*>(global(9));
        globals.pEvent = reinterpret_cast<const gsys::EnvEvent*>(global(10));
        globals.pPlayer = reinterpret_cast<const gsys::EnvPlayer*>(global(11));
        globals.pRandom = reinterpret_cast<sead::Random*>(global(13));
        auto& fluid = at<gsys::EnvFluid>(k.a[0]);
        for (int i = 0; i < 2; i++) block(&fluid.pViews[i].block);
        gsys::UpdateFluid(fluid, at<gsys::RmModelScene>(k.a[1]), at<gsys::EnvView>(k.a[2]), globals);
        // (negative integers read as NaN and the flags as a tiny float: compared exactly)
        exact(&fluid.flags, 1), exact(&fluid.activeArea, 2), exact(&fluid.resolution, 5);
        for (int i = 0; i < 2; i++) {
            const gsys::FluidView& view = fluid.pViews[i];
            exact(&view.cell, 3), exact(&view.originX, 2), exact(&view.previousCell, 3);
            exact(&view.velocity.current, 1), exact(&view.fogState.current, 1), exact(&view.density.current, 1);
            if (i != (at<gsys::EnvView>(k.a[2]).index < fluid.viewCount ? at<gsys::EnvView>(k.a[2]).index : 0)) continue;
            auto& block = view.block;
            if (const auto* p = reinterpret_cast<const gsys::FluidBlock*>(block.GetMemberAddress(0)); in(u(p)) && in(u(p + 1)) && fluid.enabled == 1)
                exact(p->moveUnits, 4), exact(&p->resolution, 1), exact(&p->gridSize, 1);
        }
    }, skip);
}
