#include "agl/agl_Capture.h"

#include "agl/agl_DrawRecord.h"
#include "nn/os/os_Atomic.h"

namespace agl {

void Capture::DrawFilter(DrawHolder& holder, CaptureFilter& filter) {
    if (filter.isOn == 1) filter.Draw(holder, &picture);
    // (the engine then makes the text "<number>_<kind>" for the result and shows it nowhere)
}

void Capture::Begin(DrawHolder& holder, const TextureData& source) {
    constexpr u8 kSwizzle[3] = {2, 3, 4};   // red, green, blue
    constexpr u8 kLinear = 1;
    constexpr u8 kClampToEdge = 7;
    if (isOn != 1) return;
    if ((filters.next == nullptr || filterCount <= 0) && (ownFilter.isOn & 1) == 0) return;

    DrawState state;
    record::Initialize(state);
    state.depthTest = 0;
    state.flags &= ~1u;
    record::Apply(state, holder);

    TextureSamplerData& sampler = picture.sampler;
    const nn::os::AtomicRef<u32> dirty(sampler.dirty);
    picture.pSource = &source;
    picture.format = nn::util::ToUnderlying(source.format);
    reserved85c = 0;
    for (s32 i = 0; i < 3; ++i) sampler.viewSwizzle[i] = kSwizzle[i];
    sampler.viewSwizzle[3] = static_cast<u8>(alphaSwizzle);
    sampler.flags |= TextureSamplerData::Flag_Swizzle;
    dirty.fetch_or(TextureSamplerData::Dirty_Texture, nn::os::MemoryOrder_Relaxed);
    sampler.SetFilterShared(kLinear, kLinear, kLinear);
    for (u8& wrap : sampler.desc.wrap) wrap = kClampToEdge;
    dirty.fetch_or(TextureSamplerData::Dirty_Wrap, nn::os::MemoryOrder_Relaxed);

    if (ownFilter.isOn == 1) DrawFilter(holder, ownFilter);
    for (const sead::ListNode* pNode = filters.next; pNode != &filters; pNode = pNode->next) {
        DrawFilter(holder, *reinterpret_cast<const FilterNode*>(pNode)->pFilter);
    }

    if (picture.pResult == nullptr) return;
    const u8 filter = resultFilter;
    sampler.Show(*static_cast<const TextureData*>(picture.pResult));
    sampler.SetFilterShared(filter, filter, kLinear);
}

}  // namespace agl
