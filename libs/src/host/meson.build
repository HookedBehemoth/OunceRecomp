# host (docs/libs-cpp-plan.md): the PC below everything of ours, libhost.a, which the game's executable links beside the
# renderer. Unlike the rest of libs it is built on Windows too.
if host_machine.system() == 'linux'
  host_system = 'linux'
elif windows
  host_system = 'windows'
else
  error('libs/src/host has no code for ' + host_machine.system())
endif

host_sources = files(
  'host_Crash.cpp',
  'host_Error.cpp',
  'host_Futex.cpp',
  'host_GamePath.cpp',
  'host_Log.cpp',
  'host_LogApi.cpp',
  'host_Mutex.cpp',
  'host_Notice.cpp',
  'host_OsApi.cpp',
  'host_Process.cpp',
  'host_Settings.cpp',
  'host_Thread.cpp',
  'media/host_Gamepads.cpp',
  'media/host_MediaApi.cpp',
  'media/host_Motion.cpp',
  'media/host_Rumble.cpp',
  'media/host_Sdl.cpp',
  'media/host_Sound.cpp',
  'media/host_Window.cpp',
)
foreach part : ['Clock', 'Fault', 'Fiber', 'File', 'Futex', 'Memory', 'Module', 'PageWatch', 'Process', 'SystemError', 'Thread']
  host_sources += files('host_' + part + '.' + host_system + '.cpp')
endforeach

host_cpp_args = cxx_include_args + target_args + ['-D_GNU_SOURCE', '-std=c++20', '-O2', '-g', '-DNDEBUG',
  '-ffunction-sections', '-fdata-sections', '-fno-exceptions', '-fno-rtti', '-Wall', '-Wextra', '-Wpedantic', '-Werror']
host_inc = include_directories('../../include')
# (the SDL3 the executable links; -isystem: its headers are not ours to warn about)
sdl_dir = get_option('sdl_headers') / 'include'
if not fs.is_file(root / sdl_dir / 'SDL3/SDL.h')
  error('no SDL headers: ' + root / sdl_dir / 'SDL3/SDL.h' + ' is missing (-Dsdl_headers=<the folder that ounce tool sdl prints>)')
endif
sdl_inc = include_directories(sdl_dir, is_system: true)
host_lib = static_library('host', host_sources,
  cpp_args: host_cpp_args,
  include_directories: [host_inc, sdl_inc],
  implicit_include_directories: false,
  pic: true,
  build_by_default: false)
host_dep = declare_dependency(link_with: host_lib, include_directories: host_inc)
