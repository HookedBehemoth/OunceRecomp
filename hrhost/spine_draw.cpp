// The drawing helpers' entry points (docs/graphics/seam/frame-spine.md)
#include "hr_host.h"

#include <chrono>
#include <thread>

#include "agl/agl_DrawRecord.h"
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

extern "C" __attribute__((visibility("default"))) void hr_host_spine_init_state(void* state) {
    agl::record::Initialize(*static_cast<agl::DrawState*>(state));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_apply_state(const void* state, void* holder) {
    agl::record::Apply(Holder(holder), *static_cast<const agl::DrawState*>(state));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_bind_program(const void* program, void* holder) {
    agl::record::BindProgram(Holder(holder), Program(program));
}
extern "C" __attribute__((visibility("default"))) uint32_t hr_host_spine_resolve_program(uint32_t* dirty, const void* program) {
    return agl::record::ResolveProgram(*dirty, Program(program));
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
extern "C" __attribute__((visibility("default"))) void hr_host_spine_push_target(void* holder, void* target, const char* name) {
    agl::record::PushTarget(Holder(holder), *static_cast<agl::RenderBuffer*>(target), name);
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
    agl::record::Barrier(Holder(holder), *static_cast<const agl::record::BarrierTarget*>(target), {*stages});
}
