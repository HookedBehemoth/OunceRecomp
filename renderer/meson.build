# ounce_renderer.so: the direct back end's sources in this folder, linked with the translator (third_party/eden,
# third_party/sirit) and zstd's decoder. api/ holds what the runtime and the back end share.

# (the generated headers' folder: include_directories('.') puts the build folder before the source folder, so
# <shaders/...> finds the SPIR-V headers made there, not the checked-in copies. Meson names it relative to the build
# root, as ninja names the generated headers: an absolute path is another file to ninja, and a change would reach the
# objects one build late. The stamp headers' -include below is named the same way)
vk_inc = include_directories('.')
gen_dir = fs.relative_to(meson.current_build_dir(), meson.project_build_root())
gpu_api_inc = include_directories('api')

# (the checked-in *_spv.h copies: `meson test` keeps them equal to the sources)
cmp = find_program('cmp')
spv_headers = []
subdir('shaders')

vk_sources = files(
  'vk_assets.cpp',
  'vk_cache_file.cpp',
  'vk_barrier.cpp',
  'vk_barrier_dep.cpp',
  'vk_check.cpp',
  'vk_cmd.cpp',
  'vk_draw.cpp',
  'vk_dump.cpp',
  'vk_fence.cpp',
  'vk_formats.cpp',
  'vk_pool.cpp',
  'vk_image.cpp',
  'vk_lists.cpp',
  'vk_main.cpp',
  'vk_marks.cpp',
  'vk_fault.cpp',
  'vk_pass.cpp',
  'vk_memory.cpp',
  'vk_precompile.cpp',
  'vk_present.cpp',
  'vk_passtime.cpp',
  'vk_pstats.cpp',
  'vk_query.cpp',
  'vk_readback.cpp',
  'vk_spv_late.cpp',
  'vk_state.cpp',
  'vk_sync.cpp',
  'vk_task.cpp',
  'vk_upscale.cpp',
  'vk_vma.cpp',
  'vk_work.cpp',
  'vk_host_windows.cpp',   # (Windows only: the executable named for the delay-load of its imports; empty elsewhere)
  'vk_cmd_api.cpp',
)
vk_args = renderer_cpp_args
vk_deps = [eden_dep, zstd_dep]
vk_incs = [vk_inc, gpu_api_inc, host_os_inc, headers_inc]

# (the shader stamps, each force-included into the one file whose program cache it keys; Meson takes no per-file
# flags, so each of those files is a library of its own. The compiler and its flags are in the stamp: they build the
# translator)
cpp = meson.get_compiler('cpp')
toolchain = [cpp.get_id(), cpp.version()] + renderer_cpp_args
stamped = []
foreach kind, src : {'graphics': 'vk_shader.cpp', 'compute': 'vk_compute.cpp'}
  stamp = custom_target('shader_stamp_' + kind + '.h',
    output: 'shader_stamp_' + kind + '.h',
    depfile: 'shader_stamp_' + kind + '.h.d',
    command: [python, '-I', files('meson/shader_stamp.py'), kind, '@OUTPUT@', '@DEPFILE@',
              root / 'third_party/eden', root / 'third_party/sirit', '--'] + toolchain)
  stamped += static_library('dx_' + fs.stem(src), [src, stamp] + spv_headers,
    cpp_args: vk_args + ['-include', gen_dir / 'shader_stamp_' + kind + '.h'],
    include_directories: vk_incs, dependencies: vk_deps,
    implicit_include_directories: false, pic: true, build_by_default: false)
endforeach

# (what the renderer calls in the executable: api/host_exports.h's rows. Linux: undefined here, bound to the
# executable's exports of the same rows when the loader maps the library (the executable links it as a needed library,
# soname ounce_renderer.so, found beside it). Windows: imported from ounce_host.lib, an import library of the same rows
# for the module "ounce_host.exe", delay-loaded and mapped to the process's own module (vk_host_windows.cpp); an
# unresolved symbol is a failed build here too. The DLL's own import library, ounce_renderer.lib, is what the
# executable links)
host_exports_h = root / 'renderer/api/host_exports.h'
if windows
  host_def = custom_target('host_exports.def',
    output: 'host_exports.def',
    command: [python, '-I', files('meson/host_exports_def.py'), host_exports_h, '@OUTPUT@'],
    depend_files: [host_exports_h])
  llvm_lib = find_program('llvm-lib', 'lib')
  host_lib = custom_target('ounce_host.lib',
    input: host_def,
    output: 'ounce_host.lib',
    command: [llvm_lib, '/nologo', '/machine:x64', '/def:@INPUT@', '/out:@OUTPUT@'])
  so_link_args = target_args + ['-fuse-ld=lld', '-Wl,/MAP:' + meson.current_build_dir() / 'ounce_renderer.dll.map',
                                '-Wl,/OPT:REF', '-Wl,/OPT:ICF', meson.current_build_dir() / 'ounce_host.lib',
                                '-Wl,/DELAYLOAD:ounce_host.exe', 'delayimp.lib',
                                '-Wl,/IMPLIB:' + meson.current_build_dir() / 'ounce_renderer.lib'] + cxx_link_args
  so_link_depends = [host_lib]
else
  so_link_args = target_args + ['-fuse-ld=lld', '-Wl,-Map=' + meson.current_build_dir() / 'ounce_renderer.so.map',
                                '-Wl,-soname,ounce_renderer.so', '-Wl,--version-script=' + (root / 'renderer/meson/ounce_renderer.ver'),
                                '-Wl,-Bsymbolic', '-Wl,--gc-sections',
                                '-ldl', '-lpthread', '-lm'] + cxx_link_args
  so_link_depends = [files('meson/ounce_renderer.ver')]
endif
vk_static = static_library('ounce_renderer_static', vk_sources, spv_headers,
  cpp_args: vk_args + ['-DOUNCE_RENDERER_STATIC'], include_directories: vk_incs, dependencies: vk_deps,
  implicit_include_directories: false, build_by_default: false)

vk_so = shared_module('ounce_renderer', vk_sources, spv_headers,
  cpp_args: vk_args, include_directories: vk_incs, dependencies: vk_deps,
  implicit_include_directories: false,
  link_whole: [eden_lib, sirit_lib, zstd_lib] + stamped,
  name_prefix: '',
  link_args: so_link_args,
  link_depends: so_link_depends)

# (the loader binds it at the executable's start: an unresolved symbol is a failed build here, not a game that does not
# start)
exe = get_option('exe') == '' ? '' : root / get_option('exe')
if not windows
  custom_target('ounce_renderer.so.symbols',
    input: vk_so,
    output: 'ounce_renderer.so.symbols',
    command: [python, '-I', files('meson/check_symbols.py'), nm, '@INPUT@', '@OUTPUT@', host_exports_h, exe, get_option('sysroot')],
    depend_files: exe == '' ? [host_exports_h] : [exe, host_exports_h],
    build_by_default: true)
endif
