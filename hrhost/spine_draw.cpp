// The drawing helpers' entry points (docs/graphics/seam/frame-spine.md)
#include "hr_host.h"

#include "agl/agl_DepthBufferDraw.h"
#include "agl/agl_DrawRecord.h"
#include "agl/agl_DynamicTextureAllocator.h"
#include "agl/agl_DynamicTexturePlaces.h"
#include "agl/agl_TextureRegistry.h"
#include "nn/gfx/gfx_NvnBackend.h"
#include "agl/agl_ComputeList.h"
#include "agl/agl_DrawRecord.h"
#include "agl/agl_TextureDraw.h"
#include "agl/agl_TextureSampling.h"
#include "agl/agl_UniformRing.h"
#include "engine/engine_Calls.h"

namespace {
agl::DrawHolder& Holder(void* holder) { return *static_cast<agl::DrawHolder*>(holder); }
const agl::ShaderProgram& Program(const void* program) { return *static_cast<const agl::ShaderProgram*>(program); }
}  // namespace

extern "C" __attribute__((visibility("default"))) void hr_host_spine_apply_state(const void* state, void* holder) {
    agl::record::Apply(Holder(holder), *static_cast<const agl::DrawState*>(state));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_bind_program(const void* program, void* holder) {
    agl::record::BindProgram(Holder(holder), Program(program));
}
extern "C" __attribute__((visibility("default"))) uint32_t hr_host_spine_bind_texture(const void* program, void* holder, uint32_t slot, void* sampler) {
    return agl::record::BindTexture(Holder(holder), Program(program), slot, *static_cast<agl::TextureSampler*>(sampler));
}
extern "C" __attribute__((visibility("default"))) uint32_t hr_host_spine_bind_block(const void* block, void* holder, uint32_t location, int32_t element) {
    return agl::record::BindBlock(Holder(holder), *static_cast<const agl::UniformBlock*>(block), location, element);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_set_viewport(const void* viewport, void* holder, const void* buffer) {
    agl::record::SetViewport(Holder(holder), *static_cast<const agl::Viewport*>(viewport), *static_cast<const agl::RenderBuffer*>(buffer));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_pop_target(void*, void* holder) {
    agl::record::PopTarget(Holder(holder));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_draw_indices(const void* indices, void* holder, uint32_t primitive, uint32_t instances) {
    agl::record::DrawIndices(Holder(holder), *static_cast<const agl::IndexStream*>(indices), primitive, instances);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_bind_vertex_buffers(const void* array, void* holder) {
    agl::record::BindVertexBuffers(Holder(holder), *static_cast<const agl::VertexArray*>(array));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_bind_vertex_states(const void* array, void* holder) {
    agl::record::BindVertexStates(Holder(holder), *static_cast<const agl::VertexArray*>(array));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_barrier(const void* target, void* holder, const uint32_t* stages) {
    agl::record::Barrier(Holder(holder), *static_cast<const agl::GPUMemAddress*>(target), {*stages});
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_set_targets(const void* buffer, void* holder, uint32_t flags, uint32_t keep) {
    agl::record::SetTargets(Holder(holder), *static_cast<const agl::RenderBuffer*>(buffer), flags, keep);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_begin_targets(void* buffer, void* holder, uint32_t flags) {
    agl::record::BeginTargets(Holder(holder), *static_cast<agl::RenderBuffer*>(buffer), flags);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_begin_view(const void* view, void* holder) {
    agl::record::BeginView(Holder(holder), *static_cast<const agl::record::ViewTargets*>(view));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_texture_places_present(void) {
    agl::GetDynamicTexturePlaces().BeginPresent();
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_texture_places(hr_texture_places* out) {
    const agl::DynamicTexturePlaces::Counts c = agl::GetDynamicTexturePlaces().GetCounts();
    *out = {c.allocations, c.placed, c.slotsMade, c.evicted, c.outside, c.parked, c.givenAgain, c.released, c.stolen,
            c.slotSize, c.peakSlotSize, c.rangeSize, c.backedSize, c.peakHeldSize, c.slots, c.usedSlots, c.parkedNow};
}
extern "C" __attribute__((visibility("default"))) void* hr_host_spine_texture_handle_take(void* manager, const int32_t* id) {
    return agl::TakeTextureHandle(*static_cast<agl::RenderManager*>(manager), *id);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_texture_builder_set(const void* shape, void* builder) {
    const nn::gfx::TextureDesc desc = agl::MakeTextureDesc(*static_cast<const agl::DynamicTextureShape*>(shape));
    nn::gfx::FillNvnTextureBuilder(builder, agl::GetGraphicsDevice().pGfxDevice, desc);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_texture_set_memory(void* texture, const void* memory, uint32_t flags) {
    constexpr uint32_t kNotRegistered = 1u << 0;
    constexpr uint32_t kNotForced = 1u << 1;
    auto& target = *static_cast<agl::DynamicTexture*>(texture);
    const auto& address = *static_cast<const agl::GPUMemAddress*>(memory);
    if ((flags & kNotRegistered) != 0) target.memory = address;
    else target.SetMemory(address, (flags & kNotForced) == 0);
}
extern "C" __attribute__((visibility("default"))) uint32_t hr_host_spine_image_bind(void* image, void* holder, uint32_t location, int32_t slot) {
    return agl::BindImage(Holder(holder), *static_cast<agl::TextureImage*>(image), location, slot);
}
extern "C" __attribute__((visibility("default"))) uint32_t hr_host_spine_texture_sampler_refresh(uint32_t* state, void* sampler) {
    (void)state;
    return static_cast<agl::TextureSamplerData*>(sampler)->Refresh();   // (state: its dirty word)
}
extern "C" __attribute__((visibility("default"))) int32_t hr_host_spine_sampler_register(void* manager, const void* desc, const char* name) {
    const int32_t id = agl::RegisterSampler(*static_cast<agl::RenderManager*>(manager), *static_cast<const agl::SamplerDesc*>(desc), name);
    return id == -1 ? 0xffff : id;
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_sampler_release(int16_t* id) {
    agl::ReleaseSampler(*id);
}
extern "C" __attribute__((visibility("default"))) void* hr_host_spine_uniform_ring_allocate(const void* data, uint64_t size) {
    return &agl::GetUniformRing().Allocate(data, size);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_sampler_show(void* sampler, const void* texture, uint32_t is_new) {
    auto& target = *static_cast<agl::TextureSamplerData*>(sampler);
    if (is_new != 0) target.InitializeState();
    target.Show(*static_cast<const agl::TextureData*>(texture));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_target_init(void* target, const void* texture, uint32_t level, uint32_t layer, uint32_t is_depth) {
    const void* pTable = is_depth != 0 ? engine::pDepthTargetVirtuals : engine::pColorTargetVirtuals;
    auto& made = *static_cast<agl::TargetData*>(target);
    made.Initialize(static_cast<const uint8_t*>(pTable) + agl::kVirtualTableHeader, level, layer);
    made.Show(*static_cast<const agl::TextureData*>(texture), level, layer);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_clear_target(const void* buffer, void* holder, int32_t index, uint32_t flags, const void* color, int32_t stencil,
                                const void* viewport, float depth) {
    agl::record::ClearTarget(*static_cast<agl::DrawHolder*>(holder), *static_cast<const agl::RenderBuffer*>(buffer), index, flags,
                             {static_cast<const float*>(color), depth, stencil}, *static_cast<const agl::Viewport*>(viewport));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_set_up_targets(void* buffer, void* holder, const void* viewport, uint32_t flags, uint32_t clear_flags,
                                  const void* values) {
    agl::record::SetUpTargets(*static_cast<agl::DrawHolder*>(holder), *static_cast<agl::RenderBuffer*>(buffer),
                              *static_cast<const agl::Viewport*>(viewport), flags, clear_flags,
                              *static_cast<const agl::RenderBufferClearValues*>(values));
}
