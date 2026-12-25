Dear ImGui 1.93.1, from https://github.com/ocornut/imgui (tag v1.93.1, the source archive imgui-1.93.1.tar.gz, sha256
ab054563b427b32d3096a1bd975813d355aaabecfeb537f13cfda9d1dedfe2af), unmodified: imgui.cpp, imgui.h, imgui_internal.h,
imgui_draw.cpp, imgui_tables.cpp, imgui_widgets.cpp, imconfig.h, imstb_rectpack.h, imstb_textedit.h, imstb_truetype.h,
backends/imgui_impl_vulkan.cpp and backends/imgui_impl_vulkan.h. MIT license (LICENSE.txt).

Built as a static library by third_party/imgui/meson.build (with IMGUI_IMPL_VULKAN_NO_PROTOTYPES: the renderer hands it
its Vulkan functions) and linked into the renderer's archive. Used by libs/src/vk/vk_overlay.cpp only: the display-list
viewer's panel (docs/dlist.md), drawn over the presented image while the viewer holds a frame.
