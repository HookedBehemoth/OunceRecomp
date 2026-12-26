# Render targets

## Sizes

| Size | Meaning | Default |
|---|---|---|
| Output `O` | what the host tells the game (`ounce::GetOutputSize`) | 2560 x 1440 |
| Frame `F` | the composed picture: `O` times the game's graphics scale (0.8 in output mode 0, else 1.0) | 2048 x 1152 |
| Scene `S` | the 3D: 3/4 of `O`, times the graphics scale, times the 3D scale `s` | 1536 x 864 |

- The window's size does not reach the game: the present blits into the swapchain.
- A change of `s` (`render_scale`) works in play. `F`, the UI layer and the window textures are made once at boot. A scale
  above the boot one waits for the next start, because the target pool and the game's memory are sized at boot.
- The target pool scales with `O`, and with `s` where that is above 1 at boot (`ounce_RenderTargetPool.cpp`).
- Some passes take their viewport from the view rectangle, not from the target. Only passes that read the target's own size,
  as the local shadows do, can be resized at the allocator.
- The descriptor of `agl::DynamicTextureAllocator::Allocate` says which targets are transient (freed within the frame): those live in
  [the transient pool](transient-pool.md).

The RGBA8 scene-sized target is a screen-space mask, not normals: the frame is forward-rendered.

## Shadows

| Kind | Size |
|---|---|
| sun cascades | from the game's quality table, not from the scene file's `DepthShadowTexWidth`: 1600 x 1600 x 3, D16 |
| local lights | set per light each frame, square; one map per light and frame |
| static sun shadow | 12288 x 12288 D16, made once |

- libs rounds a local map up to a size class (`gsys_LocalShadowMap.cpp`) so that few shapes exist.
- Filter widths are in texels: a larger map has a narrower penumbra unless the filter scales too.

## Upscaling

libs keeps one of agl's three networks, the one of variable ratio that every scene asks for
(`gsys::SmaaRenderer::Table::Load`), and `gsys::SmaaRenderer::UpdateScale` gives the 3D its size; the choices are in
`ounce_Upscale.h`. The game's network cannot take a frame down, so above
100% only the host's filters run.

A temporal upscaler (FSR3, XeSS, DLSS) is not there. The game provides depth at the render size (`RawDepth(Full)`, D32F, 0 at
the near plane), but no motion vectors, no jittered projection and no target that carries colour across frames. Motion
vectors can be derived from depth and the two frames' matrices.
