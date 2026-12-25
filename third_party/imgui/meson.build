# Dear ImGui (PROVENANCE.md): the display-list viewer's panel (libs/src/vk/vk_overlay.cpp), drawn by its Vulkan backend with
# the renderer's functions (IMGUI_IMPL_VULKAN_NO_PROTOTYPES: ImGui_ImplVulkan_LoadFunctions). A static library, imgui_lib,
# and imgui_dep: its headers and the defines both sides compile with. No files, no shell, no clipboard of its own.
imgui_args = ['-DIMGUI_IMPL_VULKAN_NO_PROTOTYPES', '-DIMGUI_DISABLE_OBSOLETE_FUNCTIONS', '-DIMGUI_DISABLE_DEFAULT_SHELL_FUNCTIONS',
              '-DIMGUI_DISABLE_WIN32_FUNCTIONS']
imgui_lib = static_library('dx_imgui', files(
    'imgui.cpp', 'imgui_draw.cpp', 'imgui_tables.cpp', 'imgui_widgets.cpp', 'backends/imgui_impl_vulkan.cpp'),
  cpp_args: renderer_cpp_args + imgui_args,
  include_directories: [include_directories('.'), headers_inc],
  implicit_include_directories: false, pic: true, build_by_default: false)
imgui_dep = declare_dependency(include_directories: include_directories('.', 'backends'), compile_args: imgui_args)
