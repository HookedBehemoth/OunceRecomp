// The drawing helpers' entry points (docs/graphics/seam/frame-spine.md)
#include "hr_host.h"
#include "hr/stand_in.h"

#include <chrono>
#include <thread>

#include "agl/agl_DepthBufferDraw.h"
#include "agl/agl_DrawRecord.h"
#include "agl/agl_DynamicTextureAllocator.h"
#include "agl/agl_DynamicTexturePlaces.h"
#include "agl/agl_TextureRegistry.h"
#include "agl/agl_ComputeList.h"
#include "agl/agl_DrawRecord.h"
#include "agl/agl_TextureDraw.h"
#include "agl/agl_TextureSampling.h"
#include "agl/agl_UniformRing.h"
#include "engine/engine_Calls.h"
#include "nn/os/os_Tick.h"

// The system's clock and sleep, for a thread that waits for another's update of a program or a sampler
namespace nn::os {
s64 GetSystemTickFrequency() { return 31250000; }
s64 ConvertToTimeSpan(s64 tick) { return tick * 1000000000 / GetSystemTickFrequency(); }
void SleepThread(s64 timeSpan) { std::this_thread::sleep_for(std::chrono::nanoseconds(timeSpan)); }
}  // namespace nn::os

namespace {
agl::DrawHolder& Holder(void* holder) { return *static_cast<agl::DrawHolder*>(holder); }
const agl::ShaderProgram& Program(const void* program) { return *static_cast<const agl::ShaderProgram*>(program); }
}  // namespace

