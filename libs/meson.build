# The engine libraries (libs/): the game's renderer code as typed C++ shaped like the engine's own libraries (nn::util,
# nn::gfx, nn::g3d, nn::vfx, sead, agl, gsys, tera). Headers as "nn/...", "sead/...", "agl/..." from libs/include.
# Built in the zoo configuration only (meson setup -Dzoo=true); its tests and lint run under `meson test --suite libs`.
nn_cpp_args = target_args + ['-std=c++20', '-O2', '-g', '-DNDEBUG', '-fno-exceptions', '-fno-rtti',
                             '-Wall', '-Wextra', '-Wpedantic', '-Werror',
                             # (offsetof on the engine's non-standard-layout classes: fixed by the ABI; as Atmosphère)
                             '-Wno-invalid-offsetof'] + meson.get_compiler('cpp').get_supported_arguments([
    '-Wno-unused',
    '-Wno-unused-parameter',
    '-Wno-unused-private-field',
    '-Wno-unused-but-set-global',
    '-Wno-unused-but-set-variable',
])

nn_inc = include_directories('include')

nn_lib = static_library('nn', files(
    'src/util/util_Arithmetic.cpp',
    'src/util/util_Matrix.cpp',
    'src/gfx/gfx_CommandBuffer.cpp',
    'src/gfx/gfx_VulkanShim.cpp',
    'src/g3d/g3d_ResShaderParam.cpp',
    'src/g3d/g3d_MaterialObj.cpp',
    'src/g3d/g3d_SkeletonObj.cpp',
    'src/g3d/g3d_ShapeObj.cpp',
    'src/vfx/vfx_TemporaryBuffer.cpp',
    'src/vfx/vfx_EmitterBuffer.cpp',
    'src/vfx/vfx_Primitive.cpp',
    'src/vfx/vfx_Renderer.cpp',
    'src/vfx/vfx_System.cpp',
    'src/vfx/vfx_Compute.cpp',
    'src/sead/sead_Projection.cpp',
    'src/sead/sead_Frustum.cpp',
    'src/sead/sead_Camera.cpp',
    'src/agl/agl_Parameter.cpp',
    'src/agl/agl_ParameterIO.cpp',
    'src/agl/agl_DrawContext.cpp',
    'src/agl/agl_CubeMap.cpp',
    'src/agl/agl_PrimitiveShape.cpp',
    'src/agl/agl_ViewFrustumCluster.cpp',
    'src/agl/agl_OcclusionDepth.cpp',
    'src/agl/agl_DepthBufferEx.cpp',
    'src/agl/agl_OcclusionQuery.cpp',
    'src/gsys/gsys_ModelUnit.cpp',
    'src/gsys/gsys_DrawList.cpp',
    'src/gsys/gsys_VfxCallback.cpp',
    'src/gsys/gsys_VfxDraw.cpp',
    'src/gsys/gsys_VfxWaterPass.cpp',
    'src/gsys/gsys_PassKeyDraw.cpp',
    'src/gsys/gsys_EnvCubeCapture.cpp',
    'src/gsys/gsys_Env.cpp',
    'src/gsys/gsys_Water.cpp',
    'src/gsys/gsys_View.cpp',
    'src/gsys/gsys_Cull.cpp',
    'src/gsys/gsys_Occluder.cpp',
    'src/gsys/gsys_Foliage.cpp',
    'src/gsys/gsys_CameraAlpha.cpp',
    'src/gsys/gsys_CameraAlphaRenderer.cpp',
    'src/gsys/gsys_Shadow.cpp',
    'src/gsys/gsys_SunShadow.cpp',
    'src/gsys/gsys_SunShadowCameras.cpp',
    'src/gsys/gsys_SunShadowTarget.cpp',
    'src/gsys/gsys_SunShadowCascades.cpp',
    'src/gsys/gsys_LocalShadow.cpp',
    'src/gsys/gsys_JobRecord.cpp',
    'src/gsys/gsys_ModelViews.cpp',
    'src/gsys/gsys_InstanceDraw.cpp',
    'src/gsys/gsys_ShapeCull.cpp',
    'src/tera/tera_Node.cpp',
    'src/tera/tera_TextureFormat.cpp',
    'src/tera/tera_Height.cpp',
    'src/tera/tera_GridMesh.cpp',
    'src/tera/tera_MaskCache.cpp',
    'src/tera/tera_NormalMap.cpp',
    'src/tera/tera_GroundSelect.cpp',
    'src/tera/tera_GroundDraw.cpp',
  ),
  cpp_args: nn_cpp_args,
  include_directories: nn_inc,
  implicit_include_directories: false,
  pic: true,
  build_by_default: false)

nn_dep = declare_dependency(
  link_with: nn_lib,
  include_directories: nn_inc)

foreach t : ['util', 'gfx', 'g3d', 'vfx', 'sead', 'agl', 'gsys', 'tera', 'water', 'cull', 'foliage', 'foundation']
  test('test_' + t,
    executable('libs_test_' + t, 'tests/test_' + t + '.cpp',
      cpp_args: nn_cpp_args,
      link_args: cxx_link_args,
      dependencies: nn_dep,
      implicit_include_directories: false,
      build_by_default: false),
    suite: 'libs')
endforeach

test('lint', python, args: ['-I', files('tools/lint.py'), '--root', meson.current_source_dir()], suite: 'libs')
