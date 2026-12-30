# guest (docs/libs-cpp-plan.md): the game's program as the lifter translated it, its memory, threads and contexts, on host
# alone: libguest.a, which the game's executable links beside libs. The lifted code calls the functions in extern "C"
# blocks here by name (ounce/lift, third_party/a64-kit/rt/a64.h)
guest_sources = files(
  'guest_Api.cpp',
  'guest_Call.cpp',
  'guest_Clock.cpp',
  'guest_CodePointers.cpp',
  'guest_Context.cpp',
  'guest_CorePlacement.cpp',
  'guest_Crash.cpp',
  'guest_Exceptions.cpp',
  'guest_Fiber.cpp',
  'guest_FixedAddresses.cpp',
  'guest_FloatingPoint.cpp',
  'guest_Jump.cpp',
  'guest_Jump.' + host_system + '.S',
  'guest_Kernel.cpp',
  'guest_Memory.cpp',
  'guest_Stops.cpp',
  'guest_SupervisorCalls.cpp',
  'guest_Thread.cpp',
  'guest_ThreadPins.cpp',
  'guest_Trace.cpp',
)
if windows
  # (guest::Enter's call of a function whose x0 and x1 are read: guest_Call.h)
  guest_sources += files('guest_Call.windows.S')
endif
# (a thread-local is read on every call into the guest: the executable's own, not looked up as a library's)
guest_cpp_args = host_cpp_args + ['-ftls-model=initial-exec']
guest_inc = include_directories('../../../third_party/a64-kit/rt')
guest_lib = static_library('guest', guest_sources,
  cpp_args: guest_cpp_args,
  c_args: target_args,
  include_directories: [host_inc, guest_inc],
  implicit_include_directories: false,
  pic: true,
  build_by_default: false)
guest_dep = declare_dependency(link_with: [guest_lib, host_lib], include_directories: host_inc)