extern "C" __attribute__((visibility("default"))) uint64_t hr_host_spine_use_value(const void* target) {
    return agl::record::ReadUseValue(*static_cast<const agl::RenderTarget*>(target));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_init_state(void* state) {
    const hr::TranslatedFrame frame;
    agl::record::Initialize(*static_cast<agl::DrawState*>(state));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_apply_state(const void* state, void* holder) {
    const hr::TranslatedFrame frame;
    agl::record::Apply(Holder(holder), *static_cast<const agl::DrawState*>(state));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_bind_program(const void* program, void* holder) {
    const hr::TranslatedFrame frame;
    agl::record::BindProgram(Holder(holder), Program(program));
}
extern "C" __attribute__((visibility("default"))) uint32_t hr_host_spine_resolve_program(uint32_t* dirty, const void* program) {
    const hr::TranslatedFrame frame;
    return agl::record::ResolveProgram(*dirty, Program(program));
}
extern "C" __attribute__((visibility("default"))) uint32_t hr_host_spine_bind_texture(const void* program, void* holder, uint32_t slot, void* sampler) {
    const hr::TranslatedFrame frame;
    return agl::record::BindTexture(Holder(holder), Program(program), slot, *static_cast<agl::TextureSampler*>(sampler));
}
extern "C" __attribute__((visibility("default"))) uint32_t hr_host_spine_bind_block(const void* block, void* holder, uint32_t location, int32_t element) {
    const hr::TranslatedFrame frame;
    return agl::record::BindBlock(Holder(holder), *static_cast<const agl::UniformBlock*>(block), location, element);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_set_viewport(const void* viewport, void* holder, const void* buffer) {
    const hr::TranslatedFrame frame;
    agl::record::SetViewport(Holder(holder), *static_cast<const agl::Viewport*>(viewport), *static_cast<const agl::RenderBuffer*>(buffer));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_push_target(void* holder, void* target, const char* name) {
    const hr::TranslatedFrame frame;
    agl::record::PushTarget(Holder(holder), *static_cast<agl::RenderBuffer*>(target), name);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_pop_target(void*, void* holder) {
    const hr::TranslatedFrame frame;
    agl::record::PopTarget(Holder(holder));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_draw_indices(const void* indices, void* holder, uint32_t primitive, uint32_t instances) {
    const hr::TranslatedFrame frame;
    agl::record::DrawIndices(Holder(holder), *static_cast<const agl::IndexStream*>(indices), primitive, instances);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_bind_vertex_buffers(const void* array, void* holder) {
    const hr::TranslatedFrame frame;
    agl::record::BindVertexBuffers(Holder(holder), *static_cast<const agl::VertexArray*>(array));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_bind_vertex_states(const void* array, void* holder) {
    const hr::TranslatedFrame frame;
    agl::record::BindVertexStates(Holder(holder), *static_cast<const agl::VertexArray*>(array));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_barrier(const void* target, void* holder, const uint32_t* stages) {
    const hr::TranslatedFrame frame;
    agl::record::Barrier(Holder(holder), *static_cast<const agl::record::BarrierTarget*>(target), {*stages});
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
extern "C" __attribute__((visibility("default"))) void* hr_host_spine_dta_alloc(void* dta, void* holder, const void* desc, uint32_t flags,
                                                                               uint64_t caller) {
    return static_cast<agl::DynamicTextureAllocator*>(dta)->Allocate(static_cast<agl::DrawHolder*>(holder),
                                                                     *static_cast<const agl::DynamicTextureDesc*>(desc), flags, caller);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_dta_free(void* dta, void* texture) {
    static_cast<agl::DynamicTextureAllocator*>(dta)->Free(*static_cast<agl::DynamicTexture*>(texture));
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
    agl::SetUpBuilder(*static_cast<agl::TextureBuilder*>(builder), *static_cast<const agl::DynamicTextureShape*>(shape));
}
extern "C" __attribute__((visibility("default"))) int32_t hr_host_spine_texture_register(void* manager, const void* texture, const void* view, const char* name) {
    return agl::RegisterTexture(*static_cast<agl::RenderManager*>(manager), texture, view, name);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_textures_drain(void* manager, uint32_t list) {
    agl::DrainReleasedTextures(*static_cast<agl::RenderManager*>(manager), list);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_texture_measure(void* shape) {
    agl::MeasureTexture(*static_cast<agl::DynamicTextureShape*>(shape));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_texture_reset_swizzle(void* texture) {
    static_cast<agl::DynamicTexture*>(texture)->ResetSwizzle();
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_texture_set_memory(void* texture, const void* memory, uint32_t flags) {
    constexpr uint32_t kNotRegistered = 1u << 0;
    constexpr uint32_t kNotForced = 1u << 1;
    auto& target = *static_cast<agl::DynamicTexture*>(texture);
    const auto& address = *static_cast<const agl::GPUMemAddress*>(memory);
    if ((flags & kNotRegistered) != 0) target.memory = address;
    else target.SetMemory(address, (flags & kNotForced) == 0);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_texture_reregister(void* texture, const void* view, uint32_t forced) {
    static_cast<agl::RegisteredTextureData*>(texture)->Reregister(view, (forced & 1u) != 0);
}
extern "C" __attribute__((visibility("default"))) int32_t hr_host_spine_texture_view_register(void* manager, const void* memory, const void* shape, const void* view, const char* name) {
    return agl::RegisterTextureView(*static_cast<agl::RenderManager*>(manager), *static_cast<const agl::GPUMemAddress*>(memory), *static_cast<const agl::DynamicTextureShape*>(shape), view, name);
}
extern "C" __attribute__((visibility("default"))) uint32_t hr_host_spine_image_bind(void* image, void* holder, uint32_t location, int32_t slot) {
    return agl::BindImage(Holder(holder), *static_cast<agl::TextureImage*>(image), location, slot);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_system_textures_write(void* view, uint32_t table) {
    static_cast<agl::SystemTextureTable*>(view)->Write(table);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_texture_sampler_update(void* sampler, uint32_t dirty) {
    static_cast<agl::TextureSamplerData*>(sampler)->Update(dirty);
}
extern "C" __attribute__((visibility("default"))) uint32_t hr_host_spine_texture_sampler_refresh(uint32_t* state, void* sampler) {
    (void)state;
    return static_cast<agl::TextureSamplerData*>(sampler)->Refresh();   // (state: its dirty word)
}
extern "C" __attribute__((visibility("default"))) int32_t hr_host_spine_sampler_register(void* manager, const void* desc, const char* name) {
    const int32_t id = agl::RegisterSampler(*static_cast<agl::RenderManager*>(manager), *static_cast<const agl::SamplerDesc*>(desc), name);
    return id == -1 ? 0xffff : id;
}
extern "C" __attribute__((visibility("default"))) int32_t hr_host_spine_sampler_register_at(void* manager, uint32_t index, const void* desc, uint32_t hash, const char* name) {
    return agl::RegisterSamplerAt(*static_cast<agl::RenderManager*>(manager), index, *static_cast<const agl::SamplerDesc*>(desc), static_cast<uint16_t>(hash), name);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_sampler_release(int16_t* id) {
    agl::ReleaseSampler(*id);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_program_create(void* program) {
    static_cast<agl::ShaderProgram*>(program)->Create();
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_program_resolve(void* program, uint32_t dirty) {
    static_cast<agl::ShaderProgram*>(program)->Resolve(dirty);
}
extern "C" __attribute__((visibility("default"))) void* hr_host_spine_uniform_ring_allocate(const void* data, uint64_t size) {
    return &agl::GetUniformRing().Allocate(data, size);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_sampler_show(void* sampler, const void* texture, uint32_t is_new) {
    auto& target = *static_cast<agl::TextureSamplerData*>(sampler);
    if (is_new != 0) target.InitializeState();
    target.Show(*static_cast<const agl::RegisteredTextureData*>(texture));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_sampler_show_default(void* sampler) {
    static_cast<agl::TextureSamplerData*>(sampler)->ShowDefault();
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_image_show(void* image, const void* texture, uint32_t level, uint32_t layer) {
    static_cast<agl::TextureImage*>(image)->Show(*static_cast<const agl::RegisteredTextureData*>(texture), level, layer);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_target_show(void* target, const void* texture, uint32_t level, uint32_t layer) {
    static_cast<agl::TargetData*>(target)->Show(*static_cast<const agl::RegisteredTextureData*>(texture), level, layer);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_target_init(void* target, const void* texture, uint32_t level, uint32_t layer, uint32_t is_depth) {
    const engine::Addresses& addresses = engine::GetAddresses();
    const void* pTable = is_depth != 0 ? addresses.pDepthTargetVirtuals : addresses.pColorTargetVirtuals;
    auto& made = *static_cast<agl::TargetData*>(target);
    made.Initialize(static_cast<const uint8_t*>(pTable) + agl::kVirtualTableHeader, level, layer);
    made.Show(*static_cast<const agl::RegisteredTextureData*>(texture), level, layer);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_compute_list_begin(void* holder, void* parent, uint32_t kind, uint32_t options, int32_t sort_key) {
    agl::BeginComputeList(*static_cast<agl::DrawHolder*>(holder), static_cast<agl::DrawHolder*>(parent), kind, options, sort_key);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_depth_grid_end(void* buffer, void* holder, uint32_t has_xlu) {
    static_cast<agl::DepthBufferDraw*>(buffer)->DispatchEnd(*static_cast<agl::DrawHolder*>(holder), (has_xlu & 1) != 0);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_depth_grid_bind(const void* grid, void* holder, const void* program, int32_t view) {
    static_cast<const agl::record::DepthGridBlocks*>(grid)->Bind(*static_cast<agl::DrawHolder*>(holder),
                                                                 *static_cast<const agl::ShaderProgram*>(program), view);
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
extern "C" __attribute__((visibility("default"))) void hr_host_spine_blit_copy(void* holder, const void* draw) {
    const hr::TranslatedFrame frame;
    agl::record::CopyTexture(*static_cast<agl::DrawHolder*>(holder), *static_cast<const agl::record::TextureDraw*>(draw));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_draw_texture(void* holder, const void* program, const void* draw) {
    agl::record::DrawTexture(*static_cast<agl::DrawHolder*>(holder), *static_cast<const agl::ShaderProgram*>(program),
                             *static_cast<const agl::record::TextureDraw*>(draw));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_draw_reduced_texture(void* holder, const void* draw, uint32_t reduction, float value) {
    agl::record::DrawReducedTexture(*static_cast<agl::DrawHolder*>(holder), *static_cast<const agl::record::TextureDraw*>(draw), reduction,
                                    value);
}
