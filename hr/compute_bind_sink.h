// A compute pass port's binds: while g_compute_binds is set on a thread, render/occlusion_gated_draw.h's
// command_bind_uniform_buffer / command_bind_storage_buffer (the NVN binds ubo_object_bind's port makes,
// hr/cull_shapes_port.cpp) go to it instead of the drawer recorder (the renderer's W1: view_frustum_cluster_dispatch)
#pragma once

#include <cstdint>

namespace agl {
struct ShaderProgram;
}  // namespace agl

namespace hr {

struct ComputeBindSink {
    virtual ~ComputeBindSink() = default;
    virtual void bind(bool storage, int32_t stage, int32_t slot, uint64_t address, uint64_t size) = 0;
};
inline thread_local ComputeBindSink* g_compute_binds = nullptr;

/// While set, agl::ShaderProgram::Activate (the engine's shader_program_bind) goes to it: the renderer's compute passes
/// that run libs code on hr's objects (W1: agl::DispatchViewFrustumCluster)
struct ProgramSink {
    virtual ~ProgramSink() = default;
    virtual void activate(const agl::ShaderProgram& program) = 0;
};
inline thread_local ProgramSink* g_program_sink = nullptr;

/// agl::GetSystemShaderProgram's table (the agl shader manager's system programs): hr's programs, set around the
/// libs code that reads them
inline thread_local const agl::ShaderProgram* g_system_programs[256] = {};

}  // namespace hr
