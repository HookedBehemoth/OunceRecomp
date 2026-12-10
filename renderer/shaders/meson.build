# The renderer's own shaders as SPIR-V headers (<name>_spv.h, array <name>_spv), made in the build folder: its compute
# shaders, and the display-list viewer's flat fragment shader (vk_draw.cpp draw_flat).
foreach src : ['report_resolve.comp', 'task_prep.comp', 'upscale.comp', 'dlist_flat.frag']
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
