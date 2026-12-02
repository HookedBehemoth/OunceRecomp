// Compares DofSettings::Update / UpdateView and DofContext::SetLens (libs/src/gsys/gsys_DofSettings.cpp) with the
// engine's 0x80351da0, 0x8034c1b0 and 0x8034c620 from emu.py, in place.
// Every word is compared exactly, except three blended values: the level, the start and the end of UpdateView. The
// engine blends a + w * (b - a) with one rounding at the end, libs rounds the product and the sum. So they are at most one
// rounding (2^-24) of the product plus two of the sum apart. The value before the blend is read in the indirect matrix's
// stand-in, which the port calls just before. Two floats that are not a number are equal.
// The same math library (tanf, powf, logf) serves both sides, so the lens itself is exact.
// Stand-ins, logged: the choice of the programs (f_8034c860) and the indirect matrix (f_80d02f30).
// Coverage 599 / 599. 287 of 302 planted bugs noticed; the other 15 change no result (a limit met exactly, a far start
// below 0, which no lens gives).
// Build and run: LIBS=1 hr/port/tests/run.sh dof_settings [seed]
#include "port/tests/arena.h"

#include "gsys/gsys_DofSettings.h"
#include "gsys/gsys_PostStage.h"
#include "gsys/gsys_VfxCallback.h"

using namespace arena;

enum Tag : uint32_t { T_PROGRAMS = 1, T_INDIRECT };
static float g_start, g_end;   // before they are blended

namespace gsys {
void DofContext::UpdatePrograms() { next(T_PROGRAMS, {u(this)}); }
void DofContext::UpdateIndirectMatrix() {
    next(T_INDIRECT, {u(this)});
    g_start = start.ref(), g_end = end.ref();
}
}  // namespace gsys

static gsys::DofContext* context_of(const Case& k) {
    if (k.kind == 1) return &at<gsys::DofContext>(k.a[0]);
    if (k.kind != 2) return nullptr;
    const auto& settings = at<gsys::DofSettings>(k.a[0]);
    const gsys::DofStage& stage = *settings.pStage;
    const uint32_t i = stage.contextMask & static_cast<uint32_t>(k.a[1]);
    return stage.ppContexts[i < stage.contextCount ? i : 0];
}

static bool close(const Case& k, uint32_t off) {
    gsys::DofContext* pContext = context_of(k);
    if (pContext == nullptr) return false;
    const uint64_t address = kData + off;
    if (address < u(pContext) || address >= u(pContext) + sizeof(*pContext)) return false;
    const float got = at<float>(address), want = wanted(off);
    const bool isFloat = address == u(&pContext->start.ref()) || address == u(&pContext->end.ref()) || address == u(&pContext->farStart.ref()) ||
                         address == u(&pContext->farEnd.ref()) || address == u(&pContext->level.ref()) || address == u(&pContext->depthBlurAdd.ref()) ||
                         address == u(&pContext->indirectScale.ref());
    if (!isFloat) return false;
    if (std::isnan(got) || std::isnan(want)) return std::isnan(got) && std::isnan(want);
    if (k.kind != 2) return false;
    const auto& settings = at<gsys::DofSettings>(k.a[0]);
    const uint32_t i = static_cast<uint32_t>(k.a[1]);
    const auto& view = settings.pViews[i < static_cast<uint32_t>(settings.viewCount) ? i : 0];
    const auto& indirect = view.GetIndirect();
    const float w = std::fabs(indirect.weight);
    float product;
    if (address == u(&pContext->level.ref())) product = w * std::fabs(indirect.level - view.GetFocus().lens.level);
    else if (address == u(&pContext->start.ref())) product = w * std::fabs(indirect.start - g_start);
    else if (address == u(&pContext->end.ref())) product = w * std::fabs(indirect.end - g_end);
    else return false;
    return std::fabs(got - want) <= (product + 2 * std::fabs(want)) / 16777216.0f;
}

int main(int argc, char** argv) {
    g_exact = true;
    return run(argc, argv, [](const Case& k) {
        if (k.kind == 0) at<gsys::DofSettings>(k.a[0]).Update(at<gsys::VfxGsysState>(k.a[1]));
        else if (k.kind == 1) {
            if (at<gsys::DofContext>(k.a[0]).SetLens(at<gsys::DofLens>(k.a[1])) != ((k.result & 1) != 0)) fail("result");
        } else at<gsys::DofSettings>(k.a[0]).UpdateView(static_cast<uint32_t>(k.a[1]), bf(k.a[2]));
    }, close);
}
