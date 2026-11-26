# The engine ports (hr/port/): whole-function C++ ports of the engine code that decides what a pass is fed, each file's
# header comment giving the function's address range, callers and fields. Inputs are plain structs; the engine
# functions not ported are the hook_* declarations, defined by the integration. No fused multiply-add the code does not
# have: -ffp-contract=off, and std::fma where the engine has fmadd / fmla.
hr_port_lib = static_library('hr_port', files(
    'param_node.cpp', 'instance_lod.cpp', 'cull_visible.cpp', 'cull_occluder.cpp', 'cull_instances_view.cpp'),
  cpp_args: ['-std=c++20', '-O2', '-g', '-Wall', '-Wextra', '-Wno-unused-parameter', '-ffp-contract=off',
             '-fno-fast-math'],
  include_directories: include_directories('..'),
  implicit_include_directories: false,
  pic: true,
  build_by_default: false)
hr_port_dep = declare_dependency(link_with: hr_port_lib, include_directories: include_directories('..'))
