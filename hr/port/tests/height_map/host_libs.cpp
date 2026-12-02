// Compares gsys::CalcHeightMapWords (libs/src/gsys/gsys_HeightMap.cpp) with the engine's functions from emu.py, in place.
// Build and run: LIBS=1 hr/port/tests/run.sh height_map [seed]
#include "port/tests/arena.h"

#include "gsys/gsys_HeightMap.h"

using namespace arena;

enum Tag : uint32_t { T_ITEM = 1, T_COUNT, T_FILTER, T_SEED, T_HASH };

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
void fix_param(uint64_t param) {
    if (!in(param)) return;
    fix(param + 0x40);
    const auto& h = at<gsys::HeightMapParam>(param);   // (every object its $parent links can reach)
    if (h.hasParent && h.pParentLink && h.pParentLink->pObject) fix_param(at<uint64_t>(u(h.pParentLink->pObject) + 8));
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
}  // namespace gsys

int main(int argc, char** argv) {
    return run(argc, argv, [](const Case& k) {
        fix_param(k.a[2]);
        auto& p0 = at<nn::util::Float4>(k.a[0]);
        auto& p1 = at<nn::util::Float4>(k.a[1]);
        const auto& param = at<gsys::HeightMapParam>(k.a[2]);
        const gsys::HeightMapGlobals globals{at<const gsys::NamedFlagTable*>(kData + 8), at<const gsys::WaterObject878*>(kData + 16),
                                             at<const gsys::StageParamOwner*>(kData + 24), at<gsys::ResourceReleaseQueue*>(kData + 32)};
        const s32 layer = k.kind == 0 ? gsys::CalcHeightMapWords(bf(k.a[4]), p0, p1, param, static_cast<u32>(k.a[3]), globals)
                                      : gsys::CalcHeightMapWords(bf(k.a[3]), p0, p1, param);
        if (layer != static_cast<s32>(k.result)) fail("the layer");
    });
}
