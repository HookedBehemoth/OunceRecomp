// Compares gsys::VfxGsysState::UpdateViewBlock (libs/src/gsys/gsys_VfxViewBlock.cpp, with gsys_FrameTimer.cpp) and
// gsys::CalcHeightMapLayerWords (gsys_HeightMap.cpp) with the engine's f_8048fee0 and f_8048f840 from emu.py, in place.
// The words the engine leaves unset are the emulator's stack fill (kUnset); libs' are 0.
// Rounding: the last column of the matrix through the previous camera position is a sum that can cancel; compared within
// 2^-21 of its terms.
// Build and run: LIBS=1 hr/port/tests/run.sh vfx_view_block [seed]
#include <algorithm>

#include "port/tests/arena.h"

#include "gsys/gsys_FrameTimer.h"
#include "gsys/gsys_HeightMap.h"
#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_VfxDraw.h"
#include "gsys/gsys_VfxViewBlock.h"

using namespace arena;

enum Tag : uint32_t { T_ITEM = 1, T_COUNT, T_FILTER, T_SEED, T_HASH, T_TLS, T_CORE };

namespace {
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
constexpr uint32_t kUnset = 0xa5a5a5a5;
nn::util::Float3 g_previous;   // the case's camera position of the last update

/// A word of the last column of the matrix through the previous camera position: a sum of large terms that can cancel
bool cancelled(const Case& k, uint32_t off) {
    const auto& state = at<gsys::VfxGsysState>(k.a[0]);
    const u32 index = static_cast<u32>(k.a[1]);
    const auto& uniformBlock = state.pViewBlocks[index < state.viewBlockCount ? index : 0];
    const uint64_t word = kData + off;
    const uint64_t matrices[2] = {u(&state) + 0x35c, u(uniformBlock.GetMemberAddress(0)) + 0x100};
    const auto& camera = at<gsys::EnvView>(k.a[3]).pCameras[0];
    const float previous[3] = {g_previous.x, g_previous.y, g_previous.z};
    for (const uint64_t matrix : matrices)
        for (int r = 0; r < 4; r++) {
            if (word != matrix + 16 * r + 12) continue;
            float terms = std::fabs(camera.camera.projection.m[r][3]);
            for (int c = 0; c < 3; c++)
                for (int i = 0; i < 3; i++)
                    terms += std::fabs(camera.camera.projection.m[r][c] * camera.worldMatrix.m[i][c] * previous[i]);
            return std::fabs(at<float>(word) - bf(g_want_word)) <= 0x1p-21f * terms;
        }
    return false;
}
bool skip(const Case& k, uint32_t off) {
    if (g_want_word == kUnset) return at<uint32_t>(kData + off) == 0;
    return k.kind == 0 && cancelled(k, off);
}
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
}  // namespace gsys
namespace nn::os {
u64 GetTlsValue(TlsSlot slot) { return next(T_TLS, {slot.innerValue})[1]; }
s32 GetCurrentCoreNumber() { return static_cast<s32>(next(T_CORE, {})[0]); }
}  // namespace nn::os

int main(int argc, char** argv) {
    return run(argc, argv, [](const Case& k) {
        const auto global = [](int i) { return at<uint64_t>(kData + 8 + 8 * i); };
        for (int i = 9; i < 12; i++)
            if (global(i)) fix(global(i) + 0x40);
        gsys::EnvUpdateGlobals globals;
        globals.pFlagTable = reinterpret_cast<const gsys::NamedFlagTable*>(global(0));
        globals.pObject878 = reinterpret_cast<const gsys::WaterObject878*>(global(1));
        globals.pStageOwner = reinterpret_cast<const gsys::StageParamOwner*>(global(2));
        globals.pReleaseQueue = reinterpret_cast<gsys::ResourceReleaseQueue*>(global(3));
        globals.pVfxManager = reinterpret_cast<const gsys::VfxManager*>(global(8));
        gsys::FrameTimerGlobals timer;
        timer.pTimer = reinterpret_cast<const gsys::FrameTimer*>(global(4));
        timer.pThreadSystem = reinterpret_cast<const gsys::ThreadSystem*>(global(5));
        timer.pThreadRegistry = reinterpret_cast<const gsys::ThreadRegistry*>(global(6));
        timer.coreSlot = {static_cast<u32>(global(7))};
        globals.pFrameTimer = &timer;
        if (k.kind == 1) {
            const gsys::HeightMapGlobals height{globals.pFlagTable, globals.pObject878, globals.pStageOwner, globals.pReleaseQueue};
            const s32 layer = gsys::CalcHeightMapLayerWords(bf(k.a[3]), at<nn::util::Float4>(k.a[0]), at<nn::util::Float4>(k.a[1]),
                                                            at<gsys::HeightMapParam>(k.a[2]), height);
            floats(&at<float>(k.a[0]), 4), floats(&at<float>(k.a[1]), 4);
            if (layer != static_cast<s32>(k.result)) fail("the layer");
            return;
        }
        auto& state = at<gsys::VfxGsysState>(k.a[0]);
        g_previous = state.previousCameraPosition;
        for (u32 i = 0; i < std::max(state.viewBlockCount, 1u); i++) block(&state.pViewBlocks[i]);
        state.UpdateViewBlock(static_cast<u32>(k.a[1]), reinterpret_cast<const gsys::RmViewShadowWords*>(k.a[2]),
                              at<gsys::EnvView>(k.a[3]), globals);
        floats(state.previousViewProjection), floats(state.translatedViewProjection);
        for (u32 i = 0; i < std::max(state.viewBlockCount, 1u); i++)
            floats(state.pViewBlocks[i].GetMemberAddress(0), sizeof(gsys::VfxViewBlock) / 4);   // (every member is a float)
    }, skip);
}
