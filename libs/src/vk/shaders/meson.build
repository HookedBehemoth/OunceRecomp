# The renderer's own shaders as SPIR-V headers (<name>_spv.h, array <name>_spv), made in the build folder: its compute
# shaders, the two of a masked clear (vk_draw.cpp clear_draw), the display-list viewer's flat fragment shader (draw_flat) and its view's three (dlist_view.glsl,
# vk_overlay.cpp: one a sampled type).
foreach src : ['report_resolve.comp', 'task_prep.comp', 'upscale.comp', 'clear.vert', 'clear_color.frag', 'dlist_flat.frag', 'dlist_view_f.comp', 'dlist_view_u.comp',
               'dlist_view_i.comp']
  name = src.split('.')[0]
  spv = custom_target(name + '_spv.h',
    input: src,
    output: name + '_spv.h',
    depfile: name + '_spv.h.d',
    command: [glslang, '--quiet', '-V', '--target-env', 'vulkan1.3', '--vn', name + '_spv',
              '--depfile', '@DEPFILE@', '-o', '@OUTPUT@', '@INPUT@'])
  spv_headers += spv
  test(name + '_spv.h matches the checked-in copy', cmp, args: [spv, files(name + '_spv.h')], suite: 'renderer')
endforeach
